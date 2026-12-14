import { useState } from 'react';
import { Spinner } from '@/components/spinner';
import { useQuery } from '@tanstack/react-query';
import { Link } from 'react-router-dom';
import { fetchGraphSpenders, type GraphTransaction } from '@/lib/api/transaction-graph';
import { formatHash, formatNumber, formatSats, formatVirtualSize } from '@/lib/utils/format';
import { transactionOutputPath } from '@/lib/utils/routes';
import { HEADER_ACTION } from '@/lib/utils/styles';
import {
  GRAPH_BATCH_SIZE,
  GRAPH_NODE_LIMIT,
  graphRequestQueue,
  formatGraphFeeRate,
} from '@/lib/utils/transaction-graph';
const REFRESH_MS = 30_000;
export function TransactionInspector({
  tx,
  endpoint,
  ids,
  add,
  select,
  queue,
  refresh,
  live = true,
}: {
  tx: GraphTransaction;
  endpoint: string;
  ids: string[];
  add: (ids: string[]) => void;
  select: (id: string) => void;
  queue: ReturnType<typeof graphRequestQueue>;
  refresh: () => void;
  live?: boolean;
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
        <dd>{formatVirtualSize(tx.virtual)}</dd>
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
                live={live}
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
  live,
}: {
  txid: string;
  index: number;
  value: number;
  endpoint: string;
  ids: string[];
  add: (ids: string[]) => void;
  select: (id: string) => void;
  queue: ReturnType<typeof graphRequestQueue>;
  live: boolean;
}) {
  const [open, setOpen] = useState(false);
  const [page, setPage] = useState(0);
  const query = useQuery({
    queryKey: [endpoint, 'transaction-graph-spenders', txid, index],
    queryFn: ({ signal }) => queue(() => fetchGraphSpenders(endpoint, txid, index, signal), signal),
    enabled: open,
    staleTime: REFRESH_MS,
    refetchInterval: open && live ? REFRESH_MS : false,
    refetchOnWindowFocus: live,
    refetchOnReconnect: live,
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
          {query.isPending && <Spinner label="Looking up spenders…" />}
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
