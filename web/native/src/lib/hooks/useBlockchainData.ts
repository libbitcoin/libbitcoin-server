import { useCallback, useEffect, useMemo, useRef, useState, useSyncExternalStore } from 'react';
import {
  type Query,
  type QueryClient,
  type QueryFunctionContext,
  type UseQueryOptions,
  type UseQueryResult,
  useQueries,
  useQuery,
  useQueryClient,
} from '@tanstack/react-query';
import {
  AddressActivityItem,
  AddressOutputs,
  BlockchainClient,
  BlockchainClientConfiguration,
  BlockReference,
  BlockchainEventStatus,
  BlockHeaderDetail,
  BlockValidation,
  BlockStats,
  BlockSummary,
  BlockchainEvent,
  ChainBranch,
  HeaderTop,
  PoolFees,
  RecentMiners,
  TemplateTransaction,
  BlockTransaction,
  TransactionInput,
  TransactionSizes,
  TransactionSummary,
  TransactionOutputSpend,
  useBlockchainClient,
} from '@/lib/api/client';
import type { Miner } from '@/lib/utils/miner';

type BlockchainQueryScope = {
  endpoint: string;
};

const DEFAULT_LIVE_BLOCK_LIMIT = 10;

type BlockRefreshMode = 'always' | 'while-unconfirmed';

interface BlockchainQueryMeta extends Record<string, unknown> {
  blockRefresh?: BlockRefreshMode;
}

interface BlockchainQueryOptions<T> {
  queryKey: readonly unknown[];
  queryFn: (client: BlockchainClient, context: QueryFunctionContext) => Promise<T>;
  enabled?: boolean;
  retry?: boolean | number | ((failureCount: number, error: Error) => boolean);
  staleTime?: number;
  refetchInterval?: UseQueryOptions<T>['refetchInterval'];
  blockRefresh?: BlockRefreshMode;
}

function getBlockchainQueryScope(client: BlockchainClient): BlockchainQueryScope {
  return { endpoint: client.metadata.endpoint ?? '' };
}

function isMatchingQueryScope(value: unknown, scope: BlockchainQueryScope) {
  if (!value || typeof value !== 'object' || Array.isArray(value)) return false;
  const candidate = value as Partial<BlockchainQueryScope>;
  return candidate.endpoint === scope.endpoint;
}

function getQueryLimit(value: unknown, fallback: number) {
  if (!value || typeof value !== 'object' || Array.isArray(value)) return fallback;
  const limit = (value as { limit?: unknown }).limit;
  return typeof limit === 'number' && Number.isFinite(limit) && limit > 0 ? limit : fallback;
}

function updateLatestBlocksCache(
  queryClient: QueryClient,
  queryScope: BlockchainQueryScope,
  block: BlockSummary
) {
  const queries = queryClient.getQueryCache().findAll({
    predicate: (query) => {
      const key = query.queryKey;
      return (
        key.length >= 4 &&
        isMatchingQueryScope(key[0], queryScope) &&
        key[1] === 'blocks' &&
        key[2] === 'latest'
      );
    },
  });

  for (const query of queries) {
    const limit = getQueryLimit(query.queryKey[3], DEFAULT_LIVE_BLOCK_LIMIT);
    // The event fully answers a tip query. A pending page read could undo it.
    if (limit === 1) void queryClient.cancelQueries({ queryKey: query.queryKey, exact: true });
    queryClient.setQueryData<BlockSummary[]>(query.queryKey, (prev) => {
      const existing = prev ?? [];
      const next = [block, ...existing.filter((item) => item.hash !== block.hash)];
      return next.slice(0, limit);
    });
  }

  queryClient.setQueryData<BlockSummary[]>(
    [queryScope, 'blocks', 'latest', { limit: DEFAULT_LIVE_BLOCK_LIMIT }],
    (prev) => {
      const existing = prev ?? [];
      const next = [block, ...existing.filter((item) => item.hash !== block.hash)];
      return next.slice(0, DEFAULT_LIVE_BLOCK_LIMIT);
    }
  );
}

// The strong chain's latest blocks, with those it displaced kept as weak.
function mergeLatestBlocks(strong: BlockSummary[], previous: BlockSummary[]): BlockSummary[] {
  const hashes = new Set(strong.map((block) => block.hash));
  const lowest = strong.at(-1)?.height ?? 0;
  const weak = previous
    .filter((block) => !hashes.has(block.hash) && block.height >= lowest)
    .map((block) => ({ ...block, weak: true }));
  return [...strong, ...weak].sort(
    (left, right) => right.height - left.height || Number(left.weak ?? false) - Number(right.weak ?? false)
  );
}

