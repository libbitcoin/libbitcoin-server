/** The reply to a socket request: text, or bytes if binary. */
export type SocketReply = string | ArrayBuffer;

interface Pending {
  target: string;
  signal?: AbortSignal;
  resolve: (reply: SocketReply) => void;
  reject: (error: unknown) => void;
  dispose: () => void;
}

interface PoolSocket {
  socket: WebSocket;
  open: boolean;
  pending: Pending[];
  idle?: ReturnType<typeof setTimeout>;
}

export const POOL_SIZE = 4;
const IDLE_MS = 60_000;
const REQUEST_TIMEOUT_MS = 30_000;

/** Sockets to a service, each answering its requests in order, a request sent
 * on the open socket with the fewest outstanding and a socket opened while
 * all are busy and the pool is not full. */
export function requestPool(url: string, size = POOL_SIZE) {
  const sockets = new Set<PoolSocket>();

  const drop = (entry: PoolSocket, error: unknown) => {
    if (!sockets.delete(entry)) return;
    clearTimeout(entry.idle);
    entry.socket.close();
    for (const pending of entry.pending.splice(0)) {
      pending.dispose();
      pending.reject(error);
    }
  };

  const rest = (entry: PoolSocket) => {
    if (!sockets.has(entry) || entry.pending.length > 0) return;
    clearTimeout(entry.idle);
    entry.idle = setTimeout(() => {
      drop(entry, new TypeError('The socket closed.'));
    }, IDLE_MS);
  };

  const send = (entry: PoolSocket, target: string) => {
    try {
      entry.socket.send(target);
    } catch (error) {
      drop(entry, error);
    }
  };

  const connect = (): PoolSocket => {
    const socket = new WebSocket(url);
    socket.binaryType = 'arraybuffer';
    const entry: PoolSocket = { socket, open: false, pending: [] };
    socket.addEventListener('open', () => {
      entry.open = true;
      for (const pending of entry.pending) send(entry, pending.target);
    });
    socket.addEventListener('error', () => {
      drop(entry, new TypeError(`Cannot connect to ${url}.`));
    });
    socket.addEventListener('message', (event: MessageEvent<SocketReply>) => {
      const pending = entry.pending.shift();
      if (!pending) return;
      pending.dispose();
      pending.resolve(event.data);
      rest(entry);
    });
    socket.addEventListener('close', () => {
      drop(entry, new TypeError('The socket closed.'));
    });
    sockets.add(entry);
    return entry;
  };

  const choose = (): PoolSocket => {
    let best: PoolSocket | undefined;
    for (const entry of sockets)
      if (!best || entry.pending.length < best.pending.length) best = entry;
    return best && (best.pending.length === 0 || sockets.size >= size) ? best : connect();
  };

  const request = (
    entry: PoolSocket,
    target: string,
    resolve: Pending['resolve'],
    reject: Pending['reject'],
    signal?: AbortSignal
  ) => {
    clearTimeout(entry.idle);
    // Only unsent requests can be removed. A canceled request on a shared
    // socket keeps its reply slot and deadline so later reads stay aligned.
    const cancel = () => {
      if (entry.pending.every((item) => item.signal?.aborted)) {
        drop(entry, signal?.reason);
        return;
      }
      if (!entry.open) {
        entry.pending.splice(entry.pending.indexOf(pending), 1);
        pending.dispose();
      }
      reject(signal?.reason);
    };
    const timeout = setTimeout(() => {
      // Replies have no IDs. After a timeout every queued read must retry.
      drop(entry, new Error('Native request timed out after 30 seconds'));
    }, REQUEST_TIMEOUT_MS);
    const pending: Pending = {
      target,
      signal,
      resolve,
      reject,
      dispose: () => {
        clearTimeout(timeout);
        signal?.removeEventListener('abort', cancel);
      },
    };
    entry.pending.push(pending);
    signal?.addEventListener('abort', cancel, { once: true });
    if (entry.open) send(entry, target);
  };

  /** The reply to a target. */
  const ask = (target: string, signal?: AbortSignal): Promise<SocketReply> =>
    new Promise<SocketReply>((resolve, reject) => {
      signal?.throwIfAborted();
      request(choose(), target, resolve, reject, signal);
    });

  return ask;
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
