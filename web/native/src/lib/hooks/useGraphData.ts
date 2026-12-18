import { useEffect, useMemo, useState } from 'react';
import { useInfiniteQuery, useQueries, useQueryClient } from '@tanstack/react-query';
import {
  fetchGraphSpenders,
  fetchGraphTransaction,
  type GraphPoint,
  type GraphTransaction,
} from '../api/transaction-graph';
import { failureReason } from '../api/errors';
import { graphRequestQueue, GRAPH_BATCH_SIZE } from '../utils/transaction-graph';
import type { GraphWorkspace } from '../graph-workspace';

export const GRAPH_REFRESH_MS = 30_000;
export interface GraphLookup {
  point: GraphPoint;
  kind: 'input' | 'output';
  spenders: GraphPoint[] | null;
  failed: boolean;
}

function summarizeLookups(pages: GraphLookup[][] | undefined, selected: string) {
  const lookups = pages?.flat() ?? [];
  const spenders = new Set<string>();
  const competitors = new Set<string>();
  let outputsChecked = 0;
  let failed = 0;
  let conflictCount = 0;
  for (const item of lookups) {
    if (item.kind === 'output') outputsChecked++;
    if (item.failed) failed++;
    const points = item.spenders;
    if (!points?.length) continue;
    if (points.some((point) => point.hash !== points[0].hash)) conflictCount++;
    const ids = item.kind === 'output' ? spenders : competitors;
    for (const point of points) ids.add(point.hash);
  }
  competitors.delete(selected);
  return {
    lookups,
    outputsChecked,
    failed,
    conflictCount,
    spenders: [...spenders],
    competitors: [...competitors],
  };
}

