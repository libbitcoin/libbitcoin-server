import { hexToBytes } from '@noble/hashes/utils.js';
import { z } from 'zod';
import { AddressQueriesDisabledError } from '@/lib/api/errors';
import {
  AddressActivityItem,
  AddressOutputs,
  AddressOutputsHold,
  AddressUtxo,
  AdvertisedService,
  BlockchainClientConfiguration,
  BlockHeaderDetail,
  BlockValidation,
  BlockStats,
  BlockSummary,
  BlockTransaction,
  BlockchainClient,
  BlockchainEventHandler,
  BlockchainEventStatus,
  BlockchainEventStatusHandler,
  BlockchainEventTransport,
  BlockReference,
  BranchHeader,
  ChainBranch,
  FaucetState,
  HeaderTop,
  SocketChannel,
  PoolFees,
  RecentMiners,
  TemplateTransaction,
  TransactionInput,
  TransactionSizes,
  TransactionSummary,
  TransactionOutputSpend,
} from '../client';
import {
  BlockHeaderResponse,
  PrunedInputResponse,
  TxOutputResponse,
  TxPoint,
  TxResponse,
  computeConfirmations,
  toBlockSummary,
  hasWitnessSizes,
  mapOutput,
  mapPrunedInput,
  mapTransaction,
  outputAddresses,
  scriptHashFromAddress,
} from './libbitcoin-mapper';
import { identifyMiner, type Miner } from '@/lib/utils/miner';
import { transactionRate } from '@/lib/utils/format';
import { difficultyChange, retargetHeights, type RetargetState } from '@/lib/utils/retarget';
import { claimFaucet, readFaucetState } from '@/lib/faucet';
import { addressPath, isAddressPath } from '@/lib/utils/routes';
import { replyStatus, requestPool, type PoolLease, type PoolListener, type SocketReply } from '@/lib/api/request-pool';

interface LibbitcoinClientOptions {
  baseUrl: string;
  pollIntervalMs?: number;
}

// Bound parallel reads of blocks, prevouts and spenders.
const REQUEST_CONCURRENCY = 8;
// Allow the same ten-minute scan window as a wallet snapshot.
const ADDRESS_REQUEST_TIMEOUT_MS = 600_000;
const TOP_QUERY_PATH = '/v1/top?format=json';
const BRANCH_WALK_LIMIT = 64;
// Miners are cached by height only at this depth, below which reorganization is not expected.
const MINER_CACHE_DEPTH = 6;
const TOP_SUBSCRIBE_PATH = '/v1/top/subscribe?format=json';
const TOP_UNSUBSCRIBE_PATH = '/v1/top/subscribe?format=json&stop=true';
const TRANSACTION_SUBSCRIBE_PATH = '/v1/tx/subscribe?format=json';
const TRANSACTION_UNSUBSCRIBE_PATH = '/v1/tx/subscribe?format=json&stop=true';
const TEMPLATE_SUBSCRIBE_PATH = '/v1/template/subscribe?format=json';
const TEMPLATE_UNSUBSCRIBE_PATH = '/v1/template/subscribe?format=json&stop=true';
const WEBSOCKET_CONNECT_TIMEOUT_MS = 5_000;
const WEBSOCKET_HEARTBEAT_INTERVAL_MS = 15_000;
const WEBSOCKET_RESPONSE_TIMEOUT_MS = 45_000;
const EVENT_STREAM_STOP_DELAY_MS = 2_500;
// After a websocket failure the client falls back to polling and retries the
// websocket with exponential backoff between these bounds.
const WEBSOCKET_RETRY_MIN_DELAY_MS = 5_000;
const WEBSOCKET_RETRY_MAX_DELAY_MS = 300_000;

const blockValidationSchema = z.object({
  hash: z.string().regex(/^[0-9a-f]{64}$/iu),
  mtp: z.number().int().nonnegative().max(0xffffffff).optional(),
  state: z
    .object({
      validated: z.boolean().optional(),
      confirmed: z.boolean().optional(),
      candidate: z.boolean().optional(),
      confirmable: z.boolean().optional(),
      unconfirmable: z.boolean().optional(),
    })
    .optional(),
  forks: z.record(z.string(), z.boolean()).optional(),
});

interface TxDetailsConfirmedResponse {
  height: number;
  position: number;
  sigops?: number;
}

interface TxDetailsResponse {
  wtxid?: string;
  segregated?: boolean;
  coinbase?: boolean;
  nominal: number;
  maximal?: number;
  weight?: number;
  virtual?: number;
  value?: number;
  spend?: number;
  fee?: number;
  /** When the tx was pooled, in seconds, if unconfirmed. */
  time?: number;
  confirmed?: TxDetailsConfirmedResponse;
  confirmable?: boolean;
}

const TOP_CACHE_TTL_MS = 5_000;
const topCache = new Map<string, { promise: Promise<number>; expiresAt: number }>();

const inFlightRequests = new Map<string, Promise<unknown>>();
const pools = new Map<string, ReturnType<typeof requestPool>>();

// The request sockets of a service, undefined without a websocket.
function servicePool(baseUrl: string): ReturnType<typeof requestPool> | undefined {
  const url = resolveWebSocketUrl(baseUrl);
  if (!url) return undefined;
  let pool = pools.get(url);
  if (!pool) {
    pool = requestPool(url);
    pools.set(url, pool);
  }
  return pool;
}

// The reply to a target of a service, over its request sockets.
async function poolReply(baseUrl: string, target: string, signal?: AbortSignal, timeoutMs?: number): Promise<SocketReply> {
  const pool = servicePool(baseUrl);
  if (!pool) throw new TypeError(`No websocket for ${baseUrl}.`);
  return pool(target, signal, timeoutMs);
}

// As poolReply, throwing error reply.
async function poolRequest(baseUrl: string, target: string, signal?: AbortSignal): Promise<SocketReply> {
  const reply = await poolReply(baseUrl, target, signal, isAddressPath(target) ? ADDRESS_REQUEST_TIMEOUT_MS : undefined);
  if (typeof reply === 'string') {
    const status = replyStatus(reply);
    if (status !== undefined) {
      throw new LibbitcoinApiError(`Request failed ${String(status)}: ${reply || 'Not Found'}`, status);
    }
  }
  return reply;
}

class LibbitcoinApiError extends Error {
  constructor(
    message: string,
    readonly status: number
  ) {
    super(message);
    this.name = 'LibbitcoinApiError';
  }
}

const feesSchema = z.object({
  count: z.number(),
  virtual: z.number(),
  fee: z.number(),
  histogram: z.array(z.tuple([z.number(), z.number()])),
  estimates: z
    .partialRecord(
      z.enum(['basic', 'geometric', 'economical', 'conservative']),
      z.record(z.string(), z.number().nullable())
    )
    .nullable()
    .optional()
    .transform((value) => value ?? null),
  projection: z
    .array(z.array(z.tuple([z.number(), z.number()])))
    .nullable()
    .optional()
    .transform((value) => value ?? null),
});

const hashesSchema = z.array(z.string());

const headerTopsSchema = z.array(
  z.object({
    hash: z.string(),
    height: z.number().int().nonnegative(),
    header: z.object({ previous: z.string(), timestamp: z.number() }),
    chain: z.enum(['confirmed', 'candidate']).optional(),
  })
);

const configurationSchema = z.object({
  store: z.object({
    address: z.boolean(),
    filter: z.boolean(),
    turbo: z.boolean(),
    silent: z.number().int().nonnegative().nullable(),
    pruned: z.number().int().nonnegative().nullable().optional(),
  }),
  node: z.object({ network: z.string().trim().min(1) }).catchall(z.unknown()),
  network: z.record(z.string(), z.unknown()),
  prefix: z.object({
    p2kh: z.number().int().min(0).max(255),
    p2sh: z.number().int().min(0).max(255),
    witness: z.string().trim().min(1),
  }),
  wallet: z.object({
    donate_address: z.string().nullable().optional(),
    donate_name: z.string().nullable().optional(),
    donate_message: z.string().nullable().optional(),
    faucet_address: z.string().nullable().optional(),
    faucet_amount: z.number().int().nonnegative().optional(),
    faucet_cooldown_minutes: z.number().int().nonnegative().optional(),
    faucet_daily_limit: z.number().int().nonnegative().optional(),
  }),
  forks: z.record(z.string(), z.boolean()),
  server: z
    .record(
      z.string(),
      z.object({
        advertise: z.array(z.string()),
        payout_address: z.string().nullable().optional(),
        coinbase_tag: z.string().nullable().optional(),
        graffiti_budget: z.number().int().nonnegative().nullable().optional(),
        miner_outputs: z.number().int().nonnegative().nullable().optional(),
      })
    )
    .optional(),
});

