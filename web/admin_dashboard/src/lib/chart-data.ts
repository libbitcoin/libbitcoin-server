import type uPlot from 'uplot';
import { POOL_STALE_AFTER_MS } from './native-contract';
import { MINING_STALE_AFTER_MS } from './mining-metrics';
import { adminMetricLimit } from './admin-metrics';
import type { ChartDefinition, ChartSeriesDefinition } from './chart-config';
import type { MetricsSnapshot, SignalValueSnapshot, TelemetryBucket } from './live-metrics';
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

function totalBeforeRange(
  snapshot: MetricsSnapshot,
  signalId: string,
  cutoff: number,
  kind: 'count' | 'sum'
): number {
  const prior = kind === 'count' ? snapshot.priorSignalCounts : snapshot.priorSignalSums;
  let total = prior[signalId] ?? 0;
  for (const bucket of snapshot.buckets) {
    if (bucket.time >= cutoff) break;
    total += bucket.signals[signalId]?.[kind] ?? 0;
  }
  return total;
}

function latestBeforeRange(
  snapshot: MetricsSnapshot,
  signalId: string,
  cutoff: number
): SignalValueSnapshot | null {
  let latest: SignalValueSnapshot | null = snapshot.priorSignalLatest[signalId] ?? null;
  for (const bucket of snapshot.buckets) {
    if (bucket.time >= cutoff) break;
    const stat = bucket.signals[signalId];
    if (stat?.unavailable) latest = null;
    if (stat?.last !== null && stat?.last !== undefined && stat.lastAt !== null) {
      latest = { value: stat.last, time: stat.lastAt };
    }
  }
  return latest;
}

function materializeTimeline(snapshot: MetricsSnapshot, cutoff: number): TelemetryBucket[] {
  const start = Math.ceil(Math.max(cutoff, snapshot.sessionStartedAt) / 1_000) * 1_000;
  const end = Math.floor(snapshot.now / 1_000) * 1_000;
  // Each bucket is one second wide. Place samples directly in their slots,
  // including late arrivals, then fill the gaps for the time axis.
  const timeline: TelemetryBucket[] = [];
  for (const bucket of snapshot.buckets) {
    if (bucket.time >= start && bucket.time <= end) timeline[(bucket.time - start) / 1_000] = bucket;
  }
  for (let time = start; time <= end; time += 1_000) {
    timeline[(time - start) / 1_000] ??= { time, signals: {} };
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
  let previous =
    definition.measure === 'payload-latest' || definition.measure === 'payload-change-rate'
      ? latestBeforeRange(snapshot, signalId, rangeStart)
      : null;
  // A terminated worker cannot emit a disconnect gap. Preserve history, but
  // stop extending its last sample as the dashboard clock advances.
  const failedAt =
    snapshot.workerFailedAt !== undefined && (signal.source === 'metrics' || signal.source === 'mining')
      ? Math.floor(snapshot.workerFailedAt / 1_000) * 1_000
      : Infinity;

  return visible.map((bucket) => {
    const stat = bucket.signals[signalId];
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
  const hasObservedData = chart.series.some((item, index) =>
    ['mining', 'metrics'].includes(getSignalDefinition(item.signalId).source)
      ? values[index].some((value) => value !== null)
      : (snapshot.signalTotals[item.signalId] ?? 0) !== 0
  );

  return {
    data: [visible.map((bucket) => bucket.time / 1_000), ...values] as uPlot.AlignedData,
    unit,
    hasObservedData,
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

const units: Record<SignalUnit, { label: string; suffix: string }> = {
  bytes: { label: 'bytes', suffix: ' B' },
  'hashes-per-second': { label: 'H/s', suffix: ' H/s' },
  'shares-per-minute': { label: 'shares/min', suffix: ' shares/min' },
  percent: { label: '%', suffix: '%' },
  seconds: { label: 's', suffix: ' s' },
  'bytes-per-second': { label: 'B/s', suffix: ' B/s' },
  occurrences: { label: 'occurrences', suffix: '' },
  'occurrences-per-second': { label: 'occurrences/s', suffix: '/s' },
  height: { label: 'height', suffix: '' },
  'height-per-second': { label: 'height/s', suffix: ' height/s' },
  milliseconds: { label: 'ms', suffix: ' ms' },
  count: { label: 'value', suffix: '' },
  transactions: { label: 'transactions', suffix: ' tx' },
  vbytes: { label: 'vB', suffix: ' vB' },
  satoshis: { label: 'sat', suffix: ' sat' },
  'sat-per-vbyte': { label: 'sat/vB', suffix: ' sat/vB' },
};

export function unitLabel(unit: SignalUnit): string {
  return units[unit].label;
}

export function unitSuffix(unit: SignalUnit): string {
  return units[unit].suffix;
}

export function zeroBasedUnit(unit: SignalUnit): boolean {
  return unit !== 'height' && unit !== 'height-per-second';
}
