import { afterEach, expect, test, vi } from 'vitest';
import { ALL_LOG_FILTER, type AdminMiningFrame } from '@/lib/admin-contract';
import { ADMIN_METRICS_RETRY_MS } from '@/lib/admin-metrics';
import { createChartFromTemplate } from '@/lib/chart-config';
import { selectChartData } from '@/lib/chart-data';
import { ReconnectingWebSocket } from '@/lib/reconnecting-websocket';
import type { TelemetryCommand, TelemetryResponse } from '@/lib/telemetry-worker-protocol';
import { TelemetryWorkerRuntime } from '@/lib/telemetry-worker-runtime';
import { WorkerMetricsStore } from '@/lib/worker-metrics-store';

const top = (height: number) => [{ hash: 'a'.repeat(64), height, header: { timestamp: 1234 } }];
const metrics = (value: number) => [
  { name: 'bs_pool_bytes', type: 'gauge', samples: [{ name: 'bs_pool_bytes', labels: {}, value }] },
];
function sample(bytes: number, cpu: number) {
  return [
    ...metrics(bytes),
    ...['process_cpu_seconds_total', 'bs_bytes_received_total'].map((name) => ({
      name,
      type: 'counter',
      samples: [{ name, labels: {}, value: name === 'process_cpu_seconds_total' ? cpu : bytes }],
    })),
  ];
}
const mining: AdminMiningFrame = {
  rigs: [
    {
      id: 'one',
      service: 'stratum_v1',
      transport: 'tcp',
      address: '',
      client: '',
      workers: [],
      connected: 1,
      rejected: 0,
      difficulty: 1,
      hashrate: 100,
      accepted: 1,
      blocks: 0,
      last_share: null,
      shares: [],
      history: [],
    },
  ],
  blocks: [],
};

class Socket extends EventTarget {
  readyState = 0;
  sent: string[] = [];
  open() {
    this.readyState = 1;
    this.dispatchEvent(new Event('open'));
  }
  send(target: string) {
    this.sent.push(target);
  }
  receive(data: unknown) {
    this.dispatchEvent(new MessageEvent('message', { data: JSON.stringify(data) }));
  }
  close() {
    this.readyState = 3;
    this.dispatchEvent(new Event('close'));
  }
}

// The initial reads use request sockets. Subscriptions share the stream socket.
class QuerySocket extends Socket {
  static queries = 0;
  static reply: ReturnType<typeof metrics> | null = metrics(100);
  static fail = false;
  static delayed: QuerySocket | null = null;
  static delay = false;
  constructor() {
    super();
    queueMicrotask(() => {
      this.open();
    });
  }
  send(target: string) {
    if (target.includes('/metrics')) QuerySocket.queries++;
    const host = { admin: { accounts: {}, cores: 1, memory: 100, disk: 100 } };
    queueMicrotask(() => {
      if (QuerySocket.fail) this.close();
      else if (target.includes('configuration')) this.receive(host);
      else if (QuerySocket.delay) QuerySocket.delayed = this;
      else if (QuerySocket.reply === null)
        this.dispatchEvent(new MessageEvent('message', { data: '' }));
      else this.receive(QuerySocket.reply);
    });
  }
}

function setup(endpoint: string, { start = 1_800_000_000_000, nativeEndpoint = endpoint } = {}) {
  vi.useFakeTimers();
  vi.setSystemTime(start);
  vi.stubGlobal('WebSocket', QuerySocket);
  const streams: Socket[] = [];
  const worker = {
    onmessage: null as ((event: MessageEvent<TelemetryResponse>) => void) | null,
    onerror: null as (() => void) | null,
    onmessageerror: null as (() => void) | null,
    postMessage(command: TelemetryCommand): void {
      runtime.handle(command);
    },
    terminate: vi.fn(),
  };
  const runtime = new TelemetryWorkerRuntime(
    (data) => worker.onmessage?.(new MessageEvent('message', { data })),
    () =>
      new ReconnectingWebSocket({
        url: endpoint,
        jitterRatio: 0,
        webSocketFactory: () => {
          const socket = new Socket();
          streams.push(socket);
          return socket as unknown as WebSocket;
        },
      })
  );
  const store = new WorkerMetricsStore(() => worker as unknown as Worker);
  store.configure(endpoint, nativeEndpoint, ALL_LOG_FILTER);
  store.start();
  streams[0].open();
  return { store, streams, worker };
}

