import { expect, test, vi } from 'vitest';
import { accountFeedView } from '@/app/account-feed';
import {
  accountName,
  coinUnit,
  decodeAccount,
  refusal,
  isSilentAccount,
  SNAPSHOT_TIMEOUT_MS,
  satoshiUnit,
  walletConflicts,
  formatCoins,
  WALLET_ACCOUNTS,
  addAccounts,
  splitAccounts,
  formatAmount,
  setUnits,
  inSatoshiUnits,
  linkedDescriptor,
  postedAccounts,
  loadAccounts,
  loadCollapsed,
  loadSatoshis,
  feedAccounts,
  openAccountFeed,
  mergeAccount,
  mergeAccounts,
  moveItem,
  runningTotals,
  parseFrame,
  sameAccount,
  saveAccounts,
  saveCollapsed,
  saveSatoshis,
  toggleItem,
  updateNotice,
  walletBalance,
  walletEntries,
  walletOutcomes,
  outcomeNames,
  walletUnspent,
  walletSummary,
  walletSession,
  isTainted,
  spendGroups,
  walletStopTarget,
  walletTarget,
  walletTxs,
  AccountTxs,
  WalletLedger,
  type WalletAccount,
  type WalletConflict,
  type WalletFrame,
  type WalletTx,
  type WalletUnspents,
  type WalletUpdate,
} from '@/lib/wallet';
import type { PoolListener } from '@/lib/api/request-pool';

// The hash of a name, as hex of its characters, a hash unchanged.
const id = (name: string) =>
  /^[0-9a-f]{64}$/u.test(name)
    ? name
    : [...name].map((char) => char.charCodeAt(0).toString(16).padStart(2, '0')).join('').padEnd(64, '0');

// The name of a hash of id, other text unchanged.
function unid(text: string): string {
  const [hash, index] = text.split(':');
  if (!/^[0-9a-f]{64}$/u.test(hash)) return text;
  const name = (hash.replace(/(00)+$/u, '').match(/../gu) ?? []).map((pair) => String.fromCharCode(Number.parseInt(pair, 16))).join('');
  if (!/^[a-z0-9]+$/u.test(name)) return text;
  return index === undefined ? name : `${name}:${index}`;
}

// A value with each hash of id named, txs and ledgers as arrays.
function rename(value: unknown): unknown {
  if (typeof value === 'string') return unid(value);
  if (value instanceof AccountTxs) return rename(Array.from({ length: value.length }, (_, tx) => value.tx(tx)));
  if (value instanceof WalletLedger) return rename(value.entries());
  if (Array.isArray(value)) return value.map(rename);
  if (value !== null && typeof value === 'object') return Object.fromEntries(Object.entries(value).map(([key, item]) => [key, rename(item)]));
  return value;
}

const named = <Value,>(value: Value) => rename(value) as Value;

const unspents = (unspent: WalletUnspents) => Array.from({ length: unspent.length }, (_, index) => unspent.at(index));

const tx = (fields: Partial<WalletTx>): WalletTx => ({
  height: null,
  position: 0,
  time: 0,
  coinbase: false,
  outputs: [],
  inputs: [],
  ...fields,
  hash: id(fields.hash ?? 'h'),
});

const update = (descriptor: string, txs: WalletTx[]): WalletUpdate => ({
  descriptor,
  height: 9,
  branches: [],
  txs,
  conflicts: [],
});

const account = (descriptor: string, txs: WalletTx[]): WalletAccount => ({ ...update(descriptor, []), txs: AccountTxs.from(txs) });

const conflict = (txs: { hash: string; spends: string[] }[], outcomes: Partial<WalletConflict> = {}): WalletConflict => ({
  complete: true,
  exact: false,
  ...outcomes,
  pessimistic: (outcomes.pessimistic ?? []).map(id),
  optimistic: (outcomes.optimistic ?? []).map(id),
  expected: (outcomes.expected ?? []).map(id),
  txs: txs.map(({ hash, spends }) => ({ hash: id(hash), inputs: spends.map((point) => coin(point, 0)) })),
});

const coin = (hash: string, value: number) => ({ hash: id(hash), index: 0, value });

function memoryStorage(): Storage {
  const items = new Map<string, string>();
  return {
    get length() {
      return items.size;
    },
    clear: () => {
      items.clear();
    },
    getItem: (key) => items.get(key) ?? null,
    key: (index) => [...items.keys()][index] ?? null,
    removeItem: (key) => {
      items.delete(key);
    },
    setItem: (key, value) => {
      items.set(key, value);
    },
  };
}

test('wallet__wallet_target__descriptor__encoded_subscribe', () => {
  expect(walletTarget('wpkh(x/0/*)')).toBe('/v1/account/wpkh(x%2F0%2F*)/subscribe?format=data');
});

test('wallet__load_accounts__saved__saved', () => {
  const storage = memoryStorage();
  saveAccounts(['pk(a)', 'pk(b)'], storage);
  expect(loadAccounts(storage)).toEqual(['pk(a)', 'pk(b)']);
});

test('wallet__load_accounts__empty_or_invalid__empty', () => {
  const storage = memoryStorage();
  storage.setItem('libbitcoinNativeWallet', '{"bad":1}');
  expect([loadAccounts(memoryStorage()), loadAccounts(storage), loadAccounts(null)]).toEqual([[], [], []]);
});

test('wallet__parse_frame__account__account', () => {
  expect(parseFrame('{"descriptor":"pk(a)","height":9,"branches":[],"txs":[]}')).toEqual({ kind: 'account', account: account('pk(a)', []) });
});

test('wallet__parse_frame__account_notification__update', () => {
  expect(parseFrame('{"notify":"account","data":{"descriptor":"pk(a)","height":9,"branches":[],"txs":[],"removed":[{"hash":"b","reason":"unconfirmable"}]}}')).toEqual({ kind: 'update', account: update('pk(a)', []), removed: [{ hash: 'b', reason: 'unconfirmable' }] });
});

test('wallet__parse_frame__other_notification__notice', () => {
  expect(parseFrame('{"notify":"address","data":"00ff"}')).toEqual({ kind: 'notice' });
});

test('wallet__parse_frame__empty__none', () => {
  expect(parseFrame('')).toEqual({ kind: 'none' });
});

