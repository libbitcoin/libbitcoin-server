import { z } from 'zod';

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
  | { kind: 'account'; account: WalletAccount }
  | { kind: 'touched' }
  | { kind: 'error'; text: string };

export type WalletPhase = 'connecting' | 'connected' | 'reconnecting';

const SATOSHIS = 100_000_000;
const COINBASE_MATURITY = 100;
const STORAGE_KEY = 'libbitcoinNativeWallet';
const RETRY_MS = 3_000;

function tabStorage(): Storage | null {
  try {
    const window_ = (globalThis as unknown as { window?: Window }).window;
    return window_?.sessionStorage ?? null;
  } catch {
    return null;
  }
}

// The account descriptors opened in this tab.
export function loadAccounts(storage: Storage | null = tabStorage()): string[] {
  try {
    const parsed: unknown = JSON.parse(storage?.getItem(STORAGE_KEY) ?? '[]');
    return z.array(z.string()).catch([]).parse(parsed);
  } catch {
    return [];
  }
}

// Keep the opened accounts for the life of this tab.
export function saveAccounts(accounts: readonly string[], storage: Storage | null = tabStorage()): void {
  try {
    storage?.setItem(STORAGE_KEY, JSON.stringify(accounts));
  } catch {
    // Storage may be disabled; the accounts then reopen by hand.
  }
}

// The native subscription target of an account descriptor.
/** The descriptor of an account path below /v1/account/, its view aside. */
export function linkedDescriptor(path: string): string {
  return path.replace(/\/(confirmed|unconfirmed|balance|subscribe)$/, '');
}

/** The items with the one at an index swapped with its neighbor at an offset. */
export function moveItem<Type>(items: readonly Type[], index: number, offset: -1 | 1): Type[] {
  const target = index + offset;
  if (target < 0 || target >= items.length) return [...items];
  const next = [...items];
  [next[index], next[target]] = [next[target], next[index]];
  return next;
}

/** Whether two descriptors are the same account, a checksum aside. */
export function sameAccount(left: string, right: string): boolean {
  return left.split('#')[0] === right.split('#')[0];
}

export function walletTarget(descriptor: string): string {
  return `/v1/account/${encodeURIComponent(descriptor)}/subscribe?format=json`;
}

// A frame as an account, a touched tx or an error.
export function parseFrame(text: string): WalletFrame {
  try {
    const value: unknown = JSON.parse(text);
    if (typeof value === 'string') return { kind: 'touched' };

    const account = accountSchema.safeParse(value);
    if (account.success) return { kind: 'account', account: account.data };
  } catch {
    // Error responses are text.
  }
  return { kind: 'error', text: text.trim() || 'Unexpected response.' };
}

// Satoshis as coins, to the satoshi.
export function formatCoins(satoshis: number): string {
  const magnitude = Math.abs(satoshis);
  const whole = Math.floor(magnitude / SATOSHIS);
  const fraction = String(magnitude % SATOSHIS).padStart(8, '0');
  return `${satoshis < 0 ? '−' : ''}${whole.toLocaleString()}.${fraction}`;
}

// The currency unit of the coin on the network, test networks prefixed.
export function coinUnit(coin: string, network: string | undefined): string {
  const unit = coin.toLowerCase() === 'litecoin' ? 'LTC' : 'BTC';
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

// The websocket url of the native service at a base url.
export function walletSocketUrl(baseUrl: string): string {
  const url = new URL(baseUrl);
  url.protocol = url.protocol === 'https:' ? 'wss:' : 'ws:';
  url.pathname = '/';
  url.search = '';
  url.hash = '';
  return url.toString();
}

// The accounts subscribed on a channel of their own, on each connection and
// again on each touched tx, each frame to the listener.
export function subscribeAccounts(
  url: string,
  accounts: readonly string[],
  listener: (frame: WalletFrame) => void,
  status: (phase: WalletPhase) => void
): () => void {
  let socket: WebSocket | undefined;
  let timer: ReturnType<typeof setTimeout> | undefined;
  let stopped = false;

  const subscribe = () => {
    for (const account of accounts) socket?.send(walletTarget(account));
  };

  const connect = () => {
    socket = new WebSocket(url);
    socket.onopen = () => {
      status('connected');
      subscribe();
    };
    socket.onmessage = (event: MessageEvent<unknown>) => {
      if (typeof event.data !== 'string') return;
      const frame = parseFrame(event.data);
      if (frame.kind === 'touched') subscribe();
      listener(frame);
    };
    socket.onclose = () => {
      if (stopped) return;
      status('reconnecting');
      timer = setTimeout(connect, RETRY_MS);
    };
  };

  status('connecting');
  connect();
  return () => {
    stopped = true;
    clearTimeout(timer);
    socket?.close();
  };
}
