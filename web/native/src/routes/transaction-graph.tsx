import { useCallback, useEffect, useMemo, useRef, useState } from 'react';
import { useInfiniteQuery, useQueries, useQuery, useQueryClient } from '@tanstack/react-query';
import { Link, useLocation, useNavigate, useParams } from 'react-router-dom';
import { CopyButton } from '@/components/copy-button';
import { SaveBookmarkButton } from '@/components/save-bookmark';
import { SpinnerIcon } from '@/components/spinner';
import { TransactionGraph } from '@/components/transaction-graph';
import { useBlockchainClient } from '@/lib/api/client';
import {
  fetchGraphSpenders,
  fetchGraphTransaction,
  type GraphPoint,
  type GraphTransaction,
} from '@/lib/api/transaction-graph';
import { usePageTitle } from '@/lib/hooks/usePageTitle';
import { formatHash, formatNumber, formatSats } from '@/lib/utils/format';
import {
  transactionGraphPath,
  transactionInputPath,
  transactionOutputPath,
  transactionPath,
} from '@/lib/utils/routes';
import { HEADER_ACTION } from '@/lib/utils/styles';
import {
  GRAPH_BATCH_SIZE,
  GRAPH_NODE_LIMIT,
  graphEdges,
  graphOutputGroups,
  formatGraphFeeRate,
  graphNodes,
  graphRequestQueue,
  readGraphNodes,
} from '@/lib/utils/transaction-graph';

const REFRESH_MS = 30_000;

export function TransactionGraphPage() {
  const { txid = '' } = useParams();
  const client = useBlockchainClient();
  const root = txid.toLowerCase();
  const endpoint = client.metadata.endpoint ?? globalThis.location.origin;
  usePageTitle(`Transaction graph ${formatHash(root, 6)}`);
  if (!/^[0-9a-f]{64}$/u.test(root))
    return <p role="alert">A valid transaction ID is required to open a graph.</p>;
  return <GraphSession key={`${endpoint}:${root}`} root={root} endpoint={endpoint} />;
}

