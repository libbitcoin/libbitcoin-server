import { z } from 'zod';
import type { BlockchainClient } from '@/lib/api/client';
import type { PoolLease } from '@/lib/api/request-pool';
import { AccountTxs, AccountTxsBuilder, HASH_SIZE, hashText, type WalletTx } from '@/lib/account-txs';

export { AccountTxs, type WalletTx } from '@/lib/account-txs';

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

export type WalletBranch = z.infer<typeof branchSchema>;
export type WalletRemoval = z.infer<typeof removalSchema>;
export type WalletConflict = z.infer<typeof conflictSchema>;

/** An account update: its height, branches and conflicts, and its changed txs. */
export type WalletUpdate = z.infer<typeof accountSchema>;

/** An account: its height, branches and conflicts, and its txs as columns. */
export interface WalletAccount {
  descriptor: string;
  height: number;
  branches: WalletBranch[];
  txs: AccountTxs;
  conflicts: WalletConflict[];
}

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
  | { kind: 'update'; account: WalletUpdate; removed: WalletRemoval[] }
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

const descriptors = z.array(z.string());

// These lists use the same tab lifetime and validation. A blocked store
// or one invalid descriptor list leaves just that preference at its default.
function loadList(key: string, storage: Storage | null): string[] {
  try {
    const value = storage?.getItem(key);
    return value ? descriptors.parse(JSON.parse(value)) : [];
  } catch {
    return [];
  }
}

function saveList(key: string, list: readonly string[], storage: Storage | null): void {
  try {
    storage?.setItem(key, JSON.stringify(list));
  } catch {
    // The in-memory list is still usable if session storage is disabled.
  }
}

export function loadAccounts(storage: Storage | null = tabStorage()): string[] {
  return loadList(STORAGE_KEY, storage);
}

export function saveAccounts(accounts: readonly string[], storage: Storage | null = tabStorage()): void {
  saveList(STORAGE_KEY, accounts, storage);
}

export interface WalletSession {
  isRestored: (descriptor: string) => boolean;
  remove: (descriptor: string) => void;
}

// New entries are saved before the node replies. Remember the descriptors
// restored on entry so a refusal can only remove a new addition.
export function walletSession(accounts: readonly string[], onRemove: (descriptor: string) => void): WalletSession {
  const restored = new Set(accounts);
  return {
    isRestored: (descriptor) => restored.has(descriptor),
    remove: (descriptor) => {
      restored.delete(descriptor);
      onRemove(descriptor);
    },
  };
}

export function loadCollapsed(storage: Storage | null = tabStorage()): string[] {
  return loadList(COLLAPSED_KEY, storage);
}

export function saveCollapsed(collapsed: readonly string[], storage: Storage | null = tabStorage()): void {
  saveList(COLLAPSED_KEY, collapsed, storage);
}

export function loadSatoshis(storage: Storage | null = tabStorage()): string[] {
  return loadList(SATOSHIS_KEY, storage);
}

export function saveSatoshis(satoshis: readonly string[], storage: Storage | null = tabStorage()): void {
  saveList(SATOSHIS_KEY, satoshis, storage);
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
  const changed = new Set(accounts.map((account) => accountKey(account)));
  const others = satoshis.filter((item) => !changed.has(accountKey(item)));
  return inSatoshis ? [...others, ...accounts] : others;
}

/** Whether an account is among the satoshi-unit accounts, a checksum aside. */
export function inSatoshiUnits(satoshis: readonly string[], account: string): boolean {
  const key = accountKey(account);
  return satoshis.some((item) => accountKey(item) === key);
}

/** The list with an item removed if present, else added. */
export function toggleItem(items: readonly string[], item: string): string[] {
  return items.includes(item) ? items.filter((other) => other !== item) : [...items, item];
}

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
  accounts: descriptors,
});

/** The account descriptors of a wallet accounts message, or null. */
export function postedAccounts(data: unknown): string[] | null {
  const parsed = walletAccountsSchema.safeParse(data);
  return parsed.success ? parsed.data.accounts : null;
}