afterEach(() => {
  QuerySocket.queries = 0;
  QuerySocket.reply = metrics(100);
  QuerySocket.fail = false;
  QuerySocket.delay = false;
  QuerySocket.delayed = null;
  vi.clearAllTimers();
  vi.useRealTimers();
  vi.unstubAllGlobals();
});

test('admin_streams__first_push_after_snapshot__starts_counter_interval', async () => {
  const {
    store,
    streams: [stream],
  } = setup('http://boundary.test');
  await vi.advanceTimersByTimeAsync(1);
  stream.receive(sample(10000, 100));
  await vi.advanceTimersByTimeAsync(10);
  stream.receive({ notify: 'metrics', data: sample(20000, 101) });
  await vi.advanceTimersByTimeAsync(1000);
  const first = store.getSnapshot().signalLatest;
  expect(first['metrics:pool-storage']?.value).toBe(20000);
  expect(first['metrics:cpu']).toBeUndefined();
  expect(first['metrics:bytes-received']).toBeUndefined();
  await vi.advanceTimersByTimeAsync(9000);
  stream.receive({ notify: 'metrics', data: sample(30000, 102) });
  await vi.advanceTimersByTimeAsync(1000);
  const next = store.getSnapshot().signalLatest;
  expect(next['metrics:cpu']?.value).toBeCloseTo(10);
  expect(next['metrics:bytes-received']?.value).toBe(1000);
  expect(QuerySocket.queries).toBe(0);
  store.stop();
});

test('admin_streams__lower_reconnected_top__keeps_new_connection_samples', async () => {
  const { store, streams } = setup('http://lower.test');
  streams[0].receive(top(101));
  streams[0].receive({ level: 6, message: 'previous run', time: Date.now() });
  streams[0].receive(sample(500, 300));
  streams[0].close();
  await vi.advanceTimersByTimeAsync(1000);
  const stream = streams[1];
  stream.open();
  stream.receive(sample(100, 100));
  await vi.advanceTimersByTimeAsync(10);
  stream.receive({ notify: 'metrics', data: sample(200, 101) });
  await vi.advanceTimersByTimeAsync(10);
  stream.receive(top(99));
  await vi.advanceTimersByTimeAsync(1000);
  expect(store.getNativeLive().tops?.candidate.height).toBe(99);
  expect(store.getSnapshot().totalLogs).toBe(0);
  expect(store.getAdminMetrics()).toMatchObject({ status: 'ready', families: sample(200, 101) });
  expect(store.getSnapshot().signalLatest['metrics:pool-storage']?.value).toBe(200);
  await vi.advanceTimersByTimeAsync(8990);
  stream.receive({ notify: 'metrics', data: sample(300, 102) });
  await vi.advanceTimersByTimeAsync(1000);
  expect(store.getSnapshot().signalLatest['metrics:cpu']?.value).toBeCloseTo(10);
  store.stop();
});

test('admin_streams__independent_native_restart__keeps_admin_values_and_push_baseline', async () => {
  const { store, streams } = setup('http://admin.test', { nativeEndpoint: 'http://native.test' });
  const [admin, native] = streams;
  native.open();
  native.receive(top(101));
  admin.receive({ notify: 'metrics', data: sample(100, 100) });
  store.recordNativeTop(101);
  const observedAt = Date.now();
  native.close();
  await vi.advanceTimersByTimeAsync(1000);
  streams[2].open();
  streams[2].receive(top(99));
  await vi.advanceTimersByTimeAsync(1000);
  const signals = store.getSnapshot().signalLatest;
  expect(signals['native:top']).toBeUndefined();
  expect(signals['metrics:pool-storage']).toEqual({ value: 100, time: observedAt });
  const chart = createChartFromTemplate('pool-storage');
  if (!('series' in chart)) throw new Error('Expected a time series');
  expect(selectChartData(store.getSnapshot(), chart).data[1].at(-1)).toBe(100);
  await vi.advanceTimersByTimeAsync(8000);
  admin.receive({ notify: 'metrics', data: sample(200, 101) });
  await vi.advanceTimersByTimeAsync(1000);
  expect(store.getSnapshot().signalLatest['metrics:cpu']?.value).toBeCloseTo(10);
  store.stop();
});