function GraphSession({ root, endpoint }: { root: string; endpoint: string }) {
  const location = useLocation();
  const navigate = useNavigate();
  const queryClient = useQueryClient();
  const container = useRef<HTMLDivElement>(null);
  const [queue] = useState(() => graphRequestQueue());
  const { ids, truncated } = useMemo(
    () => readGraphNodes(root, location.hash),
    [root, location.hash]
  );
  const [selection, setSelection] = useState(root);
  const selected = ids.includes(selection) ? selection : root;
  const [edgeId, setEdgeId] = useState<string>();
  const [notice, setNotice] = useState('');
  const [autoDiscover, setAutoDiscover] = useState(true);
  const [hidden, setHidden] = useState<string[]>([]);
  const queries = useQueries({
    queries: ids.map((txid) => ({
      queryKey: [endpoint, 'transaction-graph', txid],
      queryFn: ({ signal }: { signal: AbortSignal }) =>
        queue(
          () =>
            fetchGraphTransaction(
              endpoint,
              txid,
              signal,
              queryClient.getQueryData<GraphTransaction>([endpoint, 'transaction-graph', txid])
            ),
          signal
        ),
      staleTime: REFRESH_MS,
      refetchInterval: REFRESH_MS,
      retry: false,
    })),
  });
  const nodes = ids.map((txid, index) => ({
    txid,
    data: queries[index].data,
    error: queries[index].isError,
  }));
  const data = new Map(
    nodes.flatMap((node) => (node.data ? [[node.txid, node.data] as const] : []))
  );
  const { edges, total } = graphEdges(ids, data);
  const selectedEdge = edges.find((edge) => edge.id === edgeId);
  const selectedGroup = selectedEdge
    ? graphOutputGroups(edges).find(
        (group) =>
          group.from === selectedEdge.from &&
          group.output === selectedEdge.output &&
          group.spenders.length > 1
      )
    : undefined;
  const selectedQuery = queries[ids.indexOf(selected)];
  const discovery = useDirectConnections(
    endpoint,
    selected,
    selectedQuery.data,
    autoDiscover,
    queue
  );
  const directIds = useMemo(
    () =>
      [
        ...new Set([
          ...(selectedQuery.data?.coinbase
            ? []
            : (selectedQuery.data?.inputs?.map((point) => point.hash) ?? [])),
          ...(discovery.data?.pages.flatMap((page) =>
            page.flatMap((result) => result.spenders?.map((point) => point.hash) ?? [])
          ) ?? []),
        ]),
      ].filter((id) => id !== selected && !/^0{64}$/u.test(id)),
    [selected, selectedQuery.data, discovery.data]
  );
  const checked = discovery.data?.pages.reduce((sum, page) => sum + page.length, 0) ?? 0;
  const failed =
    discovery.data?.pages.reduce(
      (sum, page) => sum + page.filter((result) => result.failed).length,
      0
    ) ?? 0;
  const omitted = directIds.filter((id) => !ids.includes(id) && !hidden.includes(id)).length;
  const suppressed = directIds.filter((id) => hidden.includes(id)).length;
  const busy = queries.some((query) => query.isFetching) || (autoDiscover && discovery.isFetching);
  const errors = queries.filter((query) => query.isError).length;
  const setIds = useCallback(
    (next: string[]) => {
      void navigate(
        {
          pathname: transactionGraphPath(root).split('#')[0],
          search: location.search,
          hash: transactionGraphPath(root, next).split('#')[1] ?? '',
        },
        { replace: true }
      );
    },
    [navigate, root, location.search]
  );
  useEffect(() => {
    // Network results arrive after the selection event; keep the shareable URL in sync.
    // eslint-disable-next-line react-you-might-not-need-an-effect/no-event-handler
    if (!autoDiscover) return;
    const next = graphNodes(root, [...ids, ...directIds.filter((id) => !hidden.includes(id))]);
    if (next.length > ids.length) setIds(next);
  }, [autoDiscover, directIds, hidden, ids, root, setIds]);
  const add = (candidates: string[]) => {
    setHidden((current) => current.filter((id) => !candidates.includes(id)));
    const next = graphNodes(root, [...ids, ...candidates]);
    if (next.length === ids.length && candidates.some((id) => !ids.includes(id))) {
      setNotice(
        `This graph is limited to ${String(GRAPH_NODE_LIMIT)} transactions. Remove a transaction or start a new graph to explore further.`
      );
    } else {
      setNotice(
        candidates.some((id) => !next.includes(id))
          ? 'Some transactions did not fit. Remove transactions to make room.'
          : ''
      );
      setIds(next);
    }
  };
  const select = (txid: string) => {
    setSelection(txid);
    setEdgeId(undefined);
  };
  const fullScreen = async () => {
    try {
      await (document.fullscreenElement
        ? document.exitFullscreen()
        : container.current?.requestFullscreen());
    } catch {
      setNotice('Fullscreen is unavailable in this browser.');
    }
  };
  return (
    <div
      ref={container}
      className="bg-background fullscreen:p-5 space-y-5 overflow-auto rounded-xl p-1"
    >
      <header className="flex flex-wrap items-start justify-between gap-4">
        <div>
          <p className="text-accentSecondary text-sm tracking-wide uppercase">
            Explore connections
          </p>
          <h1 className="text-accent text-3xl font-semibold">Transaction graph</h1>
          <p className="text-textMuted mt-2 max-w-2xl text-sm">
            Direct parents and known spenders are discovered automatically for the selected
            transaction. Select another card to explore its immediate connections.
          </p>
        </div>
        <div className="flex flex-wrap items-center gap-2">
          <Link className={HEADER_ACTION} to={transactionPath(root)}>
            Transaction details
          </Link>
          <SaveBookmarkButton target={{ kind: 'graph', txid: root, nodes: ids }} />
          {document.fullscreenEnabled && (
            <button
              type="button"
              className={HEADER_ACTION}
              onClick={() => {
                void fullScreen();
              }}
            >
              Fullscreen
            </button>
          )}
        </div>
      </header>
      <div className="flex flex-wrap items-center justify-between gap-3 text-sm">
        <div className="text-textMuted flex flex-wrap gap-x-5 gap-y-2">
          <span>
            {ids.length} / {GRAPH_NODE_LIMIT} transactions
          </span>
          <span>
            {total} connections{total > edges.length ? ` (${String(edges.length)} drawn)` : ''}
          </span>
          <span>{busy ? 'Updating…' : 'Refreshes every 30 seconds'}</span>
        </div>
        <div className="flex gap-2">
          <button
            type="button"
            className={HEADER_ACTION}
            disabled={busy}
            onClick={() => {
              for (const query of queries) void query.refetch();
              if (autoDiscover && selectedQuery.data?.outputs?.length) void discovery.refetch();
            }}
          >
            Refresh
          </button>
          <button
            type="button"
            className={HEADER_ACTION}
            disabled={ids.length === 1 && hidden.length === 0}
            onClick={() => {
              select(root);
              setIds([root]);
              setHidden([]);
              setNotice('');
            }}
          >
            Reset graph
          </button>
        </div>
      </div>
      <div className="border-accent/25 bg-surface space-y-2 rounded-lg border p-3 text-sm">
        <label className="flex cursor-pointer items-center gap-2">
          <input
            type="checkbox"
            className="accent-accent"
            checked={autoDiscover}
            onChange={(event) => {
              setAutoDiscover(event.target.checked);
              if (!event.target.checked)
                void queryClient.cancelQueries({
                  queryKey: [endpoint, 'transaction-graph-discovery', selected],
                });
            }}
          />
          Automatically discover direct connections
        </label>
        <p role="status" className="text-textMuted">
          {autoDiscover ? (
            selectedQuery.data ? (
              <>
                {discovery.isFetching ? (
                  <>
                    <SpinnerIcon className="mr-2 h-3.5 w-3.5" />
                    Discovering direct connections
                  </>
                ) : (
                  'Direct connection discovery'
                )}
                {' · '}
                {formatHash(selected, 6)}
                {' · '}
                {selectedQuery.data.outputs === null
                  ? 'Outputs unavailable'
                  : `${String(checked)} / ${String(selectedQuery.data.outputs.length)} outputs checked`}
                {' · '}
                {directIds.length} direct transactions found.
                {selectedQuery.data.inputs === null &&
                  !selectedQuery.data.coinbase &&
                  ' Parents unavailable.'}
                {(failed > 0 || discovery.isError) &&
                  ` Discovery incomplete: ${failed > 0 ? `${String(failed)} output lookups failed` : 'a lookup failed'}.`}
              </>
            ) : selectedQuery.isError ? (
              'Transaction data unavailable; retry the transaction to discover its connections.'
            ) : (
              <>
                <SpinnerIcon className="mr-2 h-3.5 w-3.5" />
                Waiting for transaction data…
              </>
            )
          ) : (
            'Automatic discovery paused.'
          )}
        </p>
        {autoDiscover && omitted > 0 && ids.length >= GRAPH_NODE_LIMIT && (
          <p className="text-accentSecondary">
            {omitted} more direct transactions found. The graph is limited to {GRAPH_NODE_LIMIT}{' '}
            transactions; remove transactions or choose Start here to explore further.
          </p>
        )}
        {autoDiscover && suppressed > 0 && (
          <p className="text-textMuted">
            {suppressed} removed transactions kept hidden. Reset graph to include them again.
          </p>
        )}
        {autoDiscover &&
          selectedQuery.data &&
          (failed > 0 ||
            discovery.isError ||
            selectedQuery.data.inputs === null ||
            selectedQuery.data.outputs === null) && (
            <button
              type="button"
              className={HEADER_ACTION}
              disabled={busy}
              onClick={() => {
                if (selectedQuery.data.inputs === null || selectedQuery.data.outputs === null)
                  void selectedQuery.refetch();
                if (selectedQuery.data.outputs?.length) void discovery.refetch();
              }}
            >
              Retry discovery
            </button>
          )}
      </div>
      {(notice || truncated || errors > 0) && (
        <p
          role="status"
          className="border-accentSecondary/40 bg-surface text-textMuted rounded-lg border p-3 text-sm"
        >
          {notice ||
            (truncated
              ? 'The saved link contains invalid or excess transactions; only valid transactions within the graph limit were opened.'
              : `${String(errors)} transaction reads failed. Any retained data is marked stale. Select a transaction to retry.`)}
        </p>
      )}
      <div className="grid items-start gap-4 xl:grid-cols-[minmax(0,1fr)_320px]">
        <TransactionGraph
          root={root}
          nodes={nodes}
          edges={edges}
          selected={selected}
          selectedEdge={selectedEdge?.id}
          autoFit={autoDiscover}
          onSelect={select}
          onSelectEdge={(edge) => {
            setSelection(edge.to);
            setEdgeId(edge.id);
          }}
        />
        <aside
          aria-label="Transaction inspector"
          className="border-accent/25 bg-surface min-w-0 space-y-4 rounded-xl border p-4"
        >
          {selectedEdge && (
            <div className="border-accent/40 space-y-2 rounded-lg border p-3 text-sm">
              <p className="text-accent font-semibold">
                {selectedGroup ? 'Competing spends' : 'Spending connection'}
              </p>
              <Link
                className="text-accent block break-all hover:underline"
                to={transactionOutputPath(selectedEdge.from, selectedEdge.output)}
              >
                Output {selectedEdge.output} · {formatHash(selectedEdge.from, 6)}
              </Link>
              <p className="text-textMuted">
                Spent output:{' '}
                {selectedEdge.value === undefined ? 'unavailable' : formatSats(selectedEdge.value)}
              </p>
              {selectedGroup && (
                <>
                  <p className="text-textMuted text-xs">
                    These {selectedGroup.spenders.length} transactions in this graph spend the same
                    output. The amount describes that single output.
                  </p>
                  <ul className="space-y-2" aria-label="Competing spending transactions">
                    {selectedGroup.spenders.map((txid) => {
                      const node = nodes.find((item) => item.txid === txid);
                      const edge = selectedGroup.edges.find((item) => item.to === txid);
                      if (!edge) return null;
                      return (
                        <li key={txid}>
                          <button
                            type="button"
                            className="border-accent/30 hover:bg-accent/10 aria-pressed:bg-accent/10 w-full space-y-1 rounded-lg border p-2 text-left"
                            aria-pressed={selected === txid}
                            aria-label={`Select competing transaction ${txid}`}
                            onClick={() => {
                              setSelection(txid);
                              setEdgeId(edge.id);
                            }}
                          >
                            <span className="text-accent block font-mono text-xs">
                              {formatHash(txid, 8)}
                            </span>
                            <span className="text-textMuted block text-xs">
                              {node?.data?.status ?? 'unavailable'}
                              {node?.error && node.data ? ' · stale' : ''}
                              {node?.data?.height === undefined
                                ? ''
                                : ` · Block ${formatNumber(node.data.height)}`}
                            </span>
                            <span className="text-textMuted block text-xs">
                              Fee rate: {node?.data ? formatGraphFeeRate(node.data) : 'Unavailable'}
                            </span>
                          </button>
                        </li>
                      );
                    })}
                  </ul>
                </>
              )}
              <Link
                className="text-accent block break-all hover:underline"
                to={transactionInputPath(selectedEdge.to, selectedEdge.input)}
              >
                Input {selectedEdge.input} · {formatHash(selectedEdge.to, 6)}
              </Link>
            </div>
          )}
          <div className="flex items-center justify-between gap-2">
            <h2 className="text-accent text-lg font-semibold">Selected transaction</h2>
            <CopyButton value={selected} label="Copy selected transaction ID" />
          </div>
          <Link
            className="text-textPrimary block font-mono text-xs break-all hover:underline"
            to={transactionPath(selected)}
          >
            {selected}
          </Link>
          {selectedQuery.isPending && (
            <p role="status" className="text-textMuted text-sm">
              Loading transaction…
            </p>
          )}
          {selectedQuery.isError && (
            <div role="alert" className="text-accentSecondary space-y-2 text-sm">
              <p>
                {selectedQuery.data
                  ? 'The last update failed; the displayed status may be stale.'
                  : 'Transaction unavailable. The node may not have its data.'}
              </p>
              <button
                type="button"
                className={HEADER_ACTION}
                disabled={selectedQuery.isFetching}
                onClick={() => {
                  void selectedQuery.refetch();
                }}
              >
                Retry transaction
              </button>
            </div>
          )}
          {selectedQuery.data && (
            <TransactionInspector
              key={selected}
              tx={selectedQuery.data}
              endpoint={endpoint}
              ids={ids}
              add={add}
              select={select}
              queue={queue}
              refresh={() => {
                void selectedQuery.refetch();
              }}
            />
          )}
          <div className="border-accent/20 flex flex-wrap gap-2 border-t pt-4">
            <Link className={HEADER_ACTION} to={transactionGraphPath(selected)}>
              Start here
            </Link>
            {selected !== root && (
              <button
                type="button"
                className={HEADER_ACTION}
                onClick={() => {
                  setHidden((current) => [...current, selected]);
                  setIds(ids.filter((id) => id !== selected));
                  select(root);
                }}
              >
                Remove from graph
              </button>
            )}
          </div>
        </aside>
      </div>
      <p className="text-textMuted text-xs">
        Connections describe spent outputs; they do not establish ownership or trace particular
        input funds to destination outputs. Competing spends are grouped by the same transaction ID
        and output index. Only connections in this graph are shown; a missing connection does not
        establish that an output is unspent. Saved graphs reopen these transactions using the node’s
        current data.
      </p>
    </div>
  );
}

