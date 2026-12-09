import { z } from 'zod';
import type { BlockchainClient } from '@/lib/api/client';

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
  | { kind: 'rejected'; descriptor: string; text: string };

export type WalletPhase = 'connecting' | 'connected' | 'reconnecting';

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
export function accountName(descriptor: string): string {
  return descriptor.replace(/[A-Za-z0-9]{63,}/gu, (key) => `${key.slice(0, 8)}…${key.slice(-8)}`);
}

export function walletTarget(descriptor: string): string {
  return `/v1/account/${encodeURIComponent(descriptor)}/subscribe?format=json`;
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
  const txs = new Map(account.txs.map((tx) => [tx.hash, tx]));
  for (const removal of removed) txs.delete(removal.hash);
  for (const tx of update.txs) txs.set(tx.hash, tx);
  return { ...update, txs: [...txs.values()] };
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
  const spent = new Set<string>();
  const spending = new Set<string>();
  for (const tx of account.txs)
    for (const input of tx.inputs) (tx.height === null ? spending : spent).add(pointOf(input));

  return account.txs
    .flatMap((tx) =>
      tx.outputs.map((output) => ({
        hash: tx.hash,
        index: output.index,
        value: output.value,
        height: tx.height,
        spending: spending.has(pointOf({ hash: tx.hash, index: output.index })),
      }))
    )
    .filter((output) => !spent.has(pointOf(output)))
    .sort((a, b) => (b.height ?? Infinity) - (a.height ?? Infinity) || a.hash.localeCompare(b.hash) || a.index - b.index);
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
// conflicting txs spend. The spends of a coin share a lane, the lowest free
// over their span.
export function spendGroups(rows: readonly WalletEntry[], conflicts: readonly WalletConflict[] = []): SpendGroup[] {
  const indexes = new Map(rows.map((entry, index) => [entry.tx.hash, index]));
  const rivals = new Map<string, Set<string>>();
  for (const conflict of conflicts)
    for (const tx of conflict.txs)
      for (const input of tx.inputs) rivals.set(pointOf(input), (rivals.get(pointOf(input)) ?? new Set()).add(tx.hash));
  const contested = [...rivals].filter(([, txs]) => txs.size > 1);

  const spends = new Map<number, Set<number>>();
  rows.forEach((entry, spend) => {
    for (const input of entry.tx.inputs) {
      const coin = indexes.get(input.hash);
      if (coin !== undefined) spends.set(coin, (spends.get(coin) ?? new Set()).add(spend));
    }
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
  close: () => void;
}

// The targets that take a channel from the accounts it has subscribed to
// those wanted: each added account subscribed, each dropped one stopped.
export function feedTargets(
  subscribed: readonly string[],
  wanted: readonly string[]
): { target: string; added?: string }[] {
  return [
    ...wanted.filter((account) => !subscribed.includes(account)).map((added) => ({ target: walletTarget(added), added })),
    ...subscribed.filter((account) => !wanted.includes(account)).map((dropped) => ({ target: walletStopTarget(dropped) })),
  ];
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
// the server refuses is not subscribed again until it is dropped and set.
export function openAccountFeed(
  client: Pick<BlockchainClient, 'openChannel'>,
  listener: (frame: WalletFrame) => void,
  status: (phase: WalletPhase) => void
): AccountFeed {
  let send: ((target: string, reply: (text: string) => void) => void) | undefined;
  let stopped = false;
  let wanted: readonly string[] = [];
  let subscribed: readonly string[] = [];
  let refused: readonly string[] = [];

  const receive = (frame: WalletFrame, added?: string) => {
    if (stopped) return;
    if (frame.kind === 'error' && added !== undefined) {
      subscribed = subscribed.filter((account) => account !== added);
      refused = [...refused, added];
      listener({ kind: 'rejected', descriptor: added, text: frame.text });
      return;
    }
    listener(frame);
  };

  const sync = () => {
    if (send === undefined) return;
    const allowed = wanted.filter((account) => !refused.includes(account));
    for (const { target, added } of feedTargets(subscribed, allowed))
      send(target, (text) => {
        receive(parseFrame(text), added);
      });
    subscribed = allowed;
  };

  status('connecting');
  const leave = client.openChannel?.({
    open: (sender) => {
      send = sender;
      subscribed = [];
      status('connected');
      sync();
    },
    notify: (text) => {
      receive(parseFrame(text));
    },
    close: () => {
      send = undefined;
      if (!stopped) status('reconnecting');
    },
  });

  return {
    set: (accounts) => {
      wanted = accounts;
      refused = refused.filter((account) => accounts.includes(account));
      sync();
    },
    close: () => {
      wanted = [];
      sync();
      stopped = true;
      leave?.();
    },
  };
}
