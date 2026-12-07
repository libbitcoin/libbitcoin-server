import { z } from 'zod';
import type { ReconnectingWebSocket } from './reconnecting-websocket';
import type { Coin } from './wallet-prefixes';

const outputSchema = z.object({ index: z.number(), value: z.number() });
const inputSchema = z.object({ hash: z.string(), index: z.number(), value: z.number() });

const txSchema = z.object({
  hash: z.string(),
  height: z.number().nullable(),
  position: z.number(),
  time: z.number(),
  coinbase: z.boolean(),
  outputs: z.array(outputSchema),
  inputs: z.array(inputSchema),
});

const branchSchema = z.object({
  descriptor: z.string(),
  next_index: z.number(),
  next_address: z.string().nullable(),
  used: z.number(),
});

const accountSchema = z.object({
  descriptor: z.string(),
  height: z.number(),
  branches: z.array(branchSchema),
  txs: z.array(txSchema),
});

const configurationSchema = z.object({
  admin: z.object({ accounts: z.array(z.string()) }),
});

export type WalletTx = z.infer<typeof txSchema>;
export type WalletBranch = z.infer<typeof branchSchema>;
export type WalletAccount = z.infer<typeof accountSchema>;

export type TxStatus = 'confirmed' | 'immature' | 'pending' | 'conflicting';

export interface WalletEntry {
  tx: WalletTx;
  amount: number;
  confirmations: number;
  status: TxStatus;
}

export interface WalletBalance {
  confirmed: number;
  immature: number;
  pending: number;
}

export type WalletFrame =
  | { kind: 'accounts'; accounts: string[] }
  | { kind: 'account'; account: WalletAccount }
  | { kind: 'touched' }
  | { kind: 'error'; text: string };

const SATOSHIS = 100_000_000;
const COINBASE_MATURITY = 100;

export const CONFIGURATION_TARGET = '/v1/configuration?format=json';

// The native subscription target of an account descriptor.
const ORDER_KEY = 'libbitcoinAdminDashboardWalletOrder';

function browserStorage(): Storage | null {
  try {
    const window_ = (globalThis as unknown as { window?: Window }).window;
    return window_?.localStorage ?? null;
  } catch {
    return null;
  }
}

/** The account order last arranged in this browser. */
export function loadOrder(storage: Storage | null = browserStorage()): string[] {
  try {
    const parsed: unknown = JSON.parse(storage?.getItem(ORDER_KEY) ?? '[]');
    return Array.isArray(parsed) ? parsed.filter((item): item is string => typeof item === 'string') : [];
  } catch {
    return [];
  }
}

export function saveOrder(order: readonly string[], storage: Storage | null = browserStorage()): void {
  try {
    storage?.setItem(ORDER_KEY, JSON.stringify(order));
  } catch {
    // The order is a convenience, the wallet works without it.
  }
}

/** The configured accounts in an arranged order, those not yet arranged first. */
export function orderAccounts(configured: readonly string[], order: readonly string[]): string[] {
  const arranged = order.filter((descriptor) => configured.includes(descriptor));
  return [...configured.filter((descriptor) => !arranged.includes(descriptor)), ...arranged];
}

/** The items with the one at an index swapped with its neighbor at an offset. */
export function moveItem<Type>(items: readonly Type[], index: number, offset: -1 | 1): Type[] {
  const target = index + offset;
  if (target < 0 || target >= items.length) return [...items];
  const next = [...items];
  [next[index], next[target]] = [next[target], next[index]];
  return next;
}

export function walletTarget(descriptor: string): string {
  return `/v1/account/${encodeURIComponent(descriptor)}/subscribe?format=json`;
}

// A frame as configured accounts, an account, a touched tx or an error.
export function parseFrame(text: string): WalletFrame {
  try {
    const value: unknown = JSON.parse(text);
    if (typeof value === 'string') return { kind: 'touched' };

    const account = accountSchema.safeParse(value);
    if (account.success) return { kind: 'account', account: account.data };

    const configuration = configurationSchema.safeParse(value);
    if (configuration.success) return { kind: 'accounts', accounts: configuration.data.admin.accounts };
  } catch {
    // Error responses are text.
  }
  return { kind: 'error', text: text.trim() || 'Unexpected response.' };
}

// Satoshis as bitcoin, to the satoshi.
export function formatBitcoin(satoshis: number): string {
  const magnitude = Math.abs(satoshis);
  const whole = Math.floor(magnitude / SATOSHIS);
  const fraction = String(magnitude % SATOSHIS).padStart(8, '0');
  return `${satoshis < 0 ? '−' : ''}${whole.toLocaleString()}.${fraction}`;
}

