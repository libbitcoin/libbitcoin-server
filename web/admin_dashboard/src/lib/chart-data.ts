import type uPlot from 'uplot';
import { POOL_STALE_AFTER_MS } from './native-contract';
import { MINING_STALE_AFTER_MS } from './mining-metrics';
import { adminMetricLimit } from './admin-metrics';
import type { ChartDefinition, ChartSeriesDefinition } from './chart-config';
import type { MetricsSnapshot, SignalBucketSnapshot, TelemetryBucket } from './live-metrics';
import {
  getMeasureDefinition,
  getSignalDefinition,
  miningSignalKey,
  type SignalUnit,
} from './signal-catalog';

export interface SelectedChartData {
  data: uPlot.AlignedData;
  unit: SignalUnit;
  hasObservedData: boolean;
}

interface ObservedValue {
  value: number;
  time: number;
}

function statFor(bucket: TelemetryBucket, signalId: string): SignalBucketSnapshot | undefined {
  return bucket.signals[signalId];
}

function totalBeforeRange(
  snapshot: MetricsSnapshot,
  signalId: string,
  cutoff: number,
  kind: 'count' | 'sum'
): number {
  let total =
    kind === 'count'
      ? (snapshot.priorSignalCounts[signalId] ?? 0)
      : (snapshot.priorSignalSums[signalId] ?? 0);
  for (const bucket of snapshot.buckets) {
    if (bucket.time >= cutoff) break;
    const stat = statFor(bucket, signalId);
    total += kind === 'count' ? (stat?.count ?? 0) : (stat?.sum ?? 0);
  }
  return total;
}

function latestBeforeRange(
  snapshot: MetricsSnapshot,
  signalId: string,
  cutoff: number
): ObservedValue | null {
  let latest: ObservedValue | null = snapshot.priorSignalLatest[signalId] ?? null;
  for (const bucket of snapshot.buckets) {
    if (bucket.time >= cutoff) break;
    const stat = statFor(bucket, signalId);
    if (stat?.unavailable) latest = null;
    if (stat?.last !== null && stat?.last !== undefined && stat.lastAt !== null) {
      latest = { value: stat.last, time: stat.lastAt };
    }
  }
  return latest;
}

function materializeTimeline(snapshot: MetricsSnapshot, cutoff: number): TelemetryBucket[] {
  const firstBucket =
    cutoff <= snapshot.sessionStartedAt
      ? Math.ceil(snapshot.sessionStartedAt / 1_000) * 1_000
      : Math.ceil(cutoff / 1_000) * 1_000;
  const lastBucket = Math.floor(snapshot.now / 1_000) * 1_000;
  const bucketsByTime = new Map(snapshot.buckets.map((bucket) => [bucket.time, bucket]));
  const timeline: TelemetryBucket[] = [];

  for (let time = firstBucket; time <= lastBucket; time += 1_000) {
    timeline.push(bucketsByTime.get(time) ?? { time, signals: {} });
  }
  return timeline;
}

// Frames are bucketed by server time, so a bucket is observed through the
// latest frame time, or through a second ago when no frame is more recent.
function bucketDurationSeconds(bucket: TelemetryBucket, snapshot: MetricsSnapshot): number {
  const observed = Math.max(snapshot.frameTime ?? 0, snapshot.now - 1_000);
  const observedFrom = Math.max(bucket.time, snapshot.sessionStartedAt);
  const observedUntil = Math.min(observed, bucket.time + 1_000);
  return Math.max(0, (observedUntil - observedFrom) / 1_000);
}