/** Scan every output in small batches; only the selected transaction expands automatically. */
function useDirectConnections(
  endpoint: string,
  txid: string,
  tx: GraphTransaction | undefined,
  enabled: boolean,
  queue: ReturnType<typeof graphRequestQueue>
) {
  const queryClient = useQueryClient();
  const count = tx?.outputs?.length ?? 0;
  const query = useInfiniteQuery({
    queryKey: [endpoint, 'transaction-graph-discovery', txid, count],
    initialPageParam: 0,
    queryFn: ({ pageParam, signal }) =>
      Promise.all(
        Array.from({ length: Math.min(GRAPH_BATCH_SIZE, count - pageParam) }, (_, offset) => {
          const index = pageParam + offset;
          const key = [endpoint, 'transaction-graph-spenders', txid, index];
          return queue(async () => {
            try {
              const spenders = await fetchGraphSpenders(endpoint, txid, index, signal);
              signal.throwIfAborted();
              queryClient.setQueryData(key, spenders);
              return { index, spenders, failed: false };
            } catch {
              signal.throwIfAborted();
              return {
                index,
                spenders: queryClient.getQueryData<GraphPoint[]>(key) ?? null,
                failed: true,
              };
            }
          }, signal);
        })
      ),
    getNextPageParam: (lastPage, _pages, start) =>
      start + lastPage.length < count ? start + lastPage.length : undefined,
    enabled: enabled && count > 0,
    staleTime: REFRESH_MS,
    refetchInterval: enabled ? REFRESH_MS : false,
    retry: false,
  });
  const { hasNextPage, isFetching, isError, fetchNextPage } = query;
  const pages = query.data?.pages.length ?? 0;
  useEffect(() => {
    // Continue when each asynchronous batch completes, including immediately cached responses.
    // eslint-disable-next-line react-you-might-not-need-an-effect/no-event-handler
    if (enabled && hasNextPage && !isFetching && !isError) void fetchNextPage();
  }, [enabled, hasNextPage, isFetching, isError, fetchNextPage, pages]);
  return query;
}