test('wallet__merge_account__changed_and_removed__replaced_and_dropped', () => {
  const current = account('pk(a)', [tx({ hash: 'a' }), tx({ hash: 'b' }), tx({ hash: 'c' })]);
  const changed = { ...update('pk(a)', [tx({ hash: 'a', height: 10 }), tx({ hash: 'd' })]), height: 10 };
  expect(named(mergeAccount(current, changed, [{ hash: id('b'), reason: 'unconfirmable' }]))).toEqual(named({ ...account('pk(a)', [tx({ hash: 'a', height: 10 }), tx({ hash: 'c' }), tx({ hash: 'd' })]), height: 10 }));
});

test('wallet__merge_accounts__unopened__unchanged', () => {
  const opened = { 'pk(a)': account('pk(a)', [tx({ hash: 'a' })]) };
  expect(mergeAccounts(opened, update('pk(b)', [tx({ hash: 'b' })]), [])).toEqual(opened);
});

test('wallet__merge_accounts__opened__merged', () => {
  const opened = { 'pk(a)': account('pk(a)', [tx({ hash: 'a' })]) };
  expect(named(mergeAccounts(opened, update('pk(a)', [tx({ hash: 'b' })]), []))).toEqual(named({ 'pk(a)': account('pk(a)', [tx({ hash: 'a' }), tx({ hash: 'b' })]) }));
});

test('wallet__update_notice__no_change__null', () => {
  expect(updateNotice(update('pk(a)', []), [], 'BTC')).toBeNull();
});

test('wallet__update_notice__received_and_sent__lines', () => {
  const changed = update('pk(a)', [tx({ outputs: [{ index: 0, value: 150_000_000 }] }), tx({ height: 10, inputs: [coin('c', 2_000)] })]);
  expect(updateNotice(changed, [], 'BTC')).toEqual({ title: 'Wallet · pk(a)', body: 'Received 1.50000000 BTC, pending\nSent 0.00002000 BTC, confirmed at 10' });
});

test('wallet__update_notice__removed__dropped_line', () => {
  expect(updateNotice(update('pk(a)', []), [{ hash: 'b', reason: 'unconfirmable' }], 'BTC')?.body).toBe('Dropped b, unconfirmable');
});

test('wallet__update_notice__many__capped', () => {
  const removed = ['a', 'b', 'c', 'd', 'e'].map((hash) => ({ hash, reason: 'unknown' }));
  expect(updateNotice(update('pk(a)', []), removed, 'BTC')?.body).toBe('Dropped a, unknown\nDropped b, unknown\nDropped c, unknown\nand 2 more');
});

// Request sockets that record the targets sent on held sockets and reply to
// them in order, as text or as data, each held socket closed on disconnect.
const fakeSocket = () => {
  const sent: string[] = [];
  const replies: ((text: string) => void)[] = [];
  const binaries: (((bytes: ArrayBuffer) => void) | undefined)[] = [];
  let held: PoolListener[] = [];
  let closed = 0;
  const free = (listener: PoolListener) => {
    held = held.filter((holder) => holder !== listener);
  };
  return {
    sent,
    client: {
      leaseSocket: (listener: PoolListener) => {
        held.push(listener);
        return {
          send: (
            target: string,
            reply: (text: string) => void,
            data?: (bytes: ArrayBuffer) => void
          ) => {
            if (!held.includes(listener)) return;
            sent.push(target);
            replies.push(reply);
            binaries.push(data);
          },
          release: () => {
            free(listener);
          },
          close: () => {
            closed += 1;
            free(listener);
          },
        };
      },
    },
    disconnect: () => {
      const closing = held;
      held = [];
      for (const listener of closing) listener.close();
    },
    closed: () => closed,
    reply: (index: number, text: string) => replies[index](text),
    binary: (index: number, bytes: ArrayBuffer) => binaries[index]?.(bytes),
  };
};

// The frames a feed gives its listener.
const recorder = () => {
  const frames: WalletFrame[] = [];
  return { frames, listen: (frame: WalletFrame) => frames.push(frame) };
};

// Bytes of the node's binary account encoding.
const compact = (value: number) =>
  value < 0xfd ? [value] : [0xfd, value & 0xff, value >> 8];
const word = (value: number) =>
  [0, 8, 16, 24].map((shift) => (value >>> shift) & 0xff);
const text = (value: string) =>
  [...compact(value.length), ...[...value].map((char) => char.charCodeAt(0))];
const fill = (byte: number) => new Array<number>(32).fill(byte);
const hex = (byte: number) => byte.toString(16).padStart(2, '0').repeat(32);

// An account of two txs, the second pending and spending the first, with a
// conflict, in the node's binary account encoding.
const accountData = () =>
  new Uint8Array([
    ...text('addr(x)'),
    ...word(9),
    ...compact(1),
    ...[...text('addr(x)'), ...word(0), ...text('1a'), ...compact(1)],
    ...[...compact(1), ...fill(0xaa)],
    ...compact(2),
    ...[...fill(0x01), ...word(5), ...compact(2), ...word(100), 1],
    ...[...compact(1), ...compact(0), ...compact(50), ...compact(0)],
    ...[...compact(1), ...compact(0), ...fill(0x0f), ...compact(3)],
    ...[...compact(70), ...compact(0)],
    ...[...fill(0x02), ...word(0xffffffff), ...compact(0), ...word(200), 0],
    ...compact(0),
    ...[...compact(1), ...compact(1), ...compact(0), ...compact(50)],
    ...compact(0),
    ...[...compact(1), 1, 0, ...compact(1), ...fill(0x02)],
    ...[...compact(0), ...compact(0), ...compact(1), ...fill(0x02)],
    ...[...compact(1), ...fill(0x01), ...compact(0), ...compact(50)],
  ]).buffer;

// The account of accountData.
const dataAccount = (): WalletAccount => ({
  descriptor: 'addr(x)',
  height: 9,
  branches: [
    { descriptor: 'addr(x)', next_index: 0, next_address: '1a', used: 1 },
  ],
  txs: AccountTxs.from([
    tx({
      hash: hex(1),
      height: 5,
      position: 2,
      time: 100,
      coinbase: true,
      outputs: [{ index: 0, value: 50 }],
      inputs: [{ hash: hex(0x0f), index: 3, value: 70 }],
    }),
    tx({ hash: hex(2), time: 200, inputs: [coin(hex(1), 50)] }),
  ]),
  conflicts: [
    {
      complete: true,
      exact: false,
      pessimistic: [hex(2)],
      optimistic: [],
      expected: [],
      txs: [{ hash: hex(2), inputs: [coin(hex(1), 50)] }],
    },
  ],
});