function normalizeConfiguration(raw: unknown): BlockchainClientConfiguration {
  const parsed = configurationSchema.safeParse(raw);
  if (!parsed.success) {
    throw new Error('Invalid server configuration');
  }
  const { store, node, prefix, wallet, forks, network } = parsed.data;
  const served = raw as { server?: Record<string, AdvertisedService> };
  const flags = (source: Record<string, unknown>) =>
    Object.fromEntries(
      Object.entries(source).filter(
        (entry): entry is [string, boolean] => typeof entry[1] === 'boolean'
      )
    );
  const enabledForks = Object.entries(forks)
    .filter(([, enabled]) => enabled)
    .map(([fork]) => fork);
  return {
    address: store.address,
    filter: store.filter,
    turbo: store.turbo,
    silent: store.silent !== null,
    services: flags(node),
    protocol: flags(network),
    coin: enabledForks.includes('ltc_scrypt_proof_of_work') ? 'litecoin' : 'bitcoin',
    network: node.network,
    forks: enabledForks,
    wallet: { p2pkh: prefix.p2kh, p2sh: prefix.p2sh, hrp: prefix.witness },
    ...(wallet.donate_address ? { donateAddress: wallet.donate_address } : {}),
    ...(wallet.donate_name ? { donateName: wallet.donate_name } : {}),
    ...(wallet.donate_message ? { donateMessage: wallet.donate_message } : {}),
    ...(wallet.faucet_address
      ? {
          faucet: {
            address: wallet.faucet_address,
            amount: wallet.faucet_amount,
            cooldownMinutes: wallet.faucet_cooldown_minutes,
            dailyLimit: wallet.faucet_daily_limit,
          },
        }
      : {}),
    ...(typeof store.pruned === 'number' ? { pruned: store.pruned } : {}),
    server: served.server ?? {},
    source: raw,
  };
}

interface BlockHeaderContextState {
  count?: number;
  size?: number;
  weight?: number;
}

function extractHeaderContextState(context: unknown): BlockHeaderContextState | null {
  if (!isRecord(context) || !isRecord(context.state)) return null;
  const { count, size, weight } = context.state;
  return {
    count: typeof count === 'number' ? count : undefined,
    size: typeof size === 'number' ? size : undefined,
    weight: typeof weight === 'number' ? weight : undefined,
  };
}

function getHeaderContextMaximalSize(state: BlockHeaderContextState | null) {
  // In header context, size is nominal bytes and weight is (3 * nominal + maximal).
  if (state?.size === undefined || state.weight === undefined) return;
  return state.weight - 3 * state.size;
}

function blockSummary(header: BlockHeaderResponse, context: unknown): BlockSummary {
  const state = extractHeaderContextState(context);
  const summary = toBlockSummary(header, state?.count);
  summary.size = getHeaderContextMaximalSize(state);
  return summary;
}

function inputTotal({ coinbase, value }: TxDetailsResponse, fallback: number | null = null) {
  if (coinbase) return null;
  return value !== undefined && Number.isSafeInteger(value) && value >= 0 ? value : fallback;
}

function applyTxDetails(
  summary: TransactionSummary,
  details: TxDetailsResponse | null
): TransactionSummary {
  if (!details) return summary;

  return {
    ...summary,
    wtxid: details.wtxid || summary.wtxid,
    confirmable: details.confirmable === true,
    coinbase: details.coinbase === true,
    feeSats: typeof details.fee === 'number' ? details.fee : summary.feeSats,
    feeRate: transactionRate(details) ?? null,
    virtual: details.virtual,
    nominal: details.nominal,
    size: typeof details.maximal === 'number' ? details.maximal : summary.size,
    weight: typeof details.weight === 'number' ? details.weight : summary.weight,
    sigops:
      typeof details.confirmed?.sigops === 'number' ? details.confirmed.sigops : summary.sigops,
    totalInput: inputTotal(details, summary.totalInput),
    totalOutput: typeof details.spend === 'number' ? details.spend : summary.totalOutput,
  };
}

export async function fetchJson<T>(
  baseUrl: string,
  path: string,
  turbo?: boolean,
  signal?: AbortSignal
): Promise<T> {
  const normalized = path.startsWith('/') ? path : `/${path}`;
  let target = normalized.includes('?') ? normalized : `${normalized}?format=json`;
  if (turbo === false) target += '&turbo=false';
  const url = baseUrl + target;

  // Independently cancellable requests must not share another caller's lifetime.
  signal?.throwIfAborted();
  const existing = signal ? undefined : inFlightRequests.get(url);
  if (existing) {
    return existing as Promise<T>;
  }

  const promise = (async () => {
    const reply = await poolRequest(baseUrl, target, signal);
    const text = typeof reply === 'string' ? reply : new TextDecoder().decode(reply);
    // Script hex can also be a JSON number (e.g. "51"). Preserve text endpoint bytes.
    if (/[?&]format=text(?:&|$)/u.test(normalized)) return text as T;
    try {
      return JSON.parse(text) as T;
    } catch {
      // Some endpoints return primitives (e.g. /v1/top).
      return text as unknown as T;
    }
  })();
  if (!signal) inFlightRequests.set(url, promise);

  try {
    return await promise;
  } finally {
    if (inFlightRequests.get(url) === promise) inFlightRequests.delete(url);
  }
}

async function tryFetchJson<T>(baseUrl: string, path: string): Promise<T | null> {
  try {
    return await fetchJson<T>(baseUrl, path);
  } catch {
    return null;
  }
}

async function fetchBytes(baseUrl: string, path: string, signal?: AbortSignal): Promise<Uint8Array> {
  const reply = await poolRequest(baseUrl, path, signal);
  if (typeof reply === 'string') throw new TypeError(`Invalid response from ${path}`);
  return new Uint8Array(reply);
}

const HASH_SIZE = 32;
const HEX = Array.from({ length: 256 }, (_, byte) => byte.toString(16).padStart(2, '0'));

// Hashes are served in their byte order and displayed reversed.
function readHash(bytes: Uint8Array, start: number): string {
  let hash = '';
  for (let index = start + HASH_SIZE - 1; index >= start; index--) hash += HEX[bytes[index]];
  return hash;
}

function toHashes(bytes: Uint8Array): string[] {
  const hashes: string[] = [];
  for (let start = 0; start + HASH_SIZE <= bytes.length; start += HASH_SIZE) {
    hashes.push(readHash(bytes, start));
  }
  return hashes;
}

const DETAIL_SIZE = 36;
const TIME_SIZE = 4;
const WORD = 2 ** 32;

// The details of each tx as a fixed width record: nominal and maximal sizes
// (4 bytes each), value, spend and fee (8 each) and cluster (4), little endian.
// Segregation, weight and virtual size follow from the sizes. Where timed, a
// time (4 bytes) ends each record.
function toDetails(bytes: Uint8Array, timed = false): BlockTransaction[] {
  const size = timed ? DETAIL_SIZE + TIME_SIZE : DETAIL_SIZE;
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const wide = (offset: number) =>
    view.getUint32(offset, true) + view.getUint32(offset + 4, true) * WORD;
  const details: BlockTransaction[] = [];
  for (let start = 0; start + size <= bytes.length; start += size) {
    const nominal = view.getUint32(start, true);
    const maximal = view.getUint32(start + 4, true);
    const tx: BlockTransaction = {
      nominal,
      value: wide(start + 8),
      spend: wide(start + 16),
      fee: wide(start + 24),
      cluster: view.getUint32(start + 32, true),
      ...(timed ? { time: view.getUint32(start + DETAIL_SIZE, true) } : {}),
    };
    // In binary block details zero marks a pruned maximal size.
    if (maximal !== 0) {
      tx.maximal = maximal;
      tx.segregated = maximal !== nominal;
      tx.weight = 3 * nominal + maximal;
      tx.virtual = Math.ceil(tx.weight / 4);
    }
    details.push(tx);
  }
  return details;
}

function toTemplateDetails(bytes: Uint8Array, timed = false): TemplateTransaction[] {
  const txs = toDetails(bytes, timed);
  if (!hasWitnessSizes(txs)) throw new Error('Missing transaction size in pool or template.');
  return txs;
}

async function fetchJsonOrNullOnNotFound<T>(
  baseUrl: string,
  path: string
): Promise<T | null> {
  try {
    return await fetchJson<T>(baseUrl, path);
  } catch (error) {
    if (error instanceof LibbitcoinApiError && error.status === 404) {
      return null;
    }
    throw error;
  }
}

async function fetchTop(baseUrl: string) {
  const raw = await fetchJson<unknown>(baseUrl, TOP_QUERY_PATH);
  const top = parseConfirmedTop(raw);
  if (!top) throw new Error('Invalid top');
  return top;
}

function isHexHash(value: string) {
  return /^[0-9a-f]{64}$/iu.test(value);
}

interface ChainTop {
  height: number;
  hash: string;
}

// Top responses and notifications are the strong tops, the confirmed first.
function parseConfirmedTop(value: unknown): ChainTop | null {
  const top: unknown = Array.isArray(value) ? value[0] : undefined;
  if (!isRecord(top)) return null;
  const { height, hash } = top;
  if (typeof height !== 'number' || !Number.isInteger(height) || height < 0) return null;
  if (typeof hash !== 'string' || !isHexHash(hash)) return null;
  return { height, hash };
}

function normalizeTextMessage(data: MessageEvent['data']): Promise<string | null> {
  if (typeof data === 'string') return Promise.resolve(data);
  if (data instanceof ArrayBuffer) {
    return Promise.resolve(new TextDecoder().decode(data));
  }
  if (data instanceof Blob) {
    return data.text();
  }
  return Promise.resolve(null);
}

