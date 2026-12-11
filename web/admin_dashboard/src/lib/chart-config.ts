import { z } from 'zod';
import { POLLED_EVENT_IDS, UNSERVED_EVENT_IDS } from './admin-contract';
import {
  MEASURE_DEFINITIONS,
  NATIVE_TOP_SIGNAL_ID,
  eventSignalId,
  getMeasureDefinition,
  getSignalDefinition,
  isMeasureAllowed,
  type ChartType,
  type SignalMeasure,
  type SignalUnit,
} from './signal-catalog';

export const MAX_CHART_SERIES = 12;
export const MAX_CHART_TITLE_LENGTH = 80;
export const CHART_RANGES = [300, 900, 3600] as const;
export const CHART_TYPES = ['line', 'step', 'area', 'bar'] as const;
const CHART_SCALES = ['linear', 'compressed'] as const;
export const CHART_COLORS = [
  '#ffa022',
  '#38bdf8',
  '#34d399',
  '#c084fc',
  '#fb7185',
  '#e879f9',
  '#facc15',
  '#60a5fa',
] as const;

export type ChartScale = (typeof CHART_SCALES)[number];

const signalMeasureSchema = z.enum([
  'occurrence-count',
  'occurrence-rate',
  'cumulative-occurrences',
  'payload-latest',
  'payload-average',
  'payload-minimum',
  'payload-maximum',
  'payload-sum',
  'payload-cumulative',
  'payload-change-rate',
]);

