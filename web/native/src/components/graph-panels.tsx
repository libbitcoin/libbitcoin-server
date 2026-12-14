import { useEffect, useRef, useState } from 'react';
import { Link } from 'react-router-dom';
import type { GraphTransaction } from '@/lib/api/transaction-graph';
import { exploreGraphPackage, type GraphPackage, type PackageProgress } from '@/lib/graph-package';
import { packageSummary } from '@/lib/graph-workspace';
import type { GraphLookup } from '@/lib/hooks/useGraphData';
import { formatGraphFeeRate } from '@/lib/utils/transaction-graph';
import { formatHash, formatNumber, formatRate, formatSats, formatVirtualSize } from '@/lib/utils/format';
import { transactionOutputPath } from '@/lib/utils/routes';

export function GraphConflicts({
  lookups,
  transactions,
  stale,
  selected,
  complete,
  onSelect,
  onLoad,
}: {
  lookups: GraphLookup[];
  transactions: Map<string, GraphTransaction>;
  stale: Set<string>;
  selected: string;
  complete: boolean;
  onSelect: (id: string) => void;
  onLoad: (ids: string[]) => void;
}) {
  const [limit, setLimit] = useState(8);
  const [counts, setCounts] = useState<Record<string, number>>({});
  const groups = lookups
    .map((item) => ({ ...item, ids: [...new Set(item.spenders?.map((point) => point.hash))] }))
    .filter((item) => item.ids.length > 1);
  return (
    <div className="graph-panel-stack">
      <p className="graph-help">
        Compare transactions spending the same output. A higher fee rate alone does not establish
        replacement or confirmation priority.
      </p>
      {!complete && (
        <p className="graph-notice">
          Conflict discovery is incomplete. Missing competitors are not evidence that there is no
          conflict.
        </p>
      )}
      {groups.length === 0 && (
        <p className="graph-empty">
          {complete
            ? 'No competing spends found for the checked inputs and outputs.'
            : 'No competing spends found so far.'}
        </p>
      )}
      {groups.slice(0, limit).map((group) => (
        <section
          className="graph-conflict-card"
          key={`${group.point.hash}:${String(group.point.index)}`}
        >
          <h3>
            {group.kind === 'input' ? 'Input-side conflict' : 'Output-side conflict'} · output{' '}
            {group.point.index}
          </h3>
          <Link
            className="graph-mono"
            title={group.point.hash}
            to={transactionOutputPath(group.point.hash, group.point.index)}
          >
            {formatHash(group.point.hash, 9)}
          </Link>
          <p className="graph-help">
            Spent output:{' '}
            {transactions.get(group.point.hash)?.outputs?.[group.point.index] === undefined
              ? 'unavailable'
              : formatSats(transactions.get(group.point.hash)?.outputs?.[group.point.index])}
          </p>
          <p className="graph-help">
            {group.ids.length} competing transactions
            {group.failed ? ' · retained results may be stale' : ''}
          </p>
          {(!transactions.has(group.point.hash) ||
            group.ids
              .slice(0, counts[`${group.point.hash}:${String(group.point.index)}`] ?? 8)
              .some((id) => !transactions.has(id))) && (
            <button
              className="graph-tool"
              type="button"
              onClick={() => {
                onLoad([
                  group.point.hash,
                  ...group.ids.slice(
                    0,
                    counts[`${group.point.hash}:${String(group.point.index)}`] ?? 8
                  ),
                ]);
              }}
            >
              Load comparison details
            </button>
          )}
          <div
            className="graph-comparison"
            role="list"
            aria-label="Competing spending transactions"
          >
            {group.ids
              .slice(0, counts[`${group.point.hash}:${String(group.point.index)}`] ?? 8)
              .map((id) => {
                const tx = transactions.get(id);
                return (
                  <div key={id} role="listitem">
                    <button
                      type="button"
                      className="graph-compare-row"
                      aria-label={`Select competing transaction ${id}`}
                      aria-pressed={selected === id}
                      onClick={() => {
                        onSelect(id);
                      }}
                    >
                      <strong className="graph-mono">{formatHash(id, 8)}</strong>
                      <span className={`graph-state graph-state-${tx?.status ?? 'unknown'}`}>
                        {tx?.status ?? 'Details not loaded'}
                        {tx?.height === undefined ? '' : ` · Block ${formatNumber(tx.height)}`}
                        {stale.has(id) ? ' · stale' : ''}
                      </span>
                      {tx && (
                        <span>
                          {formatGraphFeeRate(tx)} · {formatSats(tx.fee)} ·{' '}
                          {formatVirtualSize(tx.virtual)}
                        </span>
                      )}
                    </button>
                  </div>
                );
              })}
          </div>
          {group.ids.length > (counts[`${group.point.hash}:${String(group.point.index)}`] ?? 8) && (
            <button
              type="button"
              className="graph-tool"
              onClick={() => {
                const key = `${group.point.hash}:${String(group.point.index)}`;
                setCounts((current) => ({ ...current, [key]: (current[key] ?? 8) + 8 }));
              }}
            >
              Show next competitors
            </button>
          )}
        </section>
      ))}
      {groups.length > limit && (
        <button
          type="button"
          className="graph-tool"
          onClick={() => {
            setLimit(limit + 8);
          }}
        >
          Show next conflict groups
        </button>
      )}
    </div>
  );
}

