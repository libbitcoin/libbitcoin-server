import { errorText } from './error-text';
import { z } from 'zod';
import { parseMetrics, sampleKey, type MetricFamily } from './metric-families';
import { SocketQueryError, socketQuery } from './socket-query';

export const ADMIN_METRICS_RETRY_MS = 10_000;

/** The notice shown where metrics are disabled by the server. */
export const METRICS_DISABLED = 'Metrics are disabled; set enable = true under [metrics] in the node configuration.';
const REQUEST_TIMEOUT_MS = 10_000;

const hostSchema = z.object({
  admin: z.object({
    accounts: z.record(z.string(), z.string()),
    cores: z.number().int().positive(),
    memory: z.number().int().nonnegative(),
    disk: z.number().int().nonnegative().nullable(),
  }),
});

/** The host of the server, from the admin section of its configuration. */
export type AdminHost = z.infer<typeof hostSchema>['admin'];

/** The unit kind of a polled metric signal. */
export type AdminMetricKind =
  | 'percent'
  | 'count'
  | 'bytes'
  | 'duration'
  | 'seconds'
  | 'bytes-per-second';

/** The host total a metric signal is a percent of. */
export type AdminMetricBase = 'cores' | 'memory' | 'disk';

export interface AdminMetricSignal {
  id: string;
  label: string;
  payloadKind: AdminMetricKind;
  category: string;
  description: string;
  metric: string;
  labels?: Readonly<Record<string, string>>;
  sum?: boolean;
  rate?: 'second' | 'poll';
  scale?: number;
  base?: AdminMetricBase;
  // The signal of the configured limit of this one.
  limit?: string;
}

function resource(
  id: string,
  label: string,
  metric: string,
  base: AdminMetricBase,
  description: string,
  labels?: Readonly<Record<string, string>>
): AdminMetricSignal {
  return {
    id,
    label,
    payloadKind: 'percent',
    category: 'node resources',
    description,
    metric,
    labels,
    base,
  };
}

function peerGauge(
  id: string,
  label: string,
  payloadKind: AdminMetricKind,
  metric: string,
  description: string,
  labels?: Readonly<Record<string, string>>,
  scale?: number
): AdminMetricSignal {
  return { id, label, payloadKind, category: 'peers', description, metric, labels, scale };
}

function peerChange(
  id: string,
  label: string,
  metric: string,
  description: string,
  labels?: Readonly<Record<string, string>>
): AdminMetricSignal {
  return {
    id,
    label,
    payloadKind: 'count',
    category: 'peers',
    description,
    metric,
    labels,
    sum: labels === undefined,
    rate: 'poll',
  };
}

const DIRECTIONS = ['inbound', 'outbound', 'manual'] as const;

const CLOSE_REASONS = [
  ['peer_disconnect', 'peer disconnect'],
  ['service_stopped', 'service stopped'],
  ['timeout', 'timeout'],
  ['protocol_violation', 'protocol violation'],
  ['version', 'version'],
  ['connect', 'connect'],
  ['other_network', 'other network'],
  ['slow', 'slow'],
  ['stalled', 'stalled'],
  ['exhausted', 'exhausted'],
  ['other_node', 'other node'],
  ['consensus', 'consensus'],
  ['store', 'store'],
  ['other', 'other'],
] as const;

const NETWORKS = ['ipv4', 'ipv6', 'onion', 'i2p', 'cjdns'] as const;

const SERVICES = [
  ['admin', 'Admin'],
  ['native', 'Native'],
  ['bitcoind', 'bitcoind'],
  ['btcd', 'btcd'],
  ['electrum', 'Electrum'],
  ['sparrow', 'Sparrow'],
  ['esplora', 'Esplora'],
  ['stratum_v1', 'Stratum v1'],
  ['stratum_v2', 'Stratum v2'],
  ['stratum_sl', 'Stratum SL'],
  ['zmq', 'ZMQ'],
] as const;

function capitalized(text: string): string {
  return text.charAt(0).toUpperCase() + text.slice(1);
}