function reconcileLatestBlocks(
  queryClient: QueryClient,
  queryScope: BlockchainQueryScope,
  client: BlockchainClient,
  block: BlockSummary
) {
  const filter = { queryKey: [queryScope, 'blocks', 'latest'] };
  void queryClient.cancelQueries(filter);
  const queries = queryClient.getQueryCache().findAll(filter);
  for (const { queryKey } of queries) {
    const limit = getQueryLimit(queryKey[3], DEFAULT_LIVE_BLOCK_LIMIT);
    // The transaction page only needs the announced tip. An earlier read
    // must not replace it with a height from the displaced branch.
    if (limit === 1) {
      queryClient.setQueryData(queryKey, [block]);
      continue;
    }

    // Keep longer histories visible while finding the displaced ancestors.
    const previous = queryClient.getQueryData<BlockSummary[]>(queryKey);
    const refresh = () => queryClient.invalidateQueries({ queryKey, exact: true });
    void client
      .getLatestBlocks(limit)
      .then((strong) => {
        // Another block may have arrived while the history was loading.
        if (strong[0]?.hash !== block.hash || queryClient.getQueryData(queryKey) !== previous) {
          return refresh();
        }
        queryClient.setQueryData(queryKey, mergeLatestBlocks(strong, previous ?? []));
      })
      .catch(refresh);
  }
}

function shouldRefreshQueryAfterBlock(query: Query, queryScope: BlockchainQueryScope) {
  if (!isMatchingQueryScope(query.queryKey[0], queryScope)) return false;

  const meta = query.meta;
  if (meta?.blockRefresh === 'always') return true;
  if (meta?.blockRefresh !== 'while-unconfirmed') return false;

  const data = query.state.data;
  if (!data || typeof data !== 'object' || Array.isArray(data)) return true;
  return (data as Partial<TransactionSummary>).status !== 'confirmed';
}

function invalidateBlockDependentQueries(
  queryClient: QueryClient,
  queryScope: BlockchainQueryScope
) {
  return queryClient.invalidateQueries({
    predicate: (query) => shouldRefreshQueryAfterBlock(query, queryScope),
    refetchType: 'active',
  });
}

function useBlockchainQuery<T>({
  queryKey,
  queryFn,
  enabled,
  retry,
  staleTime,
  refetchInterval,
  blockRefresh,
}: BlockchainQueryOptions<T>) {
  const client = useBlockchainClient();

  // Keep data isolated by node endpoint without tying it to the client instance.
  return useQuery<T>({
    queryKey: [getBlockchainQueryScope(client), ...queryKey],
    queryFn: (context) => queryFn(client, context),
    enabled,
    ...(retry === undefined ? {} : { retry }),
    staleTime,
    refetchInterval,
    meta: blockRefresh ? ({ blockRefresh } satisfies BlockchainQueryMeta) : undefined,
  });
}

// Kept current by block events, so never stale.
export function useLatestBlocks(limit = 10) {
  return useBlockchainQuery<BlockSummary[]>({
    queryKey: ['blocks', 'latest', { limit }],
    queryFn: (client) => client.getLatestBlocks(limit),
    staleTime: Infinity,
  });
}

export function useServerConfiguration() {
  return useBlockchainQuery<BlockchainClientConfiguration>({
    queryKey: ['configuration'],
    queryFn: (client) => client.getConfiguration(),
    staleTime: 60_000,
    refetchInterval: (query) => (query.state.status === 'error' ? 15_000 : false),
  });
}

export function useFees() {
  return useBlockchainQuery<PoolFees>({
    queryKey: ['fees'],
    queryFn: (client) => client.getFees(),
    staleTime: 10_000,
    refetchInterval: 15_000,
  });
}

// Templates are refreshed by template notifications, kept once mined.
export function useHeaderTops() {
  return useBlockchainQuery<HeaderTop[]>({
    queryKey: ['headers', 'top'],
    queryFn: (client) => client.getHeaderTops(),
    blockRefresh: 'always',
  });
}

