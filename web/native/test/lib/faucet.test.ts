import { expect, test } from 'vitest';
import {
  FAUCET_TARGET,
  claimFaucet,
  claimWait,
  faucetKind,
  faucetEntries,
  faucetTotals,
  formatCountdown,
  loadClaims,
  readFaucetState,
  saveClaim,
} from '@/lib/faucet';
import type { SocketReply } from '@/lib/api/request-pool';
import { walletEntries, type WalletTx } from '@/lib/wallet';

const address = 'tb1qw508d6qejxtdg4y5r3zarvary0c5xw7kxpjzsx';
const txid = 'ab'.repeat(32);

const hash = (name: string) => name.padEnd(64, '0');

const tx = (fields: Partial<WalletTx>): WalletTx => ({
  height: null,
  position: 0,
  time: 0,
  coinbase: false,
  outputs: [],
  inputs: [],
  ...fields,
  hash: hash(fields.hash ?? 'a'),
});

// A storage of the values set, in place of the browser's.
function storage(): Storage {
  const items = new Map<string, string>();
  return {
    getItem: (key: string) => items.get(key) ?? null,
    setItem: (key: string, value: string) => void items.set(key, value),
  } as Storage;
}

// Socket that records targets and answers each with reply.
function answering(reply: SocketReply) {
  const targets: string[] = [];
  const ask = (target: string) => {
    targets.push(target);
    return Promise.resolve(reply);
  };
  return { targets, ask };
}

test('claimFaucet__paid__posts_address_and_returns_txid', async () => {
  const { targets, ask } = answering(`"${txid}"`);
  await expect(claimFaucet(address, ask)).resolves.toBe(txid);
  expect(targets).toEqual([`/v1/faucet?format=json\n${address}`]);
});

test('claimFaucet__not_a_txid__reply_text', async () => {
  const { ask } = answering('faucet_cooldown\n');
  await expect(claimFaucet(address, ask)).rejects.toThrow('faucet_cooldown');
});

test('claimFaucet__empty_reply__invalid_response', async () => {
  const { ask } = answering('');
  await expect(claimFaucet(address, ask)).rejects.toThrow('Invalid response from the faucet.');
});

test('claimFaucet__socket_failure__error', async () => {
  await expect(claimFaucet(address, () => Promise.reject(new TypeError('The socket closed.')))).rejects.toThrow('The socket closed.');
});

test('loadClaims__nothing_saved__empty', () => {
  expect(loadClaims('faucet', storage())).toEqual([]);
});

test('loadClaims__no_storage__empty', () => {
  expect(loadClaims('faucet', null)).toEqual([]);
});

test('saveClaim__second_claim__latest_first_and_kept', () => {
  const kept = storage();
  saveClaim('faucet', { txid, address, time: 1 }, kept);
  const later = { txid: hash('c'), address, time: 2 };
  expect(saveClaim('faucet', later, kept)).toEqual([later, { txid, address, time: 1 }]);
  expect(loadClaims('faucet', kept)).toEqual([later, { txid, address, time: 1 }]);
});

test('loadClaims__other_faucet__empty', () => {
  const kept = storage();
  saveClaim('faucet', { txid, address, time: 1 }, kept);
  expect(loadClaims('other', kept)).toEqual([]);
});

test('loadClaims__malformed_entries__dropped', () => {
  const kept = storage();
  kept.setItem('libbitcoinNativeFaucetClaims.faucet', JSON.stringify([{ txid: 'no', address, time: 1 }, { txid, address, time: 2 }]));
  expect(loadClaims('faucet', kept)).toEqual([{ txid, address, time: 2 }]);
});

test('readFaucetState__limited__asks_target_and_returns_state', async () => {
  const { targets, ask } = answering('{"spendable":5,"next_claim_seconds":4,"daily_remaining":3,"daily_reset_seconds":2}');
  await expect(readFaucetState(ask)).resolves.toEqual({
    spendable: 5,
    nextClaimSeconds: 4,
    dailyRemaining: 3,
    dailyResetSeconds: 2,
  });
  expect(targets).toEqual([FAUCET_TARGET]);
});