const quiet = () => undefined;

test('wallet__open_account_feed__refused__not_subscribed_again', () => {
  const socket = fakeSocket();
  const feed = openAccountFeed(socket.client, quiet, quiet);
  feed.set(['pk(a)']);
  socket.reply(0, 'Bad Request');
  socket.disconnect();
  feed.set(['pk(a)']);
  expect(socket.sent).toEqual([walletTarget('pk(a)')]);
});

test('wallet__open_account_feed__refused_dropped_and_set__subscribed_again', () => {
  const socket = fakeSocket();
  const feed = openAccountFeed(socket.client, quiet, quiet);
  feed.set(['pk(a)']);
  socket.reply(0, 'Bad Request');
  feed.set([]);
  feed.set(['pk(a)']);
  expect(socket.sent).toEqual([walletTarget('pk(a)'), walletTarget('pk(a)')]);
});

test('wallet__parse_frame__error_text__error', () => {
  expect(parseFrame('Bad Request\n')).toEqual({ kind: 'error', text: 'Bad Request' });
});

test('wallet__format_coins__coin__eight_places', () => {
  expect(formatCoins(5_000_000_000)).toBe(`${(50).toLocaleString()}.00000000`);
});

test('wallet__coin_unit__networks__prefixed', () => {
  expect([coinUnit('bitcoin', 'mainnet'), coinUnit('bitcoin', 'testnet4'), coinUnit('litecoin', 'regtest')]).toEqual(['BTC', 'tBTC', 'tLTC']);
});

test('wallet__satoshi_unit__test_networks__prefixed', () => {
  expect([satoshiUnit('BTC'), satoshiUnit('tBTC'), satoshiUnit('tLTC')]).toEqual(['SAT', 'tSAT', 'tSAT']);
});

test('wallet__wallet_txs__shared_tx__merged_once', () => {
  const txs = walletTxs([
    [tx({ hash: 't', outputs: [{ index: 0, value: 10 }], inputs: [coin('c', 30)] })],
    [tx({ hash: 't', outputs: [{ index: 1, value: 15 }], inputs: [coin('c', 30)] })],
  ]);
  expect(txs).toEqual([tx({ hash: 't', outputs: [{ index: 0, value: 10 }, { index: 1, value: 15 }], inputs: [coin('c', 30)] })]);
});

test('wallet__wallet_entries__receive_and_spend__net_amounts', () => {
  const entries = walletEntries([
    tx({ hash: 'a', height: 5, outputs: [{ index: 0, value: 100 }] }),
    tx({ hash: 'b', height: 7, outputs: [{ index: 1, value: 30 }], inputs: [coin('a', 100)] }),
  ], 9);
  expect(named(entries.entries()).map((entry) => [entry.tx.hash, entry.amount, entry.confirmations, entry.status])).toEqual([['b', -70, 3, 'confirmed'], ['a', 100, 5, 'confirmed']]);
});

test('wallet__wallet_balance__rival_spends__none_to_greater_spend', () => {
  const conflicts = [conflict([{ hash: 'a', spends: ['c'] }, { hash: 'b', spends: ['c'] }])];
  const entries = walletEntries([
    tx({ hash: 'a', outputs: [{ index: 0, value: 8 }], inputs: [coin('c', 10)] }),
    tx({ hash: 'b', outputs: [{ index: 0, value: 4 }], inputs: [coin('c', 10)] }),
  ], 9, conflicts);
  expect(walletBalance(entries, conflicts)).toEqual({ confirmed: 0, immature: 0, ceiling: 0, optimistic: null, expected: 0, pessimistic: null, floor: -6 });
});

test('wallet__wallet_balance__rival_receipts__none_to_greater_receipt_and_others', () => {
  const conflicts = [conflict([{ hash: 'p', spends: ['c'] }, { hash: 'q', spends: ['c'] }])];
  const entries = walletEntries([tx({ hash: 'p', outputs: [{ index: 0, value: 100 }] }), tx({ hash: 'q', outputs: [{ index: 0, value: 150 }] }), tx({ hash: 'u', outputs: [{ index: 0, value: 7 }] })], 9, conflicts);
  expect(named(entries.entries()).map((entry) => [entry.tx.hash, entry.status]).sort()).toEqual([['p', 'conflicting'], ['q', 'conflicting'], ['u', 'pending']]);
  expect(walletBalance(entries, conflicts)).toEqual({ confirmed: 0, immature: 0, ceiling: 157, optimistic: null, expected: 7, pessimistic: null, floor: 0 });
});

test('wallet__wallet_balance__receipt_rivaled_by_foreign_tx__none_to_receipt', () => {
  const conflicts = [conflict([{ hash: 'x', spends: ['c'] }, { hash: 'y', spends: ['c'] }])];
  const entries = walletEntries([tx({ hash: 'x', outputs: [{ index: 0, value: 100 }] })], 9, conflicts);
  expect(walletBalance(entries, conflicts)).toEqual({ confirmed: 0, immature: 0, ceiling: 100, optimistic: null, expected: 0, pessimistic: null, floor: 0 });
});

test('wallet__wallet_balance__incomplete_conflict__receipt_to_spend', () => {
  const conflicts = [{ ...conflict([{ hash: 'a', spends: ['c'] }, { hash: 'b', spends: ['c'] }]), complete: false }];
  const entries = walletEntries([tx({ hash: 'a', outputs: [{ index: 0, value: 8 }] }), tx({ hash: 'b', inputs: [coin('c', 10)] })], 9, conflicts);
  expect(walletBalance(entries, conflicts)).toEqual({ confirmed: 0, immature: 0, ceiling: 8, optimistic: null, expected: 0, pessimistic: null, floor: -10 });
});

test('wallet__wallet_balance__receipt_child_of_spend__with_its_parent', () => {
  const conflicts = [conflict([{ hash: 'a', spends: ['c'] }, { hash: 'b', spends: ['c'] }, { hash: 'k', spends: ['a'] }])];
  const entries = walletEntries([tx({ hash: 'a', inputs: [coin('c', 5)] }), tx({ hash: 'k', outputs: [{ index: 0, value: 20 }] })], 9, conflicts);
  expect(walletBalance(entries, conflicts)).toEqual({ confirmed: 0, immature: 0, ceiling: 15, optimistic: null, expected: 0, pessimistic: null, floor: -5 });
});