test('admin_streams__sync_from_genesis__resets_chain_history_only', async () => {
  const {
    store,
    streams: [stream],
  } = setup('http://genesis.test');
  stream.receive({ event: 0, value: 50, time: Date.now() });
  stream.receive({ notify: 'metrics', data: sample(200, 101) });
  await vi.advanceTimersByTimeAsync(1000);
  stream.receive({ event: 0, value: 1, time: Date.now() });
  await vi.advanceTimersByTimeAsync(1000);
  expect(store.getSnapshot().totalEvents).toBe(1);
  expect(store.getSnapshot().signalLatest['metrics:pool-storage']?.value).toBe(200);
  await vi.advanceTimersByTimeAsync(8000);
  stream.receive({ notify: 'metrics', data: sample(300, 102) });
  await vi.advanceTimersByTimeAsync(1000);
  expect(store.getSnapshot().signalLatest['metrics:cpu']?.value).toBeCloseTo(10);
  store.stop();
});

test('admin_streams__delayed_subscription_snapshot__cannot_replace_a_fallback', async () => {
  QuerySocket.reply = metrics(200);
  const {
    store,
    streams: [stream],
  } = setup('http://old-snapshot.test');
  await vi.advanceTimersByTimeAsync(ADMIN_METRICS_RETRY_MS + 1);
  expect(store.getAdminMetrics()).toMatchObject({ status: 'ready', families: metrics(200) });
  stream.receive(metrics(100));
  await vi.advanceTimersByTimeAsync(1000);
  expect(store.getAdminMetrics()).toMatchObject({ status: 'ready', families: metrics(200) });
  expect(store.getSnapshot().signalLatest['metrics:pool-storage']?.value).toBe(200);
  stream.receive({ notify: 'metrics', data: metrics(50) });
  await vi.advanceTimersByTimeAsync(ADMIN_METRICS_RETRY_MS + 1);
  expect(store.getAdminMetrics()).toMatchObject({ status: 'ready', families: metrics(50) });
  expect(QuerySocket.queries).toBe(1);
  store.stop();
});

test('admin_streams__failure_mid_second__keeps_a_real_observation_only', async () => {
  const {
    store,
    streams: [stream],
    worker,
  } = setup('http://last-sample.test', { start: 1_800_000_000_300 });
  const chart = createChartFromTemplate('pool-storage');
  if (!('series' in chart)) throw new Error('Expected a time series');
  // Sample at 1.2s, worker poll at 1.3s, failure at 1.4s.
  await vi.advanceTimersByTimeAsync(900);
  stream.receive(metrics(250));
  await vi.advanceTimersByTimeAsync(200);
  expect(store.getSnapshot().signalLatest['metrics:pool-storage']?.value).toBe(250);
  worker.onerror?.();
  const points = selectChartData(store.getSnapshot(), chart, Date.now() + 2000).data[1];
  expect(points.slice(-3)).toEqual([250, null, null]);
  store.stop();
});

test('admin_streams__reconnect__accepts_subscription_snapshot_before_next_push', async () => {
  const { store, streams } = setup('http://snapshot.test');
  const [first] = streams;
  await vi.advanceTimersByTimeAsync(1);
  expect(store.getAdminMetrics().status).toBe('loading');
  first.receive(metrics(100));
  const initial = store.getAdminMetrics();
  expect(initial).toMatchObject({ status: 'ready', families: metrics(100) });
  first.receive(metrics(100));
  first.receive(top(101));
  expect(store.getNativeLive().tops?.confirmed.height).toBe(101);
  expect(store.getAdminMetrics()).toBe(initial);
  first.receive({ notify: 'metrics', data: metrics(200) });
  expect(store.getAdminMetrics()).toMatchObject({ status: 'ready', families: metrics(200) });

  first.close();
  await vi.advanceTimersByTimeAsync(1000);
  const second = streams[1];
  second.open();
  await vi.advanceTimersByTimeAsync(1);
  for (const stream of streams) {
    expect(stream.sent.filter((path) => path === '/v1/metrics/subscribe')).toHaveLength(1);
    expect(stream.sent.filter((path) => path === '/v1/mining/subscribe')).toHaveLength(1);
  }
  second.receive(metrics(250));
  second.receive(top(99));
  const recovered = store.getAdminMetrics();
  expect(recovered).toMatchObject({ status: 'ready', families: metrics(250) });
  if (recovered.status === 'ready') expect(recovered.previous.size).toBe(0);
  await vi.advanceTimersByTimeAsync(1000);
  expect(store.getSnapshot().signalLatest['metrics:pool-storage']?.value).toBe(250);
  // Even in the same millisecond, the page and the chart should agree.
  second.receive({ notify: 'metrics', data: metrics(275) });
  second.receive({ notify: 'metrics', data: metrics(300) });
  expect(store.getAdminMetrics()).toMatchObject({ status: 'ready', families: metrics(300) });
  await vi.advanceTimersByTimeAsync(1000);
  expect(store.getSnapshot().signalLatest['metrics:pool-storage']?.value).toBe(300);
  store.stop();
});