export const ADMIN_METRIC_SIGNALS: readonly AdminMetricSignal[] = [
  {
    ...resource(
      'metrics:cpu',
      'Process CPU usage',
      'process_cpu_seconds_total',
      'cores',
      'Process CPU time as a percent of host cores.'
    ),
    rate: 'second',
  },
  resource(
    'metrics:resident',
    'Process memory (resident)',
    'process_resident_memory_bytes',
    'memory',
    'Process resident memory as a percent of host memory.'
  ),
  resource(
    'metrics:virtual',
    'Process memory (virtual)',
    'process_virtual_memory_bytes',
    'memory',
    'Process virtual memory as a percent of host memory.'
  ),
  resource(
    'metrics:memory-total',
    'Host memory total',
    'bs_system_memory_bytes',
    'memory',
    'Total host physical memory.',
    { state: 'physical' }
  ),
  resource(
    'metrics:memory-available',
    'Host memory available',
    'bs_system_memory_bytes',
    'memory',
    'Available host memory as a percent of total.',
    { state: 'available' }
  ),
  resource(
    'metrics:memory-free',
    'Host memory free',
    'bs_system_memory_bytes',
    'memory',
    'Free host memory as a percent of total.',
    { state: 'free' }
  ),
  resource(
    'metrics:disk-free',
    'Free disk space',
    'bs_store_disk_free_bytes',
    'disk',
    'Free space on the database volume.'
  ),
  {
    id: 'metrics:disk-read',
    label: 'Disk read rate',
    payloadKind: 'bytes-per-second',
    category: 'node resources',
    description: 'Bytes read from the database volume per second.',
    metric: 'bs_store_disk_read_bytes_total',
    rate: 'second',
  },
  {
    id: 'metrics:disk-written',
    label: 'Disk write rate',
    payloadKind: 'bytes-per-second',
    category: 'node resources',
    description: 'Bytes written to the database volume per second.',
    metric: 'bs_store_disk_written_bytes_total',
    rate: 'second',
  },
  {
    id: 'metrics:pool-storage',
    label: 'Pool byte size',
    payloadKind: 'bytes',
    category: 'pool',
    description: 'Size of the pool tables and their indexes in the store.',
    metric: 'bs_pool_bytes',
  },
  {
    id: 'metrics:store-head',
    label: 'Store head size',
    payloadKind: 'bytes',
    category: 'node resources',
    description: 'Size of the store head files.',
    metric: 'bs_store_bytes',
    labels: { part: 'head' },
  },
  {
    id: 'metrics:store-body',
    label: 'Store body size',
    payloadKind: 'bytes',
    category: 'node resources',
    description: 'Size of the store body files.',
    metric: 'bs_store_bytes',
    labels: { part: 'body' },
  },
  {
    id: 'metrics:open-files',
    label: 'Open file descriptors',
    payloadKind: 'count',
    category: 'node resources',
    description: 'File descriptors held open by the process.',
    metric: 'process_open_fds',
  },
  ...DIRECTIONS.map((direction) =>
    peerGauge(
      `metrics:peers-${direction}`,
      `${capitalized(direction)} peers`,
      'count',
      'bs_peers',
      `Connected ${direction} peers.`,
      { direction }
    )
  ),
  peerGauge(
    'metrics:peers-encrypted',
    'Encrypted peers',
    'count',
    'bs_peers_encrypted',
    'Connected peers with encrypted transport.'
  ),
  peerGauge(
    'metrics:peers-inbound-limit',
    'Inbound peer limit',
    'count',
    'bs_peers_inbound_limit',
    'Configured maximum inbound peers.'
  ),
  ...(['minimum', 'average', 'maximum'] as const).map((stat) =>
    peerGauge(
      `metrics:ping-${stat}`,
      `Peer ping (${stat})`,
      'duration',
      'bs_peer_ping_seconds',
      `The ${stat} ping time across connected peers.`,
      { stat },
      1_000
    )
  ),
  peerGauge(
    'metrics:peer-age-oldest',
    'Oldest peer age',
    'seconds',
    'bs_peer_age_seconds',
    'Time connected of the longest connected peer.',
    { stat: 'oldest' }
  ),
  peerGauge(
    'metrics:peer-age-newest',
    'Newest peer age',
    'seconds',
    'bs_peer_age_seconds',
    'Time connected of the most recently connected peer.',
    { stat: 'newest' }
  ),
  {
    id: 'metrics:bytes-received',
    label: 'Bytes received rate',
    payloadKind: 'bytes-per-second',
    category: 'peers',
    description: 'Bytes received from peers per second.',
    metric: 'bs_bytes_received_total',
    rate: 'second',
  },
  {
    id: 'metrics:bytes-sent',
    label: 'Bytes sent rate',
    payloadKind: 'bytes-per-second',
    category: 'peers',
    description: 'Bytes sent to peers per second.',
    metric: 'bs_bytes_sent_total',
    rate: 'second',
  },
  peerChange(
    'metrics:peers-opened',
    'Peers opened',
    'bs_channel_opened_total',
    'Peer channels opened since the previous poll, all directions.'
  ),
  ...DIRECTIONS.map((direction) =>
    peerChange(
      `metrics:peers-opened-${direction}`,
      `${capitalized(direction)} peers opened`,
      'bs_channel_opened_total',
      `${capitalized(direction)} peer channels opened since the previous poll.`,
      { direction }
    )
  ),
  peerChange(
    'metrics:peers-closed',
    'Peers closed',
    'bs_channel_closed_total',
    'Peer channels closed since the previous poll, all reasons.'
  ),
  ...CLOSE_REASONS.map(([reason, name]) =>
    peerChange(
      `metrics:peers-closed-${reason}`,
      `Peers closed (${name})`,
      'bs_channel_closed_total',
      `Peer channels closed since the previous poll for ${name}.`,
      { reason }
    )
  ),
  ...NETWORKS.map((network) =>
    peerGauge(
      `metrics:addresses-${network}`,
      `Address pool (${network})`,
      'count',
      'bs_addresses',
      `Pooled peer addresses of the ${network} network.`,
      { network }
    )
  ),
  {
    id: 'metrics:connections',
    label: 'Service connections',
    payloadKind: 'count',
    category: 'services',
    description: 'Client connections across all services.',
    metric: 'bs_connections',
    sum: true,
  },
  ...SERVICES.map(([service, name]): AdminMetricSignal => ({
    id: `metrics:connections-${service}`,
    label: `${name} connections`,
    payloadKind: 'count',
    category: 'services',
    description: `Client connections to the ${name} service.`,
    metric: 'bs_connections',
    labels: { service },
    limit: `metrics:connections-limit-${service}`,
  })),
  ...SERVICES.map(([service, name]): AdminMetricSignal => ({
    id: `metrics:connections-limit-${service}`,
    label: `${name} connection limit`,
    payloadKind: 'count',
    category: 'services',
    description: `Configured maximum connections to the ${name} service.`,
    metric: 'bs_connections_limit',
    labels: { service },
  })),
];

