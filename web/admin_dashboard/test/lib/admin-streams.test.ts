import { afterEach, expect, test, vi } from 'vitest';
import { ALL_LOG_FILTER, type AdminMiningFrame } from '@/lib/admin-contract';
import { ReconnectingWebSocket } from '@/lib/reconnecting-websocket';
import type { TelemetryCommand, TelemetryResponse } from '@/lib/telemetry-worker-protocol';
import { TelemetryWorkerRuntime } from '@/lib/telemetry-worker-runtime';
import { WorkerMetricsStore } from '@/lib/worker-metrics-store';

const metrics = (value: number) => [
  { name: 'bs_pool_bytes', type: 'gauge', samples: [{ name: 'bs_pool_bytes', labels: {}, value }] },
];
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
  constructor() {
    super();
    queueMicrotask(() => {
      this.open();
    });
  }
  send(target: string) {
    const host = { admin: { accounts: {}, cores: 1, memory: 100, disk: 100 } };
    queueMicrotask(() => {
      this.receive(target.includes('configuration') ? host : metrics(100));
    });
  }
}

function setup(endpoint: string) {
  vi.useFakeTimers();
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
  store.configure(endpoint, endpoint, ALL_LOG_FILTER);
  store.start();
  streams[0].open();
  return { store, streams, worker };
}

afterEach(() => {
  vi.clearAllTimers();
  vi.useRealTimers();
  vi.unstubAllGlobals();
});

test('admin_streams__reconnect__accepts_subscription_snapshot_before_next_push', async () => {
  const { store, streams } = setup('http://snapshot.test');
  const [first] = streams;
  await vi.advanceTimersByTimeAsync(1);
  const initial = store.getAdminMetrics();
  expect(initial).toMatchObject({ status: 'ready', families: metrics(100) });
  first.receive(metrics(100));
  first.receive([{ hash: 'a'.repeat(64), height: 101, header: { timestamp: 1234 } }]);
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
  const recovered = store.getAdminMetrics();
  expect(recovered).toMatchObject({ status: 'ready', families: metrics(250) });
  if (recovered.status === 'ready') expect(recovered.previous.get('bs_pool_bytes{}')).toBe(100);
  // Even in the same millisecond, the page and the chart should agree.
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

test.each(['onerror', 'onmessageerror'] as const)(
  'admin_streams__%s__retires_active_rigs',
  async (event) => {
    const { store, streams, worker } = setup(`http://${event}.test`);
    streams[0].receive(mining);
    await vi.advanceTimersByTimeAsync(1000);
    expect(store.getSnapshot().miningRigs[0]?.active).toBe(true);
    const changed = vi.fn();
    store.subscribeMining(changed);
    worker[event]?.();
    expect(worker.terminate).toHaveBeenCalledOnce();
    expect(store.getAdminMetrics().status).toBe('failed');
    expect(store.getMining()).toBeNull();
    expect(store.getSnapshot().miningRigs.some((rig) => rig.active)).toBe(false);
    expect(changed).toHaveBeenCalledOnce();
    streams[0].receive(mining);
    expect(store.getMining()).toBeNull();
    store.stop();
  }
);