function selectSeriesValues(
  snapshot: MetricsSnapshot,
  visible: readonly TelemetryBucket[],
  rangeStart: number,
  definition: ChartSeriesDefinition
): Array<number | null> {
  const signal = getSignalDefinition(definition.signalId);
  const signalId = miningSignalKey(definition.signalId, definition.rig);
  let cumulative =
    definition.measure === 'cumulative-occurrences'
      ? totalBeforeRange(snapshot, signalId, rangeStart, 'count')
      : definition.measure === 'payload-cumulative'
        ? totalBeforeRange(snapshot, signalId, rangeStart, 'sum')
        : 0;
  let previous = latestBeforeRange(snapshot, signalId, rangeStart);
  // A terminated worker cannot emit a disconnect gap. Preserve history, but
  // stop extending its last sample as the dashboard clock advances.
  const failedAt =
    snapshot.workerFailedAt !== undefined && (signal.source === 'metrics' || signal.source === 'mining')
      ? Math.floor(snapshot.workerFailedAt / 1_000) * 1_000
      : Infinity;

  return visible.map((bucket) => {
    const stat = statFor(bucket, signalId);
    if (bucket.time >= failedAt && !stat) return null;
    if (stat?.unavailable) {
      previous = null;
      return null;
    }
    switch (definition.measure) {
      case 'occurrence-count': {
        return stat?.count ?? 0;
      }
      case 'occurrence-rate': {
        const duration = bucketDurationSeconds(bucket, snapshot);
        return duration > 0 ? (stat?.count ?? 0) / duration : null;
      }
      case 'cumulative-occurrences': {
        cumulative += stat?.count ?? 0;
        return cumulative;
      }
      case 'payload-sum': {
        return stat && stat.samples > 0 ? stat.sum : null;
      }
      case 'payload-cumulative': {
        cumulative += stat?.sum ?? 0;
        return cumulative;
      }
      case 'payload-average': {
        return stat && stat.samples > 0 ? stat.sum / stat.samples : null;
      }
      case 'payload-minimum': {
        return stat?.minimum ?? null;
      }
      case 'payload-maximum': {
        return stat?.maximum ?? null;
      }
      case 'payload-latest': {
        if (stat?.last !== null && stat?.last !== undefined && stat.lastAt !== null) {
          previous = { value: stat.last, time: stat.lastAt };
          return stat.last;
        }
        if (signal.source === 'pool' || signal.source === 'mining' || signal.source === 'metrics') {
          const at = Math.min(bucket.time + 1_000, snapshot.now);
          // A metrics snapshot holds until the next, or a disconnect records none.
          const staleAfter = signal.source === 'pool' ? POOL_STALE_AFTER_MS
            : signal.source === 'metrics' ? Infinity : MINING_STALE_AFTER_MS;
          return previous && at - previous.time < staleAfter ? previous.value : null;
        }
        return previous?.value ?? null;
      }
      case 'payload-change-rate': {
        if (stat?.last === null || stat?.last === undefined || stat.lastAt === null) return null;
        const baseline =
          previous ??
          (stat.first !== null && stat.firstAt !== null
            ? { value: stat.first, time: stat.firstAt }
            : null);
        previous = { value: stat.last, time: stat.lastAt };
        if (!baseline) return null;
        const elapsedSeconds = (stat.lastAt - baseline.time) / 1_000;
        return elapsedSeconds > 0 ? (stat.last - baseline.value) / elapsedSeconds : null;
      }
    }
  });
}

export function selectChartData(
  snapshot: MetricsSnapshot,
  chart: ChartDefinition,
  now = snapshot.now
): SelectedChartData {
  // A failed worker stops snapshots; the UI clock must still age polled data.
  if (chart.series.some((item) => ['mining', 'metrics'].includes(getSignalDefinition(item.signalId).source))) {
    snapshot = { ...snapshot, now: Math.max(now, snapshot.now) };
  }
  const cutoff = snapshot.now - chart.range * 1_000;
  const visible = materializeTimeline(snapshot, cutoff);
  const rangeStart = visible[0]?.time ?? Math.floor(snapshot.now / 1_000) * 1_000;
  const firstSeries = chart.series[0];
  const unit = getMeasureDefinition(
    getSignalDefinition(firstSeries.signalId),
    firstSeries.measure
  ).unit;
  const values = chart.series.map((item) =>
    selectSeriesValues(snapshot, visible, rangeStart, item)
  );
  const unobserved = chart.series.filter((item, index) =>
    ['mining', 'metrics'].includes(getSignalDefinition(item.signalId).source)
      ? !values[index].some((value) => value !== null)
      : (snapshot.signalTotals[item.signalId] ?? 0) === 0
  );

  return {
    data: [visible.map((bucket) => bucket.time / 1_000), ...values] as uPlot.AlignedData,
    unit,
    hasObservedData: unobserved.length < chart.series.length,
  };
}

