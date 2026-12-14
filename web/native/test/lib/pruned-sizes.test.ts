import { afterEach, expect, test, vi } from 'vitest';
import { createLibbitcoinClient } from '@/lib/api/providers/libbitcoin';
import { fetchGraphTransaction } from '@/lib/api/transaction-graph';
import { packageSummary } from '@/lib/graph-workspace';
import { formatRate, transactionRate } from '@/lib/utils/format';
import { formatGraphFeeRate } from '@/lib/utils/transaction-graph';

const id = 'a'.repeat(64);
const parent = 'b'.repeat(64);
const hash = 'c'.repeat(64);
const configuration = {
  store: { address: true, filter: false, turbo: true, silent: null, pruned: 10 },
  node: { network: 'mainnet' },
  network: {},
  prefix: { p2kh: 0, p2sh: 5, witness: 'bc' },
  wallet: {},
  forks: {},
};

// Two 36-byte records. The coinbase is complete even on a pruned block.
function records(maximal: number) {
  const data = new ArrayBuffer(72);
  const view = new DataView(data);
  view.setUint32(0, 150, true);
  view.setUint32(4, 150, true);
  view.setUint32(36, 85, true);
  view.setUint32(40, maximal, true);
  view.setUint32(60, 640, true);
  return data;
}

function node(pruned: boolean) {
  const baseUrl = pruned ? 'http://pruned.test' : 'http://complete.test';
  const tx = { outputs: [{ value: 4000, script: '' }] };
  const details = {
    coinbase: false,
    nominal: 85,
    value: 4640,
    spend: 4000,
    fee: 640,
    confirmed: { height: 10, position: 1 },
    ...(!pruned && { maximal: 105, segregated: true, weight: 360, virtual: 90 }),
  };
  const state = { count: 2, size: 500, ...(!pruned && { weight: 2080 }) };
  const record = records(105).slice(36);
  const timed = new ArrayBuffer(40);
  new Uint8Array(timed).set(new Uint8Array(record));
  new DataView(timed).setUint32(36, 1234, true);
  const responses: Record<string, unknown> = {
    '/v1/configuration': configuration,
    '/v1/top': [{ height: 11, hash }],
    '/v1/block/confirmed/10/header/context': { state, subsidy: 5000000000 },
    '/v1/block/confirmed/10/tx/0': { outputs: [{ value: 5000000640 }] },
    '/v1/block/confirmed/10/txs/details': records(pruned ? 0 : 105),
    '/v1/txs/unconfirmed/details': timed,
    '/v1/template/12/txs/details': record,
    [`/v1/tx/${id}`]: pruned ? 'Not Found' : tx,
    [`/v1/tx/${id}/details`]: details,
    [`/v1/tx/${id}/header`]: { height: 10, hash },
    [`/v1/output/${id}`]: tx.outputs,
    [`/v1/input/${id}`]: [{ point: { hash: parent, index: 1 } }],
  };
  class Socket extends EventTarget {
    constructor() {
      super();
      queueMicrotask(() => this.dispatchEvent(new Event('open')));
    }
    send(target: string) {
      const reply = responses[target.split('?')[0]];
      if (reply === undefined) throw new Error(target);
      const data =
        typeof reply === 'string' || reply instanceof ArrayBuffer ? reply : JSON.stringify(reply);
      queueMicrotask(() => this.dispatchEvent(new MessageEvent('message', { data })));
    }
    close() {}
  }
  vi.stubGlobal('WebSocket', Socket);
  return { client: createLibbitcoinClient({ baseUrl }), baseUrl };
}

afterEach(() => {
  vi.unstubAllGlobals();
});

test('getBlockStats__pruned__keeps_nominal_size_and_fees', async () => {
  const { client } = node(true);
  const stats = await client.getBlockStats('10');
  expect(stats).toMatchObject({ nominal: 500, feesSats: 640, subsidySats: 5000000000 });
  expect(stats.size).toBeUndefined();
  expect(stats.weight).toBeUndefined();
});

test('getBlockTransactionDetails__zero_maximal__only_affected_sizes_are_unknown', async () => {
  const { client } = node(true);
  const rows = await client.getBlockTransactionDetails({ chain: 'confirmed', id: '10' });
  expect(rows[0]).toMatchObject({ virtual: 150, weight: 600, segregated: false });
  expect(rows[1]).toMatchObject({ nominal: 85, fee: 640 });
  expect(transactionRate(rows[0])).toBe(0);
  expect(transactionRate(rows[1])).toBeUndefined();
  for (const key of ['segregated', 'maximal', 'weight', 'virtual'] as const)
    expect(rows[1][key]).toBeUndefined();
});

test('getTransactionHeader__pruned__keeps_fee_and_nominal_size', async () => {
  const { client } = node(true);
  const tx = await client.getTransactionHeader(id);
  expect(tx).toMatchObject({ nominal: 85, feeSats: 640, feeRate: null });
  expect(tx.size).toBeUndefined();
  expect(tx.weight).toBeUndefined();
  const sizes = await client.getTransactionSizes(id);
  expect(sizes.fee).toBe(640);
  expect(transactionRate(sizes)).toBeUndefined();
});

test('fetchGraphTransaction__pruned__keeps_connections_without_rate', async () => {
  const { baseUrl } = node(true);
  const graph = await fetchGraphTransaction(baseUrl, id, new AbortController().signal);
  expect(graph).toMatchObject({
    status: 'confirmed',
    fee: 640,
    inputs: [{ hash: parent, index: 1 }],
    outputs: [4000],
  });
  expect(graph.virtual).toBeUndefined();
  expect(formatGraphFeeRate(graph)).toBe('Unavailable');
  const pending = { ...graph, status: 'unconfirmed' as const, inputs: [] };
  expect(packageSummary([pending], true)).toMatchObject({
    rate: undefined,
    reasons: ['Fee or virtual-size data is unavailable.'],
  });
});

test('getBlockStats__complete__preserves_sizes_and_rates', async () => {
  const { client, baseUrl } = node(false);
  await expect(client.getBlockStats('10')).resolves.toMatchObject({ size: 580, weight: 2080 });
  const rows = await client.getBlockTransactionDetails({ chain: 'confirmed', id: '10' });
  expect(rows[1]).toMatchObject({ virtual: 90, weight: 360, maximal: 105, segregated: true });
  const tx = await client.getTransactionHeader(id);
  expect(tx).toMatchObject({ size: 105, weight: 360, feeRate: 640 / 90 });
  const graph = await fetchGraphTransaction(baseUrl, id, new AbortController().signal);
  expect(formatGraphFeeRate(graph)).toBe(formatRate(640 / 90));
});

test('getTemplate__pruned_node__pool_and_template_still_have_complete_sizes', async () => {
  const { client } = node(true);
  const tx = { nominal: 85, maximal: 105, virtual: 90, weight: 360, fee: 640, segregated: true };
  await expect(client.getTemplate(12)).resolves.toMatchObject([tx]);
  await expect(client.getUnconfirmedTransactionDetails()).resolves.toMatchObject([
    { ...tx, time: 1234 },
  ]);
});
