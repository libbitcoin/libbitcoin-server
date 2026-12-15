import {
  STREAMED_EVENT_FILTER,
  DEFAULT_LOG_FILTER,
  FAULT_LOG_FILTER,
  type AdminFrame,
  includesLogLevel,
  isAdminLogFrame,
  parseAdminFrame,
} from './admin-contract';
import { toFamilies, type MetricFamily } from './metric-families';
import {
  type ConnectionStatus,
  type ReconnectingWebSocket,
  type SocketChannel,
} from './reconnecting-websocket';

type FrameListener = (frame: AdminFrame) => void;
type InvalidFrameListener = (text: string) => void;
type MetricsListener = (families: MetricFamily[], snapshot: boolean) => void;

// Subscription replies are plain arrays. Validate them before claiming a
// frame, since native tops are also arrays on the shared socket.
function parseMetricsFrame(text: string): MetricFamily[] | undefined {
  try {
    if (text.startsWith('[')) return toFamilies(JSON.parse(text));
    if (!text.includes('"metrics"')) return undefined;
    const parsed = JSON.parse(text) as { notify?: unknown; data?: unknown };
    return parsed.notify === 'metrics' ? toFamilies(parsed.data) : undefined;
  } catch {
    return undefined;
  }
}

interface AdminClientOptions {
  logFilter?: number;
  eventFilter?: number;
}

export class AdminClient {
  #logFilter: number;
  #eventFilter: number;
  #logsPaused = false;
  #eventsPaused = false;
  #frameListeners = new Set<FrameListener>();
  #invalidFrameListeners = new Set<InvalidFrameListener>();
  #metricsListeners = new Set<MetricsListener>();
  #socket: ReconnectingWebSocket;
  #channel: SocketChannel;
  #detach: (() => void) | null = null;

  constructor(socket: ReconnectingWebSocket, options: AdminClientOptions = {}) {
    this.#logFilter = options.logFilter ?? DEFAULT_LOG_FILTER;
    this.#eventFilter = options.eventFilter ?? STREAMED_EVENT_FILTER;
    this.#socket = socket;
    this.#channel = {
      onOpen: (socket) => {
        this.#sendFilters(socket);
        socket.send('/v1/mining/subscribe');
        if (this.#metricsListeners.size > 0) socket.send('/v1/metrics/subscribe');
      },
      // The mining feed follows its snapshot, which is not read again.
      onHeartbeat: (socket) => {
        this.#sendFilters(socket);
      },
      onBeforeStop: (socket) => {
        socket.send('/v1/log/subscribe?filter=0');
        socket.send('/v1/event/subscribe?filter=0');
      },
      onMessage: (text) => {
        const families = parseMetricsFrame(text);
        if (families !== undefined) {
          for (const listener of this.#metricsListeners) listener(families, text.startsWith('['));
          return true;
        }
        const frame = parseAdminFrame(text);
        if (!frame) return false;
        // A few old frames may already be in flight after reducing the server mask.
        if (
          isAdminLogFrame(frame) &&
          !includesLogLevel(this.#activeLogFilter(), frame.level)
        )
          return true;
        for (const listener of this.#frameListeners) listener(frame);
        return true;
      },
      onUnclaimed: (text) => {
        for (const listener of this.#invalidFrameListeners) listener(text);
      },
    };
  }

  readonly getStatus = (): ConnectionStatus => this.#socket.getStatus();

  readonly subscribeStatus = (listener: () => void): (() => void) =>
    this.#socket.subscribeStatus(listener);

  start(): void {
    this.#detach ??= this.#socket.attach(this.#channel);
  }

  stop(): void {
    this.#detach?.();
    this.#detach = null;
  }

  subscribeFrames(listener: FrameListener): () => void {
    this.#frameListeners.add(listener);
    return () => {
      this.#frameListeners.delete(listener);
    };
  }

  // Metrics are pushed as each snapshot is taken, while any listener remains.
  subscribeMetrics(listener: MetricsListener): () => void {
    if (this.#metricsListeners.size === 0) this.#socket.send('/v1/metrics/subscribe');
    this.#metricsListeners.add(listener);
    return () => {
      this.#metricsListeners.delete(listener);
      if (this.#metricsListeners.size === 0) this.#socket.send('/v1/metrics/subscribe?stop=true');
    };
  }

  subscribeInvalidFrames(listener: InvalidFrameListener): () => void {
    this.#invalidFrameListeners.add(listener);
    return () => {
      this.#invalidFrameListeners.delete(listener);
    };
  }

  // A paused stream is not subscribed at the server.
  setPaused(stream: 'logs' | 'events', paused: boolean): void {
    if (stream === 'logs') {
      if (this.#logsPaused === paused) return;
      this.#logsPaused = paused;
      this.#socket.send(`/v1/log/subscribe?filter=${String(this.#activeLogFilter())}`);
    } else {
      if (this.#eventsPaused === paused) return;
      this.#eventsPaused = paused;
      this.#socket.send(`/v1/event/subscribe?filter=${String(this.#activeEventFilter())}`);
    }
  }

  #activeLogFilter(): number {
    return (this.#logsPaused ? 0 : this.#logFilter) | FAULT_LOG_FILTER;
  }

  #activeEventFilter(): number {
    return this.#eventsPaused ? 0 : this.#eventFilter;
  }

  setFilters(logFilter: number, eventFilter: number): void {
    if (this.#logFilter !== logFilter) {
      this.#logFilter = logFilter;
      this.#socket.send(`/v1/log/subscribe?filter=${String(this.#activeLogFilter())}`);
    }
    if (this.#eventFilter !== eventFilter) {
      this.#eventFilter = eventFilter;
      this.#socket.send(`/v1/event/subscribe?filter=${String(this.#activeEventFilter())}`);
    }
  }

  #sendFilters(socket: WebSocket): void {
    socket.send(`/v1/log/subscribe?filter=${String(this.#activeLogFilter())}`);
    socket.send(`/v1/event/subscribe?filter=${String(this.#activeEventFilter())}`);
  }
}