export function useGraphData(endpoint: string, workspace: GraphWorkspace) {
  const queryClient = useQueryClient();
  const [queue] = useState(() => graphRequestQueue());
  const transactionKey = (id: string) => [endpoint, 'transaction-graph', id] as const;
  const read = (id: string, signal: AbortSignal) =>
    fetchGraphTransaction(
      endpoint,
      id,
      signal,
      queryClient.getQueryData<GraphTransaction>(transactionKey(id))
    );
  const queries = useQueries({
    queries: workspace.ids.map((txid) => ({
      queryKey: transactionKey(txid),
      queryFn: ({ signal }: { signal: AbortSignal }) => queue(() => read(txid, signal), signal),
      staleTime: GRAPH_REFRESH_MS,
      // A confirmed tx changes only with the chain, which is refreshed by event.
      refetchInterval: (query: { state: { data?: GraphTransaction } }) =>
        workspace.view.live && query.state.data?.status !== 'confirmed' ? GRAPH_REFRESH_MS : false,
      refetchOnWindowFocus: workspace.view.live,
      refetchOnReconnect: workspace.view.live,
      retry: false,
    })),
  });
  const nodes = workspace.ids.map((txid, index) => ({
    txid,
    data: queries[index].data,
    error: queries[index].isError,
    failure: queries[index].isError ? failureReason(queries[index].error) : undefined,
  }));
  const data = new Map(
    nodes.flatMap((node) => (node.data ? [[node.txid, node.data] as const] : []))
  );
  const selectedQuery = queries[workspace.ids.indexOf(workspace.view.selected)];
  const selected = selectedQuery.data;
  const { points, parents } = useMemo(() => {
    const inputs = new Map<string, GraphPoint>();
    const ids = new Set<string>();
    if (!selected?.coinbase) {
      for (const point of selected?.inputs ?? []) {
        if (/^0{64}$/u.test(point.hash)) continue;
        inputs.set(`${point.hash}:${String(point.index)}`, point);
        ids.add(point.hash);
      }
    }
    const points = [
      ...Array.from(inputs.values(), (point) => ({ point, kind: 'input' as const })),
      ...(selected?.outputs ?? []).map((_, index) => ({
        point: { hash: workspace.view.selected, index },
        kind: 'output' as const,
      })),
    ];
    return { points, parents: [...ids] };
  }, [selected, workspace.view.selected]);
  // Finish the initial scan before periodic refreshes recheck earlier pages.
  const canRefreshDiscovery = (pages?: GraphLookup[][]) =>
    workspace.view.autoDiscover &&
    workspace.view.live &&
    points.length > 0 &&
    pages?.reduce((count, page) => count + page.length, 0) === points.length;
  const discovery = useInfiniteQuery({
    queryKey: [endpoint, 'transaction-graph-discovery', workspace.view.selected, points.length],
    initialPageParam: 0,
    queryFn: ({ pageParam, signal }) =>
      Promise.all(
        points.slice(pageParam, pageParam + GRAPH_BATCH_SIZE).map(async (item) => {
          const key = [endpoint, 'transaction-graph-spenders', item.point.hash, item.point.index];
          return queue(async (): Promise<GraphLookup> => {
            try {
              const spenders = await fetchGraphSpenders(
                endpoint,
                item.point.hash,
                item.point.index,
                signal
              );
              signal.throwIfAborted();
              queryClient.setQueryData(key, spenders);
              return { ...item, spenders, failed: false };
            } catch {
              signal.throwIfAborted();
              return {
                ...item,
                spenders: queryClient.getQueryData<GraphPoint[]>(key) ?? null,
                failed: true,
              };
            }
          }, signal);
        })
      ),
    getNextPageParam: (last, _pages, start) =>
      start + last.length < points.length ? start + last.length : undefined,
    enabled: workspace.view.autoDiscover && points.length > 0,
    staleTime: GRAPH_REFRESH_MS,
    refetchInterval: (query) =>
      canRefreshDiscovery(query.state.data?.pages) ? GRAPH_REFRESH_MS : false,
    refetchOnWindowFocus: (query) => canRefreshDiscovery(query.state.data?.pages),
    refetchOnReconnect: (query) => canRefreshDiscovery(query.state.data?.pages),
    retry: false,
  });
  const { hasNextPage, isFetching, isError, fetchNextPage } = discovery;
  const pages = discovery.data?.pages.length ?? 0;
  useEffect(() => {
    if (workspace.view.autoDiscover && hasNextPage && !isFetching && !isError) void fetchNextPage();
  }, [workspace.view.autoDiscover, hasNextPage, isFetching, isError, fetchNextPage, pages]);
  const connections = useMemo(
    () => summarizeLookups(discovery.data?.pages, workspace.view.selected),
    [discovery.data?.pages, workspace.view.selected]
  );
  // All txs, or only those not confirmed where the chain only advanced.
  const refresh = (options?: { confirmed?: boolean }) => {
    void queryClient.invalidateQueries(
      {
        queryKey: [endpoint, 'transaction-graph'],
        predicate: (query) =>
          options?.confirmed !== false ||
          (query.state.data as GraphTransaction | undefined)?.status !== 'confirmed',
      },
      { cancelRefetch: false }
    );
    void queryClient.invalidateQueries(
      { queryKey: [endpoint, 'transaction-graph-spenders'] },
      { cancelRefetch: false }
    );
    void queryClient.invalidateQueries(
      {
        queryKey: [endpoint, 'transaction-graph-discovery', workspace.view.selected],
        refetchType: discovery.hasNextPage || discovery.isFetchingNextPage ? 'none' : 'active',
      },
      { cancelRefetch: false }
    );
  };
  const load = (id: string, signal: AbortSignal) =>
    queue(async () => {
      const value = await read(id, signal);
      queryClient.setQueryData(transactionKey(id), value);
      return value;
    }, signal);
  return {
    nodes,
    queries,
    data,
    selected,
    selectedQuery,
    discovery,
    points,
    parents,
    ...connections,
    queue,
    refresh,
    load,
  };
}
