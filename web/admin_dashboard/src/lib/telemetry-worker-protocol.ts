import type { MetricsSnapshot, RecentEvent, RecentLog, TelemetryBucket } from './live-metrics';
import type { ConnectionStatus } from './reconnecting-websocket';
import type { LogQuery, LogWindow } from './log-window';
import type { EventQuery, EventWindow } from './event-window';
import type { NativeFees } from './native-contract';
import type { NativeLiveState } from './native-client';
import type { AdminMiningFrame } from './admin-contract';
import type { AdminMetricsState } from './admin-metrics';

export type TelemetryCommand =
  | {
      type: 'configure';
      generation: number;
      endpoint: string;
      nativeEndpoint: string;
      logFilter: number;
    }
  | { type: 'reset'; generation: number }
  | { type: 'poll'; generation: number; requestId: number }
  | { type: 'pause-display'; generation: number; stream: 'logs' | 'events'; paused: boolean }
  | {
      type: 'poll-events';
      generation: number;
      requestId: number;
      queryVersion: number;
      query: EventQuery;
    }
  | {
      type: 'poll-logs';
      generation: number;
      requestId: number;
      queryVersion: number;
      query: LogQuery;
    }
  | { type: 'native-top'; generation: number; height: number; receivedAt: number }
  | { type: 'native-fees'; generation: number; fees: NativeFees; receivedAt: number }
  | { type: 'clear-logs' | 'clear-events' | 'clear-faults'; generation: number }
  | { type: 'stop' };

export interface MetricsUpdate {
  summary: Omit<MetricsSnapshot, 'buckets' | 'recentLogs' | 'recentEvents'>;
  reset: boolean;
  firstBucketTime: number;
  buckets: readonly TelemetryBucket[];
  recentLogs: readonly RecentLog[] | null;
  recentEvents: readonly RecentEvent[] | null;
}

export type TelemetryResponse =
  | { type: 'admin-metrics'; generation: number; state: AdminMetricsState }
  | {
      type: 'events';
      generation: number;
      requestId: number;
      queryVersion: number;
      window: EventWindow;
    }
  | { type: 'logs'; generation: number; requestId: number; queryVersion: number; window: LogWindow }
  | {
      type: 'snapshot';
      generation: number;
      requestId: number;
      status: ConnectionStatus;
      update: MetricsUpdate;
    }
  | { type: 'native'; status: ConnectionStatus; live: NativeLiveState }
  | { type: 'mining'; generation: number; mining: AdminMiningFrame | null }
  | { type: 'stopped' };

export function createMetricsUpdate(
  current: MetricsSnapshot,
  previous: MetricsSnapshot | null
): MetricsUpdate {
  const { buckets, recentLogs, recentEvents, ...summary } = current;
  // The store reuses unchanged buckets by reference, one per second.
  const priorBuckets = new Set(previous?.buckets);
  return {
    summary,
    reset: previous === null,
    firstBucketTime: buckets[0]?.time ?? current.now,
    buckets: buckets.filter((bucket) => !priorBuckets.has(bucket)),
    recentLogs: recentLogs === previous?.recentLogs ? null : recentLogs,
    recentEvents: recentEvents === previous?.recentEvents ? null : recentEvents,
  };
}

export function applyMetricsUpdate(
  previous: MetricsSnapshot,
  update: MetricsUpdate
): MetricsSnapshot {
  const incomingRigs = update.summary.miningRigs;
  const miningRigs =
    incomingRigs.length === previous.miningRigs.length &&
    incomingRigs.every((rig, index) => {
      const prior = previous.miningRigs[index];
      return (
        rig.id === prior.id && rig.label === prior.label && rig.active === prior.active
      );
    })
      ? previous.miningRigs
      : incomingRigs;
  // Index only the changed seconds. Replace matching buckets in place in
  // the output order, then append new entries in their received order.
  const changed = new Map(update.buckets.map((bucket) => [bucket.time, bucket]));
  const buckets: TelemetryBucket[] = [];
  if (!update.reset) {
    for (const bucket of previous.buckets) {
      if (bucket.time < update.firstBucketTime) continue;
      const replacement = changed.get(bucket.time);
      buckets.push(replacement ?? bucket);
      if (replacement) changed.delete(bucket.time);
    }
  }
  for (const bucket of changed.values()) buckets.push(bucket);
  return {
    ...update.summary,
    miningRigs,
    buckets,
    recentLogs: reuseRows(update.reset ? [] : previous.recentLogs, update.recentLogs),
    recentEvents: reuseRows(update.reset ? [] : previous.recentEvents, update.recentEvents),
  };
}

export function reuseRows<T extends { id: number }>(
  previous: readonly T[],
  incoming: readonly T[] | null
): readonly T[] {
  if (incoming === null) return previous;
  if (incoming.length === 0 || previous.length === 0) return [...incoming];
  const prior = new Map<number, T>();
  for (const row of previous) prior.set(row.id, row);
  return incoming.map((row) => prior.get(row.id) ?? row);
}