export function useBranches(options?: { enabled?: boolean }) {
  return useBlockchainQuery<ChainBranch[]>({
    queryKey: ['headers', 'branches'],
    queryFn: (client) => client.getBranches(),
    enabled: options?.enabled,
    blockRefresh: 'always',
  });
}

// The pool is large, so it is read with each block and every half minute.
const POOL_REFRESH = 30_000;
const POOL_READS = 3;

export interface UnconfirmedPool {
  txs: TemplateTransaction[];
  // In the order of the txs, missing where the pool changed while it was read.
  hashes?: string[];
}

const startsWith = (hashes: readonly string[], prefix: readonly string[]) =>
  prefix.length <= hashes.length && prefix.every((hash, index) => hash === hashes[index]);

// The hashes and details are read apart, so the pool may change between
// them. Where the hashes read after the details start with those read
// before, no tx left or moved among these in between, so the details start
// with the same txs, and any after them are left to the next read; else
// they are read again.
async function readPool(client: BlockchainClient): Promise<UnconfirmedPool> {
  const readHashes = () => client.getUnconfirmedTransactionHashes().catch(() => undefined);
  let before = await readHashes();
  let txs: TemplateTransaction[] = [];
  for (let read = 0; read < POOL_READS; read += 1) {
    txs = await client.getUnconfirmedTransactionDetails();
    if (!before) return { txs };
    const after = await readHashes();
    if (after && before.length <= txs.length && startsWith(after, before))
      return { txs: txs.slice(0, before.length), hashes: before };
    before = after;
  }
  return { txs };
}

export function useUnconfirmedPool() {
  return useBlockchainQuery<UnconfirmedPool>({
    queryKey: ['txs', 'unconfirmed', 'pool'],
    queryFn: (client) => readPool(client),
    blockRefresh: 'always',
    refetchInterval: POOL_REFRESH,
    retry: false,
  });
}

export function useTemplate(height: number, options?: { enabled?: boolean }) {
  return useBlockchainQuery<TemplateTransaction[]>({
    queryKey: ['template', { height }],
    queryFn: (client) => client.getTemplate(height),
    enabled: options?.enabled,
    staleTime: Infinity,
    retry: false,
  });
}

// The most templates read above the top.
const TEMPLATES = 16;

// The templates the node holds, from the next height up to the first it does
// not, and whether that is known.
export function useTemplates(next: number, options?: { enabled?: boolean }) {
  const client = useBlockchainClient();
  const enabled = options?.enabled ?? true;
  const [asked, setAsked] = useState({ next, count: 1 });
  const count = asked.next === next ? asked.count : 1;
  if (asked.next !== next) setAsked({ next, count });

  const results = useQueries({
    queries: Array.from({ length: count }, (_, index) => ({
      queryKey: [getBlockchainQueryScope(client), 'template', { height: next + index }],
      queryFn: () => client.getTemplate(next + index),
      enabled,
      staleTime: Infinity,
      retry: false,
    })),
  });

  const found = results.findIndex((result) => result.data === undefined);
  const held = found < 0 ? results.length : found;
  const last = results.at(held);
  const growing = held === count && count < TEMPLATES;
  useEffect(() => {
    if (growing) setAsked({ next, count: count + 1 });
  }, [growing, next, count]);

  const templates = results.slice(0, held).flatMap((result) => (result.data ? [result.data] : []));
  return { templates, settled: enabled && !growing && (last === undefined || !last.isPending) };
}

// Template notifications arrive while this is mounted.
export function useTemplateNotifications(enabled = true) {
  const client = useBlockchainClient();
  useEffect(() => (enabled ? client.watchTemplates?.() : undefined), [client, enabled]);
}

// The height of the latest template notified, if any.
export function useLatestTemplateHeight(): number | undefined {
  const client = useBlockchainClient();
  const { data } = useQuery<number | null>({
    queryKey: [getBlockchainQueryScope(client), 'template', 'latest'],
    queryFn: () => null,
    enabled: false,
    staleTime: Infinity,
  });
  return data ?? undefined;
}

export function useBlockTransactionDetails(hash: string, options?: { enabled?: boolean }) {
  return useBlockchainQuery<BlockTransaction[]>({
    ...blockTransactionDetails(hash),
    enabled: options?.enabled,
  });
}

const blockTransactionDetails = (hash: string) => ({
  queryKey: ['block', hash, 'txs', 'details'],
  // The read ends with its last use, as that of a block scrolled out of view.
  queryFn: (client: BlockchainClient, context: { signal: AbortSignal }) =>
    client.getBlockTransactionDetails({ chain: 'hash', id: hash }, context.signal),
  staleTime: Infinity,
});