test('admin_streams__disconnect__waits_for_a_new_mining_snapshot_even_if_metrics_recover', async () => {
  const { store, streams } = setup('http://disconnect.test');
  streams[0].receive(mining);
  await vi.advanceTimersByTimeAsync(1);
  expect(store.getMining()?.rigs).toHaveLength(1);
  streams[0].close();
  expect(store.getMining()).toBeNull();
  expect(store.getAdminMetrics().status).not.toBe('ready');
  await vi.advanceTimersByTimeAsync(1000);
  streams[1].open();
  await vi.advanceTimersByTimeAsync(1);
  streams[1].dispatchEvent(new MessageEvent('message', { data: 'Forbidden' }));
  streams[1].receive(metrics(200));
  streams[0].receive(mining);
  await vi.advanceTimersByTimeAsync(5000);
  expect(store.getAdminMetrics()).toMatchObject({ status: 'ready', families: metrics(200) });
  expect(store.getMining()).toBeNull();
  streams[1].close();
  await vi.advanceTimersByTimeAsync(1000);
  streams[2].open();
  streams[2].receive({ rigs: [], blocks: [] });
  expect(store.getMining()?.rigs).toEqual([]);
  store.stop();
});

test('admin_streams__fallback__updates_gauges_without_seeding_push_rates', async () => {
  QuerySocket.reply = sample(10000, 100);
  const {
    store,
    streams: [stream],
  } = setup('http://rate.test');
  await vi.advanceTimersByTimeAsync(ADMIN_METRICS_RETRY_MS - 1);
  expect(QuerySocket.queries).toBe(0);
  await vi.advanceTimersByTimeAsync(11);
  expect(store.getAdminMetrics()).toMatchObject({ status: 'ready', families: sample(10000, 100) });
  stream.receive({ notify: 'metrics', data: sample(20000, 101) });
  await vi.advanceTimersByTimeAsync(1000);
  const first = store.getSnapshot().signalLatest;
  expect(first['metrics:pool-storage']?.value).toBe(20000);
  expect(first['metrics:cpu']).toBeUndefined();
  expect(first['metrics:bytes-received']).toBeUndefined();
  await vi.advanceTimersByTimeAsync(9000);
  stream.receive({ notify: 'metrics', data: sample(30000, 102) });
  await vi.advanceTimersByTimeAsync(1000);
  const next = store.getSnapshot().signalLatest;
  expect(next['metrics:cpu']?.value).toBeCloseTo(10);
  expect(next['metrics:bytes-received']?.value).toBe(1000);
  store.stop();
});

test('admin_streams__reconnect__subscribes_even_when_request_sockets_fail', async () => {
  const { store, streams } = setup('http://auxiliary.test');
  await vi.advanceTimersByTimeAsync(1);
  streams[0].close();
  QuerySocket.fail = true;
  await vi.advanceTimersByTimeAsync(1000);
  const stream = streams[1];
  stream.open();
  expect(stream.sent).toContain('/v1/metrics/subscribe');
  stream.receive(sample(250, 100));
  stream.receive({ notify: 'metrics', data: sample(250, 100) });
  await vi.advanceTimersByTimeAsync(1000);
  expect(store.getAdminMetrics()).toMatchObject({ status: 'ready', families: sample(250, 100) });
  const name = 'process_resident_memory_bytes';
  const families = [
    ...sample(300, 101),
    { name, type: 'gauge', samples: [{ name, labels: {}, value: 25 }] },
  ];
  stream.receive({ notify: 'metrics', data: families });
  QuerySocket.fail = false;
  await vi.advanceTimersByTimeAsync(10000);
  expect(store.getAdminMetrics()).toMatchObject({
    status: 'ready',
    families,
    host: { cores: 1 },
  });
  expect(store.getSnapshot().signalLatest['metrics:resident']?.value).toBe(25);
  expect(store.getSnapshot().signalLatest['metrics:bytes-received']?.value).toBe(50);
  stream.receive({ notify: 'metrics', data: sample(400, 102) });
  await vi.advanceTimersByTimeAsync(1000);
  expect(store.getSnapshot().signalLatest['metrics:cpu']?.value).toBeCloseTo(10);
  expect(stream.sent.filter((path) => path === '/v1/metrics/subscribe')).toHaveLength(1);
  store.stop();
});

