import { useEffect, useMemo, useRef, useState } from 'react';
import { formatTimestamp } from '@/lib/format';
import { parseMetrics, sampleKey, type MetricFamily } from '@/lib/prometheus';
import { HEADER_ACTION } from '@/lib/styles';

// Seconds between polls of the metrics.
const POLL = 5;

const valueFormatter = new Intl.NumberFormat(undefined, { maximumFractionDigits: 6 });

function formatValue(value: number): string {
  if (Number.isNaN(value)) return 'NaN';
  if (!Number.isFinite(value)) return value > 0 ? '+Inf' : '-Inf';
  return valueFormatter.format(value);
}

function formatChange(change: number): string {
  return `${change > 0 ? '+' : ''}${formatValue(change)}`;
}

type Poll =
  | { status: 'loading' }
  | { status: 'disabled' }
  | { status: 'failed'; message: string }
  | { status: 'ready'; families: MetricFamily[]; previous: ReadonlyMap<string, number>; time: number };

// The metrics of the admin service, polled while shown and not paused.
function useMetrics(adminUrl: string, paused: boolean): Poll {
  const [poll, setPoll] = useState<Poll>({ status: 'loading' });
  const last = useRef<ReadonlyMap<string, number>>(new Map());

  useEffect(() => {
    if (paused) return;
    let controller: AbortController | undefined;
    const fetchMetrics = async () => {
      controller?.abort();
      controller = new AbortController();
      try {
        const response = await fetch(`${adminUrl}/v1/metrics?format=text`, { signal: controller.signal });
        if (response.status === 404) {
          setPoll({ status: 'disabled' });
          return;
        }
        if (!response.ok) {
          setPoll({ status: 'failed', message: `${String(response.status)} ${response.statusText}` });
          return;
        }
        const families = parseMetrics(await response.text());
        const previous = last.current;
        last.current = new Map(
          families.flatMap((family) => family.samples.map((sample) => [sampleKey(sample), sample.value]))
        );
        setPoll({ status: 'ready', families, previous, time: Date.now() });
      } catch (error) {
        if (error instanceof DOMException && error.name === 'AbortError') return;
        setPoll({ status: 'failed', message: error instanceof Error ? error.message : 'Unreachable' });
      }
    };

    void fetchMetrics();
    const timer = setInterval(() => void fetchMetrics(), POLL * 1000);
    return () => {
      clearInterval(timer);
      controller?.abort();
    };
  }, [adminUrl, paused]);

  return poll;
}

// The node's metrics, as served to Prometheus, by family.
export function Metrics({ adminUrl }: { adminUrl: string }) {
  const [paused, setPaused] = useState(false);
  const [search, setSearch] = useState('');
  const poll = useMetrics(adminUrl, paused);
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
            setPaused(!paused);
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