/** The accounts with each added descriptor not already among them appended. */
export function addAccounts(accounts: readonly string[], added: readonly string[]): string[] {
  const next = [...accounts];
  const known = new Set(accounts.map((account) => accountKey(account)));
  for (const item of added) {
    const account = item.trim();
    const key = accountKey(account);
    if (!account || known.has(key)) continue;
    known.add(key);
    next.push(account);
  }
  return next;
}

/** The descriptor without its optional checksum. */
export function accountKey(descriptor: string): string {
  const checksum = descriptor.indexOf('#');
  return checksum === -1 ? descriptor : descriptor.slice(0, checksum);
}

export function sameAccount(left: string, right: string): boolean {
  return accountKey(left) === accountKey(right);
}

/** True if the descriptor is of a silent payment account (bip392). */
export function isSilentAccount(descriptor: string): boolean {
  return descriptor.startsWith('sp(');
}

/** A descriptor with each long key or address shortened, as an account name. */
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
    if (account.success) return { kind: 'account', account: { ...account.data, txs: AccountTxs.from(account.data.txs) } };
  } catch {
    // Error responses are text.
  }
  return { kind: 'error', text: text.trim() || 'Unexpected response.' };
}

const UNCONFIRMED = 0xffff_ffff;

// The account of the node's binary account resource, each input spending a
// tx of the account sharing that tx's hash, its txs read into columns.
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
  const hash = () => hashText(bytes, take(HASH_SIZE));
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
  const builder = new AccountTxsBuilder();
  const links: number[] = [];
  for (let index = 0; index < count; index++) {
    const start = take(HASH_SIZE);
    const txHeight = word();
    const position = variable();
    const time = word();
    const coinbase = byte() !== 0;
    builder.begin(bytes, start, txHeight === UNCONFIRMED ? null : txHeight, position, time, coinbase);
    for (let remaining = variable(); remaining > 0; remaining--) {
      builder.output(variable(), variable());
      key();
    }
    for (let remaining = variable(); remaining > 0; remaining--) {
      const tx = variable();
      if (tx > count) throw new RangeError('The account data names an unknown tx.');
      const coin = tx === 0 ? take(HASH_SIZE) : -1;
      const point = variable();
      const input = builder.input(tx === 0 ? bytes : null, coin, point, variable());
      if (tx !== 0) links.push(input, tx - 1);
      key();
    }
  }
  for (let index = 0; index < links.length; index += 2) builder.link(links[index], links[index + 1]);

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
  return { descriptor, height, branches, txs: builder.build(), conflicts };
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

// An account as updated: its height, branches and conflicts replaced, each
// changed tx in place of any it has by that hash and each removed tx dropped.
export function mergeAccount(
  account: WalletAccount,
  update: WalletUpdate,
  removed: readonly WalletRemoval[]
): WalletAccount {
  const { txs, ...fields } = update;
  return { ...fields, txs: account.txs.merge(txs, new Set(removed.map((removal) => removal.hash))) };
}

/** The accounts with an update merged into the account it is of, if opened. */
export function mergeAccounts(
  accounts: Readonly<Record<string, WalletAccount>>,
  update: WalletUpdate,
  removed: readonly WalletRemoval[]
): Record<string, WalletAccount> {
  const account = accounts[update.descriptor];
  return account ? { ...accounts, [update.descriptor]: mergeAccount(account, update, removed) } : { ...accounts };
}

const pointOf = (input: { hash: string; index: number }) => `${input.hash}:${String(input.index)}`;

