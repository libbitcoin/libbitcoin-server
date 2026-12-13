import type { BlockchainClient } from '@/lib/api/client';

export type AddressPhase = 'connecting' | 'connected' | 'reconnecting';

/** The native target that subscribes to an address (script hash). */
export function addressTarget(hash: string, turbo: boolean): string {
  return `/v1/address/${hash}/subscribe?format=json${turbo ? '' : '&turbo=false'}`;
}

/** The native target that ends the subscription of an address. */
export function addressStopTarget(hash: string): string {
  return `/v1/address/${hash}/subscribe?stop=true`;
}

// True for a notification of a change to the address.
export function isAddressNotice(text: string, hash: string): boolean {
  try {
    const value: unknown = JSON.parse(text);
    if (typeof value !== 'object' || value === null) return false;
    const { notify, data } = value as { notify?: unknown; data?: unknown };
    if (notify !== 'address' || typeof data !== 'object' || data === null) return false;
    const { address } = data as { address?: unknown };
    return typeof address === 'string' && address.toLowerCase() === hash.toLowerCase();
  } catch {
    return false;
  }
}

/** The replies to subscriptions of an address and its notices. */
export interface AddressFeedHandlers {
  reply: (text: string, reconnected: boolean) => void;
  notice: (text: string) => void;
}

// The address on a channel of the client's socket, subscribed on each
// connection and stopped when closed.
export function openAddressFeed(
  client: Pick<BlockchainClient, 'openChannel'>,
  hash: string,
  turbo: boolean,
  handlers: AddressFeedHandlers,
  status: (phase: AddressPhase) => void
): () => void {
  let send: ((target: string, reply: (text: string) => void) => void) | undefined;
  let stopped = false;
  let connections = 0;

  status('connecting');
  const leave = client.openChannel?.({
    open: (sender) => {
      send = sender;
      status('connected');
      const reconnected = connections++ > 0;
      send(addressTarget(hash, turbo), (text) => {
        if (!stopped) handlers.reply(text, reconnected);
      });
    },
    notify: (text) => {
      if (!stopped && isAddressNotice(text, hash)) handlers.notice(text);
    },
    close: () => {
      send = undefined;
      if (!stopped) status('reconnecting');
    },
  });

  return () => {
    send?.(addressStopTarget(hash), () => undefined);
    stopped = true;
    leave?.();
  };
}