test('admin_streams__late_query__cannot_replace_live_values', async () => {
  QuerySocket.delay = true;
  const {
    store,
    streams: [stream],
  } = setup('http://late.test');
  await vi.advanceTimersByTimeAsync(ADMIN_METRICS_RETRY_MS + 1);
  expect(QuerySocket.delayed).not.toBeNull();
  stream.receive(metrics(250));
  stream.receive({ notify: 'metrics', data: metrics(300) });
  stream.receive(metrics(200));
  QuerySocket.delayed?.receive(metrics(100));
  await vi.advanceTimersByTimeAsync(1000);
  expect(store.getAdminMetrics()).toMatchObject({ status: 'ready', families: metrics(300) });
  expect(store.getSnapshot().signalLatest['metrics:pool-storage']?.value).toBe(300);
  store.stop();
});

test('admin_streams__missing_initial_snapshot__recovers_on_first_push', async () => {
  QuerySocket.reply = null;
  const {
    store,
    streams: [stream],
  } = setup('http://unavailable.test');
  await vi.advanceTimersByTimeAsync(ADMIN_METRICS_RETRY_MS + 1);
  expect(store.getAdminMetrics().status).toBe('disabled');
  stream.receive({ notify: 'metrics', data: metrics(400) });
  await vi.advanceTimersByTimeAsync(11000);
  expect(store.getAdminMetrics()).toMatchObject({ status: 'ready', families: metrics(400) });
  expect(stream.sent.filter((path) => path === '/v1/metrics/subscribe')).toHaveLength(1);
  store.stop();
});

test('admin_streams__failed_worker_without_miners__ends_held_chart_data', async () => {
  const { store, worker } = setup('http://empty-fleet.test');
  await vi.advanceTimersByTimeAsync(1000);
  const changed = vi.fn();
  store.subscribe(changed);
  worker.onerror?.();
  expect(changed).toHaveBeenCalledOnce();
  expect(store.getSnapshot().workerFailedAt).toBe(Date.now());
  store.stop();
});

test.each(['onerror', 'onmessageerror'] as const)(
  'admin_streams__%s__retires_active_rigs',
  async (event) => {
    const { store, streams, worker } = setup(`http://${event}.test`);
    streams[0].receive(mining);
    streams[0].receive(metrics(100));
    await vi.advanceTimersByTimeAsync(1000);
    expect(store.getSnapshot().miningRigs[0]?.active).toBe(true);
    const chart = createChartFromTemplate('pool-storage');
    if (!('series' in chart)) throw new Error('Expected a pool storage time series');
    expect(selectChartData(store.getSnapshot(), chart).data[1].at(-1)).toBe(100);
    const changed = vi.fn();
    store.subscribeMining(changed);
    worker[event]?.();
    expect(worker.terminate).toHaveBeenCalledOnce();
    expect(store.getAdminMetrics().status).toBe('failed');
    expect(store.getMining()).toBeNull();
    expect(store.getSnapshot().miningRigs.some((rig) => rig.active)).toBe(false);
    expect(changed).toHaveBeenCalledOnce();
    const snapshot = store.getSnapshot();
    const recent = selectChartData(snapshot, chart, Date.now() + 5000);
    expect(recent.data[1]).toContain(100);
    expect(recent.data[1].at(-1)).toBeNull();
    expect(selectChartData(snapshot, chart, Date.now() + 3600000).hasObservedData).toBe(false);
    streams[0].receive(mining);
    expect(store.getMining()).toBeNull();
    store.stop();
  }
);
