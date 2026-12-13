import { expect, test } from 'vitest';
import { claimFaucet, FaucetRefusedError, faucetRefusal, faucetTarget, parseFaucetBalance } from '@/lib/faucet';

const address = 'tb1qw508d6qejxtdg4y5r3zarvary0c5xw7kxpjzsx';
const txid = 'ab'.repeat(32);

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