test('wallet__wallet_balance__pending_chain__receipt_without_its_spend', () => {
  const entries = walletEntries([tx({ hash: 'r', outputs: [{ index: 0, value: 10 }] }), tx({ hash: 's', time: 1, outputs: [{ index: 1, value: 7 }], inputs: [coin('r', 10)] })], 9);
  expect(walletBalance(entries)).toEqual({ confirmed: 0, immature: 0, ceiling: 10, optimistic: 7, expected: 7, pessimistic: 7, floor: 0 });
});

test('wallet__wallet_outcomes__rival_receipts__ceiling_expected_floor', () => {
  const conflicts = [conflict([{ hash: 'p', spends: ['c'] }, { hash: 'q', spends: ['c'] }])];
  const entries = walletEntries([tx({ hash: 'p', outputs: [{ index: 0, value: 100 }] }), tx({ hash: 'q', outputs: [{ index: 0, value: 150 }] }), tx({ hash: 'u', outputs: [{ index: 0, value: 7 }] })], 9, conflicts);
  expect(named(walletOutcomes(entries, conflicts))).toEqual([{ txs: ['u', 'q'], value: 157, kinds: ['ceiling'] }, { txs: ['u'], value: 7, kinds: ['expected'] }, { txs: [], value: 0, kinds: ['floor'] }]);
});

test('wallet__wallet_outcomes__pool_outcomes__five_kinds', () => {
  const conflicts = [conflict([{ hash: 'p', spends: ['c'] }, { hash: 'q', spends: ['c'] }], { exact: true, pessimistic: ['p'], optimistic: ['q'], expected: ['p'] })];
  const entries = walletEntries([tx({ hash: 'p', outputs: [{ index: 0, value: 100 }] }), tx({ hash: 'q', outputs: [{ index: 0, value: 150 }] }), tx({ hash: 'u', outputs: [{ index: 0, value: 7 }] })], 9, conflicts);
  expect(named(walletOutcomes(entries, conflicts))).toEqual([{ txs: ['u', 'q'], value: 157, kinds: ['ceiling', 'optimistic'] }, { txs: ['u', 'p'], value: 107, kinds: ['expected', 'pessimistic'] }, { txs: [], value: 0, kinds: ['floor'] }]);
});

test('wallet__outcome_names__no_conflict__max_min_dropped', () => {
  expect(outcomeNames({ txs: ['a'], value: -5, kinds: ['optimistic', 'expected', 'pessimistic', 'floor'] }, false)).toEqual(['expected', 'floor']);
});

test('wallet__outcome_names__bound_at_balance__confirmed', () => {
  expect(outcomeNames({ txs: [], value: 0, kinds: ['ceiling'] }, true)).toEqual(['confirmed']);
});

test('wallet__outcome_names__conflict__max_min_kept', () => {
  expect(outcomeNames({ txs: ['a'], value: 5, kinds: ['ceiling', 'optimistic'] }, true)).toEqual(['ceiling', 'optimistic']);
});

test('wallet__wallet_unspent__confirmed_spend__excluded', () => {
  const funding = tx({ hash: 'a', height: 1, outputs: [{ index: 0, value: 8 }, { index: 1, value: 2 }] });
  const spend = tx({ hash: 'b', height: 2, inputs: [coin('a', 8)] });
  expect(named(unspents(walletUnspent(account('d', [funding, spend]))))).toEqual([{ hash: 'a', index: 1, value: 2, height: 1, spending: false }]);
});

test('wallet__wallet_unspent__pending_spend__marked_spending', () => {
  const funding = tx({ hash: 'a', height: 1, outputs: [{ index: 0, value: 8 }] });
  const spend = tx({ hash: 'b', inputs: [coin('a', 8)] });
  expect(named(unspents(walletUnspent(account('d', [funding, spend]))))).toEqual([{ hash: 'a', index: 0, value: 8, height: 1, spending: true }]);
});

test('wallet__wallet_unspent__pending_receipt__first', () => {
  const funding = tx({ hash: 'a', height: 1, outputs: [{ index: 0, value: 8 }] });
  const receipt = tx({ hash: 'b', outputs: [{ index: 0, value: 3 }] });
  expect(named(unspents(walletUnspent(account('d', [funding, receipt]))))).toEqual([{ hash: 'b', index: 0, value: 3, height: null, spending: false }, { hash: 'a', index: 0, value: 8, height: 1, spending: false }]);
});

test('wallet__wallet_entries__pool_outcomes__expected_rival_pending', () => {
  const conflicts = [conflict([{ hash: 'p', spends: ['c'] }, { hash: 'q', spends: ['c'] }], { exact: true, pessimistic: ['p'], optimistic: ['q'], expected: ['p'] })];
  const entries = walletEntries([tx({ hash: 'p', outputs: [{ index: 0, value: 100 }] }), tx({ hash: 'q', outputs: [{ index: 0, value: 150 }] }), tx({ hash: 'u', outputs: [{ index: 0, value: 7 }] })], 9, conflicts);
  expect(named(entries.entries()).map((entry) => [entry.tx.hash, entry.status]).sort()).toEqual([['p', 'expected'], ['q', 'conflicting'], ['u', 'pending']]);
  expect(walletBalance(entries, conflicts)).toEqual({ confirmed: 0, immature: 0, ceiling: 157, optimistic: 157, expected: 107, pessimistic: 107, floor: 0 });
});

test('wallet__wallet_outcomes__incomplete_conflict__ceiling_expected_floor', () => {
  const conflicts = [{ ...conflict([{ hash: 'a', spends: ['c'] }, { hash: 'b', spends: ['c'] }]), complete: false }];
  const entries = walletEntries([tx({ hash: 'a', outputs: [{ index: 0, value: 8 }] }), tx({ hash: 'b', inputs: [coin('c', 10)] })], 9, conflicts);
  expect(named(walletOutcomes(entries, conflicts))).toEqual([{ txs: ['a'], value: 8, kinds: ['ceiling'] }, { txs: [], value: 0, kinds: ['expected'] }, { txs: ['b'], value: -10, kinds: ['floor'] }]);
});

test('wallet__wallet_outcomes__no_pending__one', () => {
  expect(named(walletOutcomes(walletEntries([tx({ hash: 'a', height: 1, outputs: [{ index: 0, value: 8 }] })], 9)))).toEqual([{ txs: [], value: 0, kinds: ['ceiling', 'optimistic', 'expected', 'pessimistic', 'floor'] }]);
});