export function chartSeriesLabel(
  item: ChartSeriesDefinition,
  snapshot: Pick<MetricsSnapshot, 'miningRigs'>
): string {
  if (item.label) return item.label;
  const signal = getSignalDefinition(item.signalId);
  if (signal.source !== 'mining') return signal.label;
  const rig =
    item.rig === undefined
      ? 'Fleet'
      : (snapshot.miningRigs.find((entry) => entry.id === item.rig)?.label ?? item.rig);
  return `${rig} · ${signal.label}`;
}

/** The configured limit of each series of a chart, where known. */
export function chartSeriesLimits(
  chart: ChartDefinition,
  snapshot: Pick<MetricsSnapshot, 'signalLatest'>
): (number | undefined)[] {
  return chart.series.map((item) => {
    const limit = adminMetricLimit(item.signalId);
    return limit === undefined ? undefined : snapshot.signalLatest[limit]?.value;
  });
}

/** A chart with each limited series labeled by its limit, those of no limit excluded. */
export function limitedChart(
  chart: ChartDefinition,
  limits: readonly (number | undefined)[],
  snapshot: Pick<MetricsSnapshot, 'miningRigs'>
): ChartDefinition {
  const series = chart.series.flatMap((item, index) => {
    const limit = limits[index];
    if (limit === undefined) return [item];
    return limit === 0 ? [] : [{ ...item, label: `${chartSeriesLabel(item, snapshot)} (${String(limit)})` }];
  });
  return series.length === 0 ? chart : { ...chart, series };
}

export function unitLabel(unit: SignalUnit): string {
  switch (unit) {
    case 'bytes': {
      return 'bytes';
    }
    case 'hashes-per-second': {
      return 'H/s';
    }
    case 'shares-per-minute': {
      return 'shares/min';
    }
    case 'percent': {
      return '%';
    }
    case 'seconds': {
      return 's';
    }
    case 'bytes-per-second': {
      return 'B/s';
    }
    case 'occurrences': {
      return 'occurrences';
    }
    case 'occurrences-per-second': {
      return 'occurrences/s';
    }
    case 'height': {
      return 'height';
    }
    case 'height-per-second': {
      return 'height/s';
    }
    case 'milliseconds': {
      return 'ms';
    }
    case 'count': {
      return 'value';
    }
    case 'transactions': {
      return 'transactions';
    }
    case 'vbytes': {
      return 'vB';
    }
    case 'satoshis': {
      return 'sat';
    }
    case 'sat-per-vbyte': {
      return 'sat/vB';
    }
  }
}

export function unitSuffix(unit: SignalUnit): string {
  switch (unit) {
    case 'bytes': {
      return ' B';
    }
    case 'hashes-per-second': {
      return ' H/s';
    }
    case 'shares-per-minute': {
      return ' shares/min';
    }
    case 'percent': {
      return '%';
    }
    case 'seconds': {
      return ' s';
    }
    case 'bytes-per-second': {
      return ' B/s';
    }
    case 'occurrences-per-second': {
      return '/s';
    }
    case 'height-per-second': {
      return ' height/s';
    }
    case 'milliseconds': {
      return ' ms';
    }
    case 'transactions': {
      return ' tx';
    }
    case 'vbytes': {
      return ' vB';
    }
    case 'satoshis': {
      return ' sat';
    }
    case 'sat-per-vbyte': {
      return ' sat/vB';
    }
    default: {
      return '';
    }
  }
}

export function zeroBasedUnit(unit: SignalUnit): boolean {
  return unit !== 'height' && unit !== 'height-per-second';
}