function TransactionInspector({
  tx,
  endpoint,
  ids,
  add,
  select,
  queue,
  refresh,
}: {
  tx: GraphTransaction;
  endpoint: string;
  ids: string[];
  add: (ids: string[]) => void;
  select: (id: string) => void;
  queue: ReturnType<typeof graphRequestQueue>;
  refresh: () => void;
}) {
  const [tab, setTab] = useState<'inputs' | 'outputs'>('inputs');
  const [page, setPage] = useState(0);
  const parents = [
    ...new Set(
      tx.inputs?.filter((point) => !/^0{64}$/u.test(point.hash)).map((point) => point.hash)
    ),
  ];
  const remaining = parents.filter((id) => !ids.includes(id));
  const count =
    tab === 'inputs' ? (tx.coinbase ? 0 : (tx.inputs?.length ?? 0)) : (tx.outputs?.length ?? 0);
  const start = page * GRAPH_BATCH_SIZE;
  const full = ids.length >= GRAPH_NODE_LIMIT;
  return (
    <>
      <dl className="grid grid-cols-2 gap-x-4 gap-y-2 text-sm">
        <dt className="text-textMuted">Status</dt>
        <dd className="text-textPrimary">
          {tx.status}
          {tx.height === undefined ? '' : ` · ${formatNumber(tx.height)}`}
        </dd>
        <dt className="text-textMuted">Virtual size</dt>
        <dd>{formatNumber(tx.virtual)} vB</dd>
        <dt className="text-textMuted">Fee</dt>
        <dd>{tx.coinbase ? 'Coinbase' : formatSats(tx.fee)}</dd>
        <dt className="text-textMuted">Fee rate</dt>
        <dd>{formatGraphFeeRate(tx)}</dd>
      </dl>
      {(tx.inputs === null || tx.outputs === null) && (
        <div className="text-accentSecondary space-y-2 text-sm">
          <p>
            {tx.inputs === null ? 'Inputs' : 'Outputs'} unavailable. Connections are incomplete.
          </p>
          <button type="button" className={HEADER_ACTION} onClick={refresh}>
            Retry missing data
          </button>
        </div>
      )}
      {!tx.coinbase && (
        <button
          type="button"
          className={`${HEADER_ACTION} w-full justify-center`}
          disabled={remaining.length === 0 || full}
          onClick={() => {
            add(remaining.slice(0, GRAPH_BATCH_SIZE));
          }}
        >
          {remaining.length > 0
            ? `Add ${String(Math.min(GRAPH_BATCH_SIZE, remaining.length, GRAPH_NODE_LIMIT - ids.length))} parent transactions`
            : 'No more parents to add'}
        </button>
      )}
      <div className="flex gap-2" role="group" aria-label="Connection direction">
        {(['inputs', 'outputs'] as const).map((value) => (
          <button
            key={value}
            type="button"
            aria-pressed={tab === value}
            className={`${HEADER_ACTION} flex-1 justify-center ${tab === value ? 'bg-accent/10' : ''}`}
            onClick={() => {
              setTab(value);
              setPage(0);
            }}
          >
            {value === 'inputs' ? 'Inputs' : 'Outputs'} (
            {value === 'inputs' ? (tx.inputs?.length ?? '?') : (tx.outputs?.length ?? '?')})
          </button>
        ))}
      </div>
      {tx.coinbase && tab === 'inputs' && (
        <p className="text-textMuted text-sm">Coinbase transactions have no parent transaction.</p>
      )}
      <div className="space-y-2">
        {tab === 'inputs' &&
          !tx.coinbase &&
          tx.inputs?.slice(start, start + GRAPH_BATCH_SIZE).map((point, offset) => (
            <div key={start + offset} className="border-accent/20 rounded-lg border p-3 text-xs">
              <p className="text-textMuted">
                Input {start + offset} ← output {point.index}
              </p>
              <p className="my-2 font-mono">{formatHash(point.hash, 7)}</p>
              <button
                type="button"
                className={HEADER_ACTION}
                disabled={full && !ids.includes(point.hash)}
                onClick={() => {
                  if (ids.includes(point.hash)) select(point.hash);
                  else add([point.hash]);
                }}
              >
                {ids.includes(point.hash) ? 'Select parent' : 'Add parent'}
              </button>
            </div>
          ))}
        {tab === 'outputs' &&
          tx.outputs
            ?.slice(start, start + GRAPH_BATCH_SIZE)
            .map((value, offset) => (
              <GraphOutput
                key={start + offset}
                txid={tx.txid}
                index={start + offset}
                value={value}
                endpoint={endpoint}
                ids={ids}
                add={add}
                select={select}
                queue={queue}
              />
            ))}
      </div>
      {count > GRAPH_BATCH_SIZE && (
        <div className="flex items-center justify-between gap-2 text-xs">
          <button
            type="button"
            className={HEADER_ACTION}
            disabled={page === 0}
            onClick={() => {
              setPage(page - 1);
            }}
          >
            Previous
          </button>
          <span>
            {start + 1}–{Math.min(start + GRAPH_BATCH_SIZE, count)} of {count}
          </span>
          <button
            type="button"
            className={HEADER_ACTION}
            disabled={start + GRAPH_BATCH_SIZE >= count}
            onClick={() => {
              setPage(page + 1);
            }}
          >
            Next
          </button>
        </div>
      )}
    </>
  );
}