test('wallet__wallet_conflicts__shared__once', () => {
  const shared = conflict([{ hash: 'a', spends: ['c'] }, { hash: 'b', spends: ['c'] }]);
  expect(walletConflicts([{ ...account('x', []), conflicts: [shared] }, { ...account('y', []), conflicts: [shared] }])).toEqual([shared]);
});

test('wallet__same_account__checksum_aside__true', () => {
  expect(sameAccount('wpkh(x/0/*)#abcdefgh', 'wpkh(x/0/*)')).toBe(true);
});

test('wallet__same_account__distinct__false', () => {
  expect(sameAccount('wpkh(x/0/*)', 'wpkh(x/1/*)')).toBe(false);
});

test('wallet__linked_descriptor__view__removed', () => {
  expect(linkedDescriptor('addr(2NCrZwNpmJs6G9bVpVmaFbBjC5EAJbWjLQk)/balance')).toBe('addr(2NCrZwNpmJs6G9bVpVmaFbBjC5EAJbWjLQk)');
});

test('wallet__linked_descriptor__ranged__unchanged', () => {
  expect(linkedDescriptor('wpkh(xpub/0/*)')).toBe('wpkh(xpub/0/*)');
});

test('wallet__move_item__up__swapped', () => {
  expect(moveItem(['a', 'b', 'c'], 1, -1)).toEqual(['b', 'a', 'c']);
});

test('wallet__move_item__past_end__unchanged', () => {
  expect(moveItem(['a', 'b'], 1, 1)).toEqual(['a', 'b']);
});

test('toggleItem__present_and_absent__removed_and_added', () => {
  expect(toggleItem(['a', 'b'], 'a')).toEqual(['b']);
  expect(toggleItem(['b'], 'a')).toEqual(['b', 'a']);
});

test('accountName__long_key_shortened__address_kept', () => {
  expect(accountName('pkh([73c5da0a/44h/0h/0h]xpub6BosfCnifzxcFwrSzQiqu2DBVTshkCXacvNsWGYJVVhhawA7d4R5WSWGFNbi8Aw6ZRc1brxMyWMzG3DSSSSoekkudhUd9yLb6qx39T9nMdj/0/*)#5l2aanww')).toBe('pkh([73c5da0a/44h/0h/0h]xpub6Bos…39T9nMdj/0/*)#5l2aanww');
  expect(accountName('addr(bc1p5d7rjq7g6rdk2yhzks9smlaqtedr4dekq08ge8ztwac72sfr9rusxg3297)')).toBe('addr(bc1p5d7rjq7g6rdk2yhzks9smlaqtedr4dekq08ge8ztwac72sfr9rusxg3297)');
});

test('runningTotals__chronological__each_total_adds_to_the_total_below', () => {
  const entries = walletEntries([tx({ hash: 'r1', height: 1, outputs: [{ index: 0, value: 1000 }] }), tx({ hash: 'r2', height: 2, outputs: [{ index: 0, value: 10000 }] }), tx({ hash: 's2', height: 3, inputs: [coin('r2', 10000)] }), tx({ hash: 's1', height: 4, inputs: [coin('r1', 1000)] })], 9);
  expect(named(entries.entries()).map((entry) => entry.tx.hash)).toEqual(['s1', 's2', 'r2', 'r1']);
  expect([...runningTotals(entries)]).toEqual([0, 1000, 11000, 1000]);
});

test('runningTotals__conflicting__skipped', () => {
  const conflicts = [conflict([{ hash: 'a', spends: ['r'] }, { hash: 'b', spends: ['r'] }])];
  const entries = walletEntries([tx({ hash: 'r', height: 1, outputs: [{ index: 0, value: 10 }] }), tx({ hash: 'a', time: 1, outputs: [{ index: 1, value: 4 }], inputs: [coin('r', 10)] }), tx({ hash: 'b', time: 2, inputs: [coin('r', 10)] })], 9, conflicts);
  expect([...runningTotals(entries)]).toEqual([NaN, NaN, 10]);
});

test('walletSummary__shared_tx__counted_once_with_latest_time', () => {
  const shared = tx({ hash: 'a', height: 1, time: 50, outputs: [{ index: 0, value: 7 }] });
  expect(walletSummary([account('x', [shared]), account('y', [shared])])).toEqual({ balance: 7, tainted: false, latest: 50 });
});

test('spendGroups__spend_of_listed_coin__grouped_in_first_lane', () => {
  const entries = walletEntries([tx({ hash: 'r', height: 1, outputs: [{ index: 0, value: 5 }] }), tx({ hash: 's', height: 2, inputs: [coin('r', 5)] })], 9);
  expect(named(spendGroups(entries))).toEqual([{ coin: 1, point: null, spends: [0], lane: 0, contested: false, outside: [] }]);
});

test('spendGroups__overlapping_spans__separate_lanes', () => {
  const entries = walletEntries([tx({ hash: 'r1', height: 1, outputs: [{ index: 0, value: 5 }] }), tx({ hash: 'r2', height: 2, outputs: [{ index: 0, value: 5 }] }), tx({ hash: 's1', height: 3, inputs: [coin('r1', 5)] }), tx({ hash: 's2', height: 4, inputs: [coin('r2', 5)] })], 9);
  expect(spendGroups(entries).map((group) => group.lane)).toEqual([0, 1]);
});

test('spendGroups__disjoint_spans__lane_reused', () => {
  const entries = walletEntries([tx({ hash: 'r1', height: 1, outputs: [{ index: 0, value: 5 }] }), tx({ hash: 's1', height: 2, inputs: [coin('r1', 5)] }), tx({ hash: 'r2', height: 3, outputs: [{ index: 0, value: 5 }] }), tx({ hash: 's2', height: 4, inputs: [coin('r2', 5)] })], 9);
  expect(spendGroups(entries).map((group) => group.lane)).toEqual([0, 0]);
});

test('spendGroups__unlisted_uncontested_coin__not_grouped', () => {
  const entries = walletEntries([tx({ hash: 's', height: 2, inputs: [coin('x', 5)] })], 9);
  expect(named(spendGroups(entries))).toEqual([]);
});

