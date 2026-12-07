import { expect, test } from 'vitest';
import {
  CONFIGURATION_TARGET,
  coinUnit,
  formatBitcoin,
  moveItem,
  orderAccounts,
  parseFrame,
  subscribeWallet,
  walletBalance,
  walletEntries,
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

test('wallet__wallet_target__descriptor__encoded_subscribe', () => {
  expect(walletTarget('wpkh(x/0/*)')).toBe('/v1/account/wpkh(x%2F0%2F*)/subscribe?format=json');
});

test('wallet__parse_frame__account__account', () => {
  expect(parseFrame('{"descriptor":"pk(a)","height":9,"branches":[],"txs":[]}')).toEqual({ kind: 'account', account: account('pk(a)', []) });
});

test('wallet__parse_frame__configuration__accounts', () => {
  expect(parseFrame('{"node":{},"admin":{"cores":2,"accounts":["pk(a)"]}}')).toEqual({ kind: 'accounts', accounts: ['pk(a)'] });
});

test('wallet__parse_frame__hash__touched', () => {
  expect(parseFrame('"00ff"')).toEqual({ kind: 'touched' });
});

test('wallet__parse_frame__error_text__error', () => {
  expect(parseFrame('Bad Request\n')).toEqual({ kind: 'error', text: 'Bad Request' });
});

test('wallet__format_bitcoin__coin__eight_places', () => {
  expect(formatBitcoin(5_000_000_000)).toBe(`${(50).toLocaleString()}.00000000`);
});

test('wallet__format_bitcoin__negative__signed', () => {
  expect(formatBitcoin(-1)).toBe('−0.00000001');
});

test('wallet__coin_unit__mainnet__btc', () => {
  expect(coinUnit('bitcoin', 'mainnet')).toBe('BTC');
});

test('wallet__coin_unit__testnet4__tbtc', () => {
  expect(coinUnit('bitcoin', 'testnet4')).toBe('tBTC');
});

test('wallet__coin_unit__litecoin_regtest__tltc', () => {
  expect(coinUnit('litecoin', 'regtest')).toBe('tLTC');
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

test('wallet__wallet_entries__young_coinbase__immature', () => {
  const entries = walletEntries([tx({ height: 9, coinbase: true, outputs: [{ index: 0, value: 50 }] })], 9);
  expect(entries[0]?.status).toBe('immature');
});

test('wallet__wallet_entries__pending__first', () => {
  const entries = walletEntries([tx({ hash: 'a', height: 5 }), tx({ hash: 'b' })], 9);
  expect(entries.map((entry) => [entry.tx.hash, entry.status])).toEqual([['b', 'pending'], ['a', 'confirmed']]);
});

test('wallet__wallet_entries__shared_prevout__conflicting', () => {
  const entries = walletEntries([tx({ hash: 'a', inputs: [coin('c', 10)] }), tx({ hash: 'b', inputs: [coin('c', 10)] })], 9);
  expect(entries.map((entry) => entry.status)).toEqual(['conflicting', 'conflicting']);
});

test('wallet__wallet_balance__mixed__derived', () => {
  const entries = walletEntries([
    tx({ hash: 'a', height: 1, outputs: [{ index: 0, value: 100 }] }),
    tx({ hash: 'm', height: 9, coinbase: true, outputs: [{ index: 0, value: 50 }] }),
    tx({ hash: 'p', outputs: [{ index: 0, value: 7 }] }),
  ], 9);
  expect(walletBalance(entries)).toEqual({ confirmed: 100, immature: 50, pending: 7 });
});

test('wallet__wallet_balance__conflicting__least_value', () => {
  const entries = walletEntries([
    tx({ hash: 'a', outputs: [{ index: 0, value: 8 }], inputs: [coin('c', 10)] }),
    tx({ hash: 'b', outputs: [{ index: 0, value: 4 }], inputs: [coin('c', 10)] }),
  ], 9);
  expect(walletBalance(entries)).toEqual({ confirmed: 0, immature: 0, pending: -6 });
});

test('wallet__subscribe_wallet__configured_and_touched__accounts_subscribed', () => {
  const sent: string[] = [];
  const frames: unknown[] = [];
  let channel: { onOpen?: (socket: WebSocket) => void; onMessage: (text: string) => boolean } | undefined;
  const socket = {
    attach: (value: NonNullable<typeof channel>) => {
      channel = value;
      return () => {
        channel = undefined;
      };
    },
    start: () => undefined,
    stop: () => undefined,
  };
  const stop = subscribeWallet(socket, (frame) => frames.push(frame));
  channel?.onOpen?.({ send: (text: string) => sent.push(text) } as unknown as WebSocket);
  channel?.onMessage('{"admin":{"accounts":["pk(a)"]}}');
  channel?.onMessage('"00ff"');
  stop();
  expect([sent, frames, channel]).toEqual([
    [CONFIGURATION_TARGET, walletTarget('pk(a)'), walletTarget('pk(a)')],
    [{ kind: 'accounts', accounts: ['pk(a)'] }, { kind: 'touched' }],
    undefined,
  ]);
});

test('wallet__order_accounts__new__first', () => {
  expect(orderAccounts(['a', 'b', 'c'], ['c', 'a'])).toEqual(['b', 'c', 'a']);
});

test('wallet__order_accounts__removed__dropped', () => {
  expect(orderAccounts(['a'], ['b', 'a'])).toEqual(['a']);
});

test('wallet__move_item__down__swapped', () => {
  expect(moveItem(['a', 'b', 'c'], 0, 1)).toEqual(['b', 'a', 'c']);
});