const detailsData = (results: UseQueryResult<BlockTransaction[]>[]) =>
  results.map((result) => result.data);

// The tx details of each block, in the order of the block hashes, where read.
export function useBlocksTransactionDetails(hashes: readonly string[]) {
  const client = useBlockchainClient();
  return useQueries({
    queries: hashes.map((hash) => {
      const { queryKey, queryFn, staleTime } = blockTransactionDetails(hash);
      return {
        queryKey: [getBlockchainQueryScope(client), ...queryKey],
        queryFn: (context: { signal: AbortSignal }) => queryFn(client, context),
        staleTime,
      };
    }),
    combine: detailsData,
  });
}

const summariesData = (results: UseQueryResult<BlockSummary[]>[]) =>
  results.flatMap((result) => result.data ?? []);

// The confirmed headers of each run of the given length, ending at the given
// heights, where read. A run is kept, so is to end below any reorganization.
export function useBlockRuns(ends: readonly number[], length: number) {
  const client = useBlockchainClient();
  return useQueries({
    queries: ends.map((end) => ({
      queryKey: [getBlockchainQueryScope(client), 'headers', 'before', { height: end, limit: length }],
      queryFn: () => client.getHeadersBefore(end, length),
      staleTime: Infinity,
    })),
    combine: summariesData,
  });
}

const blockTransactionHashes = (hash: string) => ({
  queryKey: ['block', hash, 'txs'],
  queryFn: (client: BlockchainClient) => client.getBlockTransactionHashes({ chain: 'hash', id: hash }),
  staleTime: Infinity,
});

export function useBlockTransactionHashes(hash: string, options?: { enabled?: boolean }) {
  return useBlockchainQuery<string[]>({ ...blockTransactionHashes(hash), enabled: options?.enabled });
}

// The tx hash at a position of a block, from its cached tx hashes where by hash.
export function useBlockTransactionHashAt() {
  const client = useBlockchainClient();
  const queryClient = useQueryClient();
  return useCallback(
    async (block: BlockReference, position: number) => {
      if (block.chain !== 'hash') return client.getBlockTransactionHash(block, position);
      const { queryKey, queryFn, staleTime } = blockTransactionHashes(block.id);
      const hashes = await queryClient.fetchQuery({
        queryKey: [getBlockchainQueryScope(client), ...queryKey],
        queryFn: () => queryFn(client),
        staleTime,
      });
      return hashes.at(position) ?? client.getBlockTransactionHash(block, position);
    },
    [client, queryClient]
  );
}

const queryData = (results: UseQueryResult<string[]>[]) => results.map((result) => result.data);

// The tx hashes of each block, in the order of the block hashes, where read.
export function useBlocksTransactionHashes(hashes: readonly string[]) {
  const client = useBlockchainClient();
  return useQueries({
    queries: hashes.map((hash) => {
      const { queryKey, queryFn, staleTime } = blockTransactionHashes(hash);
      return {
        queryKey: [getBlockchainQueryScope(client), ...queryKey],
        queryFn: () => queryFn(client),
        staleTime,
      };
    }),
    combine: queryData,
  });
}

export function useTemplateTransactionHashes(
  height: number,
  options?: { enabled?: boolean; tipHash?: string }
) {
  // A replacement tip at the same height can have a different next template.
  const tip = options?.tipHash;
  return useBlockchainQuery<string[]>({
    queryKey: tip ? ['template', { height }, 'inclusion', tip] : ['template', { height }, 'txs'],
    queryFn: (client, context) => client.getTemplateTransactionHashes(height, context.signal),
    enabled: options?.enabled,
    staleTime: tip ? 0 : Infinity,
    refetchInterval: tip ? 30_000 : false,
    retry: false,
  });
}

// Loads the template at a height (and its tx hashes) into the cache ahead of
// its page, settling whether or not the template is found.
export function usePrefetchTemplate() {
  const client = useBlockchainClient();
  const queryClient = useQueryClient();
  return useCallback(
    async (height: number) => {
      const scope = getBlockchainQueryScope(client);
      await Promise.all([
        queryClient.prefetchQuery({
          queryKey: [scope, 'template', { height }],
          queryFn: () => client.getTemplate(height),
          staleTime: Infinity,
        }),
        queryClient.prefetchQuery({
          queryKey: [scope, 'template', { height }, 'txs'],
          queryFn: () => client.getTemplateTransactionHashes(height),
          staleTime: Infinity,
        }),
      ]);
    },
    [client, queryClient]
  );
}