test('spendGroups__rivals_of_listed_coin__contested_in_one_lane', () => {
  const conflicts = [conflict([{ hash: 'a', spends: ['r'] }, { hash: 'b', spends: ['r'] }])];
  const entries = walletEntries([tx({ hash: 'r', height: 1, outputs: [{ index: 0, value: 5 }] }), tx({ hash: 'a', time: 1, inputs: [coin('r', 5)] }), tx({ hash: 'b', time: 2, inputs: [coin('r', 5)] })], 9, conflicts);
  expect(named(spendGroups(entries, conflicts))).toEqual([{ coin: 2, point: null, spends: [0, 1], lane: 0, contested: true, outside: [] }]);
});

test('spendGroups__rivals_of_unlisted_coin__contested_without_coin', () => {
  const conflicts = [conflict([{ hash: 'a', spends: ['x'] }, { hash: 'b', spends: ['x'] }])];
  const entries = walletEntries([tx({ hash: 'a', time: 1, outputs: [{ index: 0, value: 2 }] }), tx({ hash: 'b', time: 2, outputs: [{ index: 0, value: 3 }] })], 9, conflicts);
  expect(named(spendGroups(entries, conflicts))).toEqual([{ coin: null, point: 'x:0', spends: [1, 0], lane: 0, contested: true, outside: [] }]);
});

test('spendGroups__rivals_of_external_output_of_listed_tx__contested_without_coin', () => {
  const conflicts = [conflict([{ hash: 'a', spends: ['r'] }, { hash: 'b', spends: ['r'] }])];
  const entries = walletEntries([tx({ hash: 'r', height: 1, outputs: [{ index: 1, value: 5 }] }), tx({ hash: 'a', time: 1, outputs: [{ index: 0, value: 2 }], inputs: [coin('r', 5)] }), tx({ hash: 'b', time: 2, outputs: [{ index: 0, value: 3 }], inputs: [coin('r', 5)] })], 9, conflicts);
  expect(named(spendGroups(entries, conflicts))).toEqual([{ coin: null, point: 'r:0', spends: [1, 0], lane: 0, contested: true, outside: [] }]);
});

test('spendGroups__unlisted_rival__outside', () => {
  const conflicts = [conflict([{ hash: 'a', spends: ['x'] }, { hash: 'z', spends: ['x'] }])];
  const entries = walletEntries([tx({ hash: 'a', time: 1, outputs: [{ index: 0, value: 2 }] })], 9, conflicts);
  expect(named(spendGroups(entries, conflicts))).toEqual([{ coin: null, point: 'x:0', spends: [0], lane: 0, contested: true, outside: ['z'] }]);
});

test('isTainted__confirmed_only__false', () => {
  expect(isTainted({ confirmed: 5, immature: 0, ceiling: 0, optimistic: 0, expected: 0, pessimistic: 0, floor: 0 })).toBe(false);
});

test('isTainted__immature__true', () => {
  expect(isTainted({ confirmed: 5, immature: 1, ceiling: 0, optimistic: 0, expected: 0, pessimistic: 0, floor: 0 })).toBe(true);
});

test('isTainted__unconfirmed__true', () => {
  expect(isTainted({ confirmed: 5, immature: 0, ceiling: 0, optimistic: -1, expected: -1, pessimistic: -1, floor: -1 })).toBe(true);
});

test('wallet__wallet_entries__spend_chain__spends_above_receipts', () => {
  const entries = walletEntries([tx({ hash: 'p', inputs: [coin('b', 2)] }), tx({ hash: 'b', height: 5, position: 2, outputs: [{ index: 0, value: 2 }], inputs: [coin('a', 3)] }), tx({ hash: 'a', height: 5, position: 1, outputs: [{ index: 0, value: 3 }] }), tx({ hash: 'e', height: 4, outputs: [{ index: 0, value: 1 }] })], 9);
  expect(named(entries.entries()).map((entry) => entry.tx.hash)).toEqual(['p', 'b', 'a', 'e']);
});

test('wallet__wallet_entries__later_block_spend__chronological', () => {
  const entries = walletEntries([tx({ hash: 'u', height: 4, outputs: [{ index: 0, value: 1 }] }), tx({ hash: 's', height: 5, inputs: [coin('r', 2)] }), tx({ hash: 'r', height: 3, outputs: [{ index: 0, value: 2 }] })], 9);
  expect(named(entries.entries()).map((entry) => entry.tx.hash)).toEqual(['s', 'u', 'r']);
});

test('wallet__wallet_txs__duplicate_in_one_account__listed_once', () => {
  const duplicate = tx({ hash: 't', height: 5, outputs: [{ index: 0, value: 10 }], inputs: [coin('c', 30)] });
  const txs = walletTxs([[duplicate, duplicate]]);
  expect(txs).toEqual([duplicate]);
  expect(walletBalance(walletEntries(txs, 9))).toEqual({ confirmed: -20, immature: 0, ceiling: 0, optimistic: 0, expected: 0, pessimistic: 0, floor: 0 });
});

test('wallet__posted_accounts__accounts_message__accounts', () => {
  expect(postedAccounts({ type: WALLET_ACCOUNTS, accounts: ['addr(a)'] })).toEqual(['addr(a)']);
});

test('wallet__posted_accounts__other_message__null', () => {
  expect(postedAccounts({ type: 'other', accounts: ['addr(a)'] })).toBeNull();
});

test('wallet__add_accounts__new_and_same__new_appended_once', () => {
  expect(addAccounts(['addr(a)#x'], ['addr(a)#y', ' addr(b) ', 'addr(b)', ''])).toEqual(['addr(a)#x', 'addr(b)']);
});

test('wallet__stored_lists__invalid_entry_only_resets_its_own_list', () => {
  const storage = memoryStorage();
  saveAccounts(['a', 'b'], storage);
  saveCollapsed(['b'], storage);
  saveSatoshis(['a'], storage);
  expect(loadCollapsed(storage)).toEqual(['b']);
  storage.setItem('libbitcoinNativeWalletCollapsed', '["b",null]');
  expect(loadCollapsed(storage)).toEqual([]);
  expect(loadAccounts(storage)).toEqual(['a', 'b']);
  expect(loadSatoshis(storage)).toEqual(['a']);
});

test('wallet__account_keys__ignore_only_checksum_and_preserve_input_order', () => {
  const accounts = ['x#old', 'y', 'x#other'];
  expect(addAccounts(accounts, ['x#new', ' X ', 'z#1', 'z#2'])).toEqual([...accounts, 'X', 'z#1']);
  expect(setUnits(accounts, ['x#new', 'z'], true)).toEqual(['y', 'x#new', 'z']);
  expect(setUnits(accounts, ['x'], false)).toEqual(['y']);
});

