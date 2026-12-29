/* eslint-disable unicorn/prefer-add-event-listener -- Replacing the handlers isolates a retiring worker from its replacement. */
import TelemetryWorker from './telemetry.worker?worker&inline';
import { DEFAULT_LOG_FILTER, type AdminMiningFrame } from './admin-contract';
import { INITIAL_ADMIN_METRICS, type AdminMetricsState } from './admin-metrics';
import { LiveMetricsStore, type MetricsSnapshot } from './live-metrics';
import type { ConnectionStatus } from './reconnecting-websocket';
import type { LogQuery, LogWindow } from './log-window';
import { STREAM_REFRESH_MS } from './stream-window';
import type { EventQuery, EventWindow } from './event-window';
import type { NativeFees } from './native-contract';
import { INITIAL_LIVE_STATE, type NativeLiveState } from './native-client';
import {
  applyMetricsUpdate,
  reuseRows,
  type TelemetryCommand,
  type TelemetryResponse,
} from './telemetry-worker-protocol';

const INITIAL_STATUS: ConnectionStatus = {
  phase: 'idle',
  attempt: 0,
  reconnects: 0,
  connectedAt: null,
  lastMessageAt: null,
  error: null,
  refused: null,
};

type Stream = 'logs' | 'events';
type Listener = () => void;

// Logs and events have independent, single-flight polls. A query change
// invalidates the current reply without starting a second request.
class StreamPoll {
  readonly listeners = new Set<Listener>();
  timer: ReturnType<typeof setInterval> | null = null;
  pending: number | null = null;
  version = 0;
  paused = false;

  clear(): void {
    if (this.timer) clearInterval(this.timer);
    this.timer = null;
    this.pending = null;
  }
}

function subscribe(listeners: Set<Listener>, listener: Listener) {
  listeners.add(listener);
  return () => {
    listeners.delete(listener);
  };
}

export class WorkerMetricsStore {
  #worker: Worker | null = null;
  #snapshot: MetricsSnapshot = new LiveMetricsStore().getSnapshot();
  #status: ConnectionStatus = INITIAL_STATUS;
  #listeners = new Set<Listener>();
  #statusListeners = new Set<Listener>();
  #nativeStatus: ConnectionStatus = INITIAL_STATUS;
  #nativeLive: NativeLiveState = INITIAL_LIVE_STATE;
  #nativeListeners = new Set<Listener>();
  #mining: AdminMiningFrame | null = null;
  #miningListeners = new Set<Listener>();
  #adminMetrics: AdminMetricsState = INITIAL_ADMIN_METRICS;
  #adminMetricsListeners = new Set<Listener>();
  #endpoint: string | null = null;
  #nativeEndpoint: string | null = null;
  #logFilter = DEFAULT_LOG_FILTER;
  #generation = 0;
  #requestId = 0;
  #pendingRequest: number | null = null;
  #pollTimer: ReturnType<typeof setInterval> | null = null;
  readonly #streams = { logs: new StreamPoll(), events: new StreamPoll() };
  #logWindow: LogWindow = { logs: [], retained: 0, matched: 0, offset: 0 };
  #eventWindow: EventWindow = { events: [], retained: 0, matched: 0, offset: 0 };
  #logQuery: LogQuery = { search: '', filter: DEFAULT_LOG_FILTER, offset: 0 };
  #eventQuery: EventQuery = { search: '', category: 'all', offset: 0 };

  constructor(readonly createWorker: () => Worker = () => new TelemetryWorker()) {}

  readonly getSnapshot = (): MetricsSnapshot => this.#snapshot;
  readonly getStatus = (): ConnectionStatus => this.#status;
  readonly getMining = (): AdminMiningFrame | null => this.#mining;
  readonly getAdminMetrics = (): AdminMetricsState => this.#adminMetrics;
  readonly getNativeStatus = (): ConnectionStatus => this.#nativeStatus;
  readonly getNativeLive = (): NativeLiveState => this.#nativeLive;
  readonly getLogWindow = (): LogWindow => this.#logWindow;
  readonly getEventWindow = (): EventWindow => this.#eventWindow;

