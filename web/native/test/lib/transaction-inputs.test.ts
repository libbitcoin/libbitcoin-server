import { afterEach, expect, test, vi } from 'vitest';
import { createLibbitcoinClient } from '@/lib/api/providers/libbitcoin';
import { mapTransaction } from '@/lib/api/providers/libbitcoin-mapper';

const id = 'a'.repeat(64);
const parent = 'b'.repeat(64);
const input = (index: number) => ({ point: { hash: parent, index }, script: '', sequence: 0 });
const output = (value: number) => ({ value, script: '' });
const tx = {
  hash: id,
  version: 1,
  locktime: 0,
  inputs: [input(0), input(1)],
  outputs: [output(9000)],
};
const params = { p2pkh: 0, p2sh: 5, hrp: 'bc' };

test('mapTransaction__incomplete_prevouts__no_subtotal_in_either_order', () => {
  const known = output(5000);
  for (const prevouts of [[known, null], [undefined, known], [known], []]) {
    const result = mapTransaction(tx, prevouts, params, {});
    expect(result.totalInput).toBeNull();
    expect(result.totalOutput).toBe(9000);
    expect(result.inputs.map((item) => item.valueSats)).toEqual([
      prevouts[0]?.value,
      prevouts[1]?.value,
    ]);
  }
});

const total = (a: number, b: number) =>
  mapTransaction(tx, [output(a), output(b)], params, {}).totalInput;

test('mapTransaction__complete_prevouts__includes_zero_values', () => {
  expect(total(5000, 6000)).toBe(11000);
  expect(total(0, 10000)).toBe(10000);
  expect(total(0, 0)).toBe(0);
});

test('mapTransaction__invalid_prevout_or_unsafe_sum__no_total', () => {
  for (const value of [-1, Number.NaN, 1.5, Number.MAX_SAFE_INTEGER]) {
    expect(total(5000, value)).toBeNull();
  }
});

function clientFor(name: string, details: unknown, transaction = tx) {
  const responses: Record<string, unknown> = {
    '/v1/configuration': {
      store: { address: true, filter: false, turbo: true, silent: null },
      node: { network: 'mainnet' },
      network: {},
      prefix: { p2kh: 0, p2sh: 5, witness: 'bc' },
      wallet: {},
      forks: {},
    },
    '/v1/top': [{ height: 100, hash: 'd'.repeat(64) }],
    [`/v1/tx/${id}`]: transaction,
    [`/v1/tx/${id}/header`]: { height: 99, hash: 'c'.repeat(64) },
    [`/v1/tx/${id}/details`]: details,
    [`/v1/output/${parent}/0`]: output(5000),
    [`/v1/output/${parent}/1`]: 'Service Unavailable',
  };
  class Socket extends EventTarget {
    constructor() {
      super();
      queueMicrotask(() => this.dispatchEvent(new Event('open')));
    }
    send(target: string) {
      const reply = responses[target.split('?')[0]];
      if (reply === undefined) throw new Error(target);
      const data = typeof reply === 'string' ? reply : JSON.stringify(reply);
      queueMicrotask(() => this.dispatchEvent(new MessageEvent('message', { data })));
    }
    close() {}
  }
  vi.stubGlobal('WebSocket', Socket);
  return createLibbitcoinClient({ baseUrl: `http://${name}.test` });
}

afterEach(() => {
  vi.unstubAllGlobals();
});

test('getTransaction__details_and_one_prevout_failed__keeps_known_input_only', async () => {
  const client = clientFor('partial', 'Service Unavailable');
  const result = await client.getTransaction(id);
  expect(result.inputs.map((item) => item.valueSats)).toEqual([5000, undefined]);
  expect(result.totalInput).toBeNull();
  expect(result.totalOutput).toBe(9000);
  expect(result.feeSats).toBeUndefined();
});

test('getTransaction__one_prevout_failed__uses_native_total_and_fee', async () => {
  const client = clientFor('native-total', {
    coinbase: false,
    value: 11000,
    spend: 9000,
    fee: 2000,
  });
  const result = await client.getTransaction(id);
  expect(result.inputs.map((item) => item.valueSats)).toEqual([5000, undefined]);
  expect(result).toMatchObject({ totalInput: 11000, totalOutput: 9000, feeSats: 2000 });
});

test('getTransaction__coinbase__no_input_total_in_either_read', async () => {
  const coinbase = {
    ...tx,
    inputs: [{ ...input(0), point: { hash: '0'.repeat(64), index: 0xffffffff } }],
  };
  const client = clientFor('coinbase', { coinbase: true, value: 0, spend: 9000, fee: 0 }, coinbase);
  await expect(client.getTransactionHeader(id)).resolves.toMatchObject({ totalInput: null });
  await expect(client.getTransaction(id)).resolves.toMatchObject({ totalInput: null });
});