test('wallet__format_amount__satoshis__grouped_signed', () => {
  expect(formatAmount(-1234567, true)).toBe(`−${(1234567).toLocaleString()}`);
});

test('wallet__format_amount__coins__eight_places', () => {
  expect(formatAmount(928, false)).toBe('0.00000928');
});

test('wallet__set_units__satoshis__accounts_added_others_kept', () => {
  expect(setUnits(['x', 'a'], ['a', 'b'], true)).toEqual(['x', 'a', 'b']);
});

test('wallet__set_units__coins__accounts_removed_others_kept', () => {
  expect(setUnits(['x', 'a'], ['a', 'b'], false)).toEqual(['x']);
});

test('wallet__set_units__other_checksum__same_account_replaced', () => {
  expect(setUnits(['addr(a)#x'], ['addr(a)'], false)).toEqual([]);
});

test('wallet__in_satoshi_units__other_checksum__true', () => {
  expect(inSatoshiUnits(['addr(a)#x'], 'addr(a)#y')).toBe(true);
});

test('wallet__split_accounts__mixed_whitespace__descriptors', () => {
  expect(splitAccounts(' addr(a)\naddr(b)\t addr(c) ')).toEqual(['addr(a)', 'addr(b)', 'addr(c)']);
});

test('wallet__split_accounts__addresses__addr_descriptors', () => {
  expect(splitAccounts('1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa wpkh(xpub/0/*)')).toEqual(['addr(1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa)', 'wpkh(xpub/0/*)']);
});

test('wallet__decode_account__binary__account', () => {
  expect(named(decodeAccount(accountData()))).toEqual(named(dataAccount()));
});

test('wallet__decode_account__truncated__throws', () => {
  expect(() => decodeAccount(accountData().slice(0, 40))).toThrow('The account data is truncated.');
});

test('wallet__decode_account__trailing_bytes__throws', () => {
  expect(() => decodeAccount(new Uint8Array([...new Uint8Array(accountData()), 0]).buffer)).toThrow('The account data has trailing bytes.');
});

test('wallet__feed_accounts__released__latest_within_retention', () => {
  const released = new Map([['a', 100], ['b', 900], ['c', 950], ['d', 990]]);
  expect(feedAccounts(new Map([['h', 1]]), released, 1_000, 2, 500)).toEqual(['h', 'd', 'c']);
});

test('wallet__feed_accounts__expired__dropped', () => {
  expect(feedAccounts(new Map(), new Map([['a', 0]]), 1_000, 3, 1_000)).toEqual([]);
});

test('wallet__wallet_target__no_turbo__turbo_false', () => {
  expect(walletTarget('wpkh(x/0/*)', false)).toBe('/v1/account/wpkh(x%2F0%2F*)/subscribe?format=data&turbo=false');
});

test('wallet__open_account_feed__no_turbo__subscribed_with_turbo_false', () => {
  const socket = fakeSocket();
  const feed = openAccountFeed(socket.client, quiet, quiet, () => false);
  feed.set(['addr(x)']);
  expect(socket.sent).toEqual([walletTarget('addr(x)', false)]);
});

test('wallet__is_silent_account__sp__true', () => {
  expect([isSilentAccount('sp(spscan1q)'), isSilentAccount('wpkh(x)'), isSilentAccount('addr(sp1q)')]).toEqual([true, false, false]);
});

test('wallet__refusal__silent_not_implemented__silent_text', () => {
  expect(refusal('sp(a)', 'Not Implemented')).toEqual({ kind: 'failed', descriptor: 'sp(a)', text: 'This node does not index addresses and silent payments, so it cannot load silent payment accounts.' });
});

test('wallet__refusal__statuses__rejected_or_failed', () => {
  expect([refusal('pk(a)', 'Bad Request').kind, refusal('pk(a)', 'Not Implemented').kind, refusal('pk(a)', 'Internal Server Error').kind]).toEqual(['rejected', 'failed', 'failed']);
});

test('wallet__open_account_feed__binary_reply__loading_then_account', () => {
  const socket = fakeSocket();
  const { frames, listen } = recorder();
  const feed = openAccountFeed(socket.client, listen, quiet);
  feed.set(['addr(x)']);
  socket.binary(0, accountData());
  expect(named(frames)).toEqual(named([{ kind: 'loading', descriptor: 'addr(x)' }, { kind: 'account', account: dataAccount() }]));
});

test('wallet__open_account_feed__unreadable_reply__failed_and_stopped', () => {
  const socket = fakeSocket();
  const { frames, listen } = recorder();
  const feed = openAccountFeed(socket.client, listen, quiet);
  feed.set(['addr(x)']);
  socket.binary(0, new Uint8Array([1]).buffer);
  expect(frames.at(-1)).toEqual({ kind: 'failed', descriptor: 'addr(x)', text: "The node's reply for the account could not be read (The account data is truncated.)." });
  expect(socket.sent).toEqual([walletTarget('addr(x)'), walletStopTarget('addr(x)')]);
});

test('wallet__open_account_feed__not_implemented__failed_explained', () => {
  const socket = fakeSocket();
  const { frames, listen } = recorder();
  const feed = openAccountFeed(socket.client, listen, quiet);
  feed.set(['addr(x)']);
  socket.reply(0, 'Not Implemented');
  expect(frames.at(-1)).toEqual({ kind: 'failed', descriptor: 'addr(x)', text: 'This node does not index addresses, so it cannot load accounts.' });
});

test('wallet__open_account_feed__no_reply__failed_at_timeout', () => {
  vi.useFakeTimers();
  const socket = fakeSocket();
  const { frames, listen } = recorder();
  const feed = openAccountFeed(socket.client, listen, quiet);
  feed.set(['addr(x)']);
  vi.advanceTimersByTime(SNAPSHOT_TIMEOUT_MS);
  vi.useRealTimers();
  expect(frames.at(-1)).toEqual({ kind: 'failed', descriptor: 'addr(x)', text: 'The node did not return the account within 10 minutes.' });
});

test('wallet__open_account_feed__late_reply_after_failure__ignored', () => {
  const socket = fakeSocket();
  const { frames, listen } = recorder();
  const feed = openAccountFeed(socket.client, listen, quiet);
  feed.set(['addr(x)']);
  feed.cancel('addr(x)');
  socket.binary(0, accountData());
  expect(frames).toEqual([{ kind: 'loading', descriptor: 'addr(x)' }, { kind: 'failed', descriptor: 'addr(x)', text: 'Loading the account was stopped.' }]);
});

