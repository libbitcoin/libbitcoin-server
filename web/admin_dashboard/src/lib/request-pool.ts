/** The reply to a socket request: text, or bytes if binary. */
export type SocketReply = string | ArrayBuffer;

interface Pending {
  resolve: (reply: SocketReply) => void;
  reject: (error: unknown) => void;
}

interface PoolSocket {
  socket: WebSocket;
  open: Promise<void>;
  pending: Pending[];
  idle?: ReturnType<typeof setTimeout>;
}

export const POOL_SIZE = 4;
const IDLE_MS = 60_000;

/** Sockets to a service, each answering its requests in order, a request sent
 * on the open socket with the fewest outstanding and a socket opened while
 * all are busy and the pool is not full. */
export function requestPool(url: string, size = POOL_SIZE) {
  const sockets = new Set<PoolSocket>();

  const drop = (entry: PoolSocket, error: unknown) => {
    if (!sockets.delete(entry)) return;
    clearTimeout(entry.idle);
    for (const pending of entry.pending.splice(0)) pending.reject(error);
  };

  const connect = (): PoolSocket => {
    const socket = new WebSocket(url);
    socket.binaryType = 'arraybuffer';
    const entry: PoolSocket = {
      socket,
      pending: [],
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
      entry.pending.shift()?.resolve(event.data);
      if (entry.pending.length === 0) {
        entry.idle = setTimeout(() => {
          drop(entry, new TypeError('The socket closed.'));
          socket.close();
        }, IDLE_MS);
      }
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

  /** The reply to a target. */
  return async (target: string): Promise<SocketReply> => {
    const entry = choose();
    clearTimeout(entry.idle);
    const reply = new Promise<SocketReply>((resolve, reject) => {
      entry.pending.push({ resolve, reject });
    });
    try {
      await entry.open;
    } catch (error) {
      drop(entry, error);
      throw error;
    }
    if (sockets.has(entry)) entry.socket.send(target);
    return reply;
  };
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
