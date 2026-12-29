import { afterEach, expect, test, vi } from 'vitest';
import { createLibbitcoinClient } from '@/lib/api/providers/libbitcoin';
import {
  analyzeAncestors,
  analyzeSpenders,
  confirmationRoot,
  poolPosition,
  transactionWithHeader,
} from '@/lib/confirmation';

const id = 'a'.repeat(64);
const parent = 'b'.repeat(64);
const funding = 'c'.repeat(64);
const rival = 'd'.repeat(64);
const signal = new AbortController().signal;
const tx = {
  txid: id,
  hash: id,
  status: 'unconfirmed' as const,
  confirmable: true,
  confirmations: 0,
  feeSats: 420,
  virtual: 100,
  inputs: [],
  outputs: [],
  totalOutput: 500,
};
const root = confirmationRoot(tx, [
  { index: 0, prevTxId: parent, prevOutputIndex: 1 },
  { index: 1, prevTxId: parent, prevOutputIndex: 2 },
]);

// Serve real native requests through a fresh request pool for each case.
function node(name: string, responses: Record<string, unknown>) {
  const requests: string[] = [];
  class Socket extends EventTarget {
    constructor() {
      super();
      queueMicrotask(() => this.dispatchEvent(new Event('open')));
    }
    send(target: string) {
      requests.push(target);
      const reply = responses[target.split('?')[0]] ?? 'Service Unavailable';
      const data =
        typeof reply === 'string' || reply instanceof ArrayBuffer ? reply : JSON.stringify(reply);
      queueMicrotask(() => this.dispatchEvent(new MessageEvent('message', { data })));
    }
    close() {}
  }
  vi.stubGlobal('WebSocket', Socket);
  return { endpoint: `http://${name}.test`, requests };
}

afterEach(() => {
  vi.unstubAllGlobals();
});

test('the newer tip supplies confirmation data while full inputs survive confirmation and reorganization', () => {
  const full = { ...tx, tipRevision: 1, inputs: [{ index: 0, prevTxId: parent, prevOutputIndex: 0 }] };
  const header = {
    ...tx, tipRevision: 2, status: 'confirmed' as const, confirmable: false,
    blockHeight: 101, blockHash: funding, confirmations: 1, receivedTime: 123, sigops: 4,
  };
  const confirmed = transactionWithHeader(full, header)!;
  expect(confirmed).toEqual({ ...header, inputs: full.inputs });
  expect(transactionWithHeader(confirmed, tx)).toBe(confirmed);
  const replaced = transactionWithHeader(confirmed, { ...tx, tipRevision: 3, receivedTime: 100 })!;
  expect(replaced).toMatchObject({ ...full, tipRevision: 3, receivedTime: 100 });
  expect(replaced.blockHeight).toBeUndefined();
  expect(replaced.blockHash).toBeUndefined();
  expect(replaced.sigops).toBeUndefined();
  expect(transactionWithHeader(replaced, header)).toBe(replaced);
  expect(transactionWithHeader(undefined, header)).toBe(header);
  expect(transactionWithHeader(full, undefined)).toBe(full);
});

test('the transaction rate uses the native virtual size before and after confirmation', async () => {
  const responses: Record<string, unknown> = {
    '/v1/configuration': {
      store: { address: true, filter: false, turbo: true, silent: null },
      node: { network: 'mainnet' },
      network: {},
      prefix: { p2kh: 0, p2sh: 5, witness: 'bc' },
      wallet: {},
      forks: {},
    },
    '/v1/top': [{ height: 100, hash: funding }],
    [`/v1/tx/${id}`]: {
      hash: id,
      version: 2,
      locktime: 0,
      inputs: [{ point: { hash: parent, index: 0 }, script: '', sequence: 0 }],
      outputs: [{ value: 500, script: '' }],
    },
    [`/v1/output/${parent}/0`]: { value: 920, script: '' },
    [`/v1/tx/${id}/details`]: {
      coinbase: false,
      confirmable: true,
      fee: 420,
      weight: 399,
      virtual: 100,
    },
    [`/v1/tx/${id}/header`]: 'Not Found',
  };
  const { endpoint } = node('fee-rate', responses);
  const client = createLibbitcoinClient({ baseUrl: endpoint });
  await expect(client.getTransaction(id)).resolves.toMatchObject({
    status: 'unconfirmed',
    feeRate: 4.2,
  });
  responses[`/v1/tx/${id}/header`] = { height: 100, hash: funding };
  await expect(client.getTransaction(id)).resolves.toMatchObject({
    status: 'confirmed',
    feeRate: 4.2,
  });
  await expect(client.getTransactionHeader(id)).resolves.toMatchObject({
    status: 'confirmed',
    feeRate: 4.2,
  });
});

