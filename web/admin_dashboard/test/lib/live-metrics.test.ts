import { expect, test } from 'vitest';
import { ALL_LOG_FILTER } from '@/lib/admin-contract';
import { selectChartData } from '@/lib/chart-data';
import { selectEventWindow } from '@/lib/event-window';
import { LiveMetricsStore } from '@/lib/live-metrics';
import { selectLogWindow } from '@/lib/log-window';
import { STREAM_WINDOW_LIMIT } from '@/lib/stream-window';
import { applyMetricsUpdate, createMetricsUpdate, reuseRows } from '@/lib/telemetry-worker-protocol';

// Header archived events (0) of consecutive values from one.
function ingestHeaders(store: LiveMetricsStore, count: number): void {
  for (let value = 1; value <= count; value += 1) store.ingest({ event: 0, value, time: value });
}

test('live_metrics__recent_events__busy_category__quiet_category_retained', () => {
  const store = new LiveMetricsStore(() => 0, false);
  store.ingest({ event: 3, value: 42, time: 0 });
  ingestHeaders(store, 1_005);
  const events = store.getRecentEvents();
  expect(events.filter((event) => event.event === 0)).toHaveLength(1_000);
  expect(events.filter((event) => event.event === 3)).toHaveLength(1);
  expect(events[0]?.value).toBe(1_005);
});

test('live_metrics__recent_logs__busy_level__fault_retained', () => {
  const store = new LiveMetricsStore(() => 0, false);
  store.ingest({ level: 6, message: 'fault', time: 0 });
  ingestLogs(store, 1_005);
  const logs = store.getRecentLogs();
  expect(logs.filter((log) => log.level === 6)).toHaveLength(1);
  expect(logs.filter((log) => log.level === 1)).toHaveLength(1_000);
});

// News logs (1) at consecutive times from one.
function ingestLogs(store: LiveMetricsStore, count: number): void {
  for (let time = 1; time <= count; time += 1) store.ingest({ level: 1, message: 'news', time });
}

test('initial and incremental chart updates leave stream history in the worker', () => {
  const store = new LiveMetricsStore(() => 1_000, false);
  ingestHeaders(store, 1_000);
  ingestLogs(store, 1_000);
  store.flush();
  const first = store.getSnapshot();
  const initial = createMetricsUpdate(first, null);

  store.ingest({ event: 0, value: 1_001, time: 1_000 });
  store.ingest({ level: 1, message: 'latest', time: 1_000 });
  store.flush();
  const update = createMetricsUpdate(store.getSnapshot(), first);
  for (const message of [initial, update]) {
    for (const key of ['recentEvents', 'recentLogs']) {
      expect(message).not.toHaveProperty(key);
      expect(message.summary).not.toHaveProperty(key);
    }
  }
  const displayed = applyMetricsUpdate(first, structuredClone(update));
  expect(displayed).toMatchObject({ totalLogs: 1_001, totalEvents: 1_001 });
  expect(displayed.signalLatest['event:0']?.value).toBe(1_001);

  const query = { offset: 0, search: '' };
  const logs = selectLogWindow(store.getRecentLogs(), { ...query, filter: ALL_LOG_FILTER });
  const events = selectEventWindow(store.getRecentEvents(), { ...query, category: 'all' });
  expect(logs.retained).toBe(1_000);
  expect(events.retained).toBe(1_000);
  expect(logs.logs).toHaveLength(STREAM_WINDOW_LIMIT);
  expect(events.events).toHaveLength(STREAM_WINDOW_LIMIT);
  expect(logs.logs[0].message).toBe('latest');
  expect(events.events[0].value).toBe(1_001);
});

test('live_metrics__sync_reset__filtered_log_keeps_the_new_fault', () => {
  const store = new LiveMetricsStore(() => 0, false);
  store.ingest({ level: 1, message: 'started', time: 1 });
  store.ingest({ level: 6, message: 'old fault', time: 2 });
  const previous = store.getRecentLogs();
  store.clearFaults();
  const clearedThrough = store.getSnapshot().clearedFaultSequence;

  store.reset();
  store.ingest({ event: 0, value: 1, time: 3 });
  store.ingest({ level: 6, message: 'new fault', time: 4 });
  const window = selectLogWindow(store.getRecentLogs(), {
    search: 'new',
    filter: ALL_LOG_FILTER,
    offset: 0,
  });
  const displayed = reuseRows(previous, window.logs);
  expect(displayed.map((log) => log.message)).toEqual(['new fault']);
  expect(displayed[0].id).toBeGreaterThan(clearedThrough);
  store.flush();
  expect(store.getSnapshot()).toMatchObject({ totalLogs: 1, totalFaults: 1, unclearedFaults: 1 });
});

test('live_metrics__reconnect_reset__filtered_event_keeps_the_new_value', () => {
  const store = new LiveMetricsStore(() => 0, false);
  store.ingest({ event: 5, value: 222, time: 1 });
  const previous = store.getRecentEvents();

  store.reset();
  store.ingest({ event: 5, value: 333, time: 2 });
  const window = selectEventWindow(store.getRecentEvents(), {
    category: 'all',
    search: '333',
    offset: 0,
  });
  const displayed = reuseRows(previous, window.events);
  expect(displayed.map((event) => event.value)).toEqual([333]);
});

test('a late worker update fills the right second and reuses unchanged buckets', () => {
  let now = 1_200;
  const store = new LiveMetricsStore(() => now, false);
  now = 5_100;
  store.ingest({ event: 0, value: 50, time: now });
  store.flush();
  const first = store.getSnapshot();
  store.ingest({ event: 0, value: 30, time: 3_500 });
  store.ingest({ event: 0, value: 51, time: now });
  store.flush();
  const update = createMetricsUpdate(store.getSnapshot(), first);
  expect(update.buckets.map((bucket) => bucket.time)).toEqual([3_000, 5_000]);
  const next = applyMetricsUpdate(first, structuredClone(update));
  expect(next.buckets[0]).toBe(first.buckets[0]);
  const chart = selectChartData(next, {
    id: 'headers',
    title: 'Header count',
    visualization: 'bar',
    scale: 'linear',
    range: 300,
    series: [{ id: 'archived', signalId: 'event:0', measure: 'occurrence-count', color: '#ffa022' }],
  });
  expect(chart.data).toEqual([[2, 3, 4, 5], [0, 1, 0, 2]]);
});