/** The signal of the configured limit of a signal, if it has one. */
export function adminMetricLimit(id: string): string | undefined {
  return ADMIN_METRIC_SIGNALS.find((signal) => signal.id === id)?.limit;
}

export function adminMetricBase(id: string): AdminMetricBase | undefined {
  return ADMIN_METRIC_SIGNALS.find((signal) => signal.id === id)?.base;
}

// The percent of a host total, null where either is unknown.
function share(value: number | null, total: number | null | undefined): number | null {
  return value === null || !total ? null : (value * 100) / total;
}

export type AdminMetricId = string;
export type AdminMetricsState =
  | { status: 'loading' }
  | { status: 'disabled'; time: number }
  | { status: 'failed'; time: number; message: string }
  | {
      status: 'ready';
      families: MetricFamily[];
      previous: ReadonlyMap<string, number>;
      host: AdminHost | null;
      time: number;
    };

export const INITIAL_ADMIN_METRICS: AdminMetricsState = { status: 'loading' };

type MetricSelector = Pick<AdminMetricSignal, 'metric' | 'labels' | 'sum'>;

function labelsMatch(
  labels: Readonly<Record<string, string>>,
  expected: Readonly<Record<string, string>>
): boolean {
  const keys = Object.keys(labels);
  return (
    keys.length === Object.keys(expected).length &&
    keys.every((key) => labels[key] === expected[key])
  );
}

// One sample, or the sum of every sample of the metric. Null where absent,
// ambiguous, negative or not finite.
function read(families: readonly MetricFamily[], selector: MetricSelector): number | null {
  const samples = families
    .flatMap((family) => family.samples)
    .filter(
      (entry) =>
        entry.name === selector.metric &&
        (selector.sum === true || labelsMatch(entry.labels, selector.labels ?? {}))
    );
  if (samples.length === 0 || (selector.sum !== true && samples.length !== 1)) return null;
  if (samples.some((entry) => !Number.isFinite(entry.value) || entry.value < 0)) return null;
  return samples.reduce((total, entry) => total + entry.value, 0);
}

const PROCESS_START: MetricSelector = { metric: 'process_start_time_seconds' };

// Counters are cumulative. Reset their baseline after a restart, failed read
// or disconnect, rather than drawing a spike.
export class AdminMetricsTracker {
  #previous: { counters: ReadonlyMap<string, number>; start: number | null; time: number } | null =
    null;

