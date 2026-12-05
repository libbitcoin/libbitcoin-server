import { useMemo, useState, useSyncExternalStore } from 'react';
import { formatTimestamp } from '@/lib/format';
import { sampleKey } from '@/lib/prometheus';
import type { AdminMetricsState } from '@/lib/admin-metrics';
import type { WorkerMetricsStore } from '@/lib/worker-metrics-store';
import { HEADER_ACTION } from '@/lib/styles';

const valueFormatter = new Intl.NumberFormat(undefined, { maximumFractionDigits: 6 });

function formatValue(value: number): string {
  if (Number.isNaN(value)) return 'NaN';
  if (!Number.isFinite(value)) return value > 0 ? '+Inf' : '-Inf';
  return valueFormatter.format(value);
}

function formatChange(change: number): string {
  return `${change > 0 ? '+' : ''}${formatValue(change)}`;
}

// The node's metrics, as served to Prometheus, by family.
export function Metrics({ metrics }: { metrics: Pick<WorkerMetricsStore, 'subscribeAdminMetrics' | 'getAdminMetrics'> }) {
  const live = useSyncExternalStore(metrics.subscribeAdminMetrics, metrics.getAdminMetrics);
  const [frozen, setFrozen] = useState<AdminMetricsState | null>(null);
  const paused = frozen !== null;
  const poll = frozen ?? live;
  const [search, setSearch] = useState('');
  const families = useMemo(() => {
    if (poll.status !== 'ready') return [];
    const term = search.trim().toLowerCase();
    if (term === '') return poll.families;
    return poll.families.filter(
      (family) => family.name.toLowerCase().includes(term) || family.help.toLowerCase().includes(term)
    );
  }, [poll, search]);

  return (
    <section className="space-y-8">
      <header className="flex flex-wrap items-end justify-between gap-4">
        <div>
          <h1 className="text-accent text-2xl font-semibold">Metrics</h1>
          <p className="text-textMuted text-sm">
            The node&apos;s metrics, as served to Prometheus
            {poll.status === 'ready' ? `, at ${formatTimestamp(poll.time, false)}` : ''}.
          </p>
        </div>
        <button
          type="button"
          onClick={() => {
            setFrozen(paused ? null : live);
          }}
          className={HEADER_ACTION}
        >
          {paused ? 'Resume' : 'Pause'}
        </button>
      </header>

      <label className="block">
        <span className="sr-only">Search metrics</span>
        <input
          type="search"
          value={search}
          onChange={(event) => {
            setSearch(event.target.value);
          }}
          placeholder="Search metrics…"
          className="bg-surface/80 text-textPrimary placeholder:text-textMuted/60 w-full rounded-md border-0 px-3 py-2 text-sm focus:ring-0"
        />
      </label>

      {poll.status !== 'ready' ? (
        <p className="border-accent/30 bg-surface/80 text-textMuted rounded-2xl border p-5 text-sm">
          {poll.status === 'loading'
            ? 'Loading metrics…'
            : poll.status === 'disabled'
              ? 'Metrics are disabled; set enable = true under [metrics] in the node configuration.'
              : `Metrics unavailable: ${poll.message}`}
        </p>
      ) : families.length === 0 ? (
        <p className="border-accent/30 bg-surface/80 text-textMuted rounded-2xl border p-5 text-sm">
          No metrics match.
        </p>
      ) : (
        <div className="grid gap-4 md:grid-cols-2">
          {families.map((family) => (
            <section
              key={family.name}
              className="border-accent/30 bg-surface/80 min-w-0 space-y-2 rounded-2xl border p-4"
            >
              <div className="flex items-baseline justify-between gap-3">
                <h2 className="text-accent min-w-0 truncate font-mono text-sm font-semibold" title={family.name}>
                  {family.name}
                </h2>
                <span className="text-accentSecondary shrink-0 text-xs tracking-wide uppercase">{family.type}</span>
              </div>
              {family.help && <p className="text-textMuted text-xs">{family.help}</p>}
              <table className="w-full table-auto text-sm">
                <tbody>
                  {family.samples.map((sample) => {
                    const key = sampleKey(sample);
                    const before = poll.previous.get(key);
                    const change = before === undefined ? 0 : sample.value - before;
                    const suffix = sample.name === family.name ? '' : sample.name.slice(family.name.length);
                    const labels = Object.entries(sample.labels);
                    return (
                      <tr key={key} className="border-accentSecondary/10 border-t first:border-t-0">
                        <td className="text-textMuted max-w-0 py-1 pr-3 font-mono text-xs break-all">
                          {suffix && <span className="text-textPrimary">{suffix} </span>}
                          {labels.length === 0 && !suffix
                            ? '—'
                            : labels.map(([name, value]) => `${name}=${value}`).join(' ')}
                        </td>
                        <td className="text-textPrimary w-px py-1 text-right whitespace-nowrap tabular-nums">
                          {formatValue(sample.value)}
                          {change !== 0 && Number.isFinite(change) && (
                            <span className={`ml-2 text-xs ${change > 0 ? 'text-emerald-300' : 'text-rose-300'}`}>
                              {formatChange(change)}
                            </span>
                          )}
                        </td>
                      </tr>
                    );
                  })}
                </tbody>
              </table>
            </section>
          ))}
        </div>
      )}
    </section>
  );
}
