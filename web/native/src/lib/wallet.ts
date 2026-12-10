import { z } from 'zod';
import type { BlockchainClient, SocketSend } from '@/lib/api/client';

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

const conflictTxSchema = z.object({ hash: z.string(), inputs: z.array(inputSchema) });
const conflictSchema = z.object({
  complete: z.boolean(),
  exact: z.boolean().default(false),
  pessimistic: z.array(z.string()).default([]),
  optimistic: z.array(z.string()).default([]),
  expected: z.array(z.string()).default([]),
  txs: z.array(conflictTxSchema),
});

const accountSchema = z.object({
  descriptor: z.string(),
  height: z.number(),
  branches: z.array(branchSchema),
  txs: z.array(txSchema),
  conflicts: z.array(conflictSchema).default([]),
});

const removalSchema = z.object({ hash: z.string(), reason: z.string() });
const updateSchema = z.object({
  notify: z.literal('account'),
  data: accountSchema.extend({ removed: z.array(removalSchema) }),
});

export type WalletTx = z.infer<typeof txSchema>;
export type WalletBranch = z.infer<typeof branchSchema>;
export type WalletAccount = z.infer<typeof accountSchema>;
export type WalletRemoval = z.infer<typeof removalSchema>;
export type WalletConflict = z.infer<typeof conflictSchema>;

/** An outcome of the pending txs: the ceiling (receipts confirm, sends do
 * not), the pool's outcomes of most and least value to the receipts, the
 * outcome the template chooses, and the floor (sends confirm, receipts do
 * not). Conflicts are resolved by the pool in all but ceiling and floor. */
export type OutcomeKind = 'ceiling' | 'optimistic' | 'expected' | 'pessimistic' | 'floor';

export type OutcomeName = 'confirmed' | OutcomeKind;

/** Pending wallet txs that confirm in an outcome, the value they add, and
 * the outcomes it is. */
export interface WalletOutcome {
  txs: string[];
  value: number;
  kinds: OutcomeKind[];
}

export type TxStatus = 'confirmed' | 'immature' | 'pending' | 'expected' | 'conflicting';

export interface WalletEntry {
  tx: WalletTx;
  amount: number;
  confirmations: number;
  status: TxStatus;
}

export interface WalletBalance {
  confirmed: number;
  immature: number;
  ceiling: number;
  optimistic: number | null;
  expected: number;
  pessimistic: number | null;
  floor: number;
}

export type WalletFrame =
  | { kind: 'account'; account: WalletAccount }
  | { kind: 'update'; account: WalletAccount; removed: WalletRemoval[] }
  | { kind: 'notice' }
  | { kind: 'none' }
  | { kind: 'error'; text: string }
  | { kind: 'loading'; descriptor: string }
  | { kind: 'failed'; descriptor: string; text: string }
  | { kind: 'rejected'; descriptor: string; text: string };

export type WalletPhase = 'connecting' | 'connected' | 'reconnecting' | 'unavailable';

const SATOSHIS = 100_000_000;
const COINBASE_MATURITY = 100;
const STORAGE_KEY = 'libbitcoinNativeWallet';
const COLLAPSED_KEY = 'libbitcoinNativeWalletCollapsed';
const SATOSHIS_KEY = 'libbitcoinNativeWalletSatoshis';
const WALLET_SATOSHIS_KEY = 'libbitcoinNativeWalletUnit';
const SEARCH_LIMIT = 1_000_000;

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

// The account descriptors collapsed in this tab.
export function loadCollapsed(storage: Storage | null = tabStorage()): string[] {
  try {
    const parsed: unknown = JSON.parse(storage?.getItem(COLLAPSED_KEY) ?? '[]');
    return z.array(z.string()).catch([]).parse(parsed);
  } catch {
    return [];
  }
}

export function saveCollapsed(collapsed: readonly string[], storage: Storage | null = tabStorage()): void {
  try {
    storage?.setItem(COLLAPSED_KEY, JSON.stringify(collapsed));
  } catch {
    // Storage may be disabled; the accounts then reopen expanded.
  }
}

// The account descriptors shown in satoshis in this tab.
export function loadSatoshis(storage: Storage | null = tabStorage()): string[] {
  try {
    const parsed: unknown = JSON.parse(storage?.getItem(SATOSHIS_KEY) ?? '[]');
    return z.array(z.string()).catch([]).parse(parsed);
  } catch {
    return [];
  }
}

export function saveSatoshis(satoshis: readonly string[], storage: Storage | null = tabStorage()): void {
  try {
    storage?.setItem(SATOSHIS_KEY, JSON.stringify(satoshis));
  } catch {
    // Storage may be disabled; the accounts then reopen in the coin unit.
  }
}

// Whether the wallet balance is shown in satoshis in this tab.
export function loadWalletSatoshis(storage: Storage | null = tabStorage()): boolean {
  try {
    return storage?.getItem(WALLET_SATOSHIS_KEY) === 'satoshis';
  } catch {
    return false;
  }
}

export function saveWalletSatoshis(inSatoshis: boolean, storage: Storage | null = tabStorage()): void {
  try {
    storage?.setItem(WALLET_SATOSHIS_KEY, inSatoshis ? 'satoshis' : 'coins');
  } catch {
    // Storage may be disabled; the wallet then reopens in the coin unit.
  }
}