  record(
    families: readonly MetricFamily[] | null,
    time: number,
    host: AdminHost | null = null
  ): ReadonlyMap<string, number | null> {
    const points = new Map<string, number | null>(ADMIN_METRIC_SIGNALS.map(({ id }) => [id, null]));
    const previous = this.#previous;
    this.#previous = null;
    if (families === null) return points;
    const start = read(families, PROCESS_START);
    const elapsed =
      previous !== null &&
      previous.start === start &&
      time > previous.time
        ? time - previous.time
        : null;
    const counters = new Map<string, number>();
    for (const signal of ADMIN_METRIC_SIGNALS) {
      let value = read(families, signal);
      if (signal.rate !== undefined && value !== null) {
        counters.set(signal.id, value);
        const before = elapsed === null ? undefined : previous?.counters.get(signal.id);
        value =
          elapsed === null || before === undefined || value < before
            ? null
            : signal.rate === 'poll'
              ? value - before
              : ((value - before) * 1_000) / elapsed;
      }
      if (value !== null && signal.scale !== undefined) value *= signal.scale;
      points.set(signal.id, signal.base === undefined ? value : share(value, host?.[signal.base]));
    }
    this.#previous = { counters, start, time };
    return points;
  }
}

// The metrics are read until available, then pushed as each snapshot is taken.
// Reads never overlap, include a body-read deadline, and cannot publish after
// stop.
export function watchAdminMetrics(
  endpoint: string,
  receive: (state: Exclude<AdminMetricsState, { status: 'loading' }>) => void,
  subscribe: (listener: (families: MetricFamily[], snapshot: boolean) => void) => () => void,
  now: () => number = Date.now
): () => void {
  let stopped = false;
  let timer: ReturnType<typeof setTimeout> | undefined;
  let controller: AbortController | undefined;
  let deadline: ReturnType<typeof setTimeout> | undefined;
  let leave: (() => void) | undefined;
  let previous: ReadonlyMap<string, number> = new Map();
  let host: AdminHost | null = null;
  const ready = (families: MetricFamily[]) => {
    if (stopped) return;
    receive({ status: 'ready', families, previous, host, time: now() });
    previous = new Map(
      families.flatMap((family) => family.samples.map((entry) => [sampleKey(entry), entry.value]))
    );
  };
  const read = async () => {
    const request = new AbortController();
    controller = request;
    deadline = setTimeout(() => {
      request.abort();
    }, REQUEST_TIMEOUT_MS);
    try {
      host ??= await fetchHost(endpoint, request.signal);
      const text = await socketQuery(endpoint, '/v1/metrics?format=json', request.signal).catch((error: unknown) => {
        if (error instanceof SocketQueryError && error.status === 404) return null;
        throw error;
      });
      if (text === null) {
        if (!stopped) receive({ status: 'disabled', time: now() });
      } else if (!stopped && !request.signal.aborted) {
        // The subscription may repeat the initial read. Only suppress that
        // first identical reply, since unchanged pushes still measure a rate.
        let initial: MetricFamily[] | undefined = parseMetrics(text);
        ready(initial);
        leave = subscribe((families, snapshot) => {
          const duplicate = snapshot && initial && JSON.stringify(initial) === JSON.stringify(families);
          initial = undefined;
          if (!duplicate) ready(families);
        });
      }
    } catch (error) {
      if (!stopped)
        receive({
          status: 'failed',
          time: now(),
          message: request.signal.aborted
            ? 'Metrics request timed out'
            : errorText(error),
        });
    } finally {
      clearTimeout(deadline);
      if (!stopped && !leave)
        timer = setTimeout(() => {
          void read();
        }, ADMIN_METRICS_RETRY_MS);
    }
  };
  void read();
  return () => {
    stopped = true;
    clearTimeout(timer);
    clearTimeout(deadline);
    controller?.abort();
    leave?.();
  };
}

// The host, from the admin section of the configuration.
async function fetchHost(endpoint: string, signal: AbortSignal): Promise<AdminHost | null> {
  let text: string;
  try {
    text = await socketQuery(endpoint, '/v1/configuration?format=json', signal);
  } catch (error) {
    if (error instanceof SocketQueryError) return null;
    throw error;
  }
  const parsed = hostSchema.safeParse(JSON.parse(text));
  return parsed.success ? parsed.data.admin : null;
}
