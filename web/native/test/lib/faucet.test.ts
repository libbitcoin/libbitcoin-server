import { expect, test } from 'vitest';
import {
  claimFaucet,
  cooldownEnd,
  dailyRemaining,
  faucetKind,
  FaucetRefusedError,
  faucetRefusal,
  faucetEntries,
  faucetTarget,
  faucetTotals,
  formatCountdown,
  fundedClaims,
  loadClaims,
  parseFaucetBalance,
  saveClaim,
} from '@/lib/faucet';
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

// A fetch that records its request and answers with the status and body.
function answering(status: number, body: string) {
  const calls: { url: string; init?: RequestInit }[] = [];
  const request = ((url: string, init?: RequestInit) => {
    calls.push({ url, init });
    return Promise.resolve(new Response(body, { status }));
  }) as typeof fetch;
  return { calls, request };
}

test('faucetTarget__address__json_target', () => {
  expect(faucetTarget(address)).toBe(`/v1/faucet/${address}?format=json`);
});

test('faucetTarget__reserved_characters__encoded', () => {
  expect(faucetTarget('a/b?c')).toBe('/v1/faucet/a%2Fb%3Fc?format=json');
});

test('claimFaucet__paid__posts_without_body_and_returns_txid', async () => {
  const { calls, request } = answering(200, `"${txid}"`);
  await expect(claimFaucet('http://node', address, request)).resolves.toBe(txid);
  expect(calls).toEqual([{ url: `http://node/v1/faucet/${address}?format=json`, init: { method: 'POST', headers: { 'Content-Type': 'text/plain' }, body: '' } }]);
});

test('claimFaucet__refused__status_and_reason', async () => {
  const { request } = answering(429, 'faucet_cooldown\n');
  await expect(claimFaucet('http://node', address, request)).rejects.toMatchObject({ name: 'FaucetRefusedError', status: 429, reason: 'faucet_cooldown' });
});

test('claimFaucet__malformed_txid__type_error', async () => {
  const { request } = answering(200, '"not a txid"');
  await expect(claimFaucet('http://node', address, request)).rejects.toBeInstanceOf(TypeError);
});

test('faucetRefusal__faucet_reasons__messages', () => {
  expect([
    faucetRefusal(new FaucetRefusedError(429, 'faucet_cooldown'), 10),
    faucetRefusal(new FaucetRefusedError(429, 'faucet_cooldown')),
    faucetRefusal(new FaucetRefusedError(429, 'faucet_exhausted')),
    faucetRefusal(new FaucetRefusedError(503, 'faucet_unfunded')),
    faucetRefusal(new FaucetRefusedError(503, 'faucet_busy')),
  ]).toEqual([
    'Already claimed. One claim per address and client every 10 minutes.',
    'Already claimed, try again later.',
    'The faucet has paid its limit for today.',
    'The faucet is empty.',
    'The faucet is paying another claim, try again.',
  ]);
});

test('faucetRefusal__statuses__messages', () => {
  expect([
    faucetRefusal(new FaucetRefusedError(400, 'Bad Request')),
    faucetRefusal(new FaucetRefusedError(401, '')),
    faucetRefusal(new FaucetRefusedError(403, '')),
    faucetRefusal(new FaucetRefusedError(501, '')),
    faucetRefusal(new FaucetRefusedError(500, '')),
  ]).toEqual(['The address was not accepted.', 'Not authorized.', 'Not authorized.', 'The faucet is not enabled.', 'The claim failed (HTTP 500).']);
});

test('faucetRefusal__not_a_refusal__unreachable', () => {
  expect(faucetRefusal(new TypeError('Failed to fetch'))).toBe('The faucet could not be reached.');
});

test('parseFaucetBalance reads the spendable and immature satoshis', () => {
  expect(
    parseFaucetBalance({ address: 'tb1q', spendable: 150_000, immature: 5_000_000_000, unconfirmed: 7 })
  ).toEqual({
    spendable: 150_000,
    immature: 5_000_000_000,
    unconfirmed: 7,
  });
});

test('parseFaucetBalance rejects a malformed balance', () => {
  expect(() => parseFaucetBalance({ spendable: -1, immature: 0, unconfirmed: 0 })).toThrow(TypeError);
  expect(() => parseFaucetBalance({ spendable: 1, immature: 0 })).toThrow(TypeError);
  expect(() => parseFaucetBalance(null)).toThrow(TypeError);
});

test('fundedClaims__balance_of_two_and_a_half__two', () => {
  expect(fundedClaims(250_000, 100_000)).toBe(2);
});

test('fundedClaims__amount_unknown__undefined', () => {
  expect(fundedClaims(250_000)).toBeUndefined();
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

test('cooldownEnd__claims__cooldown_after_latest', () => {
  expect(cooldownEnd([{ txid, address, time: 5_000 }, { txid, address, time: 1_000 }], 10)).toBe(605_000);
});

test('cooldownEnd__no_claims_or_no_cooldown__undefined', () => {
  expect(cooldownEnd([], 10)).toBeUndefined();
  expect(cooldownEnd([{ txid, address, time: 5_000 }], 0)).toBeUndefined();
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

test('parseFaucetBalance__daily_paid__served', () => {
  expect(parseFaucetBalance({ spendable: 5, immature: 0, unconfirmed: 0, daily_paid: 3 })).toEqual({ spendable: 5, immature: 0, unconfirmed: 0, dailyPaid: 3 });
});

test('parseFaucetBalance__negative_daily_paid__type_error', () => {
  expect(() => parseFaucetBalance({ spendable: 5, immature: 0, unconfirmed: 0, daily_paid: -1 })).toThrow(TypeError);
});

test('dailyRemaining__limit_partly_paid__difference', () => {
  expect(dailyRemaining(1_000, 300)).toBe(700);
});

test('dailyRemaining__paid_over_limit__zero', () => {
  expect(dailyRemaining(1_000, 1_200)).toBe(0);
});

test('dailyRemaining__unlimited_or_not_served__undefined', () => {
  expect(dailyRemaining(0, 300)).toBeUndefined();
  expect(dailyRemaining(1_000)).toBeUndefined();
});