const chartSeriesDefinitionSchema = z
  .object({
    id: z.string().min(1).max(100),
    signalId: z.string().min(1).max(100),
    measure: signalMeasureSchema,
    color: z.string().regex(/^#[\da-f]{6}$/iu),
    label: z.string().max(80).optional(),
    rig: z.string().min(1).max(256).optional(),
  })
  .strict();

const chartDefinitionSchema = z
  .object({
    id: z.string().min(1).max(100),
    title: z.string().trim().min(1).max(MAX_CHART_TITLE_LENGTH),
    visualization: z.enum(CHART_TYPES),
    scale: z.enum(CHART_SCALES).default('linear'),
    range: z.union([z.literal(300), z.literal(900), z.literal(3600)]),
    series: z.array(chartSeriesDefinitionSchema).min(1).max(MAX_CHART_SERIES),
  })
  .strict();

const poolHistogramSchema = z
  .object({
    id: z.string().min(1).max(100),
    title: z.string().trim().min(1).max(MAX_CHART_TITLE_LENGTH),
    visualization: z.literal('histogram'),
    scale: z.enum(CHART_SCALES).default('linear'),
    color: z.string().regex(/^#[\da-f]{6}$/iu),
  })
  .strict();

const dashboardChartSchema = z.union([chartDefinitionSchema, poolHistogramSchema]);

export const LAYOUT_VERSION = 3;

const chartLayoutSchema = z
  .object({
    version: z.literal(LAYOUT_VERSION),
    charts: z.array(dashboardChartSchema),
  })
  .strict();

export type ChartSeriesDefinition = z.infer<typeof chartSeriesDefinitionSchema>;
export type ChartDefinition = z.infer<typeof chartDefinitionSchema>;
type PoolHistogramDefinition = z.infer<typeof poolHistogramSchema>;
export type DashboardChartDefinition = ChartDefinition | PoolHistogramDefinition;

export function isTimeSeriesChart(chart: DashboardChartDefinition): chart is ChartDefinition {
  return chart.visualization !== 'histogram';
}

/** Template groups, in display order. */
export const TEMPLATE_CATEGORIES = ['Chain', 'Pool', 'Peers', 'Mining', 'Host', 'Node'] as const;

export type TemplateCategory = (typeof TEMPLATE_CATEGORIES)[number];

export interface ChartTemplate {
  id: string;
  category: TemplateCategory;
  label: string;
  description: string;
  chart: DashboardChartDefinition;
}

const syncPipeline: ChartDefinition = {
  id: 'default-sync-pipeline',
  title: 'Sync pipeline',
  visualization: 'area',
  scale: 'compressed',
  range: 300,
  series: [
    series('sync-header', eventSignalId(0), 'occurrence-rate', CHART_COLORS[3]),
    series('sync-archive', eventSignalId(3), 'occurrence-rate', CHART_COLORS[0]),
    series('sync-validate', eventSignalId(4), 'occurrence-rate', CHART_COLORS[1]),
    series('sync-confirm', eventSignalId(5), 'occurrence-rate', CHART_COLORS[2]),
  ],
};

const chainProgress: ChartDefinition = {
  id: 'default-chain-progress',
  title: 'Chain progress',
  visualization: 'step',
  scale: 'linear',
  range: 900,
  series: [
    series('progress-top', NATIVE_TOP_SIGNAL_ID, 'payload-latest', CHART_COLORS[0]),
    series('progress-organized', eventSignalId(7), 'payload-latest', CHART_COLORS[2]),
    series('progress-confirmed', eventSignalId(5), 'payload-latest', CHART_COLORS[1]),
  ],
};

const poolTransactions: ChartDefinition = {
  id: 'default-pool-transactions',
  title: 'Pool transactions',
  visualization: 'step',
  scale: 'linear',
  range: 900,
  series: [series('pool-count', 'pool:count', 'payload-latest', CHART_COLORS[0])],
};

const poolTotalFees: ChartDefinition = {
  ...poolTransactions,
  id: 'default-pool-fees',
  title: 'Pool total fees',
  series: [series('pool-fees', 'pool:total_fee', 'payload-latest', CHART_COLORS[3])],
};

const poolVirtualSize: ChartDefinition = {
  ...poolTransactions,
  id: 'default-pool-virtual-size',
  title: 'Pool virtual size',
  series: [series('pool-size', 'pool:vsize', 'payload-latest', CHART_COLORS[1])],
};

const transactionArchiveRate: ChartDefinition = {
  id: 'default-transaction-archive-rate',
  title: 'Transactions archived',
  visualization: 'line',
  scale: 'linear',
  range: 900,
  series: [series('tx-archived', eventSignalId(9), 'occurrence-rate', CHART_COLORS[2])],
};

const blockLifecycle: ChartDefinition = {
  id: 'default-block-lifecycle',
  title: 'Block lifecycle',
  visualization: 'line',
  scale: 'compressed',
  range: 300,
  series: [
    series('lifecycle-tx-archived', eventSignalId(9), 'occurrence-rate', CHART_COLORS[7]),
    series('lifecycle-header-organized', eventSignalId(1), 'occurrence-rate', CHART_COLORS[3]),
    series('lifecycle-organized', eventSignalId(7), 'occurrence-rate', CHART_COLORS[6]),
  ],
};

const chainEvents: ChartDefinition = {
  id: 'default-chain-events',
  title: 'Chain and peer events',
  visualization: 'bar',
  scale: 'linear',
  range: 900,
  series: [
    series('events-header-reorganized', eventSignalId(2), 'occurrence-count', CHART_COLORS[3]),
    series('events-block-reorganized', eventSignalId(8), 'occurrence-count', CHART_COLORS[2]),
    series('events-unconfirmable', eventSignalId(6), 'occurrence-count', CHART_COLORS[4]),
    series('events-tx-dropped', eventSignalId(12), 'occurrence-count', CHART_COLORS[0]),
    series('events-tx-refused', eventSignalId(10), 'occurrence-count', CHART_COLORS[1]),
    series('events-tx-unserved', eventSignalId(11), 'occurrence-count', CHART_COLORS[7]),
  ],
};

const topLatency: ChartDefinition = {
  id: 'default-top-latency',
  title: 'Top latency',
  visualization: 'bar',
  scale: 'compressed',
  range: 3600,
  series: [
    series('top-header', eventSignalId(34), 'payload-average', CHART_COLORS[0]),
    series('top-validate', eventSignalId(33), 'payload-average', CHART_COLORS[1]),
  ],
};

const poolAdmission: ChartDefinition = {
  id: 'default-pool-admission',
  title: 'Pool transaction performance',
  visualization: 'line',
  scale: 'compressed',
  range: 900,
  series: [
    series('admission-submit', eventSignalId(35), 'payload-average', CHART_COLORS[0]),
    series('admission-coverage', eventSignalId(36), 'payload-average', CHART_COLORS[1]),
    series('admission-connect', eventSignalId(37), 'payload-average', CHART_COLORS[2]),
    series('admission-admit', eventSignalId(38), 'payload-average', CHART_COLORS[3]),
  ],
};

const poolBlocks: ChartDefinition = {
  id: 'default-pool-blocks',
  title: 'Pool block performance',
  visualization: 'line',
  scale: 'compressed',
  range: 900,
  series: [
    series('pool-block-in', eventSignalId(40), 'payload-maximum', CHART_COLORS[2]),
    series('pool-block-out', eventSignalId(41), 'payload-maximum', CHART_COLORS[4]),
    series('pool-compact', eventSignalId(39), 'payload-maximum', CHART_COLORS[1]),
    series('pool-context', eventSignalId(42), 'payload-maximum', CHART_COLORS[3]),
    series('pool-template', eventSignalId(43), 'payload-maximum', CHART_COLORS[6]),
    series('pool-project', eventSignalId(44), 'payload-maximum', CHART_COLORS[0]),
    series('pool-list', eventSignalId(45), 'payload-maximum', CHART_COLORS[5]),
  ],
};

const poolRows: ChartDefinition = {
  id: 'default-pool-rows',
  title: 'Pool rows',
  visualization: 'step',
  scale: 'linear',
  range: 900,
  series: [series('pool-rows', eventSignalId(21), 'payload-latest', CHART_COLORS[5])],
};

const servingLatency: ChartDefinition = {
  id: 'default-serving-latency',
  title: 'Serving latency',
  visualization: 'line',
  scale: 'compressed',
  range: 900,
  series: [
    series('serve-block', eventSignalId(25), 'payload-average', CHART_COLORS[0]),
    series('serve-ancestry', eventSignalId(26), 'payload-average', CHART_COLORS[1]),
    series('serve-filter', eventSignalId(27), 'payload-average', CHART_COLORS[2]),
    series('serve-filter-hashes', eventSignalId(28), 'payload-average', CHART_COLORS[3]),
    series('serve-filter-checkpoints', eventSignalId(29), 'payload-average', CHART_COLORS[4]),
  ],
};

const signatureBatches: ChartDefinition = {
  id: 'default-signature-batches',
  title: 'Signature batches',
  visualization: 'line',
  scale: 'compressed',
  range: 900,
  series: [
    series('batch-ecdsa', eventSignalId(30), 'payload-average', CHART_COLORS[0]),
    series('batch-schnorr', eventSignalId(31), 'payload-average', CHART_COLORS[1]),
    series('batch-silent', eventSignalId(32), 'payload-average', CHART_COLORS[2]),
  ],
};

const storeOperations: ChartDefinition = {
  id: 'default-store-operations',
  title: 'Store operations',
  visualization: 'step',
  scale: 'compressed',
  range: 3600,
  series: [
    series('store-snapshot', eventSignalId(22), 'payload-maximum', CHART_COLORS[0]),
    series('store-prune', eventSignalId(23), 'payload-maximum', CHART_COLORS[1]),
    series('store-compaction', eventSignalId(46), 'payload-maximum', CHART_COLORS[2]),
  ],
};

const poolHistogram: PoolHistogramDefinition = {
  id: 'default-pool-fee-histogram',
  title: 'Pool fee distribution',
  visualization: 'histogram',
  scale: 'linear',
  color: CHART_COLORS[0],
};

const fleetHashrate: ChartDefinition = {
  id: 'default-mining-hashrate',
  title: 'Fleet hash rate',
  visualization: 'line',
  scale: 'linear',
  range: 900,
  series: [series('mining-hashrate', 'mining:hashrate', 'payload-latest', CHART_COLORS[0])],
};

const miningShares: ChartDefinition = {
  ...fleetHashrate,
  id: 'default-mining-shares',
  title: 'Fleet share rate',
  visualization: 'step',
  series: [
    { ...series('mining-accepted', 'mining:accepted', 'payload-latest', CHART_COLORS[2]), label: 'Accept rate' },
    { ...series('mining-rejected', 'mining:rejected', 'payload-latest', CHART_COLORS[4]), label: 'Reject rate' },
  ],
};

type MetricSeries = readonly [signalId: string, label: string];

// A step chart of the latest values of polled metric signals.
function metricsChart(
  id: string,
  title: string,
  signals: readonly MetricSeries[],
  visualization: ChartType = 'step'
): ChartDefinition {
  return {
    id: `template-${id}`,
    title,
    visualization,
    scale: 'linear',
    range: 900,
    series: signals.map(([signalId, label], index) => ({
      ...series(`${id}-${String(index)}`, signalId, 'payload-latest', CHART_COLORS[index % CHART_COLORS.length]),
      label,
    })),
  };
}

const METRIC_TEMPLATES: ReadonlyArray<
  readonly [TemplateCategory, string, string, string, readonly MetricSeries[], ChartType?]
> = [
  [
    'Peers',
    'peer-connections',
    'Peer connections',
    'Connected peers by direction, and those encrypted.',
    [
      ['metrics:peers-outbound', 'Outbound'],
      ['metrics:peers-inbound', 'Inbound'],
      ['metrics:peers-manual', 'Manual'],
      ['metrics:peers-encrypted', 'Encrypted'],
    ],
  ],
  [
    'Peers',
    'peer-traffic',
    'Peer traffic',
    'Bytes received from and sent to peers per second.',
    [['metrics:bytes-received', 'Received'], ['metrics:bytes-sent', 'Sent']],
    'line',
  ],
  [
    'Peers',
    'peer-ping',
    'Peer ping',
    'Minimum, average and maximum ping across connected peers.',
    [
      ['metrics:ping-minimum', 'Minimum'],
      ['metrics:ping-average', 'Average'],
      ['metrics:ping-maximum', 'Maximum'],
    ],
    'line',
  ],
  [
    'Peers',
    'peer-churn',
    'Peer churn',
    'Peer channels opened and closed at each poll.',
    [['metrics:peers-opened', 'Opened'], ['metrics:peers-closed', 'Closed']],
  ],
  [
    'Peers',
    'peer-close',
    'Peer close',
    'Peer channels closed at each poll, by reason.',
    [
      ['metrics:peers-closed-peer_disconnect', 'Disconnect'],
      ['metrics:peers-closed-timeout', 'Timeout'],
      ['metrics:peers-closed-stalled', 'Stalled'],
      ['metrics:peers-closed-slow', 'Slow'],
      ['metrics:peers-closed-protocol_violation', 'Protocol'],
      ['metrics:peers-closed-consensus', 'Consensus'],
      ['metrics:peers-closed-version', 'Version'],
      ['metrics:peers-closed-other_node', 'Other'],
    ],
  ],
  [
    'Peers',
    'peer-age',
    'Peer age',
    'Time connected of the oldest and newest peers.',
    [['metrics:peer-age-oldest', 'Oldest'], ['metrics:peer-age-newest', 'Newest']],
  ],
  [
    'Peers',
    'address-pool',
    'Address pool',
    'Pooled peer addresses by network.',
    [
      ['metrics:addresses-ipv4', 'IPv4'],
      ['metrics:addresses-ipv6', 'IPv6'],
      ['metrics:addresses-onion', 'Onion'],
      ['metrics:addresses-i2p', 'I2P'],
      ['metrics:addresses-cjdns', 'CJDNS'],
    ],
  ],
  [
    'Host',
    'store-size',
    'Store size',
    'Store head and body file sizes.',
    [['metrics:store-head', 'Head'], ['metrics:store-body', 'Body']],
  ],
  [
    'Host',
    'disk-io',
    'Disk I/O',
    'Bytes read from and written to the database volume per second.',
    [['metrics:disk-read', 'Read'], ['metrics:disk-written', 'Written']],
    'line',
  ],
  [
    'Node',
    'service-connections',
    'Service connections',
    'Client connections by service.',
    [
      ['metrics:connections-admin', 'Admin'],
      ['metrics:connections-native', 'Native'],
      ['metrics:connections-electrum', 'Electrum'],
      ['metrics:connections-sparrow', 'Sparrow'],
      ['metrics:connections-esplora', 'Esplora'],
      ['metrics:connections-bitcoind', 'bitcoind'],
      ['metrics:connections-btcd', 'btcd'],
      ['metrics:connections-stratum_v1', 'Stratum v1'],
      ['metrics:connections-stratum_v2', 'Stratum v2'],
      ['metrics:connections-stratum_sl', 'Stratum SL'],
      ['metrics:connections-zmq', 'ZMQ'],
    ],
  ],
];

export const CHART_TEMPLATES: readonly ChartTemplate[] = [
  ...[
    ['process-cpu', 'Process CPU usage', 'metrics:cpu'],
    ['process-memory', 'Process memory', 'metrics:resident'],
    ['disk-free', 'Free disk space', 'metrics:disk-free'],
    ['pool-storage', 'Pool byte size', 'metrics:pool-storage'],
  ].map(([id, label, signalId]): ChartTemplate => ({
    id,
    category: 'Host',
    label,
    description: getSignalDefinition(signalId).description,
    chart: {
      id: `template-${id}`,
      title: label,
      visualization: 'step',
      scale: 'linear',
      range: 900,
      series: [series(id, signalId, 'payload-latest', CHART_COLORS[0])],
    },
  })),
  {
    id: 'mining-hashrate',
    category: 'Mining',
    label: 'Fleet hash rate',
    description: 'Combined hash rate, or compare individual rigs.',
    chart: fleetHashrate,
  },
  {
    id: 'mining-shares',
    category: 'Mining',
    label: 'Fleet share rate',
    description: 'Accepted and rejected shares per minute.',
    chart: miningShares,
  },
  {
    id: 'pool-fee-histogram',
    category: 'Pool',
    label: 'Pool fee distribution',
    description: 'Current pool virtual size grouped by fee rate.',
    chart: poolHistogram,
  },
  {
    id: 'sync-pipeline',
    category: 'Chain',
    label: 'Sync pipeline',
    description: 'Header and block lifecycle throughput.',
    chart: syncPipeline,
  },
  {
    id: 'chain-progress',
    category: 'Chain',
    label: 'Chain progress',
    description: 'Canonical, organized, and confirmed heights.',
    chart: chainProgress,
  },
  {
    id: 'pool-transactions',
    category: 'Pool',
    label: 'Pool transactions',
    description: 'Current pool transaction count.',
    chart: poolTransactions,
  },
  {
    id: 'transaction-archive-rate',
    category: 'Chain',
    label: 'Transaction archive rate',
    description: 'Newly archived transactions per second.',
    chart: transactionArchiveRate,
  },
  {
    id: 'pool-virtual-size',
    category: 'Pool',
    label: 'Pool virtual size',
    description: 'Current pool virtual size in vbytes.',
    chart: poolVirtualSize,
  },
  {
    id: 'pool-fees',
    category: 'Pool',
    label: 'Pool total fees',
    description: 'Total fees currently in the pool, in satoshis.',
    chart: poolTotalFees,
  },
  {
    id: 'block-lifecycle',
    category: 'Chain',
    label: 'Block lifecycle',
    description: 'Other header, block and transaction rates.',
    chart: blockLifecycle,
  },
  {
    id: 'chain-events',
    category: 'Chain',
    label: 'Chain and peer events',
    description: 'Reorganizations, rejections and drops.',
    chart: chainEvents,
  },
  {
    id: 'top-latency',
    category: 'Chain',
    label: 'Top latency',
    description: 'Time to confirmed top and block validation.',
    chart: topLatency,
  },
  {
    id: 'pool-admission',
    category: 'Pool',
    label: 'Pool transaction performance',
    description: 'Transaction set admission stage times.',
    chart: poolAdmission,
  },
  {
    id: 'pool-blocks',
    category: 'Pool',
    label: 'Pool block performance',
    description: 'Block and template stage times.',
    chart: poolBlocks,
  },
  {
    id: 'pool-rows',
    category: 'Pool',
    label: 'Pool rows',
    description: 'Pool table rows at each organized block.',
    chart: poolRows,
  },
  {
    id: 'serving-latency',
    category: 'Node',
    label: 'Serving latency',
    description: 'Time to serve blocks, ancestry and filters.',
    chart: servingLatency,
  },
  {
    id: 'signature-batches',
    category: 'Node',
    label: 'Signature batches',
    description: 'ECDSA and Schnorr batch verification and silent payment scan times.',
    chart: signatureBatches,
  },
  {
    id: 'store-operations',
    category: 'Node',
    label: 'Store operations',
    description: 'Snapshot, prune and pool compaction times.',
    chart: storeOperations,
  },
  {
    id: 'transaction-fee-rate',
    category: 'Chain',
    label: 'New transaction fee rate',
    description: 'Average fee rate of newly archived transactions, in sat/vB.',
    chart: {
      ...transactionArchiveRate,
      id: 'template-tx-fees',
      title: 'New transaction fee rate',
      scale: 'compressed',
      series: [series('tx-fee-rate', eventSignalId(9), 'payload-average', CHART_COLORS[0])],
    },
  },
  ...METRIC_TEMPLATES.map(
    ([category, id, label, description, signals, visualization]): ChartTemplate => ({
      id,
      category,
      label,
      description,
      chart: metricsChart(id, label, signals, visualization),
    })
  ),
];

const STORAGE_KEY = 'libbitcoinAdminDashboardCharts';
let idSequence = 0;

function series(
  id: string,
  signalId: string,
  measure: SignalMeasure,
  color: string
): ChartSeriesDefinition {
  return { id, signalId, measure, color };
}

function createId(prefix: string): string {
  idSequence += 1;
  return `${prefix}-${Date.now().toString(36)}-${String(idSequence)}`;
}

function cloneChart(chart: DashboardChartDefinition, replaceIds = false): DashboardChartDefinition {
  if (!isTimeSeriesChart(chart)) {
    return { ...chart, id: replaceIds ? createId('chart') : chart.id };
  }
  return {
    ...chart,
    id: replaceIds ? createId('chart') : chart.id,
    series: chart.series.map((item) => ({
      ...item,
      id: replaceIds ? createId('series') : item.id,
    })),
  };
}

export function defaultChartDefinitions(): DashboardChartDefinition[] {
  return TEMPLATE_CATEGORIES.flatMap((category) =>
    CHART_TEMPLATES.filter((template) => template.category === category).map((template) => cloneChart(template.chart))
  );
}

/** Whether a chart shows only node metrics, so has no data with metrics off. */
export function metricsOnly(chart: DashboardChartDefinition): boolean {
  return (
    isTimeSeriesChart(chart) &&
    chart.series.length > 0 &&
    chart.series.every((item) => getSignalDefinition(item.signalId).source === 'metrics')
  );
}

/** The signals a chart captures, as a key independent of series order. */
export function chartSignals(chart: DashboardChartDefinition): string {
  if (!isTimeSeriesChart(chart)) return chart.visualization;
  const keys = chart.series.map((item) => `${item.signalId}@${item.rig ?? ''}`);
  return [...new Set(keys)].sort().join(',');
}

export function createChartFromTemplate(templateId: string): DashboardChartDefinition {
  const template = CHART_TEMPLATES.find((item) => item.id === templateId);
  return cloneChart(template?.chart ?? syncPipeline, true);
}

export function createCustomChart(): ChartDefinition {
  return {
    id: createId('chart'),
    title: 'Custom chart',
    visualization: 'line',
    scale: 'linear',
    range: 900,
    series: [
      {
        id: createId('series'),
        signalId: eventSignalId(3),
        measure: 'occurrence-rate',
        color: CHART_COLORS[0],
      },
    ],
  };
}

export function duplicateChart(chart: DashboardChartDefinition): DashboardChartDefinition {
  const suffix = ' copy';
  const title = `${chart.title.slice(0, MAX_CHART_TITLE_LENGTH - suffix.length).trimEnd()}${suffix}`;
  return { ...cloneChart(chart, true), title };
}

export function chartAxisUnit(chart: DashboardChartDefinition): SignalUnit | null {
  if (!isTimeSeriesChart(chart)) return 'vbytes';
  const units = new Set(
    chart.series.map(
      (item) => getMeasureDefinition(getSignalDefinition(item.signalId), item.measure).unit
    )
  );
  return units.size === 1 ? ([...units][0] ?? null) : null;
}

export function chartValidationError(chart: DashboardChartDefinition): string | null {
  const parsed = dashboardChartSchema.safeParse(chart);
  if (!parsed.success) return parsed.error.issues[0]?.message ?? 'Invalid chart configuration';
  if (!isTimeSeriesChart(chart)) return null;

  for (const item of chart.series) {
    const signal = getSignalDefinition(item.signalId);
    if (item.rig !== undefined && signal.source !== 'mining') {
      return 'Rig selection is only available for mining signals.';
    }
    if (!isMeasureAllowed(signal, item.measure)) {
      return `${MEASURE_DEFINITIONS[item.measure].label} is not valid for ${signal.label}.`;
    }
    const measure = getMeasureDefinition(signal, item.measure);
    if (!measure.chartTypes.includes(chart.visualization)) {
      return `${measure.label} cannot be displayed as a ${chart.visualization} chart.`;
    }
  }

  if (chartAxisUnit(chart) === null) return 'All series on a chart must use compatible units.';
  return null;
}

const VERSION_1_EVENTS: readonly (number | null)[] = [
  0, 1, 2, 3, null, 4, 5, 6, null, null, 7, null,
  null, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18,
  19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30,
  31, 32, 33, 34, 35, 38, 36, 37, 39, 40, 41, 42,
  43,
];

const VERSION_2_EVENTS: readonly number[] = [
  0, 1, 2, 3, 4, 5, 6, 9, 7, 8, 15, 22,
  23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34,
  21, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45,
  10, 11, 12, 13, 14, 46, 47, 16, 17, 18, 19, 20,
];

const REMOVED_SIGNALS: ReadonlySet<unknown> = new Set([
  'mining:rejection-percent',
  ...POLLED_EVENT_IDS.map(eventSignalId),
  ...UNSERVED_EVENT_IDS.map(eventSignalId),
]);

function renumberSignal(signalId: unknown, version: unknown): unknown {
  const match = typeof signalId === 'string' ? /^event:(\d+)$/u.exec(signalId) : null;
  if (!match || version === LAYOUT_VERSION) return signalId;
  const first = Number(match[1]);
  const second = version === 1 ? VERSION_1_EVENTS[first] : first;
  const event = typeof second === 'number' ? VERSION_2_EVENTS[second] : undefined;
  return event === undefined ? null : eventSignalId(event);
}

function migrateSignal(signalId: unknown, version: unknown): unknown {
  const migrated = renumberSignal(signalId, version);
  return REMOVED_SIGNALS.has(migrated) ? null : migrated;
}

function migrateLayout(value: unknown): unknown {
  const layout = value as { version?: unknown; charts?: unknown } | null;
  const version = layout?.version;
  if ((version !== 1 && version !== 2 && version !== LAYOUT_VERSION) || !Array.isArray(layout?.charts)) return value;

  const charts = (layout.charts as unknown[]).flatMap((chart) => {
    const { series: items } = chart as { series?: unknown };
    if (!Array.isArray(items)) return [chart];
    const series = (items as Array<{ signalId?: unknown }>).flatMap((item) => {
      const signalId = migrateSignal(item.signalId, version);
      return signalId === null ? [] : [{ ...item, signalId }];
    });
    return series.length === 0 ? [] : [{ ...(chart as object), series }];
  });

  return { version: LAYOUT_VERSION, charts };
}

export function parseChartDefinitions(value: unknown): DashboardChartDefinition[] | null {
  const parsed = chartLayoutSchema.safeParse(migrateLayout(value));
  if (!parsed.success) return null;
  if (new Set(parsed.data.charts.map((chart) => chart.id)).size !== parsed.data.charts.length) {
    return null;
  }
  if (
    parsed.data.charts.some(
      (chart) =>
        isTimeSeriesChart(chart) &&
        new Set(chart.series.map((item) => item.id)).size !== chart.series.length
    )
  ) {
    return null;
  }
  return parsed.data.charts.every((chart) => chartValidationError(chart) === null)
    ? parsed.data.charts
    : null;
}

function browserStorage(): Storage | null {
  try {
    const window_ = (globalThis as unknown as { window?: Window }).window;
    return window_?.localStorage ?? null;
  } catch {
    return null;
  }
}

export function loadChartDefinitions(
  storage: Storage | null = browserStorage()
): DashboardChartDefinition[] {
  try {
    const stored = storage?.getItem(STORAGE_KEY);
    if (!stored) return defaultChartDefinitions();
    return parseChartDefinitions(JSON.parse(stored) as unknown) ?? defaultChartDefinitions();
  } catch {
    return defaultChartDefinitions();
  }
}

export function saveChartDefinitions(
  charts: readonly DashboardChartDefinition[],
  storage: Storage | null = browserStorage()
): void {
  try {
    const layout = { version: LAYOUT_VERSION, charts };
    if (!parseChartDefinitions(layout)) return;
    storage?.setItem(STORAGE_KEY, JSON.stringify(layout));
  } catch {
    // Storage may be disabled or full; the in-memory layout remains usable.
  }
}