// The currency unit of the coin on the network, test networks prefixed.
export function coinUnit(coin: Coin, network: string): string {
  const unit = coin === 'litecoin' ? 'LTC' : 'BTC';
  return network === 'mainnet' ? unit : `t${unit}`;
}

const pointOf = (input: { hash: string; index: number }) => `${input.hash}:${String(input.index)}`;

// The txs of all accounts, each tx once with the outputs and inputs of every
// account it touches.
export function walletTxs(accounts: readonly WalletAccount[]): WalletTx[] {
  const txs = new Map<string, WalletTx>();
  for (const account of accounts) {
    for (const tx of account.txs) {
      const known = txs.get(tx.hash);
      if (!known) {
        txs.set(tx.hash, { ...tx, outputs: [...tx.outputs], inputs: [...tx.inputs] });
        continue;
      }

      const outputs = new Set(known.outputs.map((output) => output.index));
      const inputs = new Set(known.inputs.map(pointOf));
      known.outputs.push(...tx.outputs.filter((output) => !outputs.has(output.index)));
      known.inputs.push(...tx.inputs.filter((input) => !inputs.has(pointOf(input))));
    }
  }
  return [...txs.values()];
}

// Each tx with its net amount to the wallet and its status. Pending txs that
// spend a coin also spent by another pending tx are conflicting.
export function walletEntries(txs: readonly WalletTx[], height: number): WalletEntry[] {
  const spends = new Map<string, number>();
  for (const tx of txs)
    if (tx.height === null)
      for (const input of tx.inputs) spends.set(pointOf(input), (spends.get(pointOf(input)) ?? 0) + 1);

  const entries = txs.map((tx) => {
    const received = tx.outputs.reduce((sum, output) => sum + output.value, 0);
    const sent = tx.inputs.reduce((sum, input) => sum + input.value, 0);
    const confirmations = tx.height === null ? 0 : height - tx.height + 1;
    const status: TxStatus =
      tx.height === null
        ? tx.inputs.some((input) => (spends.get(pointOf(input)) ?? 0) > 1)
          ? 'conflicting'
          : 'pending'
        : tx.coinbase && confirmations < COINBASE_MATURITY
          ? 'immature'
          : 'confirmed';
    return { tx, amount: received - sent, confirmations, status };
  });

  return entries.sort(
    (a, b) =>
      Number(b.tx.height === null) - Number(a.tx.height === null) ||
      (b.tx.height ?? 0) - (a.tx.height ?? 0) ||
      b.tx.position - a.tx.position ||
      b.tx.time - a.tx.time
  );
}

// Confirmed and immature from the chain; pending as the outcome of least
// value, each set of conflicting txs counted by its least amount.
export function walletBalance(entries: readonly WalletEntry[]): WalletBalance {
  const sum = (status: TxStatus) =>
    entries.filter((entry) => entry.status === status).reduce((total, entry) => total + entry.amount, 0);

  const rivals = entries.filter((entry) => entry.status === 'conflicting');
  const groups: WalletEntry[][] = [];
  for (const entry of rivals) {
    const points = new Set(entry.tx.inputs.map(pointOf));
    const joined = groups.filter((group) => group.some((other) => other.tx.inputs.some((input) => points.has(pointOf(input)))));
    const merged = [entry, ...joined.flat()];
    for (const group of joined) groups.splice(groups.indexOf(group), 1);
    groups.push(merged);
  }

  const worst = groups.reduce((total, group) => total + Math.min(...group.map((entry) => entry.amount)), 0);
  return {
    confirmed: sum('confirmed'),
    immature: sum('immature'),
    pending: sum('pending') + worst,
  };
}

// The configured accounts, each subscribed on each connection of the socket
// and again on each touched tx, each frame to the listener.
export function subscribeWallet(
  socket: Pick<ReconnectingWebSocket, 'attach' | 'start' | 'stop'>,
  listener: (frame: WalletFrame) => void
): () => void {
  let accounts: string[] = [];
  let send: ((text: string) => void) | undefined;
  const subscribe = () => {
    for (const account of accounts) send?.(walletTarget(account));
  };

  const detach = socket.attach({
    onOpen: (open) => {
      send = (text) => {
        open.send(text);
      };
      open.send(CONFIGURATION_TARGET);
    },
    onMessage: (text) => {
      const frame = parseFrame(text);
      if (frame.kind === 'accounts') {
        accounts = frame.accounts;
        subscribe();
      } else if (frame.kind === 'touched') {
        subscribe();
      }
      listener(frame);
      return true;
    },
  });
  socket.start();
  return () => {
    detach();
    socket.stop();
  };
}
