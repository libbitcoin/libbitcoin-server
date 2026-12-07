import { expect, test } from 'vitest';
import {
  coinUnit,
  formatCoins,
  linkedDescriptor,
  loadAccounts,
  moveItem,
  parseFrame,
  sameAccount,
  saveAccounts,
  walletBalance,
  walletEntries,
  walletSocketUrl,
  walletTarget,
  walletTxs,
  type WalletAccount,
  type WalletTx,
} from '@/lib/wallet';

const tx = (fields: Partial<WalletTx>): WalletTx => ({
  hash: 'h',
  height: null,
  position: 0,
  time: 0,
  coinbase: false,
  outputs: [],
  inputs: [],
  ...fields,
});

const account = (descriptor: string, txs: WalletTx[]): WalletAccount => ({
  descriptor,
  height: 9,
  branches: [],
  txs,
});

const coin = (hash: string, value: number) => ({ hash, index: 0, value });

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
  expect(walletTarget('wpkh(x/0/*)')).toBe('/v1/account/wpkh(x%2F0%2F*)/subscribe?format=json');
});

test('wallet__wallet_socket_url__https__wss_root', () => {
  expect(walletSocketUrl('https://node.example:8443/v1/wallet?x=1')).toBe('wss://node.example:8443/');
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

test('wallet__parse_frame__hash__touched', () => {
  expect(parseFrame('"00ff"')).toEqual({ kind: 'touched' });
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

test('wallet__wallet_txs__shared_tx__merged_once', () => {
  const txs = walletTxs([
    account('a', [tx({ hash: 't', outputs: [{ index: 0, value: 10 }], inputs: [coin('c', 30)] })]),
    account('b', [tx({ hash: 't', outputs: [{ index: 1, value: 15 }], inputs: [coin('c', 30)] })]),
  ]);
  expect(txs).toEqual([tx({ hash: 't', outputs: [{ index: 0, value: 10 }, { index: 1, value: 15 }], inputs: [coin('c', 30)] })]);
});

test('wallet__wallet_entries__receive_and_spend__net_amounts', () => {
  const entries = walletEntries([
    tx({ hash: 'a', height: 5, outputs: [{ index: 0, value: 100 }] }),
    tx({ hash: 'b', height: 7, outputs: [{ index: 1, value: 30 }], inputs: [coin('a', 100)] }),
  ], 9);
  expect(entries.map((entry) => [entry.tx.hash, entry.amount, entry.confirmations, entry.status])).toEqual([['b', -70, 3, 'confirmed'], ['a', 100, 5, 'confirmed']]);
});

test('wallet__wallet_balance__conflicting__least_value', () => {
  const entries = walletEntries([
    tx({ hash: 'a', outputs: [{ index: 0, value: 8 }], inputs: [coin('c', 10)] }),
    tx({ hash: 'b', outputs: [{ index: 0, value: 4 }], inputs: [coin('c', 10)] }),
  ], 9);
  expect(walletBalance(entries)).toEqual({ confirmed: 0, immature: 0, pending: -6 });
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