function GraphOutput({
  txid,
  index,
  value,
  endpoint,
  ids,
  add,
  select,
  queue,
}: {
  txid: string;
  index: number;
  value: number;
  endpoint: string;
  ids: string[];
  add: (ids: string[]) => void;
  select: (id: string) => void;
  queue: ReturnType<typeof graphRequestQueue>;
}) {
  const [open, setOpen] = useState(false);
  const [page, setPage] = useState(0);
  const query = useQuery({
    queryKey: [endpoint, 'transaction-graph-spenders', txid, index],
    queryFn: ({ signal }) => queue(() => fetchGraphSpenders(endpoint, txid, index, signal), signal),
    enabled: open,
    staleTime: REFRESH_MS,
    refetchInterval: open ? REFRESH_MS : false,
    retry: false,
  });
  const spenders = query.data ?? [];
  const uniqueSpenders = [...new Set(spenders.map((point) => point.hash))];
  const remaining = uniqueSpenders.filter((id) => !ids.includes(id));
  return (
    <div className="border-accent/20 space-y-2 rounded-lg border p-3 text-xs">
      <div className="flex flex-wrap justify-between gap-2">
        <Link className="text-accent hover:underline" to={transactionOutputPath(txid, index)}>
          Output {index}
        </Link>
        <span>{formatSats(value)}</span>
      </div>
      <button
        type="button"
        className={HEADER_ACTION}
        aria-expanded={open}
        onClick={() => {
          setOpen(!open);
        }}
      >
        {open ? 'Hide spenders' : 'Find spenders'}
      </button>
      {open && (
        <>
          {query.isPending && <p role="status">Looking up spenders…</p>}
          {query.isError && (
            <div role="alert">
              <p>Spenders could not be checked{query.data ? '; the list may be stale' : ''}.</p>
              <button
                type="button"
                className={HEADER_ACTION}
                disabled={query.isFetching}
                onClick={() => {
                  void query.refetch();
                }}
              >
                Retry spenders
              </button>
            </div>
          )}
          {query.isSuccess && spenders.length === 0 && (
            <p className="text-textMuted">No known spenders.</p>
          )}
          {uniqueSpenders.length > 1 && (
            <div className="text-accentSecondary space-y-1">
              <p className="font-semibold">Competing spends · {uniqueSpenders.length}</p>
              <p className="text-textMuted">These transactions spend the same output.</p>
            </div>
          )}
          {remaining.length > 1 && (
            <button
              type="button"
              className={HEADER_ACTION}
              disabled={ids.length >= GRAPH_NODE_LIMIT}
              onClick={() => {
                add(remaining.slice(0, GRAPH_BATCH_SIZE));
              }}
            >
              Add next {Math.min(remaining.length, GRAPH_BATCH_SIZE)} spenders
            </button>
          )}
          {spenders.slice(page * GRAPH_BATCH_SIZE, (page + 1) * GRAPH_BATCH_SIZE).map((point) => (
            <div
              key={`${point.hash}:${String(point.index)}`}
              className="border-accent/30 space-y-1 border-l-2 pl-2"
            >
              <p className="font-mono">{formatHash(point.hash, 6)}</p>
              <p className="text-textMuted">Input {point.index}</p>
              <button
                type="button"
                className={HEADER_ACTION}
                disabled={ids.length >= GRAPH_NODE_LIMIT && !ids.includes(point.hash)}
                onClick={() => {
                  if (ids.includes(point.hash)) select(point.hash);
                  else add([point.hash]);
                }}
              >
                {ids.includes(point.hash) ? 'Select spender' : 'Add spender'}
              </button>
            </div>
          ))}
          {spenders.length > GRAPH_BATCH_SIZE && (
            <div className="flex justify-between gap-2">
              <button
                type="button"
                className={HEADER_ACTION}
                disabled={page === 0}
                onClick={() => {
                  setPage(page - 1);
                }}
              >
                Previous spenders
              </button>
              <button
                type="button"
                className={HEADER_ACTION}
                disabled={(page + 1) * GRAPH_BATCH_SIZE >= spenders.length}
                onClick={() => {
                  setPage(page + 1);
                }}
              >
                Next spenders
              </button>
            </div>
          )}
        </>
      )}
    </div>
  );
}