test('the package counts shared ancestors once and stops at confirmed parents', async () => {
  const { endpoint, requests } = node('ancestors', {
    [`/v1/tx/${parent}/details`]: { coinbase: false, confirmable: true, fee: 200, virtual: 100 },
    [`/v1/input/${parent}`]: [{ point: { hash: funding, index: 0 } }],
    [`/v1/tx/${funding}/details`]: { coinbase: false, confirmed: { height: 20 } },
  });
  const result = await analyzeAncestors(endpoint, root, signal);
  expect(result).toMatchObject({ complete: true, ids: [parent], rate: 3.1 });
  expect(requests).toEqual([
    `/v1/tx/${parent}/details?format=json`,
    `/v1/input/${parent}?format=json&witness=false`,
    `/v1/tx/${funding}/details?format=json`,
  ]);
});

test('a missing ancestor or missing input suppresses the package rate', async () => {
  const { endpoint } = node('failed', {});
  const result = await analyzeAncestors(endpoint, root, signal);
  expect(result.complete).toBe(false);
  expect(result.rate).toBeUndefined();
  expect(confirmationRoot(tx).inputs).toBeNull();
  expect(confirmationRoot(tx, [{ index: 0 }]).inputs).toBeNull();
});

test('no package rate for a conflicted transaction or a missing virtual size', async () => {
  const { endpoint } = node('conflicted', {
    [`/v1/tx/${parent}/details`]: { coinbase: false, confirmed: { height: 40 } },
  });
  for (const changed of [
    { ...root, status: 'unconfirmable' as const },
    { ...root, virtual: undefined },
  ]) {
    const result = await analyzeAncestors(endpoint, changed, signal);
    expect(result.rate).toBeUndefined();
    expect(result.reason).toBeTruthy();
  }
});

test('a rival spending two of the same outputs is counted once and the root is excluded', async () => {
  const spends = [
    { hash: id, index: 0 },
    { hash: rival, index: 1 },
  ];
  const { endpoint } = node('alternatives', {
    [`/v1/output/${parent}/1/spenders`]: spends,
    [`/v1/output/${parent}/2/spenders`]: spends,
  });
  expect(await analyzeSpenders(endpoint, root, signal)).toMatchObject({
    ids: [rival],
    parents: [parent],
    read: 2,
    complete: true,
  });
});

test('failed input checks are distinguished from no known competing spends', async () => {
  const { endpoint } = node('missing-spenders', {
    [`/v1/output/${parent}/1/spenders`]: 'Not Found',
  });
  expect(await analyzeSpenders(endpoint, root, signal)).toMatchObject({
    ids: [],
    read: 1,
    total: 2,
    complete: false,
  });
});

test('automatic scans are bounded and report truncation', async () => {
  const { endpoint, requests } = node('bounded', {});
  const large = {
    ...root,
    inputs: Array.from({ length: 150 }, (_, index) => ({
      hash: (index + 1).toString(16).padStart(64, '0'),
      index,
    })),
  };
  const group = await analyzeAncestors(endpoint, large, signal);
  expect(group.complete).toBe(false);
  expect(group.rate).toBeUndefined();
  expect(requests).toHaveLength(24);
  const conflicts = await analyzeSpenders(endpoint, large, signal);
  expect(conflicts.complete).toBe(false);
  expect(requests).toHaveLength(48);
});

test('cancelled reads do not become incomplete or empty results', async () => {
  const { endpoint, requests } = node('cancelled', {});
  const abort = new AbortController();
  abort.abort();
  await expect(analyzeAncestors(endpoint, root, abort.signal)).rejects.toMatchObject({
    name: 'AbortError',
  });
  await expect(analyzeSpenders(endpoint, root, abort.signal)).rejects.toMatchObject({
    name: 'AbortError',
  });
  expect(requests).toHaveLength(0);
});

test('pool position uses virtual size and bounds the bin that crosses the rate', () => {
  const bins: [number, number][] = [
    [12, 100],
    [6, 300],
    [1, 600],
  ];
  expect(poolPosition(bins, 6)).toEqual({ higher: 100, boundary: 300, total: 1000 });
  expect(poolPosition(bins, 0)).toEqual({ higher: 1000, boundary: 0, total: 1000 });
  expect(poolPosition(bins, 20)).toEqual({ higher: 0, boundary: 100, total: 1000 });
  expect(poolPosition([], 1)).toBeUndefined();
  expect(
    poolPosition(
      [
        [1, 100],
        [3, 200],
      ],
      2
    )
  ).toBeUndefined();
});

test('truncated template hashes cannot establish exclusion from a template', async () => {
  const { endpoint } = node('template-hashes', { '/v1/template/10/txs': new ArrayBuffer(33) });
  const client = createLibbitcoinClient({ baseUrl: endpoint });
  await expect(client.getTemplateTransactionHashes(10)).rejects.toThrow('Incomplete template');
});