test('readFaucetState__unlimited__null_limits', async () => {
  const { ask } = answering('{"spendable":5,"next_claim_seconds":0,"daily_remaining":null,"daily_reset_seconds":null}');
  await expect(readFaucetState(ask)).resolves.toMatchObject({ dailyRemaining: null, dailyResetSeconds: null });
});

test('readFaucetState__other_reply__invalid_response', async () => {
  const { ask } = answering('{}');
  await expect(readFaucetState(ask)).rejects.toThrow('Invalid response from the faucet.');
});

const state = { spendable: 0, nextClaimSeconds: 60, dailyRemaining: 100, dailyResetSeconds: 7_200 };

test('claimWait__amount_remaining__cooldown', () => {
  expect(claimWait(state, 100)).toBe(60);
  expect(claimWait({ ...state, dailyRemaining: null, dailyResetSeconds: null }, 100)).toBe(60);
});

test('claimWait__daily_limit_exhausted__later_of_cooldown_and_reset', () => {
  expect(claimWait(state, 101)).toBe(7_200);
  expect(claimWait({ ...state, dailyResetSeconds: 10 }, 101)).toBe(60);
});

test('formatCountdown__hours__shown', () => {
  expect(formatCountdown(3_599_000)).toBe('59:59');
  expect(formatCountdown(7_265_000)).toBe('2:01:05');
});

test('formatCountdown__part_of_a_second__rounded_up', () => {
  expect(formatCountdown(61_001)).toBe('1:02');
  expect(formatCountdown(-5)).toBe('0:00');
});

test('faucetKind__spend_reward_and_receipt__paid_mined_deposit', () => {
  const ledger = walletEntries([
    tx({ hash: 'a', height: 1, coinbase: true, outputs: [{ index: 0, value: 500 }] }),
    tx({ hash: 'b', height: 2, outputs: [{ index: 0, value: 300 }] }),
    tx({ hash: 'c', height: 3, outputs: [{ index: 1, value: 180 }], inputs: [{ hash: hash('b'), index: 0, value: 300 }] }),
  ], 200);
  expect(ledger.entries().map(faucetKind)).toEqual(['paid', 'deposit', 'mined']);
});

const history = () => walletEntries([
  tx({ hash: 'a', height: 1, time: 100, coinbase: true, outputs: [{ index: 0, value: 500 }] }),
  tx({ hash: 'b', height: 2, time: 200, outputs: [{ index: 0, value: 300 }] }),
  tx({ hash: 'c', height: 3, time: 300, outputs: [{ index: 1, value: 180 }], inputs: [{ hash: hash('b'), index: 0, value: 300 }] }),
  tx({ hash: 'd', time: 90_000, outputs: [{ index: 1, value: 70 }], inputs: [{ hash: hash('c'), index: 1, value: 180 }] }),
], 200);

test('faucetTotals__payments_and_receipts__counted_and_summed', () => {
  expect(faucetTotals(history(), 90_100)).toEqual({ payments: 2, paid: 230, dayPayments: 1, dayPaid: 110, latest: 90_000, received: 800 });
});

test('faucetTotals__no_payments__none_and_no_latest', () => {
  const ledger = walletEntries([tx({ hash: 'b', height: 2, time: 200, outputs: [{ index: 0, value: 300 }] })], 200);
  expect(faucetTotals(ledger, 300)).toEqual({ payments: 0, paid: 0, dayPayments: 0, dayPaid: 0, latest: null, received: 300 });
});

test('faucetEntries__paid__payments_latest_first', () => {
  expect(faucetEntries(history(), true, 10).map((entry) => entry.tx.hash)).toEqual([hash('d'), hash('c')]);
});

test('faucetEntries__funding__receipts_within_limit', () => {
  expect(faucetEntries(history(), false, 1).map((entry) => entry.tx.hash)).toEqual([hash('b')]);
});
