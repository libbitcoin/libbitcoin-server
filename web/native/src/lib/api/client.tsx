import { createContext, useCallback, useContext, useSyncExternalStore } from 'react';
import type { ReactNode } from 'react';
import type { Miner } from '@/lib/utils/miner';
import type { RetargetState } from '@/lib/utils/retarget';
import { createLibbitcoinClient } from './providers/libbitcoin';
import type { PoolLease, PoolListener } from './request-pool';

/** A block by hash, confirmed height or candidate height. */
export interface BlockReference {
  chain: 'hash' | 'confirmed' | 'candidate';
  id: string;
}

/** Totals of the pool and its rates (sat/vB) by virtual size. */
/** Fee estimate modes of the node. */
export type EstimateMode = 'basic' | 'geometric' | 'economical' | 'conservative';

/** Fee rates (sat/vB) by mode and confirmation target in blocks, null if none. */
export type FeeEstimates = Partial<Record<EstimateMode, Partial<Record<string, number | null>>>>;

export interface PoolFees {
  count: number;
  virtual: number;
  fee: number;
  histogram: Array<[number, number]>;
  /** Null while the node cannot estimate. */
  estimates: FeeEstimates | null;
  /** Rate and chargeable size bins of each projected block, null where not given. */
  projection: Array<Array<[number, number]>> | null;
}

interface WitnessSizes {
  segregated: boolean;
  maximal: number;
  weight: number;
  virtual: number;
}

/** Pruned transactions retain their nominal size and position in the block. */
export interface BlockTransaction extends Partial<WitnessSizes> {
  nominal: number;
  value: number;
  spend: number;
  fee: number;
  cluster: number;
  /** When the tx was pooled, in seconds, where given. */
  time?: number;
}

/** Templates and transaction pool records always have complete sizes. */
export type TemplateTransaction = BlockTransaction & WitnessSizes;

export interface RecentMiners {
  top: number;
  /** Newest first; null where the coinbase matches no known pool. */
  miners: Array<Miner | null>;
}

export interface BlockSummary {
  hash: string;
  height: number;
  timestamp: number;
  txCount?: number;
  size?: number;
  weight?: number;
  difficulty?: number;
  previousBlockHash?: string | null;
  /** Not of the strong chain, as last reconciled. */
  weak?: boolean;
}

/** A top of the header tree, of a strong chain or of a weak branch. */
export interface HeaderTop {
  hash: string;
  height: number;
  previous: string;
  timestamp: number;
  chain?: 'confirmed' | 'candidate';
}

/** The sizes and fee of a tx, with the total value of its inputs and of its
 * outputs, each absent where it is not known. */
export interface TransactionSizes {
  virtual?: number;
  weight?: number;
  fee?: number;
  value?: number;
  spend?: number;
}

/** A header of a branch: of a weak branch, or of the candidate lead. */
export interface BranchHeader {
  hash: string;
  height: number;
  timestamp: number;
}

/** A branch off the confirmed chain, its headers from its top down. */
export interface ChainBranch {
  top: HeaderTop;
  headers: BranchHeader[];
  /** Height of the confirmed block the branch builds on, if reached. */
  fork?: number;
}

export interface NetworkParams {
  p2pkh: number;
  p2sh: number;
  hrp: string;
}

/** A service of the node advertised by its configuration. */
export interface AdvertisedService {
  /** Public http/https urls (ws/wss on the same port). */
  advertise: string[];
  payout_address?: string | null;
  coinbase_tag?: string | null;
  /** Bytes of graffiti a stratum local miner may add to the coinbase. */
  graffiti_budget?: number | null;
  /** Outputs a stratum local miner adds, allocating the reward. */
  miner_outputs?: number | null;
}

export interface BlockchainClientConfiguration {
  address: boolean;
  filter: boolean;
  turbo: boolean;
  silent: boolean;
  services: Readonly<Partial<Record<string, boolean>>>;
  protocol: Readonly<Partial<Record<string, boolean>>>;
  coin: string;
  network?: string;
  forks: string[];
  wallet: NetworkParams;
  /** The donation payment address of the node. */
  donateAddress?: string;
  /** The donation name of the node. */
  donateName?: string;
  /** The donation message of the node. */
  donateMessage?: string;
  /** The faucet of the node, if it pays claims. */
  faucet?: Faucet;
  /** Height at and below which tx inputs (scripts and witnesses) are pruned. */
  pruned?: number;
  /** Advertised services, by configuration section name (as served). */
  server: Readonly<Partial<Record<string, AdvertisedService>>>;
  /** The configuration as served. */
  source: unknown;
}

