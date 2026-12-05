import { parseMetrics, sampleKey, type MetricFamily } from './prometheus';

export const ADMIN_METRICS_POLL_MS = 5_000;
export const ADMIN_METRICS_STALE_MS = 15_000;
const REQUEST_TIMEOUT_MS = 10_000;

export const ADMIN_METRIC_SIGNALS = [
  {
    id: 'metrics:cpu',
    label: 'Process CPU usage',
    payloadKind: 'percent',
    description:
      'Process CPU time per elapsed second. 100% is one fully used logical CPU core; multiple cores can exceed 100%. Requires two samples.',
  },
  {
    id: 'metrics:resident',
    label: 'Process memory (resident)',
    payloadKind: 'bytes',
    description: 'Physical memory resident in the server process, in bytes.',
  },
  {
    id: 'metrics:virtual',
    label: 'Process memory (virtual)',
    payloadKind: 'bytes',
    description: 'Virtual address space of the server process, in bytes.',
  },
  {
    id: 'metrics:memory-total',
    label: 'Host memory total',
    payloadKind: 'bytes',
    description: 'Total physical memory on the server host, in bytes.',
  },
  {
    id: 'metrics:memory-available',
    label: 'Host memory available',
    payloadKind: 'bytes',
    description: 'Memory available on the server host, in bytes.',
  },
  {
    id: 'metrics:memory-free',
    label: 'Host memory free',
    payloadKind: 'bytes',
    description: 'Free memory on the server host, in bytes.',
  },
  {
    id: 'metrics:disk-free',
    label: 'Free disk space',
    payloadKind: 'bytes',
    description: 'Free disk space on the volume containing the node database, in bytes.',
  },
  {
    id: 'metrics:pool-storage',
    label: 'Transaction pool storage size',
    payloadKind: 'bytes',
    description:
      'Transaction pool storage including spends and witness transaction ID indexes, in bytes.',
  },
] as const;

export type AdminMetricId = (typeof ADMIN_METRIC_SIGNALS)[number]['id'];
export type AdminMetricsState =
  | { status: 'loading' }
  | { status: 'disabled'; time: number }
  | { status: 'failed'; time: number; message: string }
  | {
      status: 'ready';
      families: MetricFamily[];
      previous: ReadonlyMap<string, number>;
      time: number;
    };

export const INITIAL_ADMIN_METRICS: AdminMetricsState = { status: 'loading' };

function sample(families: readonly MetricFamily[], name: string, state?: string): number | null {
  const matches = families
    .flatMap((family) => family.samples)
    .filter(
      (entry) =>
        entry.name === name &&
        (state === undefined
          ? Object.keys(entry.labels).length === 0
          : Object.keys(entry.labels).length === 1 && entry.labels.state === state)
    );
  const value = matches.length === 1 ? matches[0].value : undefined;
  return value !== undefined && Number.isFinite(value) && value >= 0 ? value : null;
}

// CPU is a cumulative process counter. Reset its baseline after a restart,
// missing sample, failed poll or stale interval, rather than drawing a spike.
export class AdminMetricsTracker {
  #cpu: { seconds: number; start: number | null; time: number } | null = null;

  record(
    families: readonly MetricFamily[] | null,
    time: number
  ): ReadonlyMap<string, number | null> {
    const points = new Map<string, number | null>(ADMIN_METRIC_SIGNALS.map(({ id }) => [id, null]));
    const previous = this.#cpu;
    this.#cpu = null;
    if (families === null) return points;
    const seconds = sample(families, 'process_cpu_seconds_total');
    const start = sample(families, 'process_start_time_seconds');
    if (seconds !== null) {
      this.#cpu = { seconds, start, time };
      if (
        previous &&
        previous.start === start &&
        seconds >= previous.seconds &&
        time > previous.time &&
        time - previous.time < ADMIN_METRICS_STALE_MS
      ) {
        const percent = ((seconds - previous.seconds) * 100_000) / (time - previous.time);
        if (Number.isFinite(percent)) points.set('metrics:cpu', percent);
      }
    }
    points.set('metrics:resident', sample(families, 'process_resident_memory_bytes'));
    points.set('metrics:virtual', sample(families, 'process_virtual_memory_bytes'));
    points.set('metrics:memory-total', sample(families, 'bs_system_memory_bytes', 'physical'));
    points.set('metrics:memory-available', sample(families, 'bs_system_memory_bytes', 'available'));
    points.set('metrics:memory-free', sample(families, 'bs_system_memory_bytes', 'free'));
    points.set('metrics:disk-free', sample(families, 'bs_store_disk_free_bytes'));
    points.set('metrics:pool-storage', sample(families, 'bs_pool_bytes'));
    return points;
  }
}

// One HTTP poll serves both chart history and the raw Metrics view. Requests
// never overlap, include a body-read deadline, and cannot publish after stop.
export function pollAdminMetrics(
  endpoint: string,
  receive: (state: Exclude<AdminMetricsState, { status: 'loading' }>) => void,
  now: () => number = Date.now
): () => void {
  let stopped = false;
  let timer: ReturnType<typeof setTimeout> | undefined;
  let controller: AbortController | undefined;
  let deadline: ReturnType<typeof setTimeout> | undefined;
  let previous: ReadonlyMap<string, number> = new Map();
  const poll = async () => {
    const request = new AbortController();
    controller = request;
    deadline = setTimeout(() => {
      request.abort();
    }, REQUEST_TIMEOUT_MS);
    try {
      const response = await fetch(`${endpoint.replace(/\/$/u, '')}/v1/metrics?format=text`, {
        signal: request.signal,
        cache: 'no-store',
      });
      if (response.status === 404) {
        if (!stopped) receive({ status: 'disabled', time: now() });
      } else {
        if (!response.ok) throw new Error(`${String(response.status)} ${response.statusText}`);
        const families = parseMetrics(await response.text());
        if (!stopped && !request.signal.aborted) {
          receive({ status: 'ready', families, previous, time: now() });
          previous = new Map(
            families.flatMap((family) =>
              family.samples.map((entry) => [sampleKey(entry), entry.value])
            )
          );
        }
      }
    } catch (error) {
      if (!stopped)
        receive({
          status: 'failed',
          time: now(),
          message: request.signal.aborted
            ? 'Metrics request timed out'
            : error instanceof Error
              ? error.message
              : 'Unreachable',
        });
    } finally {
      clearTimeout(deadline);
      if (!stopped)
        timer = setTimeout(() => {
          void poll();
        }, ADMIN_METRICS_POLL_MS);
    }
  };
  void poll();
  return () => {
    stopped = true;
    clearTimeout(timer);
    clearTimeout(deadline);
    controller?.abort();
  };
}