export function useNetwork() {
  const { data } = useServerConfiguration();
  return { network: data?.network, params: data?.wallet };
}

export function useBlockHeader(
  hashOrHeight: string,
  options?: {
    enabled?: boolean;
    retry?: boolean | number | ((failureCount: number, error: Error) => boolean);
  }
) {
  return useBlockchainQuery<BlockHeaderDetail>({
    queryKey: ['block', hashOrHeight, 'header'],
    queryFn: (client) => client.getBlockHeader(hashOrHeight),
    enabled: (options?.enabled ?? true) && Boolean(hashOrHeight.trim()),
    retry: options?.retry,
    blockRefresh: 'always',
  });
}

export function useBlockStats(hashOrHeight: string, options?: { enabled?: boolean }) {
  return useBlockchainQuery<BlockStats>({
    queryKey: ['block', hashOrHeight, 'stats'],
    queryFn: (client) => client.getBlockStats(hashOrHeight),
    enabled: (options?.enabled ?? true) && Boolean(hashOrHeight.trim()),
    staleTime: Infinity,
  });
}

export function useBlockMiner(hash: string, options?: { enabled?: boolean }) {
  return useBlockchainQuery<Miner | null>({
    queryKey: ['block', hash, 'miner'],
    queryFn: (client) => client.getBlockMiner(hash),
    enabled: (options?.enabled ?? true) && Boolean(hash.trim()),
    staleTime: Infinity,
  });
}

export function useRecentMiners(count: number) {
  return useBlockchainQuery<RecentMiners>({
    queryKey: ['blocks', 'miners', { count }],
    queryFn: (client, { signal }) => client.getRecentMiners(count, signal),
    blockRefresh: 'always',
  });
}

export function useBlockValidation(hash: string, options?: { enabled?: boolean }) {
  return useBlockchainQuery<BlockValidation>({
    queryKey: ['block', hash, 'validation'],
    queryFn: (client) => client.getBlockValidation(hash),
    enabled: (options?.enabled ?? true) && Boolean(hash.trim()),
    blockRefresh: 'always',
  });
}

export function useBlockCoinbase(hashOrHeight: string) {
  return useBlockchainQuery<TransactionSummary | null>({
    queryKey: ['block', hashOrHeight, 'coinbase'],
    queryFn: (client) => client.getBlockCoinbase(hashOrHeight),
    enabled: Boolean(hashOrHeight.trim()),
  });
}

export function useTransactionHeader(
  txid: string,
  options?: {
    enabled?: boolean;
    retry?: boolean | number | ((failureCount: number, error: Error) => boolean);
  }
) {
  return useBlockchainQuery<TransactionSummary>({
    queryKey: ['transaction', txid, 'header'],
    queryFn: (client) => client.getTransactionHeader(txid),
    enabled: (options?.enabled ?? true) && Boolean(txid.trim()),
    retry: options?.retry,
    blockRefresh: 'while-unconfirmed',
  });
}

export function useTransaction(txid: string, options?: { enabled?: boolean }) {
  return useBlockchainQuery<TransactionSummary>({
    queryKey: ['transaction', txid],
    queryFn: (client) => client.getTransaction(txid),
    enabled: options?.enabled ?? Boolean(txid.trim()),
    blockRefresh: 'while-unconfirmed',
  });
}

export function useTransactionPrunedInputs(txid: string, options?: { enabled?: boolean }) {
  return useBlockchainQuery<TransactionInput[]>({
    queryKey: ['transaction', txid, 'inputs', 'pruned'],
    queryFn: (client) => client.getPrunedInputs(txid),
    enabled: (options?.enabled ?? true) && Boolean(txid.trim()),
    staleTime: Infinity,
  });
}

export function useTransactionOutputScriptHex(
  txid: string,
  outputIndex: number,
  options?: { enabled?: boolean }
) {
  return useBlockchainQuery<string>({
    queryKey: ['transaction', txid, 'output', outputIndex, 'scriptHex'],
    queryFn: (client) => client.getTransactionOutputScriptHex(txid, outputIndex),
    enabled: (options?.enabled ?? true) && Boolean(txid.trim()),
    staleTime: Infinity,
  });
}