export interface BlockStats {
  weight?: number;
  size?: number;
  nominal?: number;
  feesSats?: number;
  subsidySats?: number;
}

interface ScriptData {
  hex?: string;
  mnemonic?: string; //usually refered to as asm
}

export interface TransactionInput {
  index: number;
  prevTxId?: string;
  prevOutputIndex?: number;
  address?: string;
  valueSats?: number;
  scriptType?: string;
  isCoinbase?: boolean;
  script?: ScriptData;
  witness?: string[];
  sequence?: number;
  /** The script and witness are not provided. */
  pruned?: boolean;
}

export interface TransactionOutput {
  index: number;
  address?: string;
  valueSats: number;
  scriptType?: string;
  spent?: boolean;
  script?: ScriptData;
}

export type TransactionOutputSpend = { outputIndex: number } & (
  | { status: 'unspent' }
  | { status: 'spent'; txid: string; inputIndex: number }
  | { status: 'pending'; spenders: { txid: string; inputIndex: number }[] }
  | { status: 'unknown' }
);

export interface TransactionSummary {
  txid: string;
  hash: string;
  wtxid?: string;
  /** Local order of the chain tips used by the header and full transaction reads. */
  tipRevision?: number;
  status: 'unconfirmed' | 'confirmed';
  /** Not confirmed and not conflicted by a confirmed tx. */
  confirmable?: boolean;
  coinbase?: boolean;
  confirmations: number;
  blockHeight?: number;
  blockHash?: string;
  receivedTime?: number;
  feeSats?: number | null;
  feeRate?: number | null;
  virtual?: number;
  nominal?: number;
  size?: number;
  weight?: number;
  sigops?: number;
  version?: number;
  locktime?: number;
  totalInput?: number | null;
  totalOutput: number;
  inputs: TransactionInput[];
  outputs: TransactionOutput[];
}

export interface BlockHeaderDetail extends BlockSummary {
  merkleRoot?: string;
  nonce?: number;
  bits?: number;
  version?: number;
  nextBlockHash?: string | null;
  feesSats?: number;
  subsidySats?: number;
  sigops?: number;
}

export interface BlockValidation {
  medianTimePast?: number;
  state?: {
    validated?: boolean;
    confirmed?: boolean;
    candidate?: boolean;
    confirmable?: boolean;
    unconfirmable?: boolean;
  };
  /** Flags reported for this block's context, not inferred from activation heights. */
  rules?: Record<string, boolean>;
}

export interface AddressActivityItem {
  txid: string;
  valueChange: number;
  /** Output index within the txid for received rows. */
  outputIndex?: number;
  /** Stable row ID in the received/spent ledger. */
  id: string;
  /** Direction relative to the address, in the received/spent ledger. */
  direction: 'received' | 'sent';
  /** For received rows: whether that output has been spent (undefined = not determined). */
  spent?: boolean;
  /** Opaque cursor to fetch the page after this item; absent on the last page. */
  cursor?: string;
}

/** Outputs of an address, counted and summed, read a range at a time. */
export interface AddressOutputs {
  readonly length: number;
  readonly total: number;
  slice(start: number, end?: number): AddressUtxo[];
}

/** Outputs of an address, set by a subscription reply and changed by notices. */
export interface AddressOutputsHold {
  /** Sets the outputs from a subscription reply. */
  reply(text: string): void;
  /** Changes the outputs by a notice, true if it is of the address. */
  notice(text: string): boolean;
  release(): void;
}

export interface AddressUtxo {
  txid: string;
  outputIndex: number;
  valueSats: number;
  status: 'confirmed' | 'unconfirmed';
  blockHeight?: number;
  blockHash?: string;
  timestamp?: number;
}

// A new top is contiguous when it extends the last top seen. Any other
// (reorganization, regression, missed notification) is to be reconciled.
export type BlockchainEvent =
  | { type: 'block.new'; payload: BlockSummary; contiguous: boolean }
  | { type: 'template.new'; payload: { height: number } };

export type BlockchainEventHandler = (event: BlockchainEvent) => void;
export type BlockchainEventTransport = 'idle' | 'connecting' | 'websocket' | 'polling';