function parseFrame(text: string): unknown {
  try {
    return JSON.parse(text);
  } catch {
    return null;
  }
}

function resolveWebSocketUrl(baseUrl: string): string | null {
  const trimmed = baseUrl.trim();
  const browser: { window?: Window; WebSocket?: typeof WebSocket } = globalThis;
  if (!trimmed || !browser.WebSocket) return null;

  const hasScheme = /^[a-z][a-z\d+\-.]*:\/\//iu.test(trimmed);
  const normalized = hasScheme ? trimmed : `http://${trimmed}`;

  try {
    const url = new URL(normalized, browser.window?.location.href ?? 'http://localhost');
    if (url.protocol === 'http:') {
      url.protocol = 'ws:';
    } else if (url.protocol === 'https:') {
      url.protocol = 'wss:';
    } else if (url.protocol !== 'ws:' && url.protocol !== 'wss:') {
      return null;
    }
    url.hash = '';
    url.search = '';
    return url.toString();
  } catch {
    return null;
  }
}

async function fetchTopHeightCached(baseUrl: string) {
  const now = Date.now();
  const cached = topCache.get(baseUrl);
  if (cached && cached.expiresAt > now) {
    return cached.promise;
  }
  const promise = fetchTop(baseUrl).then(
    ({ height }) => {
      if (topCache.get(baseUrl)?.promise === promise) {
        topCache.set(baseUrl, { promise, expiresAt: Date.now() + TOP_CACHE_TTL_MS });
      }
      return height;
    },
    (error: unknown) => {
      // Evict the failed entry (unless a newer attempt already replaced it) so
      // the next caller retries the network instead of replaying this rejection
      // for the rest of the TTL.
      if (topCache.get(baseUrl)?.promise === promise) {
        topCache.delete(baseUrl);
      }
      throw error;
    }
  );
  topCache.set(baseUrl, { promise, expiresAt: now + TOP_CACHE_TTL_MS });
  return promise;
}

async function resolveBlockPath(baseUrl: string, hashOrHeight: string) {
  if (hashOrHeight === 'latest' || hashOrHeight === 'tip') {
    const tip = await fetchTopHeightCached(baseUrl);
    return { path: `/v1/block/confirmed/${String(tip)}`, height: tip };
  }
  if (/^\d+$/u.test(hashOrHeight)) {
    return { path: `/v1/block/confirmed/${hashOrHeight}` };
  }
  return { path: `/v1/block/hash/${hashOrHeight}` };
}

const PREVOUT_CACHE_LIMIT = 10_000;

// Outputs do not change, so those read are kept, up to a limit.
function createPrevoutResolver(baseUrl: string) {
  const cache = new Map<string, Promise<TxOutputResponse | null>>();
  return (hash: string, index: number) => {
    const key = `${hash}:${String(index)}`;
    const cached = cache.get(key);
    if (cached) return cached;
    if (cache.size >= PREVOUT_CACHE_LIMIT) cache.clear();
    const promise = fetchJson<TxOutputResponse>(
      baseUrl,
      `/v1/output/${hash}/${String(index)}?format=json`
    ).catch(() => {
      cache.delete(key);
      return null;
    });
    cache.set(key, promise);
    return promise;
  };
}

function fetchCoinbase(baseUrl: string, path: string) {
  return fetchJsonOrNullOnNotFound<TxResponse>(baseUrl, `${path}/tx/0?format=json`);
}

function descendingHeights(height: number, limit: number) {
  return Array.from({ length: limit }, (_, index) => height - index).filter((h) => h >= 0);
}

// Fetches header + context for each height with bounded parallelism and maps
// them to block summaries, preserving the input height order.
async function fetchBlockSummaries(baseUrl: string, heights: number[]): Promise<BlockSummary[]> {
  return mapWithConcurrency(heights, async (h) => {
    const path = `/v1/block/confirmed/${String(h)}/header`;
    const [header, context] = await Promise.all([
      fetchJson<BlockHeaderResponse>(baseUrl, `${path}?format=json`),
      tryFetchJson<unknown>(baseUrl, `${path}/context?format=json`),
    ]);
    return blockSummary(header, context);
  });
}

// Summaries of the headers alone, so without the tx count and size.
async function fetchHeaderSummaries(baseUrl: string, heights: number[]): Promise<BlockSummary[]> {
  return mapWithConcurrency(heights, async (h) => {
    const path = `/v1/block/confirmed/${String(h)}/header?format=json`;
    return toBlockSummary(await fetchJson<BlockHeaderResponse>(baseUrl, path));
  });
}

function isRecord(value: unknown): value is Record<string, unknown> {
  return Boolean(value) && typeof value === 'object' && !Array.isArray(value);
}

function isTxPoint(value: unknown): value is TxPoint {
  if (!isRecord(value)) return false;
  return (
    typeof value.hash === 'string' &&
    value.hash.length > 0 &&
    typeof value.index === 'number' &&
    Number.isInteger(value.index) &&
    value.index >= 0
  );
}

type AddressOutpoint = { point: TxPoint; value: number };

const OUTPOINT_SIZE = 44;

// Outpoints as data, each hash in internal byte order.
function encodeOutpoints(outputs: AddressOutpoint[]): Uint8Array {
  const bytes = new Uint8Array(outputs.length * OUTPOINT_SIZE);
  const view = new DataView(bytes.buffer);
  for (const [index, { point, value }] of outputs.entries()) {
    const start = index * OUTPOINT_SIZE;
    bytes.set(hexToBytes(point.hash).reverse(), start);
    view.setUint32(start + HASH_SIZE, point.index, true);
    view.setUint32(start + HASH_SIZE + 4, value % WORD, true);
    view.setUint32(start + HASH_SIZE + 8, Math.floor(value / WORD), true);
  }
  return bytes;
}

// The order of the node's outpoint sets: by index, then by hash bytes.
function compareOutpoints(left: Uint8Array, right: Uint8Array): number {
  // Compare the little-endian index most significant byte first.
  for (let at = HASH_SIZE + 3; at >= HASH_SIZE; at--) {
    if (left[at] !== right[at]) return left[at] - right[at];
  }
  for (let at = 0; at < HASH_SIZE; at++) if (left[at] !== right[at]) return left[at] - right[at];
  return 0;
}

const outpointSchema = z.object({
  point: z.object({ hash: z.string().regex(/^[0-9a-f]{64}$/iu), index: z.number().int().nonnegative() }),
  value: z.number().int().nonnegative(),
});

const addressNoticeSchema = z.object({
  notify: z.literal('address'),
  data: z.object({
    address: z.string(),
    outpoints: z.array(outpointSchema),
    removed: z.array(outpointSchema.pick({ point: true })),
  }),
});

// The outpoints of a json subscription reply, empty where none (404), else
// undefined.
function parseOutpointsReply(text: string): AddressOutpoints | undefined {
  if (replyStatus(text) === 404) return new AddressOutpoints(new Uint8Array());
  try {
    return new AddressOutpoints(encodeOutpoints(z.array(outpointSchema).parse(JSON.parse(text))));
  } catch {
    return undefined;
  }
}

// Outpoints as data: each a tx hash, a 32 bit index and a 64 bit value, kept
// as received and decoded only as read.
class AddressOutpoints implements AddressOutputs {
  readonly length: number;
  readonly total: number;
  private readonly view: DataView;

  constructor(private readonly bytes: Uint8Array) {
    this.view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
    this.length = Math.floor(bytes.length / OUTPOINT_SIZE);
    let total = 0;
    for (let index = 0; index < this.length; index++) total += this.value(index);
    this.total = total;
  }

  private value(index: number): number {
    const start = index * OUTPOINT_SIZE + HASH_SIZE + 4;
    return this.view.getUint32(start + 4, true) * WORD + this.view.getUint32(start, true);
  }

  // The outpoints less those removed and plus those added, in point order.
  changed(added: AddressOutpoint[], removed: TxPoint[]): AddressOutpoints {
    const key = ({ hash, index }: TxPoint) => `${hash}:${String(index)}`;
    const seen = new Set<string>();
    for (const point of removed) seen.add(key(point));
    const records: Uint8Array[] = [];
    for (let index = 0; index < this.length; index++) {
      const start = index * OUTPOINT_SIZE;
      const id = key(this.point(start));
      if (seen.has(id)) continue;
      seen.add(id);
      records.push(this.bytes.subarray(start, start + OUTPOINT_SIZE));
    }
    for (const output of added) {
      const id = key(output.point);
      if (seen.has(id)) continue;
      seen.add(id);
      records.push(encodeOutpoints([output]));
    }
    records.sort(compareOutpoints);
    const bytes = new Uint8Array(records.length * OUTPOINT_SIZE);
    for (const [index, record] of records.entries()) bytes.set(record, index * OUTPOINT_SIZE);
    return new AddressOutpoints(bytes);
  }

  private point(start: number): TxPoint {
    return { hash: readHash(this.bytes, start), index: this.view.getUint32(start + HASH_SIZE, true) };
  }