  readonly subscribe = (listener: Listener) => subscribe(this.#listeners, listener);
  readonly subscribeStatus = (listener: Listener) => subscribe(this.#statusListeners, listener);
  readonly subscribeMining = (listener: Listener) => subscribe(this.#miningListeners, listener);
  readonly subscribeAdminMetrics = (listener: Listener) =>
    subscribe(this.#adminMetricsListeners, listener);
  readonly subscribeNative = (listener: Listener) => subscribe(this.#nativeListeners, listener);
  readonly subscribeEvents = (listener: Listener) => this.#subscribeWindow('events', listener);
  readonly subscribeLogs = (listener: Listener) => this.#subscribeWindow('logs', listener);

  #subscribeWindow(stream: Stream, listener: Listener) {
    const poll = this.#streams[stream];
    poll.listeners.add(listener);
    this.#requestWindow(stream);
    this.#startPolling(stream);
    return () => {
      poll.listeners.delete(listener);
      if (poll.listeners.size === 0) poll.clear();
    };
  }

  configure(endpoint: string, nativeEndpoint: string, logFilter: number): void {
    if (
      endpoint === this.#endpoint &&
      nativeEndpoint === this.#nativeEndpoint &&
      logFilter === this.#logFilter
    )
      return;
    if (this.#endpoint !== null && endpoint !== this.#endpoint) {
      this.reset();
      this.#setMining(null);
      this.#setAdminMetrics(INITIAL_ADMIN_METRICS);
      this.#setStatus({ ...INITIAL_STATUS, phase: 'connecting' });
    }
    if (this.#nativeEndpoint !== null && nativeEndpoint !== this.#nativeEndpoint) {
      this.#setNative({ ...INITIAL_STATUS, phase: 'connecting' }, INITIAL_LIVE_STATE);
    }
    this.#endpoint = endpoint;
    this.#nativeEndpoint = nativeEndpoint;
    this.#logFilter = logFilter;
    this.#sendConfiguration();
  }

  start(): void {
    if (this.#worker || this.#endpoint === null || this.#nativeEndpoint === null) return;
    try {
      const worker = this.createWorker();
      this.#worker = worker;
      this.#logWindow = { logs: [], retained: 0, matched: 0, offset: 0 };
      this.#eventWindow = { events: [], retained: 0, matched: 0, offset: 0 };
      for (const listener of this.#streams.logs.listeners) listener();
      for (const listener of this.#streams.events.listeners) listener();
      this.#setStatus({ ...INITIAL_STATUS, phase: 'connecting' });
      this.#setNative({ ...INITIAL_STATUS, phase: 'connecting' }, INITIAL_LIVE_STATE);
      this.#setAdminMetrics(INITIAL_ADMIN_METRICS);
      worker.onmessage = (event: MessageEvent<TelemetryResponse>) => {
        if (this.#worker !== worker) return;
        const response = event.data;
        if (response.type === 'admin-metrics') {
          if (response.generation === this.#generation) this.#setAdminMetrics(response.state);
          return;
        }
        if (response.type === 'events' || response.type === 'logs') {
          const poll = this.#streams[response.type];
          if (response.requestId !== poll.pending) return;
          poll.pending = null;
          if (response.generation !== this.#generation) return;
          if (response.queryVersion !== poll.version) {
            this.#requestWindow(response.type);
            return;
          }
          if (response.type === 'events') {
            this.#eventWindow = {
              ...response.window,
              events: reuseRows(this.#eventWindow.events, response.window.events),
            };
          } else {
            this.#logWindow = {
              ...response.window,
              logs: reuseRows(this.#logWindow.logs, response.window.logs),
            };
          }
          for (const listener of poll.listeners) listener();
          return;
        }
        if (response.type === 'native') {
          this.#setNative(response.status, response.live);
          return;
        }
        if (response.type === 'mining') {
          if (response.generation === this.#generation) this.#setMining(response.mining);
          return;
        }
        if (response.type !== 'snapshot') return;
        if (response.requestId !== this.#pendingRequest) return;
        this.#pendingRequest = null;
        if (response.generation !== this.#generation) return;
        this.#snapshot = applyMetricsUpdate(this.#snapshot, response.update);
        this.#setStatus(response.status);
        for (const listener of this.#listeners) listener();
      };
      worker.onerror = () => {
        if (this.#worker !== worker) return;
        this.#fail('Telemetry worker failed. Reload the dashboard to reconnect.');
      };
      worker.onmessageerror = () => {
        if (this.#worker !== worker) return;
        this.#fail('Unable to read telemetry worker data. Reload the dashboard to reconnect.');
      };
      this.#sendConfiguration();
      for (const stream of ['logs', 'events'] as const) {
        if (this.#streams[stream].paused) {
          this.#send({ type: 'pause-display', generation: this.#generation, stream, paused: true });
        }
      }
      this.#requestSnapshot();
      if (this.getStatus().error === null)
        this.#pollTimer = setInterval(() => {
          this.#requestSnapshot();
        }, 1_000);
      this.#startPolling('logs');
      this.#startPolling('events');
    } catch (error) {
      this.#fail(
        `Unable to start telemetry worker: ${error instanceof Error ? error.message : String(error)}`
      );
    }
  }

  stop(): void {
    this.#clearPolling();
    const worker = this.#worker;
    this.#worker = null;
    if (worker) {
      // Give the socket a chance to unsubscribe and close; don't keep a stuck worker alive.
      const timer = setTimeout(() => {
        worker.terminate();
      }, 500);
      const finish = () => {
        clearTimeout(timer);
        worker.terminate();
      };
      worker.onmessage = (event: MessageEvent<TelemetryResponse>) => {
        if (event.data.type === 'stopped') finish();
      };
      worker.onerror = finish;
      worker.onmessageerror = finish;
      try {
        worker.postMessage({ type: 'stop' } satisfies TelemetryCommand);
      } catch {
        finish();
      }
    }
    this.#setStatus(INITIAL_STATUS);
    this.#setNative(INITIAL_STATUS, INITIAL_LIVE_STATE);
    this.#setMining(null);
    this.#setAdminMetrics(INITIAL_ADMIN_METRICS);
  }

  recordNativeTop(height: number, receivedAt = Date.now()): void {
    this.#send({ type: 'native-top', generation: this.#generation, height, receivedAt });
  }

  recordNativeFees(fees: NativeFees, receivedAt = Date.now()): void {
    this.#send({ type: 'native-fees', generation: this.#generation, fees, receivedAt });
  }

  clearLogs(): void {
    this.#send({ type: 'clear-logs', generation: this.#generation });
    this.#refreshWindow('logs');
  }

  clearFaults(): void {
    this.#send({ type: 'clear-faults', generation: this.#generation });
  }

  clearEvents(): void {
    this.#send({ type: 'clear-events', generation: this.#generation });
    this.#refreshWindow('events');
  }

  setLogsPaused(paused: boolean): void {
    this.#setPaused('logs', paused);
  }

  setEventsPaused(paused: boolean): void {
    this.#setPaused('events', paused);
  }

  #setPaused(stream: Stream, paused: boolean): void {
    const poll = this.#streams[stream];
    if (paused === poll.paused) return;
    poll.paused = paused;
    poll.clear();
    this.#send({ type: 'pause-display', generation: this.#generation, stream, paused });
    this.#refreshWindow(stream);
    this.#startPolling(stream);
  }

  reset(): void {
    this.#generation += 1;
    this.#pendingRequest = null;
    this.#streams.logs.pending = null;
    this.#streams.events.pending = null;
    this.#logWindow = { logs: [], retained: 0, matched: 0, offset: 0 };
    this.#eventWindow = { events: [], retained: 0, matched: 0, offset: 0 };
    this.#snapshot = new LiveMetricsStore().getSnapshot();
    this.#send({ type: 'reset', generation: this.#generation });
    for (const listener of this.#listeners) listener();
    for (const listener of this.#streams.logs.listeners) listener();
    for (const listener of this.#streams.events.listeners) listener();
  }

  setLogQuery(query: LogQuery): void {
    if (JSON.stringify(query) === JSON.stringify(this.#logQuery)) return;
    this.#logQuery = query;
    this.#refreshWindow('logs');
  }

  setEventQuery(query: EventQuery): void {
    if (JSON.stringify(query) === JSON.stringify(this.#eventQuery)) return;
    this.#eventQuery = query;
    this.#refreshWindow('events');
  }

  #refreshWindow(stream: Stream): void {
    this.#streams[stream].version += 1;
    this.#requestWindow(stream);
  }

  #startPolling(stream: Stream): void {
    const poll = this.#streams[stream];
    if (!this.#worker || poll.listeners.size === 0 || poll.timer || poll.paused) return;
    // Socket errors do not stop display polling. Install the timer before
    // the request so a failed worker can clear it with the other timers.
    poll.timer = setInterval(() => {
      this.#requestWindow(stream);
    }, STREAM_REFRESH_MS);
    this.#requestWindow(stream);
  }

  #requestWindow(stream: Stream): void {
    const poll = this.#streams[stream];
    if (poll.pending !== null || !this.#worker || poll.listeners.size === 0) return;
    poll.pending = ++this.#requestId;
    const request = {
      generation: this.#generation,
      requestId: poll.pending,
      queryVersion: poll.version,
    };
    this.#send(
      stream === 'logs'
        ? { type: 'poll-logs', ...request, query: this.#logQuery }
        : { type: 'poll-events', ...request, query: this.#eventQuery }
    );
  }

  #sendConfiguration(): void {
    if (this.#endpoint !== null && this.#nativeEndpoint !== null)
      this.#send({
        type: 'configure',
        generation: this.#generation,
        endpoint: this.#endpoint,
        nativeEndpoint: this.#nativeEndpoint,
        logFilter: this.#logFilter,
      });
  }

  #requestSnapshot(): void {
    if (this.#pendingRequest !== null || !this.#worker) return;
    this.#pendingRequest = ++this.#requestId;
    this.#send({ type: 'poll', generation: this.#generation, requestId: this.#pendingRequest });
  }

  #send(command: TelemetryCommand): void {
    try {
      this.#worker?.postMessage(command);
    } catch {
      this.#fail('Unable to communicate with telemetry worker. Reload the dashboard to reconnect.');
    }
  }

  #clearPolling(): void {
    this.#streams.logs.clear();
    this.#streams.events.clear();
    if (this.#pollTimer) clearInterval(this.#pollTimer);
    this.#pollTimer = null;
    this.#pendingRequest = null;
  }

  #fail(error: string): void {
    this.#clearPolling();
    this.#worker?.terminate();
    this.#worker = null;
    this.#setStatus({ ...INITIAL_STATUS, error });
    this.#setNative({ ...INITIAL_STATUS, error }, INITIAL_LIVE_STATE);
    const time = Date.now();
    this.#setMining(null, { ...this.#snapshot, workerFailedAt: time });
    this.#setAdminMetrics({ status: 'failed', message: error, time });
  }

  #setAdminMetrics(state: AdminMetricsState): void {
    this.#adminMetrics = state;
    for (const listener of this.#adminMetricsListeners) listener();
  }

  #setMining(mining: AdminMiningFrame | null, snapshot = this.#snapshot): void {
    this.#mining = mining;
    // A failed worker cannot publish the next chart snapshot. Keep historical
    // labels available without listing the old rigs as active.
    if (mining === null && snapshot.miningRigs.some((rig) => rig.active)) {
      snapshot = {
        ...snapshot,
        miningRigs: snapshot.miningRigs.map((rig) => ({ ...rig, active: false })),
      };
    }
    if (snapshot !== this.#snapshot) {
      this.#snapshot = snapshot;
      for (const listener of this.#listeners) listener();
    }
    for (const listener of this.#miningListeners) listener();
  }

  #setNative(status: ConnectionStatus, live: NativeLiveState): void {
    this.#nativeStatus = status;
    this.#nativeLive = live;
    for (const listener of this.#nativeListeners) listener();
  }

  #setStatus(status: ConnectionStatus): void {
    if (JSON.stringify(status) === JSON.stringify(this.#status)) return;
    this.#status = status;
    for (const listener of this.#statusListeners) listener();
  }
}