export interface BlockchainEventStatus {
  transport: BlockchainEventTransport;
  websocketAvailable: boolean;
  connectionState: BlockchainClientMetadata['connectionState'];
}

export type BlockchainEventStatusHandler = (status: BlockchainEventStatus) => void;

/** A request on the event socket, its reply as text, or as data if binary
 * and a data handler is given. */
export type SocketSend = (target: string, reply: (text: string) => void, data?: (bytes: ArrayBuffer) => void) => void;

/** A party to the event socket: each request answered in request order, the
 * notifications the client does not consume, and each open and close. */
export interface SocketChannel {
  open(send: SocketSend): void;
  notify(text: string): void;
  close(): void;
}

export interface BlockchainClientMetadata {
  label: string;
  connectionState: 'connected' | 'degraded' | 'offline' | 'unknown';
  supportsWebsocket: boolean;
  endpoint?: string;
  description?: string;
}

/** The faucet of a node: the address it pays from, and what and how often it pays. */
export interface Faucet {
  address: string;
  /** Satoshis paid by a claim. */
  amount?: number;
  /** Minutes between the claims of a client or address. */
  cooldownMinutes?: number;
  /** Satoshis paid within a day at most, zero if unlimited. */
  dailyLimit?: number;
}

/** The funds of a faucet and the limits of this client. */
export interface FaucetState {
  /** Satoshis the faucet can spend. */
  spendable: number;
  /** Seconds until the cooldown of this client ends. */
  nextClaimSeconds: number;
  /** Satoshis left of the daily limit, null if unlimited. */
  dailyRemaining: number | null;
  /** Seconds until the daily limit resets, null if unlimited. */
  dailyResetSeconds: number | null;
}

export interface BlockchainClient {
  metadata: BlockchainClientMetadata;
  getConfiguration(): Promise<BlockchainClientConfiguration>;
  getLatestBlocks(limit?: number): Promise<BlockSummary[]>;
  getHeaderTops(): Promise<HeaderTop[]>;
  getTransactionSizes(txid: string): Promise<TransactionSizes>;
  getBranches(): Promise<ChainBranch[]>;
  getUnconfirmedTransactionHashes(): Promise<string[]>;
  getUnconfirmedTransactionDetails(): Promise<TemplateTransaction[]>;
  getBlocksBefore(height: number, limit?: number): Promise<BlockSummary[]>;
  /** As getBlocksBefore, of the headers alone: without the tx count and size. */
  getHeadersBefore(height: number, limit?: number): Promise<BlockSummary[]>;
  getBlockHeader(hashOrHeight: string): Promise<BlockHeaderDetail>;
  /** Query a specific block hash so a height lookup cannot switch blocks mid-request. */
  getBlockValidation(hash: string): Promise<BlockValidation>;
  getBlockStats(hashOrHeight: string): Promise<BlockStats>;
  /** The coinbase of a block, without its prevouts or details. */
  getBlockCoinbase(hashOrHeight: string): Promise<TransactionSummary | null>;
  /** Txs of the block in block order, with their clusters within the block. */
  /** A read no longer wanted is ended by the signal. */
  getBlockTransactionDetails(
    block: BlockReference,
    signal?: AbortSignal
  ): Promise<BlockTransaction[]>;
  getBlockTransactionHashes(block: BlockReference): Promise<string[]>;
  /** Hash of the candidate block at height. */
  getCandidateBlockHash(height: number): Promise<string>;
  /** Hash of the tx at position in the block. */
  getBlockTransactionHash(block: BlockReference, position: number): Promise<string>;
  getFees(): Promise<PoolFees>;
  /** The confirmed headers of the retarget period at the top. */
  getRetargetState(): Promise<RetargetState>;
  /** Txs of the template of the block at height, in block order (less the coinbase). */
  getTemplate(height: number): Promise<TemplateTransaction[]>;
  /** Hashes of the txs of the template of the block at height, in block order. */
  getTemplateTransactionHashes(height: number, signal?: AbortSignal): Promise<string[]>;
  /** Pool identified from the block's coinbase, null when unrecognized. */
  getBlockMiner(hashOrHeight: string): Promise<Miner | null>;
  getRecentMiners(count: number, signal?: AbortSignal): Promise<RecentMiners>;
  getTransactionHeader(txid: string): Promise<TransactionSummary>;
  getTransaction(txid: string): Promise<TransactionSummary>;
  getPrunedInputs(txid: string): Promise<TransactionInput[]>;
  getTransactionInputScriptHex(txid: string, inputIndex: number): Promise<string>;
  getTransactionOutputScriptHex(txid: string, outputIndex: number): Promise<string>;
  /** Spend status for known outputs; failed lookups must never be reported as unspent.
   * Outputs known to be spent by a confirmed tx are not looked up again. */
  getTransactionOutputSpends(
    txid: string,
    outputIndices: number[],
    known?: TransactionOutputSpend[]
  ): Promise<TransactionOutputSpend[]>;
  /** Confirmed satoshis of the address, immature included. */
  getAddressBalance(address: string): Promise<number>;
  getAddressUtxos(address: string, turbo: boolean): Promise<AddressOutputs>;
  /** Every output received by the address, spent or not. */
  getAddressOutputs(address: string, turbo: boolean): Promise<AddressOutputs>;
  getAddressTransactions(address: string, turbo: boolean, cursor?: string): Promise<AddressActivityItem[]>;
  /** Claim a faucet payment to the address, the id of the paying tx. */
  claimFaucet?(address: string): Promise<string>;
  /** The funds of the faucet and the limits of this client. */
  getFaucetState?(): Promise<FaucetState>;
  /** The outputs of an address (script hash) held by its subscription. */
  holdAddressOutputs?(hash: string, turbo: boolean): AddressOutputsHold;
  subscribeToEvents(handler: BlockchainEventHandler): () => void;
  /** Template events are carried only while watched. */
  watchTemplates?(): () => void;
  /** Each tx as it is pooled, by its id, while subscribed. */
  subscribeToTransactions?(handler: (txid: string) => void): () => void;
  getEventStatus?(): BlockchainEventStatus;
  subscribeToEventStatus?(handler: BlockchainEventStatusHandler): () => void;
  /** The event socket shared with a channel, kept open while it remains. */
  openChannel?(channel: SocketChannel): () => void;
  /** A request socket held for a listener, undefined without a socket. */
  leaseSocket?(listener: PoolListener): PoolLease | undefined;
}