export function useTransactionInputScriptHex(
  txid: string,
  inputIndex: number,
  options?: { enabled?: boolean }
) {
  return useBlockchainQuery<string>({
    queryKey: ['transaction', txid, 'input', inputIndex, 'scriptHex'],
    queryFn: (client) => client.getTransactionInputScriptHex(txid, inputIndex),
    enabled: (options?.enabled ?? true) && Boolean(txid.trim()),
    staleTime: Infinity,
  });
}

export function useAddressUtxos(address: string, turbo: boolean, enabled = true) {
  return useBlockchainQuery<AddressOutputs>({
    queryKey: ['address', address, 'utxos', turbo],
    queryFn: (client) => client.getAddressUtxos(address, turbo),
    enabled: enabled && Boolean(address.trim()),
    blockRefresh: 'always',
  });
}

// Refetched on notification of a change to the address, not by block.
export function useAddressOutputs(address: string, turbo: boolean) {
  return useBlockchainQuery<AddressOutputs>({
    queryKey: ['address', address, 'outputs', turbo],
    queryFn: (client) => client.getAddressOutputs(address, turbo),
    enabled: Boolean(address.trim()),
  });
}

export function useAddressTransactions(address: string, turbo: boolean) {
  return useBlockchainQuery<AddressActivityItem[]>({
    queryKey: ['address', address, 'transactions', turbo],
    queryFn: (client) => client.getAddressTransactions(address, turbo),
    enabled: Boolean(address.trim()),
    blockRefresh: 'always',
  });
}

export function useTransactionOutputSpends(txid: string, outputIndices: number[]) {
  const queryClient = useQueryClient();
  return useBlockchainQuery<TransactionOutputSpend[]>({
    queryKey: ['transaction', txid, 'outputSpends', outputIndices],
    // A reorg resets these, so a confirmed spend is kept until then.
    queryFn: (client, { queryKey }) =>
      client.getTransactionOutputSpends(txid, outputIndices, queryClient.getQueryData(queryKey)),
    enabled: Boolean(txid.trim()) && outputIndices.length > 0,
    blockRefresh: 'always',
  });
}

export function useTransactionSizes(txid: string, enabled = true) {
  return useBlockchainQuery<TransactionSizes>({
    queryKey: ['transaction', txid, 'sizes'],
    queryFn: (client) => client.getTransactionSizes(txid),
    enabled,
    staleTime: Infinity,
    retry: false,
  });
}

export interface RecentTransaction {
  txid: string;
  /** When its notification arrived, in seconds. */
  received: number;
}

const RECENT_TRANSACTIONS_INTERVAL_MS = 2000;

// The latest pooled txs, newest first, from their notifications. Arrivals are
// gathered and shown at intervals, as they can be many each second.
export function useRecentTransactions(limit: number): RecentTransaction[] {
  const client = useBlockchainClient();
  const [recent, setRecent] = useState<RecentTransaction[]>([]);

  useEffect(() => {
    setRecent([]);
    let arrived: RecentTransaction[] = [];
    let unsubscribe: (() => void) | undefined;

    // The stream is carried only while the page is showing.
    const sync = () => {
      if (document.hidden) {
        unsubscribe?.();
        unsubscribe = undefined;
      } else {
        unsubscribe ??= client.subscribeToTransactions?.((txid) => {
          arrived.unshift({ txid, received: Math.floor(Date.now() / 1000) });
          if (arrived.length > limit) arrived.length = limit;
        });
      }
    };

    sync();
    document.addEventListener('visibilitychange', sync);
    const timer = setInterval(() => {
      if (arrived.length === 0) return;
      const batch = arrived;
      arrived = [];
      setRecent((current) => [...batch, ...current].slice(0, limit));
    }, RECENT_TRANSACTIONS_INTERVAL_MS);
    return () => {
      clearInterval(timer);
      document.removeEventListener('visibilitychange', sync);
      unsubscribe?.();
    };
  }, [client, limit]);

  return recent;
}

function useBlockchainEvents(subscribe: (event: BlockchainEvent) => void) {
  const client = useBlockchainClient();
  const subscribeRef = useRef(subscribe);

  useEffect(() => {
    subscribeRef.current = subscribe;
  }, [subscribe]);

  useEffect(() => {
    const unsubscribe = client.subscribeToEvents((event) => {
      subscribeRef.current(event);
    });
    return () => {
      unsubscribe();
    };
  }, [client]);
}