/** The satoshi-unit accounts with each of the given accounts set to one unit. */
export function setUnits(satoshis: readonly string[], accounts: readonly string[], inSatoshis: boolean): string[] {
  const others = satoshis.filter((item) => !accounts.some((account) => sameAccount(item, account)));
  return inSatoshis ? [...others, ...accounts] : others;
}

/** Whether an account is among the satoshi-unit accounts, a checksum aside. */
export function inSatoshiUnits(satoshis: readonly string[], account: string): boolean {
  return satoshis.some((item) => sameAccount(item, account));
}

/** The list with an item removed if present, else added. */
export function toggleItem(items: readonly string[], item: string): string[] {
  return items.includes(item) ? items.filter((other) => other !== item) : [...items, item];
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

/** The message a wallet opened by the admin site posts to its opener. */
export const WALLET_READY = 'libbitcoin-wallet-ready';

/** The message the admin site answers with, its configured accounts. */
export const WALLET_ACCOUNTS = 'libbitcoin-wallet-accounts';

const walletAccountsSchema = z.object({
  type: z.literal(WALLET_ACCOUNTS),
  accounts: z.array(z.string()),
});

/** The account descriptors of a wallet accounts message, or null. */
export function postedAccounts(data: unknown): string[] | null {
  const parsed = walletAccountsSchema.safeParse(data);
  return parsed.success ? parsed.data.accounts : null;
}

/** The accounts with each added descriptor not already among them appended. */
export function addAccounts(accounts: readonly string[], added: readonly string[]): string[] {
  const next = [...accounts];
  for (const account of added.map((item) => item.trim())) {
    if (account && !next.some((item) => sameAccount(item, account))) next.push(account);
  }
  return next;
}

/** Whether two descriptors are the same account, a checksum aside. */
export function sameAccount(left: string, right: string): boolean {
  return left.split('#')[0] === right.split('#')[0];
}

/** A descriptor with each long key or address shortened, as an account name. */
/** True if the descriptor is of a silent payment account (bip392). */
export function isSilentAccount(descriptor: string): boolean {
  return descriptor.startsWith('sp(');
}

export function accountName(descriptor: string): string {
  return descriptor.replace(/[A-Za-z0-9]{63,}/gu, (key) => `${key.slice(0, 8)}…${key.slice(-8)}`);
}

export function walletTarget(descriptor: string, turbo = true): string {
  return `/v1/account/${encodeURIComponent(descriptor)}/subscribe?format=data${turbo ? '' : '&turbo=false'}`;
}

/** The native target that ends the subscription of an account descriptor. */
export function walletStopTarget(descriptor: string): string {
  return `/v1/account/${encodeURIComponent(descriptor)}/subscribe?stop=true`;
}

// A frame as an account, an account update, another notification, an empty
// response or an error.
export function parseFrame(text: string): WalletFrame {
  try {
    if (text.trim() === '') return { kind: 'none' };

    const value: unknown = JSON.parse(text);
    if (typeof value === 'object' && value !== null && 'notify' in value) {
      const update = updateSchema.safeParse(value);
      if (!update.success) return { kind: 'notice' };

      const { removed, ...account } = update.data.data;
      return { kind: 'update', account, removed };
    }

    const account = accountSchema.safeParse(value);
    if (account.success) return { kind: 'account', account: account.data };
  } catch {
    // Error responses are text.
  }
  return { kind: 'error', text: text.trim() || 'Unexpected response.' };
}

const HEX = Array.from({ length: 256 }, (_, byte) => byte.toString(16).padStart(2, '0'));
const HEX_CODES = HEX.flatMap((pair) => [pair.charCodeAt(0), pair.charCodeAt(1)]);
const HASH_SIZE = 32;
const UNCONFIRMED = 0xffff_ffff;

// The account of the node's binary account resource, each input spending a
// tx of the account sharing that tx's hash.
export function decodeAccount(buffer: ArrayBuffer): WalletAccount {
  const bytes = new Uint8Array(buffer);
  const view = new DataView(buffer);
  const text = new TextDecoder();
  let at = 0;
  const take = (size: number) => {
    if (at + size > bytes.length) throw new RangeError('The account data is truncated.');
    const start = at;
    at += size;
    return start;
  };
  const byte = () => bytes[take(1)];
  const word = () => view.getUint32(take(4), true);
  const variable = () => {
    const prefix = byte();
    if (prefix < 0xfd) return prefix;
    if (prefix === 0xfd) return view.getUint16(take(2), true);
    if (prefix === 0xfe) return word();
    const start = take(8);
    return view.getUint32(start, true) + view.getUint32(start + 4, true) * 2 ** 32;
  };
  const string = () => {
    const size = variable();
    const start = take(size);
    return text.decode(bytes.subarray(start, start + size));
  };
  const codes = new Array<number>(2 * HASH_SIZE);
  const hash = () => {
    const start = take(HASH_SIZE);
    for (let index = 0; index < HASH_SIZE; index++) {
      const byte = bytes[start + HASH_SIZE - 1 - index];
      codes[2 * index] = HEX_CODES[2 * byte];
      codes[2 * index + 1] = HEX_CODES[2 * byte + 1];
    }
    return String.fromCharCode.apply(null, codes);
  };
  const hashes = () => Array.from({ length: variable() }, hash);

  const descriptor = string();
  const height = word();
  const branches = Array.from({ length: variable() }, () => {
    const branch = string();
    const nextIndex = word();
    const nextAddress = string();
    return { descriptor: branch, next_index: nextIndex, next_address: nextAddress || null, used: variable() };
  });

  const keys = variable();
  take(keys * HASH_SIZE);
  const key = () => {
    if (variable() >= keys) throw new RangeError('The account data names an unknown key.');
  };

  const count = variable();
  const txs: WalletTx[] = [];
  const linked: { hash: string }[] = [];
  const links: number[] = [];
  for (let index = 0; index < count; index++) {
    const txHash = hash();
    const txHeight = word();
    const position = variable();
    const time = word();
    const coinbase = byte() !== 0;
    const outputs: WalletTx['outputs'] = [];
    for (let remaining = variable(); remaining > 0; remaining--) {
      outputs.push({ index: variable(), value: variable() });
      key();
    }
    const inputs: WalletTx['inputs'] = [];
    for (let remaining = variable(); remaining > 0; remaining--) {
      const tx = variable();
      if (tx > count) throw new RangeError('The account data names an unknown tx.');
      const input = { hash: tx === 0 ? hash() : '', index: variable(), value: variable() };
      if (tx !== 0) {
        linked.push(input);
        links.push(tx - 1);
      }
      key();
      inputs.push(input);
    }
    txs.push({
      hash: txHash,
      height: txHeight === UNCONFIRMED ? null : txHeight,
      position,
      time,
      coinbase,
      outputs,
      inputs,
    });
  }

  linked.forEach((input, index) => {
    input.hash = txs[links[index]].hash;
  });

  const conflicts = Array.from({ length: variable() }, () => {
    const complete = byte() !== 0;
    const exact = byte() !== 0;
    const pessimistic = hashes();
    const optimistic = hashes();
    const expected = hashes();
    const members = Array.from({ length: variable() }, () => ({
      hash: hash(),
      inputs: Array.from({ length: variable() }, () => ({ hash: hash(), index: variable(), value: variable() })),
    }));
    return { complete, exact, pessimistic, optimistic, expected, txs: members };
  });

  if (at !== bytes.length) throw new RangeError('The account data has trailing bytes.');
  return { descriptor, height, branches, txs, conflicts };
}

// Satoshis as coins, to the satoshi.
export function formatCoins(satoshis: number): string {
  const magnitude = Math.abs(satoshis);
  const whole = Math.floor(magnitude / SATOSHIS);
  const fraction = String(magnitude % SATOSHIS).padStart(8, '0');
  return `${satoshis < 0 ? '−' : ''}${whole.toLocaleString()}.${fraction}`;
}

/** The unit of an amount shown in satoshis, test networks prefixed as the coin unit. */
export function satoshiUnit(unit: string): string {
  return unit.startsWith('t') ? 'tSAT' : 'SAT';
}

/** An amount of satoshis, in satoshis or else in the coin unit. */
export function formatAmount(satoshis: number, inSatoshis: boolean): string {
  return inSatoshis ? `${satoshis < 0 ? '−' : ''}${Math.abs(satoshis).toLocaleString()}` : formatCoins(satoshis);
}

// The currency unit of the coin on the network, test networks prefixed.
export function coinUnit(coin: string, network: string | undefined): string {
  const unit = coin.toLowerCase() === 'litecoin' ? 'LTC' : 'BTC';
  return network === 'mainnet' ? unit : `t${unit}`;
}

// An account as updated: its height and branches replaced, each changed tx
// in place of any it has by that hash and each removed tx dropped.
export function mergeAccount(
  account: WalletAccount,
  update: WalletAccount,
  removed: readonly WalletRemoval[]
): WalletAccount {
  const changed = new Map(update.txs.map((tx) => [tx.hash, tx]));
  const dropped = new Set(removed.map((removal) => removal.hash));
  const txs: WalletTx[] = [];
  for (const tx of account.txs) {
    const replaced = changed.get(tx.hash);
    if (replaced === undefined && dropped.has(tx.hash)) continue;
    txs.push(replaced ?? tx);
    changed.delete(tx.hash);
  }
  txs.push(...changed.values());
  return { ...update, txs };
}

/** The accounts with an update merged into the account it is of, if opened. */
export function mergeAccounts(
  accounts: Readonly<Record<string, WalletAccount>>,
  update: WalletAccount,
  removed: readonly WalletRemoval[]
): Record<string, WalletAccount> {
  const account = accounts[update.descriptor];
  return account ? { ...accounts, [update.descriptor]: mergeAccount(account, update, removed) } : { ...accounts };
}

const pointOf = (input: { hash: string; index: number }) => `${input.hash}:${String(input.index)}`;

// The txs of all accounts, each tx once with the outputs and inputs of every
// account it touches.
export function walletTxs(accounts: readonly WalletAccount[]): WalletTx[] {
  const txs = new Map<string, WalletTx>();
  const merged = new Set<string>();
  for (const account of accounts) {
    for (const tx of account.txs) {
      let known = txs.get(tx.hash);
      if (!known) {
        txs.set(tx.hash, tx);
        continue;
      }

      if (!merged.has(tx.hash)) {
        known = { ...known, outputs: [...known.outputs], inputs: [...known.inputs] };
        txs.set(tx.hash, known);
        merged.add(tx.hash);
      }

      const outputs = new Set(known.outputs.map((output) => output.index));
      const inputs = new Set(known.inputs.map(pointOf));
      known.outputs.push(...tx.outputs.filter((output) => !outputs.has(output.index)));
      known.inputs.push(...tx.inputs.filter((input) => !inputs.has(pointOf(input))));
    }
  }
  return [...txs.values()];
}

// The conflicts of all accounts, each once.
export function walletConflicts(accounts: readonly WalletAccount[]): WalletConflict[] {
  const conflicts = new Map<string, WalletConflict>();
  for (const account of accounts)
    for (const conflict of account.conflicts) conflicts.set(conflict.txs.map((tx) => tx.hash).join(), conflict);
  return [...conflicts.values()];
}

interface PendingNode {
  hash: string;
  amount: number;
  parents: string[];
  points: string[];
  conflicted: boolean;
}

interface Bound {
  value: number;
  txs: Set<string> | null;
}

// The pending txs of the entries and conflicts, each after its pending
// parents, with its value to the wallet.
function pendingNodes(entries: readonly WalletEntry[], conflicts: readonly WalletConflict[]): PendingNode[] {
  const amounts = new Map<string, number>();
  const inputs = new Map<string, Map<string, string>>();
  const add = (hash: string, spends: readonly { hash: string; index: number }[]) => {
    const known = inputs.get(hash) ?? new Map<string, string>();
    for (const input of spends) known.set(pointOf(input), input.hash);
    inputs.set(hash, known);
  };

  for (const entry of entries)
    if (entry.tx.height === null) {
      amounts.set(entry.tx.hash, entry.amount);
      add(entry.tx.hash, entry.tx.inputs);
    }

  const conflicted = new Set<string>();
  for (const conflict of conflicts)
    for (const tx of conflict.txs) {
      conflicted.add(tx.hash);
      add(tx.hash, tx.inputs);
    }

  const pending = [...inputs].map(([hash, spends]) => ({
    hash,
    amount: amounts.get(hash) ?? 0,
    parents: [...new Set(spends.values())].filter((parent) => inputs.has(parent)),
    points: [...spends.keys()],
    conflicted: conflicted.has(hash),
  }));

  const listed = new Set<string>();
  const ordered: PendingNode[] = [];
  while (pending.length > 0) {
    const ready = pending.findIndex((node) => node.parents.every((parent) => listed.has(parent)));
    const [next] = pending.splice(Math.max(ready, 0), 1);
    listed.add(next.hash);
    ordered.push(next);
  }
  return ordered;
}

// The pending txs linked by spends or a spent coin, each group in order.
function pendingGroups(nodes: readonly PendingNode[]): PendingNode[][] {
  const parent = new Map(nodes.map((node) => [node.hash, node.hash]));
  const root = (hash: string) => {
    let top = hash;
    for (let next = parent.get(top); next !== undefined && next !== top; next = parent.get(top)) top = next;
    return top;
  };

  const spenders = new Map<string, string>();
  for (const node of nodes) {
    const links = [...node.parents, ...node.points.flatMap((point) => spenders.get(point) ?? [])];
    for (const link of links) parent.set(root(link), root(node.hash));
    for (const point of node.points) spenders.set(point, node.hash);
  }

  const groups = new Map<string, PendingNode[]>();
  for (const node of nodes) {
    const key = root(node.hash);
    const group = groups.get(key);
    if (group) group.push(node);
    else groups.set(key, [node]);
  }
  return [...groups.values()];
}

// The txs of an ordered group that confirm in its outcome of most value (of
// least for a negative sign), each with its pending parents and no two
// spending one coin. A search cut short gives no txs and a bound as value.
function extreme(group: readonly PendingNode[], sign: 1 | -1): Bound {
  const ahead = new Array<number>(group.length + 1).fill(0);
  for (let at = group.length - 1; at >= 0; at--) ahead[at] = ahead[at + 1] + Math.max(sign * group[at].amount, 0);

  const chosen = new Set<string>();
  const spent = new Set<string>();
  let top = 0;
  let found: string[] = [];
  let visits = 0;
  const visit = (at: number, score: number): void => {
    if (++visits > SEARCH_LIMIT || score + ahead[at] <= top) return;
    if (at === group.length) {
      top = score;
      found = [...chosen];
      return;
    }

    const node = group[at];
    if (node.parents.every((hash) => chosen.has(hash)) && node.points.every((point) => !spent.has(point))) {
      chosen.add(node.hash);
      for (const point of node.points) spent.add(point);
      visit(at + 1, score + sign * node.amount);
      for (const point of node.points) spent.delete(point);
      chosen.delete(node.hash);
    }
    visit(at + 1, score);
  };

  visit(0, 0);
  return visits > SEARCH_LIMIT ? { value: sign * ahead[0], txs: null } : { value: sign * top, txs: new Set(found) };
}

// The outcomes of most and of least value of all pending txs.
function pendingBounds(nodes: readonly PendingNode[]): { best: Bound; worst: Bound } {
  const sum = (bounds: readonly Bound[]): Bound => ({
    value: bounds.reduce((total, bound) => total + bound.value, 0),
    txs: bounds.every((bound) => bound.txs !== null) ? new Set(bounds.flatMap((bound) => [...(bound.txs ?? [])])) : null,
  });

  const groups = pendingGroups(nodes);
  return { best: sum(groups.map((group) => extreme(group, 1))), worst: sum(groups.map((group) => extreme(group, -1))) };
}

// The pending txs that confirm when those of each conflict picked confirm,
// with every pending tx of no conflict, each only if its pending parents
// confirm. Null if an outcome of a conflict is not given.
function confirming(
  nodes: readonly PendingNode[],
  conflicts: readonly WalletConflict[],
  pick: (conflict: WalletConflict) => readonly string[] | null
): Set<string> | null {
  const picked = conflicts.map(pick);
  if (picked.some((txs) => txs === null)) return null;

  const resolved = new Set(picked.flatMap((txs) => txs ?? []));
  const confirms = new Set<string>();
  for (const node of nodes)
    if ((!node.conflicted || resolved.has(node.hash)) && node.parents.every((parent) => confirms.has(parent)))
      confirms.add(node.hash);
  return confirms;
}

const optimistic = (conflict: WalletConflict) => (conflict.exact ? conflict.optimistic : null);
const pessimistic = (conflict: WalletConflict) => (conflict.exact ? conflict.pessimistic : null);
const expected = (conflict: WalletConflict) => conflict.expected;

// The outcomes of the pending txs of the entries, most value first, each
// listing its txs in the order of the entries, outcomes alike once.
export function walletOutcomes(entries: readonly WalletEntry[], conflicts: readonly WalletConflict[] = []): WalletOutcome[] {
  const nodes = pendingNodes(entries, conflicts);
  const { best, worst } = pendingBounds(nodes);
  const pending = entries.filter((entry) => entry.tx.height === null);
  const outcomes = new Map<string, WalletOutcome>();
  const add = (txs: ReadonlySet<string> | null, kind: OutcomeKind) => {
    if (txs === null) return;
    const listed = pending.filter((entry) => txs.has(entry.tx.hash));
    const key = listed.map((entry) => entry.tx.hash).join();
    const known = outcomes.get(key);
    if (known) known.kinds.push(kind);
    else
      outcomes.set(key, {
        txs: listed.map((entry) => entry.tx.hash),
        value: listed.reduce((total, entry) => total + entry.amount, 0),
        kinds: [kind],
      });
  };

  add(best.txs, 'ceiling');
  add(confirming(nodes, conflicts, optimistic), 'optimistic');
  add(confirming(nodes, conflicts, expected), 'expected');
  add(confirming(nodes, conflicts, pessimistic), 'pessimistic');
  add(worst.txs, 'floor');
  return [...outcomes.values()].sort((a, b) => b.value - a.value);
}

/** The names of an outcome: max and min only under conflict, and a bound at
 * the confirmed balance named as the confirmed balance. */
export function outcomeNames(outcome: WalletOutcome, conflicted: boolean): OutcomeName[] {
  const kinds = outcome.kinds.filter((kind) => conflicted || (kind !== 'optimistic' && kind !== 'pessimistic'));
  if (outcome.value !== 0) return kinds;
  return ['confirmed', ...kinds.filter((kind) => kind !== 'ceiling' && kind !== 'floor')];
}

/** An output of an account that no confirmed tx spends. */
export interface WalletUnspent {
  hash: string;
  index: number;
  value: number;
  height: number | null;
  spending: boolean;
}

/** The outputs of the txs of an account that no confirmed tx spends, each
 * marked if a pending tx spends it, most recent receipt first. */
export function walletUnspent(account: WalletAccount): WalletUnspent[] {
  const spent = new Map<string, number | number[]>();
  const spending = new Map<string, number | number[]>();
  for (const tx of account.txs)
    for (const input of tx.inputs) {
      const points = tx.height === null ? spending : spent;
      const indexes = points.get(input.hash);
      if (indexes === undefined) points.set(input.hash, input.index);
      else if (typeof indexes === 'number') points.set(input.hash, [indexes, input.index]);
      else indexes.push(input.index);
    }

  const has = (points: Map<string, number | number[]>, hash: string, index: number) => {
    const indexes = points.get(hash);
    return typeof indexes === 'number' ? indexes === index : (indexes?.includes(index) ?? false);
  };
  const unspent: WalletUnspent[] = [];
  for (const tx of account.txs)
    for (const output of tx.outputs)
      if (!has(spent, tx.hash, output.index))
        unspent.push({
          hash: tx.hash,
          index: output.index,
          value: output.value,
          height: tx.height,
          spending: has(spending, tx.hash, output.index),
        });

  return unspent.sort((a, b) => (b.height ?? Infinity) - (a.height ?? Infinity) || a.hash.localeCompare(b.hash) || a.index - b.index);
}

// Each tx with its net amount to the wallet and its status. Pending txs of a
// conflict are expected if they confirm in the outcome the template chooses,
// and pending txs that do not are conflicting.
export function walletEntries(txs: readonly WalletTx[], height: number, conflicts: readonly WalletConflict[] = []): WalletEntry[] {
  const conflicted = new Set(conflicts.flatMap((conflict) => conflict.txs.map((tx) => tx.hash)));
  const entries: WalletEntry[] = txs.map((tx) => {
    const received = tx.outputs.reduce((sum, output) => sum + output.value, 0);
    const sent = tx.inputs.reduce((sum, input) => sum + input.value, 0);
    const confirmations = tx.height === null ? 0 : height - tx.height + 1;
    const status: TxStatus =
      tx.height === null
        ? 'pending'
        : tx.coinbase && confirmations < COINBASE_MATURITY
          ? 'immature'
          : 'confirmed';
    return { tx, amount: received - sent, confirmations, status };
  });

  const confirms = confirming(pendingNodes(entries, conflicts), conflicts, expected) ?? new Set<string>();
  for (const entry of entries)
    if (entry.status === 'pending')
      entry.status = !confirms.has(entry.tx.hash) ? 'conflicting' : conflicted.has(entry.tx.hash) ? 'expected' : 'pending';

  return chronological(entries).reverse();
}

// Confirmed by height and position, then pending by arrival, each after its
// funders.
function chronological(entries: readonly WalletEntry[]): WalletEntry[] {
  const confirmed = entries
    .filter((entry) => entry.tx.height !== null)
    .sort((a, b) => (a.tx.height ?? 0) - (b.tx.height ?? 0) || a.tx.position - b.tx.position);
  const pending = entries
    .filter((entry) => entry.tx.height === null)
    .sort((a, b) => a.tx.time - b.tx.time || a.tx.hash.localeCompare(b.tx.hash));
  const unlisted = new Set(pending.map((entry) => entry.tx.hash));
  const ordered = confirmed;
  while (pending.length > 0) {
    const index = pending.findIndex((entry) => !entry.tx.inputs.some((input) => unlisted.has(input.hash)));
    const [next] = pending.splice(index, 1);
    unlisted.delete(next.tx.hash);
    ordered.push(next);
  }
  return ordered;
}

/** Whether a balance holds unconfirmed or immature value. */
export function isTainted(balance: WalletBalance): boolean {
  return balance.immature !== 0 || balance.ceiling !== 0 || balance.floor !== 0;
}

// The balance of accounts, each tx once, whether tainted, and the time of
// their latest tx.
export function walletSummary(accounts: readonly WalletAccount[]): { balance: number; tainted: boolean; latest: number | null } {
  const height = accounts.reduce((top, account) => Math.max(top, account.height), 0);
  const conflicts = walletConflicts(accounts);
  const entries = walletEntries(walletTxs(accounts), height, conflicts);
  const balance = walletBalance(entries, conflicts);
  const latest = entries.reduce((time, entry) => Math.max(time, entry.tx.time), 0);
  return { balance: balance.confirmed + balance.immature, tainted: isTainted(balance), latest: latest > 0 ? latest : null };
}

/** The spends of a coin, by row: the coin's row if listed, else its point if
 * contested, its lane, whether conflicting txs spend it, and those of them not
 * listed. */
export interface SpendGroup {
  coin: number | null;
  point: string | null;
  spends: number[];
  lane: number;
  contested: boolean;
  outside: string[];
}

// The spends of each listed coin, by row, and of each unlisted coin that
// conflicting txs spend, each starting above the limit row. The spends of a
// coin share a lane, the lowest free over their span.
export function spendGroups(
  rows: readonly WalletEntry[],
  conflicts: readonly WalletConflict[] = [],
  limit = Infinity
): SpendGroup[] {
  const indexes = new Map<string, number>();
  rows.forEach((entry, index) => indexes.set(entry.tx.hash, index));
  const rivals = new Map<string, Set<string>>();
  for (const conflict of conflicts)
    for (const tx of conflict.txs)
      for (const input of tx.inputs) rivals.set(pointOf(input), (rivals.get(pointOf(input)) ?? new Set()).add(tx.hash));
  const contested = [...rivals].filter(([, txs]) => txs.size > 1);

  const coins: number[] = [];
  const spenders: number[] = [];
  const first = new Int32Array(rows.length).fill(-1);
  rows.forEach((entry, spend) => {
    for (const input of entry.tx.inputs) {
      const coin = indexes.get(input.hash);
      if (coin === undefined) continue;
      coins.push(coin);
      spenders.push(spend);
      if (first[coin] < 0) first[coin] = spend;
    }
  });

  const spends = new Map<number, Set<number>>();
  coins.forEach((coin, at) => {
    if (Math.min(coin, first[coin]) < limit)
      spends.set(coin, (spends.get(coin) ?? new Set()).add(spenders[at]));
  });

  const unlisted = (txs: Set<string>) => [...txs].filter((hash) => !indexes.has(hash));
  const listed = [...spends].map(([coin, set]) => {
    const points = contested.filter(([point]) => point.startsWith(`${rows[coin].tx.hash}:`));
    const outside = [...new Set(points.flatMap(([, txs]) => unlisted(txs)))];
    return { coin, point: null, spends: [...set], contested: points.length > 0, outside };
  });
  const others = contested.flatMap(([point, txs]) => {
    if (indexes.has(point.slice(0, point.lastIndexOf(':')))) return [];
    const found = [...txs].flatMap((hash) => {
      const row = indexes.get(hash);
      return row === undefined ? [] : [row];
    });
    return found.length === 0 ? [] : [{ coin: null, point, spends: found, contested: true, outside: unlisted(txs) }];
  });

  const span = (group: { coin: number | null; spends: number[] }) => [...group.spends, ...(group.coin === null ? [] : [group.coin])];
  const ends: number[] = [];
  return [...listed, ...others]
    .map((group) => ({ ...group, top: Math.min(...span(group)), bottom: Math.max(...span(group)) }))
    .filter((group) => group.top < limit)
    .sort((a, b) => a.top - b.top || a.bottom - b.bottom)
    .map(({ top, bottom, ...group }) => {
      let lane = ends.findIndex((end) => end < top);
      if (lane < 0) lane = ends.push(bottom) - 1;
      else ends[lane] = bottom;
      return { ...group, lane };
    });
}

// The balance after each entry, from the last entry up, conflicting
// entries without one as at most one of each conflicting set can confirm.
export function runningTotals(entries: readonly WalletEntry[]): (number | null)[] {
  const totals: (number | null)[] = new Array<number | null>(entries.length).fill(null);
  let total = 0;
  for (let index = entries.length - 1; index >= 0; index--) {
    const entry = entries[index];
    if (entry.status === 'conflicting') continue;
    total += entry.amount;
    totals[index] = total;
  }
  return totals;
}

// Confirmed and immature from the chain; what the pending txs add in each
// outcome, max and min null if the pool does not weigh every outcome.
export function walletBalance(entries: readonly WalletEntry[], conflicts: readonly WalletConflict[] = []): WalletBalance {
  const sum = (status: TxStatus) =>
    entries.filter((entry) => entry.status === status).reduce((total, entry) => total + entry.amount, 0);

  const nodes = pendingNodes(entries, conflicts);
  const { best, worst } = pendingBounds(nodes);
  const value = (txs: ReadonlySet<string> | null) =>
    txs === null ? null : entries.filter((entry) => txs.has(entry.tx.hash)).reduce((total, entry) => total + entry.amount, 0);

  return {
    confirmed: sum('confirmed'),
    immature: sum('immature'),
    ceiling: best.value,
    optimistic: value(confirming(nodes, conflicts, optimistic)),
    expected: sum('pending') + sum('expected'),
    pessimistic: value(confirming(nodes, conflicts, pessimistic)),
    floor: worst.value,
  };
}

export interface WalletNotice {
  title: string;
  body: string;
}

const NOTICE_LINES = 3;

// A browser notice of an account update, null if it changes nothing.
export function updateNotice(
  update: WalletAccount,
  removed: readonly WalletRemoval[],
  unit: string
): WalletNotice | null {
  const lines = [
    ...update.txs.map((tx) => {
      const amount =
        tx.outputs.reduce((total, output) => total + output.value, 0) -
        tx.inputs.reduce((total, input) => total + input.value, 0);
      const verb = amount < 0 ? 'Sent' : 'Received';
      const state = tx.height === null ? 'pending' : `confirmed at ${tx.height.toLocaleString()}`;
      return `${verb} ${formatCoins(Math.abs(amount))} ${unit}, ${state}`;
    }),
    ...removed.map((removal) => `Dropped ${accountName(removal.hash)}, ${removal.reason}`),
  ];
  if (lines.length === 0) return null;

  const more = lines.length - NOTICE_LINES;
  const shown = more > 0 ? [...lines.slice(0, NOTICE_LINES), `and ${String(more)} more`] : lines;
  return { title: `Wallet · ${accountName(update.descriptor)}`, body: shown.join('\n') };
}

export interface AccountFeed {
  /** The accounts to keep subscribed. */
  set: (accounts: readonly string[]) => void;
  /** Subscribe a failed account again. */
  retry: (descriptor: string) => void;
  /** Stop loading an account, as a failure. */
  cancel: (descriptor: string) => void;
  close: () => void;
}

/** The longest an account may take to load before it fails. */
export const SNAPSHOT_TIMEOUT_MS = 600_000;

/** The connections an account may lose while loading before it fails. */
export const SNAPSHOT_ATTEMPTS = 2;

// A refusal of an account as rejected if the account itself is refused,
// otherwise as a failure, either explained.
export function refusal(descriptor: string, text: string): WalletFrame {
  switch (text) {
    case 'Bad Request':
      return { kind: 'rejected', descriptor, text: 'the descriptor is invalid, or its history or subscriptions exceed the limits of the node' };
    case 'Not Implemented':
      return isSilentAccount(descriptor)
        ? { kind: 'failed', descriptor, text: 'This node does not index addresses and silent payments, so it cannot load silent payment accounts.' }
        : { kind: 'failed', descriptor, text: 'This node does not index addresses, so it cannot load accounts.' };
    case 'Not Acceptable':
      return { kind: 'failed', descriptor, text: 'This node does not serve accounts in the binary format of this page.' };
    case 'Internal Server Error':
      return { kind: 'failed', descriptor, text: 'The node failed while loading the account.' };
    default:
      return { kind: 'failed', descriptor, text: `The node did not return the account (${text || 'empty reply'}).` };
  }
}

// The targets that take a channel from the accounts it has subscribed to
// those wanted: each added account subscribed, each dropped one stopped.
export function feedTargets(
  subscribed: readonly string[],
  wanted: readonly string[],
  turbo = true
): { target: string; added?: string }[] {
  return [
    ...wanted.filter((account) => !subscribed.includes(account)).map((added) => ({ target: walletTarget(added, turbo), added })),
    ...subscribed.filter((account) => !wanted.includes(account)).map((dropped) => ({ target: walletStopTarget(dropped) })),
  ];
}

/** The accounts a feed keeps: those held, then the most recently released
 * within the retention time, at most a count of them. */
export function feedAccounts(
  held: ReadonlyMap<string, number>,
  released: ReadonlyMap<string, number>,
  now: number,
  count: number,
  retain: number
): string[] {
  const kept = [...released]
    .filter(([, at]) => now - at < retain)
    .sort((left, right) => right[1] - left[1])
    .slice(0, count)
    .map(([account]) => account);
  return [...held.keys(), ...kept];
}

/** The descriptors of whitespace-separated text, each address as addr(address). */
export function splitAccounts(text: string): string[] {
  return text
    .split(/\s+/u)
    .filter(Boolean)
    .map((item) => (item.includes('(') ? item : `addr(${item})`));
}

// Accounts on a channel of the client's socket, each subscribed once on each
// connection and stopped when dropped, each frame to the listener. An account
// the server refuses is not subscribed again until it is dropped and set, and
// one that fails to load is not subscribed again until retried. An account
// fails to load if its reply is unreadable or refused, if it takes too long,
// if it is canceled, or if the connection closes too often while it loads.
export function openAccountFeed(
  client: Pick<BlockchainClient, 'openChannel'>,
  listener: (frame: WalletFrame) => void,
  status: (phase: WalletPhase) => void,
  turbo: () => boolean = () => true
): AccountFeed {
  let send: SocketSend | undefined;
  let stopped = false;
  let wanted: readonly string[] = [];
  let subscribed: readonly string[] = [];
  let refused: readonly string[] = [];
  let failed: readonly string[] = [];
  const loading = new Map<string, ReturnType<typeof setTimeout>>();
  const losses = new Map<string, number>();

  const settle = (descriptor: string) => {
    const timer = loading.get(descriptor);
    if (timer === undefined) return false;
    clearTimeout(timer);
    loading.delete(descriptor);
    return true;
  };

  const fail = (descriptor: string, text: string) => {
    settle(descriptor);
    failed = [...failed, descriptor];
    if (subscribed.includes(descriptor)) {
      subscribed = subscribed.filter((account) => account !== descriptor);
      send?.(walletStopTarget(descriptor), () => undefined);
    }
    listener({ kind: 'failed', descriptor, text });
  };

  const refuse = (descriptor: string, frame: WalletFrame) => {
    if (frame.kind === 'failed') {
      fail(descriptor, frame.text);
      return;
    }
    subscribed = subscribed.filter((account) => account !== descriptor);
    refused = [...refused, descriptor];
    listener(frame);
  };

  const opened = (account: WalletAccount) => {
    losses.delete(account.descriptor);
    listener({ kind: 'account', account });
  };

  const reply = (added: string) => (text: string) => {
    if (stopped || !settle(added)) return;
    const frame = parseFrame(text);
    if (frame.kind === 'account') opened(frame.account);
    else refuse(added, refusal(added, frame.kind === 'error' ? frame.text : ''));
  };

  const data = (added: string) => (bytes: ArrayBuffer) => {
    if (stopped || !settle(added)) return;
    try {
      opened(decodeAccount(bytes));
    } catch (error) {
      fail(added, `The node's reply for the account could not be read (${error instanceof Error ? error.message : String(error)}).`);
    }
  };

  const sync = () => {
    if (send === undefined) return;
    const allowed = wanted.filter((account) => !refused.includes(account) && !failed.includes(account));
    for (const { target, added } of feedTargets(subscribed, allowed, turbo())) {
      if (added === undefined) {
        send(target, () => undefined);
        continue;
      }
      settle(added);
      loading.set(
        added,
        setTimeout(() => {
          fail(added, `The node did not return the account within ${String(SNAPSHOT_TIMEOUT_MS / 60_000)} minutes.`);
        }, SNAPSHOT_TIMEOUT_MS)
      );
      listener({ kind: 'loading', descriptor: added });
      send(target, reply(added), data(added));
    }
    for (const dropped of subscribed.filter((account) => !allowed.includes(account))) settle(dropped);
    subscribed = allowed;
  };

  if (!client.openChannel) {
    status('unavailable');
    return { set: () => undefined, retry: () => undefined, cancel: () => undefined, close: () => undefined };
  }

  status('connecting');
  const leave = client.openChannel({
    open: (sender) => {
      send = sender;
      subscribed = [];
      status('connected');
      sync();
    },
    notify: (text) => {
      const frame = parseFrame(text);
      if (!stopped && (frame.kind === 'update' || frame.kind === 'notice')) listener(frame);
    },
    close: () => {
      send = undefined;
      subscribed = [];
      for (const descriptor of [...loading.keys()]) {
        settle(descriptor);
        const lost = (losses.get(descriptor) ?? 0) + 1;
        losses.set(descriptor, lost);
        if (!stopped && lost >= SNAPSHOT_ATTEMPTS)
          fail(descriptor, 'The connection to the node closed while loading the account, more than once.');
      }
      if (!stopped) status('reconnecting');
    },
  });

  return {
    set: (accounts) => {
      wanted = accounts;
      refused = refused.filter((account) => accounts.includes(account));
      failed = failed.filter((account) => accounts.includes(account));
      sync();
    },
    retry: (descriptor) => {
      failed = failed.filter((account) => account !== descriptor);
      losses.delete(descriptor);
      sync();
    },
    cancel: (descriptor) => {
      if (loading.has(descriptor)) fail(descriptor, 'Loading the account was stopped.');
    },
    close: () => {
      wanted = [];
      sync();
      for (const descriptor of [...loading.keys()]) settle(descriptor);
      stopped = true;
      leave();
    },
  };
}