const BlockchainClientContext = createContext<BlockchainClient | null>(null);
const TurboContext = createContext<{
  turbo: boolean;
  setTurbo: (value: boolean) => void;
} | null>(null);

export function BlockchainClientProvider({
  children,
  client,
}: {
  children: ReactNode;
  client: BlockchainClient;
}) {
  return (
    <BlockchainClientContext.Provider value={client}>{children}</BlockchainClientContext.Provider>
  );
}

export function TurboProvider({
  children,
  turbo,
  setTurbo,
}: {
  children: ReactNode;
  turbo: boolean;
  setTurbo: (value: boolean) => void;
}) {
  return <TurboContext.Provider value={{ turbo, setTurbo }}>{children}</TurboContext.Provider>;
}

export function useBlockchainClient(): BlockchainClient {
  const client = useContext(BlockchainClientContext);
  if (!client) {
    throw new Error('BlockchainClientProvider missing in component tree');
  }
  return client;
}

export function useServerInfo() {
  const client = useBlockchainClient();
  const subscribe = useCallback(
    (onChange: () => void) => client.subscribeToEventStatus?.(onChange) ?? (() => {}),
    [client]
  );
  const getConnectionState = useCallback(
    () => client.getEventStatus?.().connectionState ?? client.metadata.connectionState,
    [client]
  );
  const connectionState = useSyncExternalStore(subscribe, getConnectionState, getConnectionState);
  return { ...client.metadata, connectionState };
}

export function useTurbo() {
  const ctx = useContext(TurboContext);
  if (!ctx) {
    throw new Error('TurboProvider missing in component tree');
  }
  return ctx;
}

function resolveLibbitcoinBaseUrl() {
  if (import.meta.env.VITE_LIBBITCOIN_API_URL) {
    return import.meta.env.VITE_LIBBITCOIN_API_URL;
  }
  const window_ = (globalThis as unknown as { window?: Window }).window;
  if (window_?.location.origin) return window_.location.origin;
  return 'http://localhost:8080';
}

export function createBlockchainClient(): BlockchainClient {
  return createLibbitcoinClient({
    baseUrl: resolveLibbitcoinBaseUrl(),
  });
}