// The txs of lists, each tx once with the outputs and inputs of every list
// it is in.
export function walletTxs(lists: readonly (readonly WalletTx[])[]): WalletTx[] {
  const txs = new Map<string, WalletTx>();
  const merged = new Set<string>();
  for (const list of lists) {
    for (const tx of list) {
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

// Consume a private work list in priority order. Normally the first item is
// ready, so advance a cursor instead of shifting the rest of the array.
// For a dependency cycle retain the original first-item fallback.
function parentsFirst<T>(
  pending: T[],
  hash: (item: T) => string,
  blocked: (item: T, remaining: ReadonlySet<string>) => boolean
): T[] {
  const remaining = new Set(pending.map((item) => hash(item)));
  const ordered: T[] = [];
  let first = 0;
  while (first < pending.length) {
    let ready = first;
    while (ready < pending.length && blocked(pending[ready], remaining)) ready += 1;
    if (ready === pending.length) ready = first;
    const next = pending[ready];
    if (ready === first) first += 1;
    else pending.splice(ready, 1);
    remaining.delete(hash(next));
    ordered.push(next);
  }
  return ordered;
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

  return parentsFirst(pending, (node) => node.hash, (node, remaining) =>
    node.parents.some((parent) => remaining.has(parent))
  );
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

// The outcomes of the pending txs of the ledger, most value first, each
// listing its txs in the order of the ledger, outcomes alike once.
export function walletOutcomes(ledger: WalletLedger, conflicts: readonly WalletConflict[] = []): WalletOutcome[] {
  const pending = ledger.pending;
  const nodes = pendingNodes(pending, conflicts);
  const { best, worst } = pendingBounds(nodes);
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

/** The unspent outputs of an account, most recent receipt first, each read
 * as needed. */
export interface WalletUnspents {
  length: number;
  total: number;
  at: (index: number) => WalletUnspent;
}

/** The outputs of the txs of an account that no confirmed tx spends, each
 * marked if a pending tx spends it, most recent receipt first. */
export function walletUnspent(account: WalletAccount): WalletUnspents {
  const { txs } = account;
  const outputs = txs.outStarts[txs.length];
  const spent = new Uint8Array(outputs);
  const funding = txs.funding();
  for (let tx = 0; tx < txs.length; tx++) {
    if (txs.repeats(tx)) continue;
    for (let input = txs.inStarts[tx]; input < txs.inStarts[tx + 1]; input++) {
      const coin = funding[input];
      const output = coin < 0 ? -1 : txs.output(coin, txs.inIndexes[input]);
      if (output >= 0) spent[output] |= txs.height(tx) === null ? 2 : 1;
    }
  }

  const owners = new Int32Array(outputs);
  let count = 0;
  let total = 0;
  for (let tx = 0; tx < txs.length; tx++)
    for (let output = txs.outStarts[tx]; output < txs.outStarts[tx + 1]; output++) {
      owners[output] = tx;
      if (txs.repeats(tx)) spent[output] |= 1;
      else if ((spent[output] & 1) === 0) {
        count++;
        total += txs.outValues[output];
      }
    }

  const order = new Int32Array(count);
  for (let output = 0, at = 0; output < outputs; output++) if ((spent[output] & 1) === 0) order[at++] = output;
  const height = (tx: number) => txs.height(tx) ?? Infinity;
  const hashOrder = (left: number, right: number) => {
    for (let index = HASH_SIZE - 1; index >= 0; index--) {
      const difference = txs.hashes[left * HASH_SIZE + index] - txs.hashes[right * HASH_SIZE + index];
      if (difference !== 0) return difference;
    }
    return 0;
  };
  order.sort((left, right) => {
    const a = owners[left];
    const b = owners[right];
    return height(b) - height(a) || hashOrder(a, b) || txs.outIndexes[left] - txs.outIndexes[right];
  });

  return {
    length: count,
    total,
    at: (index) => {
      const output = order[index];
      const tx = owners[output];
      return {
        hash: txs.hash(tx),
        index: txs.outIndexes[output],
        value: txs.outValues[output],
        height: txs.height(tx),
        spending: (spent[output] & 2) !== 0,
      };
    },
  };
}

const STATUSES: readonly TxStatus[] = ['confirmed', 'immature', 'pending', 'expected', 'conflicting'];

/** The txs of an account as a ledger, most recent first: each row a tx with
 * its net amount to the account and its status, the pending rows also as
 * entries. */
export class WalletLedger {
  readonly length: number;

  constructor(
    readonly txs: AccountTxs,
    readonly height: number,
    private readonly order: Int32Array,
    private readonly rows: Int32Array,
    private readonly statuses: Uint8Array,
    readonly pending: readonly WalletEntry[]
  ) {
    this.length = order.length;
  }

  /** The tx of a row. */
  txAt(row: number): number {
    return this.order[row];
  }

  /** The row of a tx. */
  rowOf(tx: number): number {
    return this.rows[tx];
  }

  status(row: number): TxStatus {
    return STATUSES[this.statuses[this.order[row]]];
  }

  amount(row: number): number {
    return this.txs.amounts[this.order[row]];
  }

  entry(row: number): WalletEntry {
    const tx = this.order[row];
    const height = this.txs.height(tx);
    return {
      tx: this.txs.tx(tx),
      amount: this.txs.amounts[tx],
      confirmations: height === null ? 0 : this.height - height + 1,
      status: STATUSES[this.statuses[tx]],
    };
  }

  /** Every row as an entry. */
  entries(): WalletEntry[] {
    return Array.from({ length: this.length }, (_, row) => this.entry(row));
  }
}

// The txs as a ledger, each with its net amount to the wallet and its status.
// Pending txs of a conflict are expected if they confirm in the outcome the
// template chooses, and pending txs that do not are conflicting.
export function walletEntries(
  txs: AccountTxs | readonly WalletTx[],
  height: number,
  conflicts: readonly WalletConflict[] = []
): WalletLedger {
  const store = txs instanceof AccountTxs ? txs : AccountTxs.from(txs);
  const statuses = new Uint8Array(store.length);
  const order = new Int32Array(store.length);
  let confirmed = 0;
  const pending: WalletEntry[] = [];
  const pendingTx = new Map<string, number>();
  for (let tx = 0; tx < store.length; tx++) {
    if (store.repeats(tx)) continue;
    const at = store.height(tx);
    if (at === null) {
      const entry: WalletEntry = { tx: store.tx(tx), amount: store.amounts[tx], confirmations: 0, status: 'pending' };
      pending.push(entry);
      pendingTx.set(entry.tx.hash, tx);
      continue;
    }
    order[confirmed++] = tx;
    statuses[tx] = store.coinbases[tx] !== 0 && height - at + 1 < COINBASE_MATURITY ? 1 : 0;
  }
  order
    .subarray(0, confirmed)
    .sort((a, b) => store.heights[a] - store.heights[b] || store.positions[a] - store.positions[b]);

  const conflicted = new Set(conflicts.flatMap((conflict) => conflict.txs.map((tx) => tx.hash)));
  const confirms = confirming(pendingNodes(pending, conflicts), conflicts, expected) ?? new Set<string>();
  for (const entry of pending)
    entry.status = !confirms.has(entry.tx.hash) ? 'conflicting' : conflicted.has(entry.tx.hash) ? 'expected' : 'pending';

  const arrived = chronological(pending);
  arrived.forEach((entry, index) => {
    const tx = pendingTx.get(entry.tx.hash) ?? 0;
    order[confirmed + index] = tx;
    statuses[tx] = STATUSES.indexOf(entry.status);
  });

  const listed = order.subarray(0, confirmed + arrived.length).reverse();
  const rows = new Int32Array(store.length);
  listed.forEach((tx, row) => {
    rows[tx] = row;
  });
  return new WalletLedger(store, height, listed, rows, statuses, arrived.reverse());
}

// Pending by arrival, each after its funders.
function chronological(entries: readonly WalletEntry[]): WalletEntry[] {
  const pending = [...entries].sort((a, b) => a.tx.time - b.tx.time || a.tx.hash.localeCompare(b.tx.hash));
  return parentsFirst(pending, (entry) => entry.tx.hash, (entry, remaining) =>
    entry.tx.inputs.some((input) => remaining.has(input.hash))
  );
}

/** Whether a balance holds unconfirmed or immature value. */
export function isTainted(balance: WalletBalance): boolean {
  return balance.immature !== 0 || balance.ceiling !== 0 || balance.floor !== 0;
}

// The balance of accounts, each tx once, whether tainted, and the time of
// their latest tx.
export function walletSummary(accounts: readonly WalletAccount[]): { balance: number; tainted: boolean; latest: number | null } {
  const height = accounts.reduce((top, account) => Math.max(top, account.height), 0);
  let held = 0;
  let immature = 0;
  let latest = 0;
  const pending: WalletTx[][] = [];
  accounts.forEach((account, index) => {
    const { txs } = account;
    const earlier = accounts.slice(0, index).map((other) => other.txs);
    const unconfirmed: WalletTx[] = [];
    for (let tx = 0; tx < txs.length; tx++) {
      if (txs.repeats(tx)) continue;
      latest = Math.max(latest, txs.times[tx]);
      const at = txs.height(tx);
      if (at === null) {
        unconfirmed.push(txs.tx(tx));
        continue;
      }

      let amount = txs.amounts[tx];
      const copies = earlier.flatMap((other) => {
        const copy = other.findAt(txs.hashes, tx * HASH_SIZE);
        return copy < 0 ? [] : [{ other, copy }];
      });
      if (copies.length > 0) {
        amount = 0;
        for (let output = txs.outStarts[tx]; output < txs.outStarts[tx + 1]; output++)
          if (copies.every(({ other, copy }) => other.output(copy, txs.outIndexes[output]) < 0)) amount += txs.outValues[output];
        for (let input = txs.inStarts[tx]; input < txs.inStarts[tx + 1]; input++)
          if (copies.every(({ other, copy }) => !spends(other, copy, txs, input))) amount -= txs.inValues[input];
      }
      held += amount;
      if (txs.coinbases[tx] !== 0 && height - at + 1 < COINBASE_MATURITY) immature += amount;
    }
    pending.push(unconfirmed);
  });

  const conflicts = walletConflicts(accounts);
  const balance = walletBalance(walletEntries(walletTxs(pending), height, conflicts), conflicts);
  return {
    balance: held,
    tainted: isTainted({ ...balance, immature }),
    latest: latest > 0 ? latest : null,
  };
}

// Whether a tx of an account spends the coin of an input of another.
function spends(account: AccountTxs, tx: number, other: AccountTxs, input: number): boolean {
  for (let at = account.inStarts[tx]; at < account.inStarts[tx + 1]; at++) {
    if (account.inIndexes[at] !== other.inIndexes[input]) continue;
    let same = true;
    for (let index = 0; index < HASH_SIZE && same; index++)
      same = account.inHashes[at * HASH_SIZE + index] === other.inHashes[input * HASH_SIZE + index];
    if (same) return true;
  }
  return false;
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

// The spends of each coin of the account, by row, and of each other coin that
// conflicting txs spend, each starting above the limit row, the rows of the
// ledger reversed if oldest first. The spends of a coin share a lane, the
// lowest free over their span.
export function spendGroups(
  ledger: WalletLedger,
  conflicts: readonly WalletConflict[] = [],
  limit = Infinity,
  oldest = false
): SpendGroup[] {
  const { txs } = ledger;
  const last = ledger.length - 1;
  const rowOf = (tx: number) => (oldest ? last - ledger.rowOf(tx) : ledger.rowOf(tx));
  const hashOf = (row: number) => txs.hash(ledger.txAt(oldest ? last - row : row));
  const listedRow = (hash: string) => {
    const tx = txs.find(hash);
    return tx < 0 ? undefined : rowOf(tx);
  };
  const owned = (point: string) => {
    const split = point.lastIndexOf(':');
    const tx = txs.find(point.slice(0, split));
    return tx >= 0 && txs.output(tx, Number(point.slice(split + 1))) >= 0;
  };

  const rivals = new Map<string, Set<string>>();
  for (const conflict of conflicts)
    for (const tx of conflict.txs)
      for (const input of tx.inputs) rivals.set(pointOf(input), (rivals.get(pointOf(input)) ?? new Set()).add(tx.hash));
  const contested = [...rivals].filter(([, members]) => members.size > 1);

  const funding = txs.funding();
  const ours = (input: number) => funding[input] >= 0 && txs.output(funding[input], txs.inIndexes[input]) >= 0;
  const first = new Int32Array(ledger.length).fill(-1);
  for (let tx = 0; tx < txs.length; tx++) {
    if (txs.repeats(tx)) continue;
    const spend = rowOf(tx);
    for (let input = txs.inStarts[tx]; input < txs.inStarts[tx + 1]; input++) {
      if (!ours(input)) continue;
      const coin = rowOf(funding[input]);
      if (first[coin] < 0 || spend < first[coin]) first[coin] = spend;
    }
  }

  const spends = new Map<number, Set<number>>();
  for (let tx = 0; tx < txs.length; tx++) {
    if (txs.repeats(tx)) continue;
    const spend = rowOf(tx);
    for (let input = txs.inStarts[tx]; input < txs.inStarts[tx + 1]; input++) {
      if (!ours(input)) continue;
      const coin = rowOf(funding[input]);
      if (Math.min(coin, first[coin]) < limit) spends.set(coin, (spends.get(coin) ?? new Set()).add(spend));
    }
  }

  const unlisted = (members: Set<string>) => [...members].filter((hash) => listedRow(hash) === undefined);
  const listed = [...spends]
    .sort(([a], [b]) => Math.min(a, first[a]) - Math.min(b, first[b]) || a - b)
    .map(([coin, set]) => {
      const points = contested.filter(([point]) => point.startsWith(`${hashOf(coin)}:`) && owned(point));
      const outside = [...new Set(points.flatMap(([, members]) => unlisted(members)))];
      return { coin, point: null, spends: [...set].sort((a, b) => a - b), contested: points.length > 0, outside };
    });
  const others = contested.flatMap(([point, members]) => {
    if (owned(point)) return [];
    const found = [...members].flatMap((hash) => {
      const row = listedRow(hash);
      return row === undefined ? [] : [row];
    });
    return found.length === 0 ? [] : [{ coin: null, point, spends: found, contested: true, outside: unlisted(members) }];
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

// The balance after each row, from the last row up, conflicting rows without
// one (NaN) as at most one of each conflicting set can confirm.
export function runningTotals(ledger: WalletLedger): Float64Array {
  const totals = new Float64Array(ledger.length).fill(Number.NaN);
  let total = 0;
  for (let row = ledger.length - 1; row >= 0; row--) {
    if (ledger.status(row) === 'conflicting') continue;
    total += ledger.amount(row);
    totals[row] = total;
  }
  return totals;
}

// Confirmed and immature from the chain; what the pending txs add in each
// outcome, max and min null if the pool does not weigh every outcome.
export function walletBalance(ledger: WalletLedger, conflicts: readonly WalletConflict[] = []): WalletBalance {
  let confirmed = 0;
  let immature = 0;
  for (let row = 0; row < ledger.length; row++) {
    const status = ledger.status(row);
    if (status === 'confirmed') confirmed += ledger.amount(row);
    else if (status === 'immature') immature += ledger.amount(row);
  }

  const pending = ledger.pending;
  const sum = (...statuses: TxStatus[]) =>
    pending.filter((entry) => statuses.includes(entry.status)).reduce((total, entry) => total + entry.amount, 0);
  const nodes = pendingNodes(pending, conflicts);
  const { best, worst } = pendingBounds(nodes);
  const value = (txs: ReadonlySet<string> | null) =>
    txs === null ? null : pending.filter((entry) => txs.has(entry.tx.hash)).reduce((total, entry) => total + entry.amount, 0);

  return {
    confirmed,
    immature,
    ceiling: best.value,
    optimistic: value(confirming(nodes, conflicts, optimistic)),
    expected: sum('pending', 'expected'),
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
  update: WalletUpdate,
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

// Accounts each subscribed on a held request socket and stopped when dropped,
// each frame to the listener. An account dropped while loading closes its
// socket, abandoning its scan, and any other account on that socket is
// subscribed again. An account the server refuses is not subscribed again
// until it is dropped and set, and one that fails to load is not subscribed
// again until retried. An account fails to load if its reply is unreadable or
// refused, if it takes too long, if it is canceled, or if its socket closes
// too often while it loads.
export function openAccountFeed(
  client: Pick<BlockchainClient, 'leaseSocket'>,
  listener: (frame: WalletFrame) => void,
  status: (phase: WalletPhase) => void,
  turbo: () => boolean = () => true,
  isRestored: (descriptor: string) => boolean = () => false
): AccountFeed {
  let stopped = false;
  let wanted: readonly string[] = [];
  let refused: readonly string[] = [];
  let failed: readonly string[] = [];
  const leases = new Map<string, PoolLease>();
  const named = new Map<string, string>();
  const loading = new Map<string, ReturnType<typeof setTimeout>>();
  const losses = new Map<string, number>();

  const settle = (descriptor: string) => {
    const timer = loading.get(descriptor);
    if (timer === undefined) return false;
    clearTimeout(timer);
    loading.delete(descriptor);
    return true;
  };

  const drop = (descriptor: string) => {
    const lease = leases.get(descriptor);
    leases.delete(descriptor);
    if (settle(descriptor)) {
      lease?.close();
      return;
    }
    lease?.send(walletStopTarget(descriptor), () => undefined);
    lease?.release();
  };

  const fail = (descriptor: string, text: string) => {
    // Closing a shared socket can synchronously resubscribe its other accounts.
    failed = [...failed, descriptor];
    drop(descriptor);
    listener({ kind: 'failed', descriptor, text });
  };

  const refuse = (descriptor: string, frame: WalletFrame) => {
    if (frame.kind === 'failed') {
      fail(descriptor, frame.text);
      return;
    }
    // The node can also refuse a valid descriptor when it reaches a limit.
    // A tab reload loses the feed's record of previously opened accounts.
    if (frame.kind === 'rejected' && (named.has(descriptor) || isRestored(descriptor))) {
      fail(descriptor, `The node refused to reload this account because ${frame.text}.`);
      return;
    }
    leases.get(descriptor)?.release();
    leases.delete(descriptor);
    refused = [...refused, descriptor];
    listener(frame);
  };

  const opened = (added: string, account: WalletAccount) => {
    losses.delete(added);
    named.set(added, account.descriptor);
    status('connected');
    listener({ kind: 'account', account });
  };

  const reply = (added: string) => (text: string) => {
    if (stopped || !settle(added)) return;
    const frame = parseFrame(text);
    if (frame.kind === 'account') opened(added, frame.account);
    else refuse(added, refusal(added, frame.kind === 'error' ? frame.text : ''));
  };

  const data = (added: string) => (bytes: ArrayBuffer) => {
    if (stopped || !settle(added)) return;
    try {
      opened(added, decodeAccount(bytes));
    } catch (error) {
      fail(added, `The node's reply for the account could not be read (${error instanceof Error ? error.message : String(error)}).`);
    }
  };

  const notify = (added: string) => (text: string) => {
    if (stopped || !leases.has(added) || loading.has(added)) return;
    const frame = parseFrame(text);
    if (frame.kind === 'update' && frame.account.descriptor === named.get(added)) listener(frame);
  };

  const lost = (added: string) => () => {
    if (stopped || !leases.has(added)) return;
    leases.delete(added);
    if (settle(added)) {
      const count = (losses.get(added) ?? 0) + 1;
      losses.set(added, count);
      if (count >= SNAPSHOT_ATTEMPTS) {
        failed = [...failed, added];
        listener({ kind: 'failed', descriptor: added, text: 'The connection to the node closed while loading the account, more than once.' });
        return;
      }
    }
    status('reconnecting');
    sync();
  };

  const subscribe = (added: string) => {
    const lease = client.leaseSocket?.({ notify: notify(added), close: lost(added) });
    if (!lease) {
      failed = [...failed, added];
      listener({ kind: 'failed', descriptor: added, text: 'There is no connection to the node.' });
      return;
    }
    leases.set(added, lease);
    loading.set(
      added,
      setTimeout(() => {
        fail(added, `The node did not return the account within ${String(SNAPSHOT_TIMEOUT_MS / 60_000)} minutes.`);
      }, SNAPSHOT_TIMEOUT_MS)
    );
    listener({ kind: 'loading', descriptor: added });
    lease.send(walletTarget(added, turbo()), reply(added), data(added), SNAPSHOT_TIMEOUT_MS);
  };

  function sync() {
    if (stopped) return;
    const allowed = wanted.filter((account) => !refused.includes(account) && !failed.includes(account));
    for (const dropped of [...leases.keys()].filter((account) => !allowed.includes(account))) drop(dropped);
    for (const added of allowed.filter((account) => !leases.has(account))) subscribe(added);
  }

  if (!client.leaseSocket) {
    status('unavailable');
    return { set: () => undefined, retry: () => undefined, cancel: () => undefined, close: () => undefined };
  }

  status('connected');
  return {
    set: (accounts) => {
      wanted = accounts;
      for (const descriptor of named.keys()) if (!accounts.includes(descriptor)) named.delete(descriptor);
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
      stopped = true;
    },
  };
}