  at(index: number): AddressOutpoint {
    return { point: this.point(index * OUTPOINT_SIZE), value: this.value(index) };
  }

  outpoints(start: number, end = this.length): AddressOutpoint[] {
    const last = Math.min(end, this.length);
    const result: AddressOutpoint[] = [];
    for (let index = Math.max(0, start); index < last; index++) result.push(this.at(index));
    return result;
  }

  slice(start: number, end?: number): AddressUtxo[] {
    return this.outpoints(start, end).map((output) => ({
      txid: output.point.hash,
      outputIndex: output.point.index,
      valueSats: output.value,
      status: 'confirmed',
    }));
  }
}

// The outpoints of an address resource, empty where there are none (404).
// Other failures propagate so an outage is never shown as a zero balance.
async function fetchAddressOutpoints(baseUrl: string, path: string, turbo: boolean): Promise<AddressOutpoints> {
  try {
    return new AddressOutpoints(await fetchBytes(baseUrl, `${path}?format=data${turbo ? '' : '&turbo=false'}`));
  } catch (error) {
    if (error instanceof LibbitcoinApiError && error.status === 404) return new AddressOutpoints(new Uint8Array());
    throw error;
  }
}

// Confirmed unspent outputs.
function fetchConfirmedUtxos(baseUrl: string, hash: string, turbo: boolean): Promise<AddressOutpoints> {
  return fetchAddressOutpoints(baseUrl, `/v1/address/${hash}/confirmed`, turbo);
}

// Every received output (spent and unspent).
function fetchAddressOutputs(baseUrl: string, hash: string, turbo: boolean): Promise<AddressOutpoints> {
  return fetchAddressOutpoints(baseUrl, `/v1/address/${hash}`, turbo);
}

// The ledger is paged by received output, so spender lookups are bounded by
// the page size, not the address history.
const ADDRESS_PAGE_SIZE = 25;
const ADDRESS_OUTPUTS_TTL_MS = 30_000;

function parseOffsetCursor(cursor?: string): number {
  if (cursor === undefined) return 0;
  const offset = Number(cursor);
  return Number.isInteger(offset) && offset > 0 ? offset : 0;
}

// Returns the spending outpoint for an output, or null when unspent (404).
async function fetchOutputSpender(
  baseUrl: string,
  txid: string,
  index: number
): Promise<TxPoint | null> {
  const endpoint = `/v1/output/${txid}/${String(index)}/spender?format=json`;
  let spender: unknown;
  try {
    spender = await fetchJson<unknown>(baseUrl, endpoint);
  } catch (error) {
    if (error instanceof LibbitcoinApiError && error.status === 404) return null;
    throw error;
  }
  if (!isTxPoint(spender)) {
    throw new TypeError(`Invalid response from ${endpoint}`);
  }
  return spender;
}

// Returns every spending outpoint for an output, empty when unspent (404).
async function fetchOutputSpenders(baseUrl: string, txid: string, index: number): Promise<TxPoint[]> {
  const endpoint = `/v1/output/${txid}/${String(index)}/spenders?format=json`;
  let spenders: unknown;
  try {
    spenders = await fetchJson<unknown>(baseUrl, endpoint);
  } catch (error) {
    if (error instanceof LibbitcoinApiError && error.status === 404) return [];
    throw error;
  }
  if (!Array.isArray(spenders) || !spenders.every(isTxPoint)) {
    throw new TypeError(`Invalid response from ${endpoint}`);
  }
  return spenders;
}

// Runs `fn` over `items` with a bounded number of concurrent promises,
// preserving input order in the result. No item starts after a failure or
// after `signal` aborts.
async function mapWithConcurrency<T, R>(
  items: T[],
  fn: (item: T) => Promise<R>,
  signal?: AbortSignal
): Promise<R[]> {
  const results = Array.from<R>({ length: items.length });
  let next = 0;
  let failed = false;
  async function worker() {
    while (next < items.length && !failed) {
      signal?.throwIfAborted();
      const current = next;
      next += 1;
      try {
        results[current] = await fn(items[current]);
      } catch (error) {
        failed = true;
        throw error;
      }
    }
  }
  const workerCount = Math.min(REQUEST_CONCURRENCY, items.length);
  await Promise.all(Array.from({ length: workerCount }, () => worker()));
  return results;
}

// One page of received outputs as ledger rows: each output received, and each
// spent output also sent by its spender, right after its receipt.
async function buildAddressLedgerPage(
  baseUrl: string,
  pageOutputs: AddressOutpoint[],
  nextCursor: string | null
): Promise<AddressActivityItem[]> {
  const spenders = await mapWithConcurrency(pageOutputs, (output) =>
    fetchOutputSpender(baseUrl, output.point.hash, output.point.index)
  );

  const items: AddressActivityItem[] = [];
  for (const [i, output] of pageOutputs.entries()) {
    const { hash, index } = output.point;
    const spender = spenders[i];
    items.push({
      id: `in:${hash}:${String(index)}`,
      txid: hash,
      outputIndex: index,
      valueChange: output.value,
      direction: 'received',
      spent: spender !== null,
      ...(nextCursor === null ? {} : { cursor: nextCursor }),
    });
    if (spender) {
      items.push({
        id: `out:${hash}:${String(index)}`,
        txid: spender.hash,
        valueChange: -output.value,
        direction: 'sent',
        ...(nextCursor === null ? {} : { cursor: nextCursor }),
      });
    }
  }
  return items;
}

