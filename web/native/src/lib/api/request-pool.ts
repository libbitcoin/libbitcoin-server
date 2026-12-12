/** The reply to a socket request: text, or bytes if binary. */
export type SocketReply = string | ArrayBuffer;

interface PoolRequest {
  target: string;
  signal?: AbortSignal;
  timeoutMs?: number;
  resolve: (reply: SocketReply) => void;
  // Lease holders are notified through close() instead of a promise.
  reject?: (error: unknown) => void;
}

interface Pending extends PoolRequest {
  onSend?: () => void;
  dispose: () => void;
  exclusive: boolean;
}

/** A holder of a pool socket: its notifications, and the close of its socket. */
export interface PoolListener {
  notify(text: string): void;
  close(): void;
}

/** A pool socket held for requests and their notifications, released when no
 * longer needed or closed to abandon what it is still answering. */
export interface PoolLease {
  send(
    target: string,
    reply: (text: string) => void,
    data?: (bytes: ArrayBuffer) => void,
    timeoutMs?: number
  ): void;
  release(): void;
  close(): void;
}

interface PoolSocket {
  socket: WebSocket;
  open: boolean;
  pending: Pending[];
  sent: number;
  listeners: Set<PoolListener>;
  idle?: ReturnType<typeof setTimeout>;
}

export const POOL_SIZE = 4;
const IDLE_MS = 60_000;
const REQUEST_TIMEOUT_MS = 30_000;

// A notification may still arrive after the last listener unsubscribes.
function isNotification(reply: SocketReply): reply is string {
  if (typeof reply !== 'string' || !reply.includes('"notify"')) return false;
  try {
    const value: unknown = JSON.parse(reply);
    return typeof value === 'object' && value !== null && typeof (value as { notify?: unknown }).notify === 'string';
  } catch {
    return false;
  }
}

/** Sockets to a service, each answering its requests in order, a request sent
 * on the open socket with the fewest outstanding and a socket opened while
 * all are busy and the pool is not full. A lease prefers a socket no other
 * lease holds, and its socket stays open while held. */