export function GraphPackagePanel({
  selected,
  transaction,
  spenders,
  onAdd,
  onSelect,
}: {
  selected: string;
  transaction: Parameters<typeof exploreGraphPackage>[0]['transaction'];
  spenders: Parameters<typeof exploreGraphPackage>[0]['spenders'];
  onAdd: (ids: string[]) => void;
  onSelect: (id: string) => void;
}) {
  const [direction, setDirection] = useState<'ancestors' | 'descendants'>('ancestors');
  const [depth, setDepth] = useState(3);
  const [progress, setProgress] = useState<PackageProgress>();
  const [result, setResult] = useState<GraphPackage>();
  const [error, setError] = useState('');
  const [running, setRunning] = useState(false);
  const controller = useRef<AbortController | undefined>(undefined);
  useEffect(
    () => () => {
      controller.current?.abort();
    },
    []
  );
  const start = async () => {
    controller.current?.abort();
    const request = new AbortController();
    controller.current = request;
    setRunning(true);
    setError('');
    setResult(undefined);
    setProgress({ transactions: 0, outputs: 0, depth: 0 });
    try {
      const next = await exploreGraphPackage({
        root: selected,
        direction,
        depth,
        signal: request.signal,
        transaction,
        spenders,
        progress: setProgress,
      });
      if (request.signal.aborted) return;
      setResult(next);
      onAdd(next.transactions.map((tx) => tx.txid));
    } catch {
      if (!request.signal.aborted)
        setError('Dependency exploration failed. Retry when the node is available.');
    } finally {
      if (!request.signal.aborted) setRunning(false);
    }
  };
  const summary = result
    ? packageSummary(result.transactions, result.reasons.length === 0)
    : undefined;
  return (
    <div className="graph-panel-stack">
      <p className="graph-help">
        Explore unconfirmed dependencies across several levels. Confirmed ancestors close the
        dependency chain.
      </p>
      <div className="graph-form-row">
        <label>
          Direction
          <select
            value={direction}
            disabled={running}
            onChange={(event) => {
              setDirection(event.target.value as typeof direction);
            }}
          >
            <option value="ancestors">Ancestors</option>
            <option value="descendants">Descendants</option>
          </select>
        </label>
        <label>
          Depth
          <select
            value={depth}
            disabled={running}
            onChange={(event) => {
              setDepth(Number(event.target.value));
            }}
          >
            {[1, 2, 3, 5, 10].map((value) => (
              <option key={value} value={value}>
                {value} levels
              </option>
            ))}
          </select>
        </label>
      </div>
      <div className="graph-tool-group">
        <button
          type="button"
          className="graph-tool graph-tool-primary"
          disabled={running}
          onClick={() => {
            void start();
          }}
        >
          Explore dependencies
        </button>
        {running && (
          <button
            type="button"
            className="graph-tool"
            onClick={() => {
              controller.current?.abort();
              setRunning(false);
              setError('Exploration cancelled. No complete package result was produced.');
            }}
          >
            Cancel
          </button>
        )}
      </div>
      {progress && (
        <p role="status" className="graph-help">
          {running ? 'Exploring' : 'Checked'} {progress.transactions} transactions ·{' '}
          {progress.outputs} outputs · depth {progress.depth}
        </p>
      )}
      {error && (
        <p role="alert" className="graph-notice">
          {error}
        </p>
      )}
      {result && summary && (
        <>
          <div className="graph-package-summary">
            <strong>{summary.count} unconfirmed transactions</strong>
            {summary.rate === undefined ? (
              <p>Combined package fee rate unavailable</p>
            ) : (
              <>
                <span className="graph-package-rate">{formatRate(summary.rate)}</span>
                <p>
                  {formatSats(summary.fee)} · {formatNumber(summary.virtual)} vB
                </p>
              </>
            )}
          </div>
          {[...new Set([...result.reasons, ...summary.reasons])].map((reason) => (
            <p className="graph-notice" key={reason}>
              {reason}
            </p>
          ))}
          <p className="graph-help">
            Only a complete, compatible unconfirmed dependency set receives a combined fee rate.
            This is not a confirmation estimate.
          </p>
          <div className="graph-package-list">
            {result.transactions.map((tx) => (
              <button
                type="button"
                className="graph-compare-row"
                key={tx.txid}
                onClick={() => {
                  onSelect(tx.txid);
                }}
              >
                <span className="graph-mono">{formatHash(tx.txid, 9)}</span>
                <span>
                  {tx.status} · {formatGraphFeeRate(tx)}
                </span>
              </button>
            ))}
          </div>
        </>
      )}
      <p className="graph-help">
        Exploration stops at 200 transactions or 2,000 output lookups and reports the boundary.
        Output connections do not identify ownership or trace particular input funds.
      </p>
    </div>
  );
}
