/** The reply to a socket request: text, or bytes if binary. */
export type SocketReply = string | ArrayBuffer;

interface Pending {
  resolve: (reply: SocketReply) => void;
  reject: (error: unknown) => void;
}

/** A holder of a pool socket: its notifications, and the close of its socket. */
export interface PoolListener {
  notify(text: string): void;
  close(): void;
}

/** A pool socket held for requests and their notifications, released when no
 * longer needed or closed to abandon what it is still answering. */
export interface PoolLease {
  send(target: string, reply: (text: string) => void, data?: (bytes: ArrayBuffer) => void): void;
  release(): void;
  close(): void;
}

interface PoolSocket {
  socket: WebSocket;
  open: Promise<void>;
  pending: Pending[];
  listeners: Set<PoolListener>;
  idle?: ReturnType<typeof setTimeout>;
}

export const POOL_SIZE = 4;
const IDLE_MS = 60_000;

// A notification envelope, as distinct from a reply.
function isNotification(reply: SocketReply): reply is string {
  if (typeof reply !== 'string' || !reply.startsWith('{"notify"')) return false;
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
    for (const pending of entry.pending.splice(0)) pending.reject(error);
    for (const listener of [...entry.listeners]) listener.close();
    entry.listeners.clear();
  };

  const rest = (entry: PoolSocket) => {
    if (entry.pending.length > 0 || entry.listeners.size > 0) return;
    clearTimeout(entry.idle);
    entry.idle = setTimeout(() => {
      drop(entry, new TypeError('The socket closed.'));
      entry.socket.close();
    }, IDLE_MS);
  };

  const connect = (): PoolSocket => {
    const socket = new WebSocket(url);
    socket.binaryType = 'arraybuffer';
    const entry: PoolSocket = {
      socket,
      pending: [],
      listeners: new Set(),
      open: new Promise<void>((resolve, reject) => {
        socket.addEventListener('open', () => {
          resolve();
        });
        socket.addEventListener('error', () => {
          reject(new TypeError(`Cannot connect to ${url}.`));
        });
      }),
    };
    entry.open.catch(() => undefined);
    socket.addEventListener('message', (event: MessageEvent<SocketReply>) => {
      if (entry.listeners.size > 0 && isNotification(event.data)) {
        for (const listener of [...entry.listeners]) listener.notify(event.data);
        return;
      }
      entry.pending.shift()?.resolve(event.data);
      rest(entry);
    });
    socket.addEventListener('close', () => {
      drop(entry, new TypeError('The socket closed.'));
    });
    sockets.add(entry);
    return entry;
  };

  const load = (entry: PoolSocket, leased: boolean) => entry.pending.length + (leased ? entry.listeners.size : 0);

  const choose = (leased: boolean): PoolSocket => {
    let best: PoolSocket | undefined;
    for (const entry of sockets)
      if (!best || load(entry, leased) < load(best, leased) || (load(entry, leased) === load(best, leased) && entry.pending.length < best.pending.length))
        best = entry;
    return best && (load(best, leased) === 0 || sockets.size >= size) ? best : connect();
  };

  const request = (entry: PoolSocket, target: string, pending: Pending) => {
    clearTimeout(entry.idle);
    entry.pending.push(pending);
    entry.open.then(
      () => {
        if (sockets.has(entry)) entry.socket.send(target);
      },
      (error: unknown) => {
        drop(entry, error);
      }
    );
  };

  /** The reply to a target. */
  const ask = (target: string): Promise<SocketReply> =>
    new Promise<SocketReply>((resolve, reject) => {
      request(choose(false), target, { resolve, reject });
    });

  /** A socket held by a listener. */
  const lease = (listener: PoolListener): PoolLease => {
    const entry = choose(true);
    clearTimeout(entry.idle);
    entry.listeners.add(listener);
    return {
      send: (target, reply, data) => {
        if (!entry.listeners.has(listener)) return;
        request(entry, target, {
          resolve: (value) => {
            if (typeof value === 'string') reply(value);
            else if (data) data(value);
            else reply('');
          },
          reject: () => undefined,
        });
      },
      release: () => {
        if (entry.listeners.delete(listener)) rest(entry);
      },
      close: () => {
        if (!entry.listeners.delete(listener)) return;
        drop(entry, new TypeError('The socket closed.'));
        entry.socket.close();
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
