import { toWebSocketUrl } from './endpoints';
import { replyStatus, requestPool } from './request-pool';

const pools = new Map<string, ReturnType<typeof requestPool>>();

/** A failed socket query and its http status. */
export class SocketQueryError extends Error {
  constructor(
    message: string,
    readonly status: number
  ) {
    super(message);
    this.name = 'SocketQueryError';
  }
}

/** The text reply to a target of a service, over its request sockets. */
export async function socketQuery(baseUrl: string, target: string, signal: AbortSignal): Promise<string> {
  const url = toWebSocketUrl(baseUrl);
  let pool = pools.get(url);
  if (!pool) {
    pool = requestPool(url);
    pools.set(url, pool);
  }
  const aborted = new Promise<never>((_resolve, reject) => {
    signal.addEventListener(
      'abort',
      () => {
        // eslint-disable-next-line @typescript-eslint/prefer-promise-reject-errors -- Preserve the caller's AbortSignal.reason, which can be any value.
        reject(signal.reason);
      },
      { once: true }
    );
  });
  aborted.catch(() => undefined);
  signal.throwIfAborted();
  const reply = await Promise.race([pool(target), aborted]);
  const text = typeof reply === 'string' ? reply : new TextDecoder().decode(reply);
  const status = replyStatus(text);
  if (status !== undefined) throw new SocketQueryError(`HTTP ${String(status)}`, status);
  return text;
}