test('wallet__open_account_feed__closed_once_while_loading__subscribed_again', () => {
  const socket = fakeSocket();
  const feed = openAccountFeed(socket.client, quiet, quiet);
  feed.set(['addr(x)']);
  socket.disconnect();
  expect(socket.sent).toEqual([walletTarget('addr(x)'), walletTarget('addr(x)')]);
});

test('wallet__open_account_feed__closed_twice_while_loading__failed', () => {
  const socket = fakeSocket();
  const { frames, listen } = recorder();
  const feed = openAccountFeed(socket.client, listen, quiet);
  feed.set(['addr(x)']);
  socket.disconnect();
  socket.disconnect();
  expect(frames.at(-1)).toEqual({ kind: 'failed', descriptor: 'addr(x)', text: 'The connection to the node closed while loading the account, more than once.' });
  expect(socket.sent).toEqual([walletTarget('addr(x)'), walletTarget('addr(x)')]);
});

test('wallet__open_account_feed__refused_rescan__keeps_account_for_retry', () => {
  const socket = fakeSocket();
  const { frames, listen } = recorder();
  const feed = openAccountFeed(socket.client, listen, quiet);
  feed.set(['addr(x)']);
  socket.binary(0, accountData());
  socket.disconnect();
  socket.reply(1, 'Bad Request');
  expect(frames.at(-1)).toMatchObject({ kind: 'failed', descriptor: 'addr(x)' });
  feed.retry('addr(x)');
  expect(socket.sent.at(-1)).toBe(walletTarget('addr(x)'));
  socket.binary(socket.sent.length - 1, accountData());
  expect(frames.at(-1)?.kind).toBe('account');
  feed.close();
});

test('wallet__restored_account__refused_across_reloads__incomplete_until_retry', () => {
  const storage = memoryStorage();
  const accounts = ['addr(a)', 'addr(x)'];
  saveAccounts(accounts, storage);

  for (const retry of [false, true]) {
    const restored = loadAccounts(storage);
    const wallet = walletSession(restored, (descriptor) => {
      saveAccounts(restored.filter((item) => item !== descriptor), storage);
    });
    const socket = fakeSocket();
    const opened: Record<string, WalletAccount> = {};
    const failed: Record<string, string> = {};
    const feed = openAccountFeed(socket.client, (frame) => {
      if (frame.kind === 'account') opened[frame.account.descriptor] = frame.account;
      if (frame.kind === 'loading') delete failed[frame.descriptor];
      if (frame.kind === 'failed') failed[frame.descriptor] = frame.text;
      if (frame.kind === 'rejected') wallet.remove(frame.descriptor);
    }, quiet, undefined, wallet.isRestored);
    const view = () => accountFeedView(loadAccounts(storage), { phase: 'connected', opened, failed, loading: {}, refused: [], feed });
    feed.set(restored);
    socket.reply(0, JSON.stringify(update('addr(a)', [])));
    socket.reply(1, 'Bad Request');
    expect(loadAccounts(storage)).toEqual(accounts);
    expect(view().status).toBe('incomplete');
    expect(view().load('addr(x)').failure).toContain('limits');
    if (retry) {
      view().load('addr(x)').retry();
      expect(socket.sent.at(-1)).toBe(walletTarget('addr(x)'));
      expect(view().status).toBe('incomplete');
      socket.binary(socket.sent.length - 1, accountData());
      expect(view().status).toBe('live');
      expect(view().load('addr(x)').failure).toBeUndefined();
    }
    feed.close();
  }
});

test('wallet__restored_account__removed_after_refusal__new_entry_can_be_rejected', () => {
  const storage = memoryStorage();
  saveAccounts(['addr(x)'], storage);
  const wallet = walletSession(loadAccounts(storage), (descriptor) => {
    saveAccounts(loadAccounts(storage).filter((item) => item !== descriptor), storage);
  });
  const socket = fakeSocket();
  const feed = openAccountFeed(socket.client, (frame) => {
    if (frame.kind === 'rejected') wallet.remove(frame.descriptor);
  }, quiet, undefined, wallet.isRestored);
  feed.set(loadAccounts(storage));
  socket.reply(0, 'Bad Request');
  expect(loadAccounts(storage)).toEqual(['addr(x)']);

  wallet.remove('addr(x)');
  expect(loadAccounts(storage)).toEqual([]);
  feed.set(loadAccounts(storage));
  const sent = socket.sent.length;
  feed.retry('addr(x)');
  expect(socket.sent).toHaveLength(sent);

  saveAccounts(['addr(x)'], storage);
  feed.set(loadAccounts(storage));
  socket.reply(socket.sent.length - 1, 'Bad Request');
  expect(loadAccounts(storage)).toEqual([]);
  feed.close();
});

test('wallet__open_account_feed__failed_and_retried__subscribed_again', () => {
  const socket = fakeSocket();
  const feed = openAccountFeed(socket.client, quiet, quiet);
  feed.set(['addr(x)']);
  socket.reply(0, 'Internal Server Error');
  feed.retry('addr(x)');
  expect(socket.sent).toEqual([walletTarget('addr(x)'), walletStopTarget('addr(x)'), walletTarget('addr(x)')]);
});

test('wallet__open_account_feed__dropped_while_loading__socket_closed', () => {
  const socket = fakeSocket();
  const feed = openAccountFeed(socket.client, quiet, quiet);
  feed.set(['addr(x)']);
  feed.set([]);
  expect([socket.sent, socket.closed()]).toEqual([[walletTarget('addr(x)')], 1]);
});

test('wallet__open_account_feed__dropped_when_loaded__stopped', () => {
  const socket = fakeSocket();
  const feed = openAccountFeed(socket.client, quiet, quiet);
  feed.set(['addr(x)']);
  socket.binary(0, accountData());
  feed.set([]);
  expect([socket.sent, socket.closed()]).toEqual([[walletTarget('addr(x)'), walletStopTarget('addr(x)')], 0]);
});

test('wallet__open_account_feed__no_channel__unavailable', () => {
  const phases: string[] = [];
  openAccountFeed({}, quiet, (phase) => phases.push(phase));
  expect(phases).toEqual(['unavailable']);
});