export function requestPool(url: string, size = POOL_SIZE) {
  const sockets = new Set<PoolSocket>();

  const drop = (entry: PoolSocket, error: unknown) => {
    if (!sockets.delete(entry)) return;
    clearTimeout(entry.idle);
    entry.socket.close();
    for (const pending of entry.pending.splice(0)) {
      pending.dispose();
      pending.reject?.(error);
    }
    for (const listener of [...entry.listeners]) listener.close();
    entry.listeners.clear();
  };

  const rest = (entry: PoolSocket) => {
    if (!sockets.has(entry) || entry.pending.length > 0 || entry.listeners.size > 0) return;
    clearTimeout(entry.idle);
    entry.idle = setTimeout(() => {
      drop(entry, new TypeError('The socket closed.'));
    }, IDLE_MS);
  };

  // Pipeline ordinary reads, but hold later requests behind a long scan or
  // a lease command until its reply (including the stop acknowledgment).
  const flush = (entry: PoolSocket) => {
    if (!entry.open) return;
    try {
      while (entry.sent < entry.pending.length) {
        if (entry.sent > 0 && entry.pending[entry.sent - 1].exclusive) return;
        const pending = entry.pending[entry.sent++];
        pending.onSend?.();
        entry.socket.send(pending.target);
      }
    } catch (error) {
      drop(entry, error);
    }
  };

  const connect = (): PoolSocket => {
    const socket = new WebSocket(url);
    socket.binaryType = 'arraybuffer';
    const entry: PoolSocket = { socket, open: false, pending: [], sent: 0, listeners: new Set() };
    socket.addEventListener('open', () => {
      entry.open = true;
      flush(entry);
    });
    socket.addEventListener('error', () => {
      drop(entry, new TypeError(`Cannot connect to ${url}.`));
    });
    socket.addEventListener('message', (event: MessageEvent<SocketReply>) => {
      if (isNotification(event.data)) {
        for (const listener of [...entry.listeners]) listener.notify(event.data);
        return;
      }
      if (entry.sent === 0) return;
      const pending = entry.pending.shift();
      if (!pending) return;
      entry.sent -= 1;
      pending.dispose();
      pending.resolve(event.data);
      flush(entry);
      rest(entry);
    });
    socket.addEventListener('close', () => {
      drop(entry, new TypeError('The socket closed.'));
    });
    sockets.add(entry);
    return entry;
  };

  const load = (entry: PoolSocket, leased: boolean) => {
    if (leased) return entry.pending.length + entry.listeners.size;
    // Prefer sockets that can send a page read immediately.
    return entry.pending.some((pending) => pending.exclusive) ? Infinity : entry.pending.length;
  };

  const choose = (leased: boolean): PoolSocket => {
    let best: PoolSocket | undefined;
    for (const entry of sockets)
      if (!best || load(entry, leased) < load(best, leased) || (load(entry, leased) === load(best, leased) && entry.pending.length < best.pending.length))
        best = entry;
    return best && (load(best, leased) === 0 || sockets.size >= size) ? best : connect();
  };

  const request = (entry: PoolSocket, query: PoolRequest) => {
    const { signal, reject, timeoutMs = REQUEST_TIMEOUT_MS } = query;
    clearTimeout(entry.idle);
    // Only unsent requests can be removed. A canceled request on a shared
    // socket keeps its reply slot and deadline so later reads stay aligned.
    const removeUnsent = () => {
      const index = entry.pending.indexOf(pending);
      if (index < entry.sent) return false;
      entry.pending.splice(index, 1);
      pending.dispose();
      return true;
    };
    const cancel = () => {
      if (entry.listeners.size === 0 && entry.pending.every((item) => item.signal?.aborted)) {
        drop(entry, signal?.reason);
        return;
      }
      removeUnsent();
      reject?.(signal?.reason);
    };
    const expire = () => {
      const error = new Error(`Request timed out after ${String(timeoutMs / 1_000)} seconds`);
      if (reject && entry.open && removeUnsent()) reject(error);
      else drop(entry, error);
    };
    // Reads and scans include queue time. A queued lease acknowledgment
    // gets its full reply window after the preceding scan finishes.
    const queuedAck = !reject && query.timeoutMs === undefined && entry.pending.length > 0;
    let timeout: ReturnType<typeof setTimeout> | undefined;
    const startTimeout = () => {
      timeout = setTimeout(expire, timeoutMs);
    };
    if (!queuedAck) startTimeout();
    const pending: Pending = {
      ...query,
      onSend: queuedAck ? startTimeout : undefined,
      exclusive: !reject || timeoutMs > REQUEST_TIMEOUT_MS,
      dispose: () => {
        clearTimeout(timeout);
        signal?.removeEventListener('abort', cancel);
      },
    };
    entry.pending.push(pending);
    signal?.addEventListener('abort', cancel, { once: true });
    flush(entry);
  };

  /** The reply to a target. */
  const ask = (target: string, signal?: AbortSignal, timeoutMs?: number): Promise<SocketReply> =>
    new Promise<SocketReply>((resolve, reject) => {
      signal?.throwIfAborted();
      request(choose(false), { target, signal, timeoutMs, resolve, reject });
    });

  /** A socket held by a listener. */
  const lease = (listener: PoolListener): PoolLease => {
    const entry = choose(true);
    clearTimeout(entry.idle);
    entry.listeners.add(listener);
    return {
      send: (target, reply, data, timeoutMs) => {
        if (!entry.listeners.has(listener)) return;
        const receive = (value: SocketReply) => {
          if (typeof value === 'string') reply(value);
          else if (data) data(value);
          else reply('');
        };
        request(entry, { target, timeoutMs, resolve: receive });
      },
      release: () => {
        if (entry.listeners.delete(listener)) rest(entry);
      },
      close: () => {
        if (!entry.listeners.delete(listener)) return;
        drop(entry, new TypeError('The socket closed.'));
      },
    };
  };

  return Object.assign(ask, { lease });
}

const STATUSES: readonly (readonly [string, number])[] = [
  ['Bad Request', 400],
  ['Unauthorized', 401],
  ['Forbidden', 403],
  ['Not Found', 404],
  ['Method Not Allowed', 405],
  ['Not Acceptable', 406],
  ['Payload Too Large', 413],
  ['Internal Server Error', 500],
  ['Not Implemented', 501],
  ['Service Unavailable', 503],
];

/** The http status of a text reply that is an error (an empty reply is not
 * found), undefined if the reply is not an error. */
export function replyStatus(reply: string): number | undefined {
  if (reply.length === 0) return 404;
  for (const [phrase, status] of STATUSES)
    if (reply === phrase || reply.startsWith(`${phrase} [`)) return status;
  return undefined;
}