export function useBlockchainEventStatus(): BlockchainEventStatus {
  const client = useBlockchainClient();
  const fallbackStatus = useMemo<BlockchainEventStatus>(
    () => ({
      transport: 'idle',
      websocketAvailable: client.metadata.supportsWebsocket,
      connectionState: client.metadata.connectionState,
    }),
    [client.metadata.supportsWebsocket, client.metadata.connectionState]
  );
  const subscribe = useCallback(
    (onChange: () => void) => {
      return client.subscribeToEventStatus?.(onChange) ?? (() => {});
    },
    [client]
  );
  const getSnapshot = useCallback(() => {
    return client.getEventStatus?.() ?? fallbackStatus;
  }, [client, fallbackStatus]);
  return useSyncExternalStore(subscribe, getSnapshot, getSnapshot);
}

// A query of the template at a height: [scope, 'template', { height }, ...].
function isTemplateQuery(key: readonly unknown[], scope: BlockchainQueryScope, height: number) {
  const [candidate, kind, target] = key;
  if (!isMatchingQueryScope(candidate, scope) || kind !== 'template') return false;
  if (!target || typeof target !== 'object') return false;
  return (target as { height?: unknown }).height === height;
}

export function BlockchainEventCacheUpdater() {
  const client = useBlockchainClient();
  const queryScope = useMemo(() => getBlockchainQueryScope(client), [client]);
  const queryClient = useQueryClient();
  const lastBlockHashByScope = useRef(new Map<string, string>());
  const blockRefreshByScope = useRef(
    new Map<string, { dirty: boolean; running: Promise<void> | null }>()
  );

  const scheduleBlockRefresh = useCallback(
    (scope: BlockchainQueryScope) => {
      const scopeKey = scope.endpoint;
      let refresh = blockRefreshByScope.current.get(scopeKey);
      if (!refresh) {
        refresh = { dirty: false, running: null };
        blockRefreshByScope.current.set(scopeKey, refresh);
      }

      refresh.dirty = true;
      if (refresh.running) return;

      const run = async () => {
        while (refresh.dirty) {
          refresh.dirty = false;
          await invalidateBlockDependentQueries(queryClient, scope);
        }
      };

      refresh.running = run().finally(() => {
        refresh.running = null;
        if (!refresh.dirty) {
          blockRefreshByScope.current.delete(scopeKey);
        }
      });
    },
    [queryClient]
  );

  const handleEvent = useCallback(
    (event: BlockchainEvent) => {
      if (event.type === 'template.new') {
        const { height } = event.payload;
        queryClient.setQueryData([queryScope, 'template', 'latest'], height);
        // Invalidation reuses a pending first read. Abort the superseded
        // hash list so even the first inclusion check reads the new template.
        void queryClient.cancelQueries({
          queryKey: [queryScope, 'template', { height }, 'inclusion'],
          fetchStatus: 'fetching',
        });
        void queryClient.invalidateQueries({
          predicate: (query) => isTemplateQuery(query.queryKey, queryScope, height),
        });
        return;
      }

      const scopeKey = queryScope.endpoint;
      if (lastBlockHashByScope.current.get(scopeKey) === event.payload.hash) return;
      lastBlockHashByScope.current.set(scopeKey, event.payload.hash);
      // Invalidation alone reuses an unfinished first scan. Retire reads
      // from the previous tip before the block refresh requests the balance.
      void queryClient.cancelQueries({
        queryKey: [queryScope, 'address'],
        predicate: (query) => query.queryKey[3] === 'utxos',
        fetchStatus: 'fetching',
      });
      if (event.contiguous) {
        updateLatestBlocksCache(queryClient, queryScope, event.payload);
      } else {
        // Discard what a reorg changes before publishing the new height. A
        // background invalidation would keep displaying the old state on failure.
        void queryClient.resetQueries({
          queryKey: [queryScope, 'transaction'],
          predicate: (query) =>
            query.meta?.blockRefresh === 'while-unconfirmed' || query.queryKey[3] === 'outputSpends',
        });
        reconcileLatestBlocks(queryClient, queryScope, client, event.payload);
      }
      scheduleBlockRefresh(queryScope);
    },
    [client, queryClient, queryScope, scheduleBlockRefresh]
  );
  useBlockchainEvents(handleEvent);

  return null;
}