export function createLibbitcoinClient({
  baseUrl,
  pollIntervalMs = 15000,
}: LibbitcoinClientOptions): BlockchainClient {
  const resolvePrevout = createPrevoutResolver(baseUrl);
  const listeners = new Set<BlockchainEventHandler>();
  const transactionListeners = new Set<(txid: string) => void>();
  let templateWatchers = 0;
  const statusListeners = new Set<BlockchainEventStatusHandler>();
  const channels = new Set<SocketChannel>();
  let replies: { text: (text: string) => unknown; data?: (bytes: ArrayBuffer) => unknown }[] = [];
  let socketOpen = false;
  let poller: ReturnType<typeof setInterval> | null = null;
  let socket: WebSocket | null = null;
  let socketConnectTimer: ReturnType<typeof setTimeout> | null = null;
  let socketHeartbeatTimer: ReturnType<typeof setInterval> | null = null;
  let stopEventStreamTimer: ReturnType<typeof setTimeout> | null = null;
  let websocketRetryTimer: ReturnType<typeof setTimeout> | null = null;
  let websocketRetryDelayMs = WEBSOCKET_RETRY_MIN_DELAY_MS;
  let websocketUnavailable = false;
  let closingSocket = false;
  let eventTransport: BlockchainEventTransport = 'idle';
  let lastBlockHash: string | null = null;
  // A newer top can be lower or at the same height after a reorganization.
  let topRevision = 0;
  // Only published block changes affect transaction reads. Probes can
  // advance topRevision without changing the chain.
  let tipRevision = 0;
  let configuration: BlockchainClientConfiguration | null = null;
  let configurationPromise: Promise<BlockchainClientConfiguration> | null = null;
  const websocketUrl = resolveWebSocketUrl(baseUrl);
  const supportsWebsocket = websocketUrl !== null;
  let httpAvailable: boolean | null = null;
  let eventStatus: BlockchainEventStatus = {
    transport: 'idle',
    websocketAvailable: supportsWebsocket,
    connectionState: 'unknown',
  };
  const minersByHeight = new Map<number, Miner | null>();


  function ensureConfiguration(): Promise<BlockchainClientConfiguration> {
    if (configurationPromise) return configurationPromise;
    configurationPromise = observeHttp(fetchJson<unknown>(baseUrl, '/v1/configuration?format=json'))
      .then((raw) => {
        const cfg = normalizeConfiguration(raw);
        configuration = cfg;
        return cfg;
      })
      .catch((error: unknown) => {
        configurationPromise = null;
        throw error;
      });
    return configurationPromise;
  }

  async function fetchMiner(path: string): Promise<Miner | null> {
    const params = await resolveNetworkParams();
    const [coinbase, script] = await Promise.all([
      fetchJson<TxResponse>(baseUrl, `${path}/tx/0?format=json`),
      fetchJson<string>(baseUrl, `${path}/tx/0/input/0/script?format=text`),
    ]);
    return identifyMiner(script.trim(), outputAddresses(coinbase, params)) ?? null;
  }

  async function resolveNetworkParams() {
    const config = configuration ?? (await ensureConfiguration());
    return config.wallet;
  }

  type OutpointsCache = Map<string, { request: Promise<AddressOutpoints>; expiresAt: number }>;
  const addressOutputsCache: OutpointsCache = new Map();
  const confirmedUtxosCache: OutpointsCache = new Map();
  const confirmedScans = new Map<string, Promise<AddressOutpoints>>();

  // A request shared by concurrent and later callers until it expires or fails.
  async function cachedOutpoints(cache: OutpointsCache, hash: string, fetch: () => Promise<AddressOutpoints>) {
    const now = Date.now();
    const cached = cache.get(hash);
    if (cached && cached.expiresAt > now) return cached.request;

    const request = fetch();
    cache.set(hash, { request, expiresAt: now + ADDRESS_OUTPUTS_TTL_MS });
    try {
      return await request;
    } catch (error) {
      if (cache.get(hash)?.request === request) cache.delete(hash);
      throw error;
    }
  }

  // The received outputs, kept briefly so paging does not refetch them.
  function getAddressOutputsCached(hash: string, turbo: boolean) {
    return cachedOutpoints(addressOutputsCache, hash, () => fetchAddressOutputs(baseUrl, hash, turbo));
  }

  function getConfirmedUtxosCached(hash: string, turbo: boolean): Promise<AddressOutpoints> {
    const pending = confirmedScans.get(hash);
    if (pending) {
      // A slow scan can outlast the cache lifetime. Share it until a block
      // invalidates its result, then wait for its socket before reading again.
      if (confirmedUtxosCache.has(hash)) return pending;
      const refresh = () => getConfirmedUtxosCached(hash, turbo);
      return pending.then(refresh, refresh);
    }
    const request = cachedOutpoints(confirmedUtxosCache, hash, () =>
      fetchConfirmedUtxos(baseUrl, hash, turbo)
    ).finally(() => {
      confirmedScans.delete(hash);
    });
    confirmedScans.set(hash, request);
    return request;
  }

  // The address of the page, its script hash, or a refusal where disabled.
  async function resolveAddressHash(address: string) {
    const networkParams = await resolveNetworkParams();
    const scriptInfo = scriptHashFromAddress(address, networkParams);
    if (!scriptInfo) throw new Error('Unsupported address format for libbitcoin adapter');
    const config = configuration ?? (await ensureConfiguration());
    if (!config.address) throw new AddressQueriesDisabledError();
    return scriptInfo;
  }

  function getEventStatus(): BlockchainEventStatus {
    return eventStatus;
  }

  function getConnectionState(): BlockchainEventStatus['connectionState'] {
    if (eventTransport === 'websocket') return httpAvailable === false ? 'degraded' : 'connected';
    if (httpAvailable === false) return 'offline';
    if (httpAvailable === null) return 'unknown';
    return supportsWebsocket && poller !== null ? 'degraded' : 'connected';
  }

  function publishEventStatus() {
    const next: BlockchainEventStatus = {
      transport: eventTransport,
      websocketAvailable: supportsWebsocket && !websocketUnavailable,
      connectionState: getConnectionState(),
    };
    if (
      next.transport === eventStatus.transport &&
      next.websocketAvailable === eventStatus.websocketAvailable &&
      next.connectionState === eventStatus.connectionState
    )
      return;
    eventStatus = next;
    for (const listener of statusListeners) listener(eventStatus);
  }

  async function observeHttp<T>(request: Promise<T>): Promise<T> {
    try {
      const value = await request;
      httpAvailable = true;
      publishEventStatus();
      return value;
    } catch (error) {
      // A missing block or unsupported request still proves HTTP is reachable.
      httpAvailable = error instanceof LibbitcoinApiError && error.status < 500;
      publishEventStatus();
      throw error;
    }
  }

  function setEventTransport(transport: BlockchainEventTransport) {
    eventTransport = transport;
    publishEventStatus();
  }

  async function emitBlockEvent(hash: string, revision: number) {
    const path = `/v1/block/hash/${hash}`;
    const [header, context] = await Promise.all([
      observeHttp(fetchJson<BlockHeaderResponse>(baseUrl, `${path}/header?format=json`)),
      tryFetchJson<unknown>(baseUrl, `${path}/header/context?format=json`),
    ]);

    if (revision !== topRevision || lastBlockHash === header.hash) return;

    // The first top observed starts the branch rather than changing it.
    const contiguous = lastBlockHash === null || header.previous === lastBlockHash;
    // Even an ordinary block can confirm a pending transaction. A recheck
    // must not join a header or details read from the previous tip.
    tipRevision = revision;
    for (const url of inFlightRequests.keys()) {
      if (url.startsWith(`${baseUrl}/v1/tx/`) && /\/(header|details)\?/u.test(url)) {
        inFlightRequests.delete(url);
      }
    }
    topCache.set(baseUrl, {
      promise: Promise.resolve(header.height),
      expiresAt: Date.now() + TOP_CACHE_TTL_MS,
    });
    const summary = blockSummary(header, context);
    lastBlockHash = header.hash;

    // Invalidate balances before notifying listeners. Keep pending reads
    // separate so a burst of blocks cannot occupy a socket for each tip.
    confirmedUtxosCache.clear();
    for (const listener of listeners) {
      listener({ type: 'block.new', payload: summary, contiguous });
    }
  }

  function transactionState(txid: string) {
    return {
      revision: tipRevision,
      header: fetchJsonOrNullOnNotFound<BlockHeaderResponse>(baseUrl, `/v1/tx/${txid}/header?format=json`),
      tip: fetchTopHeightCached(baseUrl).catch(() => null),
      details: fetchJson<TxDetailsResponse>(baseUrl, `/v1/tx/${txid}/details?format=json`),
    };
  }

  // A block can arrive while resolving previous outputs. Keep the newest
  // header read available to older readers until the last of them finishes.
  const activeTransactions = new Map<string, {
    readers: number;
    latest: ReturnType<typeof transactionState>;
  }>();

  async function transactionAtTip<T, D>(
    txid: string,
    content: Promise<T>,
    detailsOf: (details: Promise<TxDetailsResponse>) => Promise<D>
  ) {
    let state = transactionState(txid);
    const active = activeTransactions.get(txid) ?? { readers: 0, latest: state };
    active.readers += 1;
    active.latest = state;
    activeTransactions.set(txid, active);
    try {
      for (;;) {
        const mutable = Promise.all([state.header, state.tip, detailsOf(state.details)]).catch((error: unknown) => {
          if (state.revision === tipRevision) throw error;
          return null;
        });
        const [data, current] = await Promise.all([content, mutable]);
        if (current && state.revision === tipRevision) {
          const [header, tip, details] = current;
          return { data, revision: state.revision, header, tip, details };
        }
        if (active.latest.revision !== tipRevision) active.latest = transactionState(txid);
        state = active.latest;
      }
    } finally {
      if (--active.readers === 0) activeTransactions.delete(txid);
    }
  }

  async function checkForNewTop() {
    const atStart = topRevision;
    try {
      const top = await observeHttp(fetchTop(baseUrl));
      if (atStart !== topRevision) return;
      const revision = ++topRevision;
      if (lastBlockHash === null) {
        lastBlockHash = top.hash;
        return;
      }
      if (top.hash !== lastBlockHash) {
        await emitBlockEvent(top.hash, revision);
      }
    } catch (error) {
      console.warn('Libbitcoin poller failed', error);
    }
  }

  function startPolling() {
    if (listeners.size === 0) return;
    if (!poller) {
      poller = setInterval(() => {
        void checkForNewTop();
      }, pollIntervalMs);
      void checkForNewTop();
    }
    setEventTransport('polling');
  }

  function stopPolling() {
    if (poller) {
      clearInterval(poller);
      poller = null;
    }
  }

  function clearSocketConnectTimer() {
    if (socketConnectTimer) {
      clearTimeout(socketConnectTimer);
      socketConnectTimer = null;
    }
  }

  function clearSocketHeartbeatTimer() {
    if (socketHeartbeatTimer !== null) {
      clearInterval(socketHeartbeatTimer);
      socketHeartbeatTimer = null;
    }
  }

  function clearStopEventStreamTimer() {
    if (stopEventStreamTimer) {
      clearTimeout(stopEventStreamTimer);
      stopEventStreamTimer = null;
    }
  }

  function clearWebSocketRetryTimer() {
    if (websocketRetryTimer) {
      clearTimeout(websocketRetryTimer);
      websocketRetryTimer = null;
    }
  }

  // Whether anything needs the event stream.
  function isActive() {
    return listeners.size > 0 || channels.size > 0;
  }

  // Each request on the open socket, its reply the next response.
  function request(
    target: string,
    reply: (text: string) => unknown = () => undefined,
    data?: (bytes: ArrayBuffer) => unknown
  ) {
    if (socket?.readyState !== 1) return;
    socket.send(target);
    replies.push({ text: reply, data });
  }

  function openChannel(channel: SocketChannel) {
    channel.open((target, reply, data) => {
      request(target, reply, data);
    });
  }

  function closeChannels() {
    if (!socketOpen) return;
    socketOpen = false;
    replies = [];
    for (const channel of channels) channel.close();
  }

  function scheduleWebSocketRetry() {
    if (websocketRetryTimer || !supportsWebsocket || !isActive()) return;
    const delay = websocketRetryDelayMs;
    websocketRetryDelayMs = Math.min(websocketRetryDelayMs * 2, WEBSOCKET_RETRY_MAX_DELAY_MS);
    websocketRetryTimer = setTimeout(() => {
      websocketRetryTimer = null;
      if (socket || !isActive()) return;
      websocketUnavailable = false;
      startWebSocket();
    }, delay);
  }

  // Falls back to polling and schedules a websocket reconnect with backoff, so a
  // transient drop does not permanently downgrade the session to polling.
  function handleWebSocketFailure() {
    websocketUnavailable = true;
    closeSocket(false);
    startPolling();
    scheduleWebSocketRetry();
  }

  function closeSocket(sendStop: boolean) {
    topRevision += 1;
    clearSocketConnectTimer();
    clearSocketHeartbeatTimer();
    if (!socket) return;
    closingSocket = true;
    try {
      if (sendStop) {
        request(TOP_UNSUBSCRIBE_PATH);
        if (templateWatchers > 0) request(TEMPLATE_UNSUBSCRIBE_PATH);
        if (transactionListeners.size > 0) request(TRANSACTION_UNSUBSCRIBE_PATH);
      }
      socket.close();
    } catch {
      // The socket is already closing or unavailable.
    } finally {
      socket = null;
      closeChannels();
    }
  }

  function startWebSocket(): boolean {
    clearStopEventStreamTimer();
    if (socket) {
      return true;
    }

    if (!websocketUrl || websocketUnavailable || !isActive()) {
      return false;
    }

    try {
      closingSocket = false;
      socket = new WebSocket(websocketUrl);
      socket.binaryType = 'arraybuffer';
      setEventTransport('connecting');
    } catch (error) {
      console.warn('Libbitcoin websocket unavailable, falling back to polling', error);
      handleWebSocketFailure();
      return false;
    }

    const activeSocket = socket;
    let probeSentAt: number | null = null;

    // Tops as a top notification, or as the reply to a top query.
    const handleTop = async (data: unknown) => {
      const top = parseConfirmedTop(data);
      if (!top) return;
      // Even a return to the current hash supersedes a pending branch read.
      const revision = ++topRevision;
      probeSentAt = null;
      // An open but unresponsive socket must not reset reconnect backoff.
      websocketRetryDelayMs = WEBSOCKET_RETRY_MIN_DELAY_MS;
      if (top.hash === lastBlockHash) {
        // Heartbeats do not need to reload an unchanged block, but can
        // check whether a previously unavailable HTTP endpoint recovered.
        if (httpAvailable === false) void checkForNewTop();
        return;
      }
      await emitBlockEvent(top.hash, revision);
    };
    const topReply = (text: string) => handleTop(parseFrame(text.trim()));
    socketConnectTimer = setTimeout(() => {
      if (socket !== activeSocket) return;
      console.warn('Libbitcoin websocket connect timed out, falling back to polling');
      handleWebSocketFailure();
    }, WEBSOCKET_CONNECT_TIMEOUT_MS);

    activeSocket.addEventListener('open', () => {
      if (socket !== activeSocket) return;
      clearSocketConnectTimer();
      try {
        replies = [];
        request(TOP_SUBSCRIBE_PATH, topReply);
        if (templateWatchers > 0) request(TEMPLATE_SUBSCRIBE_PATH);
        if (transactionListeners.size > 0) request(TRANSACTION_SUBSCRIBE_PATH);
        stopPolling();
        websocketUnavailable = false;
        socketHeartbeatTimer = setInterval(() => {
          if (socket !== activeSocket) return;
          if (probeSentAt !== null) {
            if (Date.now() - probeSentAt >= WEBSOCKET_RESPONSE_TIMEOUT_MS) {
              console.warn('Libbitcoin websocket response timed out, falling back to polling');
              handleWebSocketFailure();
            }
            return;
          }
          // A reply behind a long request would time out a live socket.
          if (replies.length > 0) return;
          try {
            // Native top queries reply even when no new block has arrived.
            request(TOP_QUERY_PATH, topReply);
            probeSentAt = Date.now();
          } catch (error) {
            console.warn('Libbitcoin websocket heartbeat failed, falling back to polling', error);
            handleWebSocketFailure();
          }
        }, WEBSOCKET_HEARTBEAT_INTERVAL_MS);
        setEventTransport('websocket');
        socketOpen = true;
        for (const channel of channels) openChannel(channel);
        // Verify HTTP has also recovered before clearing a degraded state.
        if (httpAvailable === false) void checkForNewTop();
      } catch (error) {
        console.warn('Libbitcoin websocket subscribe failed, falling back to polling', error);
        handleWebSocketFailure();
      }
    });

    activeSocket.addEventListener('message', (event) => {
      if (socket !== activeSocket) return;
      void (async () => {
        try {
          const data = replies[0]?.data;
          if (event.data instanceof ArrayBuffer && data) {
            replies.shift();
            await data(event.data);
            return;
          }
          const text = await normalizeTextMessage(event.data);
          if (text === null || socket !== activeSocket) return;
          // Only notifications carry a type. Replies consume the queue in order.
          const frame = parseFrame(text);
          if (!isRecord(frame) || typeof frame.notify !== 'string') {
            await replies.shift()?.text(text);
            return;
          }
          const { notify, data: payload } = frame;
          if (notify === 'top') {
            await handleTop(payload);
          } else if (
            notify === 'template' &&
            typeof payload === 'number' && Number.isInteger(payload) && payload >= 0
          ) {
            for (const listener of listeners) {
              listener({ type: 'template.new', payload: { height: payload } });
            }
          } else if (notify === 'tx' && typeof payload === 'string' && /^[0-9a-f]{64}$/u.test(payload)) {
            for (const listener of transactionListeners) listener(payload);
          } else {
            for (const channel of channels) channel.notify(text);
          }
        } catch (error) {
          console.warn('Libbitcoin websocket event handling failed', error);
        }
      })();
    });

    activeSocket.addEventListener('error', (error) => {
      if (closingSocket || socket !== activeSocket) return;
      console.warn('Libbitcoin websocket failed, falling back to polling', error);
      handleWebSocketFailure();
    });

    activeSocket.addEventListener('close', () => {
      // Ignore close events from a superseded socket (a reconnect is active).
      if (socket !== null && socket !== activeSocket) return;
      clearSocketConnectTimer();
      clearSocketHeartbeatTimer();
      if (socket === activeSocket) {
        socket = null;
        closeChannels();
      }
      if (closingSocket) {
        closingSocket = false;
        return;
      }
      if (!isActive()) return;
      handleWebSocketFailure();
    });

    return true;
  }

  function startEventStream() {
    if (startWebSocket()) return;
    startPolling();
    // If the websocket is in failure backoff, make sure a retry is pending.
    scheduleWebSocketRetry();
  }

  function stopEventStream() {
    clearStopEventStreamTimer();
    clearWebSocketRetryTimer();
    websocketRetryDelayMs = WEBSOCKET_RETRY_MIN_DELAY_MS;
    websocketUnavailable = false;
    stopPolling();
    closeSocket(true);
    setEventTransport('idle');
  }

  function stopEventStreamIfIdle() {
    if (isActive() || stopEventStreamTimer) return;
    stopEventStreamTimer = setTimeout(() => {
      stopEventStreamTimer = null;
      if (!isActive()) {
        stopEventStream();
      }
    }, EVENT_STREAM_STOP_DELAY_MS);
  }


  return {
    metadata: {
      label: 'Server',
      get connectionState() {
        return eventStatus.connectionState;
      },
      supportsWebsocket,
      endpoint: baseUrl,
      description: 'Adapter for the libbitcoin embedded REST API.',
    },

    getConfiguration() {
      return ensureConfiguration();
    },

    async getLatestBlocks(limit = 10): Promise<BlockSummary[]> {
      const tip = await observeHttp(fetchTopHeightCached(baseUrl));
      const summaries = await fetchBlockSummaries(baseUrl, descendingHeights(tip, limit));
      // Once initialized, only the event stream advances the observed branch.
      lastBlockHash ??= summaries[0]?.hash ?? null;
      return summaries;
    },

    async getTransactionSizes(txid: string): Promise<TransactionSizes> {
      const path = `/v1/tx/${txid}/details?format=json`;
      const details = await fetchJson<TxDetailsResponse>(baseUrl, path);
      return {
        virtual: details.virtual,
        weight: details.weight,
        fee: details.fee,
        value: details.value,
        spend: details.spend,
      };
    },

    async getHeaderTops(): Promise<HeaderTop[]> {
      const raw = await fetchJson<unknown>(baseUrl, '/v1/headers/top?format=json');
      return headerTopsSchema.parse(raw).map((top) => ({
        hash: top.hash,
        height: top.height,
        previous: top.header.previous,
        timestamp: top.header.timestamp,
        chain: top.chain,
      }));
    },

    // Each top not of the confirmed chain is walked back to the confirmed
    // block it builds on, to a limit of headers.
    async getBranches(): Promise<ChainBranch[]> {
      const tops = await this.getHeaderTops();
      const confirmed = tops.find((top) => top.chain === 'confirmed');
      const others = tops.filter((top) => top.chain !== 'confirmed');
      return mapWithConcurrency(others, async (top) => {
        const headers: BranchHeader[] = [];
        let next: { hash: string; height: number; previous: string; timestamp: number } = top;
        for (let count = 0; count < BRANCH_WALK_LIMIT; count++) {
          headers.push({ hash: next.hash, height: next.height, timestamp: next.timestamp });
          if (next.height === 0) return { top, headers };

          const below = next.height - 1;
          const strong =
            confirmed !== undefined && below > confirmed.height
              ? null
              : await tryFetchJson<BlockHeaderResponse>(
                  baseUrl,
                  `/v1/block/confirmed/${String(below)}/header?format=json`
                );
          if (strong?.hash === next.previous) return { top, headers, fork: below };

          const parent = await tryFetchJson<BlockHeaderResponse>(
            baseUrl,
            `/v1/block/hash/${next.previous}/header?format=json`
          );
          if (!parent) return { top, headers };
          next = {
            hash: parent.hash,
            height: below,
            previous: parent.previous,
            timestamp: parent.timestamp,
          };
        }

        return { top, headers };
      });
    },

    async getUnconfirmedTransactionHashes(): Promise<string[]> {
      return toHashes(await fetchBytes(baseUrl, '/v1/txs/unconfirmed?format=data'));
    },

    async getUnconfirmedTransactionDetails(): Promise<TemplateTransaction[]> {
      const path = '/v1/txs/unconfirmed/details?format=data';
      return toTemplateDetails(await fetchBytes(baseUrl, path), true);
    },

    async getBlocksBefore(height: number, limit = 10): Promise<BlockSummary[]> {
      return fetchBlockSummaries(baseUrl, descendingHeights(height, limit));
    },

    async getHeadersBefore(height: number, limit = 10): Promise<BlockSummary[]> {
      return fetchHeaderSummaries(baseUrl, descendingHeights(height, limit));
    },

    async getBlockHeader(hashOrHeight: string): Promise<BlockHeaderDetail> {
      const { path, height } = await resolveBlockPath(baseUrl, hashOrHeight);
      const tipPromise =
        height === undefined ? fetchTopHeightCached(baseUrl) : Promise.resolve(height);
      const [header, tip, context] = await Promise.all([
        fetchJson<BlockHeaderResponse>(baseUrl, `${path}/header?format=json`),
        tipPromise,
        tryFetchJson<unknown>(baseUrl, `${path}/header/context?format=json`),
      ]);

      let nextBlockHash: string | null = null;
      if (header.height < tip) {
        const nextHeader = await tryFetchJson<BlockHeaderResponse>(
          baseUrl,
          `/v1/block/confirmed/${String(header.height + 1)}/header?format=json`
        );
        // The confirmed block above is next only where it builds on this one.
        nextBlockHash = nextHeader?.previous === header.hash ? nextHeader.hash : null;
      }

      return {
        ...blockSummary(header, context),
        merkleRoot: header.merkle_root,
        nonce: header.nonce,
        bits: header.bits,
        version: header.version,
        nextBlockHash,
      };
    },

    async getBlockValidation(hash: string): Promise<BlockValidation> {
      const raw = await fetchJson<unknown>(
        baseUrl,
        `/v1/block/hash/${hash}/header/context?format=json`
      );
      const result = blockValidationSchema.safeParse(raw);
      if (!result.success) throw new TypeError('Invalid block validation response from Libbitcoin');
      const context = result.data;
      if (context.hash.toLowerCase() !== hash.toLowerCase()) {
        throw new Error('Block validation response does not match the requested block');
      }
      return {
        medianTimePast: context.mtp,
        state: context.state,
        rules: context.forks,
      };
    },

    async getBlockStats(hashOrHeight: string): Promise<BlockStats> {
      const { path } = await resolveBlockPath(baseUrl, hashOrHeight);
      const [context, coinbase] = await Promise.all([
        tryFetchJson<{ subsidy?: number }>(baseUrl, `${path}/header/context?format=json`),
        fetchCoinbase(baseUrl, path),
      ]);
      const state = extractHeaderContextState(context);
      const subsidy = context?.subsidy;
      const claim = coinbase?.outputs.reduce((total, output) => total + output.value, 0);
      return {
        weight: state?.weight,
        size: getHeaderContextMaximalSize(state),
        nominal: state?.size,
        // Fees as claimed by the coinbase, short of the reward where it underclaims.
        feesSats: claim === undefined || subsidy === undefined ? undefined : Math.max(0, claim - subsidy),
        subsidySats: subsidy,
      };
    },

    async getBlockCoinbase(hashOrHeight: string): Promise<TransactionSummary | null> {
      const networkParams = await resolveNetworkParams();
      const { path } = await resolveBlockPath(baseUrl, hashOrHeight);
      const [header, tip, coinbase] = await Promise.all([
        fetchJson<BlockHeaderResponse>(baseUrl, `${path}/header?format=json`),
        fetchTopHeightCached(baseUrl),
        fetchCoinbase(baseUrl, path),
      ]);
      if (coinbase === null) return null;
      return mapTransaction(coinbase, [], networkParams, {
        blockHeight: header.height,
        blockHash: header.hash,
        tipHeight: tip,
        timestamp: header.timestamp,
      });
    },

    async getBlockTransactionDetails(
      block: BlockReference,
      signal?: AbortSignal
    ): Promise<BlockTransaction[]> {
      const id = encodeURIComponent(block.id);
      const path = `/v1/block/${block.chain}/${id}/txs/details?format=data`;
      return toDetails(await fetchBytes(baseUrl, path, signal));
    },

    async getCandidateBlockHash(height: number): Promise<string> {
      const path = `/v1/block/candidate/${String(height)}/header?format=json`;
      const header = await fetchJson<BlockHeaderResponse>(baseUrl, path);
      return header.hash;
    },

    async getBlockTransactionHash(block: BlockReference, position: number): Promise<string> {
      const id = encodeURIComponent(block.id);
      const path = `/v1/block/${block.chain}/${id}/txs?format=json`;
      const hashes = hashesSchema.parse(await fetchJson<unknown>(baseUrl, path));
      const hash = hashes.at(position);
      if (hash === undefined) throw new LibbitcoinApiError('Transaction position not found', 404);
      return hash;
    },

    async getFees(): Promise<PoolFees> {
      return feesSchema.parse(await fetchJson<unknown>(baseUrl, '/v1/fees?format=json'));
    },

    async getRetargetState(): Promise<RetargetState> {
      const { height } = await fetchTop(baseUrl);
      const heights = retargetHeights(height);
      const header = (at: number) =>
        fetchJson<BlockHeaderResponse>(baseUrl, `/v1/block/confirmed/${String(at)}/header?format=json`);
      const [top, start, window, prior] = await Promise.all([
        header(height),
        header(heights.start),
        heights.window === undefined ? undefined : header(heights.window),
        heights.prior === undefined ? undefined : header(heights.prior),
      ]);
      return {
        height,
        start: start.timestamp,
        window: window?.timestamp ?? 0,
        top: top.timestamp,
        previous: prior ? difficultyChange(start.bits, prior.bits) : 0,
      };
    },

    async getTemplate(height: number): Promise<TemplateTransaction[]> {
      const path = `/v1/template/${String(height)}/txs/details?format=data`;
      return toTemplateDetails(await fetchBytes(baseUrl, path));
    },

    async getBlockTransactionHashes(block: BlockReference): Promise<string[]> {
      const id = encodeURIComponent(block.id);
      const path = `/v1/block/${block.chain}/${id}/txs?format=data`;
      return toHashes(await fetchBytes(baseUrl, path));
    },

    async getTemplateTransactionHashes(height: number, signal?: AbortSignal): Promise<string[]> {
      const path = `/v1/template/${String(height)}/txs?format=data`;
      const bytes = await fetchBytes(baseUrl, path, signal);
      if (bytes.length % HASH_SIZE !== 0) throw new TypeError('Incomplete template transaction list');
      return toHashes(bytes);
    },

    async getBlockMiner(hashOrHeight: string): Promise<Miner | null> {
      const { path } = await resolveBlockPath(baseUrl, hashOrHeight);
      return fetchMiner(path);
    },

    async getRecentMiners(count: number, signal?: AbortSignal): Promise<RecentMiners> {
      const top = await observeHttp(fetchTopHeightCached(baseUrl));
      const bottom = Math.max(0, top - count + 1);
      for (const height of minersByHeight.keys()) {
        if (height < bottom) minersByHeight.delete(height);
      }

      const heights = Array.from({ length: top - bottom + 1 }, (_, idx) => top - idx);
      const miners = await mapWithConcurrency(heights, async (height) => {
        const cached = minersByHeight.get(height);
        if (cached !== undefined) return cached;
        const miner = await fetchMiner(`/v1/block/confirmed/${String(height)}`);
        if (height <= top - MINER_CACHE_DEPTH) minersByHeight.set(height, miner);
        return miner;
      }, signal);
      return { top, miners };
    },

    async getTransaction(txid: string): Promise<TransactionSummary> {
      const networkParams = await resolveNetworkParams();
      const content = fetchJson<TxResponse>(baseUrl, `/v1/tx/${txid}?format=json`).then(async (tx) => {
        const prevouts = await mapWithConcurrency(tx.inputs, (input) => {
          const isCoinbase = /^0{64}$/u.test(input.point.hash);
          if (isCoinbase) return Promise.resolve(null);
          return resolvePrevout(input.point.hash, input.point.index);
        });
        return { tx, prevouts };
      });
      const { data, revision, header, tip, details } =
        await transactionAtTip(txid, content, (request) => request.catch(() => null));

      const mapped = mapTransaction(
        data.tx,
        data.prevouts,
        networkParams,
        {
          blockHeight: header?.height,
          blockHash: header?.hash,
          tipHeight: typeof tip === 'number' ? tip : undefined,
          timestamp: header?.timestamp ?? details?.time,
        },
        typeof details?.fee === 'number' ? details.fee : undefined
      );
      mapped.tipRevision = revision;
      return applyTxDetails(mapped, details);
    },

    async getPrunedInputs(txid: string): Promise<TransactionInput[]> {
      const networkParams = await resolveNetworkParams();
      const inputs = await fetchJson<PrunedInputResponse[]>(
        baseUrl,
        `/v1/input/${txid}?format=json`
      );
      const prevouts = await mapWithConcurrency(inputs, (input) =>
        resolvePrevout(input.point.hash, input.point.index)
      );
      return inputs.map((input, index) =>
        mapPrunedInput(input, prevouts[index], networkParams, index)
      );
    },

    // Of the parts of a tx, which are provided when the tx itself is pruned:
    // its block, details and outputs. Its inputs are of the whole tx.
    async getTransactionHeader(txid: string): Promise<TransactionSummary> {
      const networkParams = await resolveNetworkParams();
      // The outputs are of the tx where it is whole, shared with the tx query.
      const outputsPromise = fetchJsonOrNullOnNotFound<TxResponse>(baseUrl, `/v1/tx/${txid}?format=json`).then(
        (tx) => tx?.outputs ?? fetchJson<TxOutputResponse[]>(baseUrl, `/v1/output/${txid}?format=json`)
      );
      const { data: outputs, revision, header, tip, details } =
        await transactionAtTip(txid, outputsPromise, (request) => request);
      const height = header?.height;
      return {
        txid,
        hash: txid,
        tipRevision: revision,
        status: typeof height === 'number' ? 'confirmed' : 'unconfirmed',
        confirmable: details.confirmable === true,
        coinbase: details.coinbase === true,
        confirmations: computeConfirmations(tip ?? undefined, height),
        blockHeight: height,
        blockHash: header?.hash,
        receivedTime: header?.timestamp ?? details.time,
        feeSats: details.fee ?? null,
        feeRate: transactionRate(details) ?? null,
        virtual: details.virtual,
        nominal: details.nominal,
        size: details.maximal,
        weight: details.weight,
        sigops: details.confirmed?.sigops,
        totalInput: inputTotal(details),
        totalOutput: details.spend ?? 0,
        inputs: [],
        outputs: outputs.map((output, index) => mapOutput(output, index, networkParams)),
      };
    },

    async getTransactionInputScriptHex(txid: string, inputIndex: number): Promise<string> {
      const raw = await fetchJson<string>(
        baseUrl,
        `/v1/input/${txid}/${String(inputIndex)}/script?format=text`
      );
      return raw.trim();
    },

    async getTransactionOutputScriptHex(txid: string, outputIndex: number): Promise<string> {
      const raw = await fetchJson<string>(
        baseUrl,
        `/v1/output/${txid}/${String(outputIndex)}/script?format=text`
      );
      return raw.trim();
    },

    getTransactionOutputSpends(txid, outputIndices, known): Promise<TransactionOutputSpend[]> {
      const spent = new Map(known?.filter((spend) => spend.status === 'spent').map((spend) => [spend.outputIndex, spend]));
      return mapWithConcurrency(outputIndices, async (outputIndex) => {
        const confirmed = spent.get(outputIndex);
        if (confirmed) return confirmed;
        try {
          const spenders = await fetchOutputSpenders(baseUrl, txid, outputIndex);
          if (spenders.length === 0) return { outputIndex, status: 'unspent' };
          if (spenders.some((point) => !isHexHash(point.hash) || point.index > 0xffffffff)) {
            return { outputIndex, status: 'unknown' };
          }
          const spender = await fetchOutputSpender(baseUrl, txid, outputIndex);
          if (spender === null) {
            return {
              outputIndex,
              status: 'pending',
              spenders: spenders.map((point) => ({ txid: point.hash.toLowerCase(), inputIndex: point.index })),
            };
          }
          if (!isHexHash(spender.hash) || spender.index > 0xffffffff) {
            return { outputIndex, status: 'unknown' };
          }
          return {
            outputIndex,
            status: 'spent',
            txid: spender.hash.toLowerCase(),
            inputIndex: spender.index,
          };
        } catch {
          // Preserve successful siblings when a node cannot resolve one output.
          return { outputIndex, status: 'unknown' };
        }
      });
    },

    async getAddressBalance(address: string): Promise<number> {
      return z.number().int().nonnegative().parse(await fetchJson<unknown>(baseUrl, `${addressPath(address)}/balance`));
    },

    async getAddressUtxos(address: string, turbo: boolean): Promise<AddressOutputs> {
      const scriptInfo = await resolveAddressHash(address);
      return getConfirmedUtxosCached(scriptInfo.hash, turbo);
    },

    async getAddressOutputs(address: string, turbo: boolean): Promise<AddressOutputs> {
      const scriptInfo = await resolveAddressHash(address);
      return getAddressOutputsCached(scriptInfo.hash, turbo);
    },

    async getAddressTransactions(address: string, turbo: boolean, cursor?: string): Promise<AddressActivityItem[]> {
      const scriptInfo = await resolveAddressHash(address);
      const outputs = await getAddressOutputsCached(scriptInfo.hash, turbo);
      const offset = parseOffsetCursor(cursor);
      const nextOffset = offset + ADDRESS_PAGE_SIZE;
      const nextCursor = nextOffset < outputs.length ? String(nextOffset) : null;
      return buildAddressLedgerPage(baseUrl, outputs.outpoints(offset, nextOffset), nextCursor);
    },

    claimFaucet(address: string): Promise<string> {
      return claimFaucet(address, (target) => poolReply(baseUrl, target, undefined, ADDRESS_REQUEST_TIMEOUT_MS));
    },

    getFaucetState(): Promise<FaucetState> {
      return readFaucetState((target) => poolRequest(baseUrl, target));
    },

    holdAddressOutputs(hash: string, turbo: boolean): AddressOutputsHold {
      let settle!: (outputs: Promise<AddressOutpoints>) => void;
      let current = new Promise<AddressOutpoints>((resolve) => {
        settle = resolve;
      });
      let pending = true;
      // A failed read is not held, so the next is made anew.
      const hold = (request: Promise<AddressOutpoints>) => {
        current = request;
        addressOutputsCache.set(hash, { request, expiresAt: Infinity });
        request.catch(() => {
          if (addressOutputsCache.get(hash)?.request === request) addressOutputsCache.delete(hash);
        });
      };
      hold(current);
      return {
        reply(text: string) {
          const outputs = parseOutpointsReply(text);
          const request = outputs ? Promise.resolve(outputs) : fetchAddressOutputs(baseUrl, hash, turbo);
          if (pending) settle(request);
          else hold(request);
          pending = false;
        },
        notice(text: string) {
          const notice = addressNoticeSchema.safeParse(parseFrame(text));
          if (!notice.success || notice.data.data.address.toLowerCase() !== hash.toLowerCase()) return false;
          const { outpoints, removed } = notice.data.data;
          hold(current.then((outputs) => outputs.changed(outpoints, removed.map((item) => item.point))));
          return true;
        },
        release() {
          if (addressOutputsCache.get(hash)?.request === current) addressOutputsCache.delete(hash);
          if (pending) settle(Promise.reject(new Error('Address subscription released')));
          pending = false;
        },
      };
    },

    subscribeToEvents(handler: BlockchainEventHandler): () => void {
      clearStopEventStreamTimer();
      listeners.add(handler);
      startEventStream();
      return () => {
        listeners.delete(handler);
        stopEventStreamIfIdle();
      };
    },

    // Template notifications demand templates of the node, so are subscribed
    // only while something watches them.
    watchTemplates(): () => void {
      if (templateWatchers++ === 0) request(TEMPLATE_SUBSCRIBE_PATH);
      return () => {
        if (--templateWatchers === 0) request(TEMPLATE_UNSUBSCRIBE_PATH);
      };
    },

    // The tx stream is carried only while something listens for it.
    subscribeToTransactions(handler: (txid: string) => void): () => void {
      transactionListeners.add(handler);
      if (transactionListeners.size === 1) request(TRANSACTION_SUBSCRIBE_PATH);
      return () => {
        transactionListeners.delete(handler);
        if (transactionListeners.size === 0) request(TRANSACTION_UNSUBSCRIBE_PATH);
      };
    },

    getEventStatus,

    openChannel(channel: SocketChannel): () => void {
      clearStopEventStreamTimer();
      channels.add(channel);
      if (socketOpen) openChannel(channel);
      else startEventStream();
      return () => {
        channels.delete(channel);
        stopEventStreamIfIdle();
      };
    },

    leaseSocket(listener: PoolListener): PoolLease | undefined {
      return servicePool(baseUrl)?.lease(listener);
    },

    subscribeToEventStatus(handler: BlockchainEventStatusHandler): () => void {
      statusListeners.add(handler);
      handler(getEventStatus());
      return () => {
        statusListeners.delete(handler);
      };
    },
  };
}
