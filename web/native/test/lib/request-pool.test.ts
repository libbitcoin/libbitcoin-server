import { afterEach, expect, test, vi } from 'vitest';
import { replyStatus, requestPool, type PoolListener } from '@/lib/api/request-pool';
import { createLibbitcoinClient, fetchJson } from '@/lib/api/providers/libbitcoin';
import { openAccountFeed, walletStopTarget, walletTarget } from '@/lib/wallet';

test('replyStatus__empty__not_found', () => {
  expect(replyStatus('')).toBe(404);
});

test('replyStatus__reason_phrase__status', () => {
  expect([replyStatus('Bad Request [target=\nreason=invalid_target]'), replyStatus('Not Acceptable'), replyStatus('Service Unavailable')]).toEqual([400, 406, 503]);
});

test('replyStatus__json_or_phrase_prefix__undefined', () => {
  expect([replyStatus('{"count":1}'), replyStatus('Not Acceptably'), replyStatus('51')]).toEqual([undefined, undefined, undefined]);
});

// Sockets that open at once, record what each sends, and deliver a message.
class FakeSocket extends EventTarget {
  static made: FakeSocket[] = [];
  readyState = 1;
  binaryType = '';
  sent: string[] = [];
  closed = false;
  constructor(readonly url: string) {
    super();
    FakeSocket.made.push(this);
    queueMicrotask(() => this.dispatchEvent(new Event('open')));
  }
  send(text: string) {
    this.sent.push(text);
  }
  close() {
    this.closed = true;
  }
  message(data: string | ArrayBuffer) {
    this.dispatchEvent(new MessageEvent('message', { data }));
  }
}

const opened = async () => {
  vi.stubGlobal('WebSocket', FakeSocket);
  FakeSocket.made = [];
  await Promise.resolve();
};

afterEach(() => {
  vi.useRealTimers();
  vi.unstubAllGlobals();
});

// A listener that records its notifications and closes.
const holder = () => {
  const notes: string[] = [];
  let closes = 0;
  const listener: PoolListener = {
    notify: (text) => notes.push(text),
    close: () => {
      closes += 1;
    },
  };
  return { listener, notes, closes: () => closes };
};

const settle = async () => {
  for (let round = 0; round < 4; round += 1) await Promise.resolve();
};

test('requestPool__leases__own_sockets', async () => {
  await opened();
  const pool = requestPool('ws://node');
  pool.lease(holder().listener);
  pool.lease(holder().listener);
  expect(FakeSocket.made.length).toBe(2);
});

test('requestPool__lease_notification__to_holder_not_reply', async () => {
  await opened();
  const pool = requestPool('ws://node', 1);
  const held = holder();
  const replies: string[] = [];
  const lease = pool.lease(held.listener);
  lease.send('/a', (text) => replies.push(text));
  await settle();
  FakeSocket.made[0].message('{"notify":"account","data":{}}');
  FakeSocket.made[0].message('reply');
  expect([held.notes, replies, FakeSocket.made[0].sent]).toEqual([['{"notify":"account","data":{}}'], ['reply'], ['/a']]);
});

test('requestPool__lease_closed__socket_closed_other_holder_told', async () => {
  await opened();
  const pool = requestPool('ws://node', 1);
  const closing = holder();
  const other = holder();
  const lease = pool.lease(closing.listener);
  pool.lease(other.listener);
  lease.close();
  expect([FakeSocket.made[0].closed, closing.closes(), other.closes()]).toEqual([true, 0, 1]);
});

test('requestPool__lease_released__send_ignored', async () => {
  await opened();
  const pool = requestPool('ws://node');
  const lease = pool.lease(holder().listener);
  lease.release();
  lease.send('/a', () => undefined);
  await settle();
  expect(FakeSocket.made[0].sent).toEqual([]);
});

test('requestPool__late_notification_after_release__stop_and_next_read_keep_their_replies', async () => {
  await opened();
  const pool = requestPool('ws://node', 1);
  const held = holder();
  const lease = pool.lease(held.listener);
  const stops: string[] = [];
  lease.send('/v1/account/addr(x)/subscribe?stop=true', (reply) => stops.push(reply));
  lease.release();
  const page = pool('/v1/configuration');
  await settle();
  const socket = FakeSocket.made[0];
  expect(socket.sent).toHaveLength(1);
  socket.message('{"notify":"account","data":{}}');
  expect(socket.sent).toHaveLength(1);
  socket.message('');
  expect(socket.sent[1]).toBe('/v1/configuration');
  socket.message('{"data":{}, "notify":"account"}');
  socket.message('{"node":{}}');
  expect(held.notes).toEqual([]);
  expect(stops).toEqual(['']);
  await expect(page).resolves.toBe('{"node":{}}');
});

test.each([
  [100, 101],
  [101, 99],
  [100, 100],
])(
  'top announcements %i then %i keep the last announced hash when reads finish backwards',
  async (first, second) => {
    vi.useFakeTimers();
    await opened();
    const baseUrl = `http://tips-${String(first)}-${String(second)}.test`;
    const client = createLibbitcoinClient({ baseUrl });
    const tips: string[] = [];
    const stop = client.subscribeToEvents((event) => {
      if (event.type === 'block.new') tips.push(event.payload.hash);
    });
    await settle();
    const [stream] = FakeSocket.made;
    const header = { previous: '0'.repeat(64), timestamp: 1_700_000_000, bits: 486604799 };
    const older = { ...header, height: first, hash: 'a'.repeat(64) };
    const newer = { ...header, height: second, hash: 'b'.repeat(64) };
    stream.message(JSON.stringify([older]));
    stream.message(JSON.stringify({ notify: 'top', data: [newer] }));
    await vi.advanceTimersByTimeAsync(0);
    for (const block of [newer, older]) {
      for (const socket of FakeSocket.made) {
        const target = socket.sent.at(-1);
        if (target?.includes(block.hash)) {
          socket.message(JSON.stringify(target.includes('/context') ? {} : block));
        }
      }
      await vi.advanceTimersByTimeAsync(0);
    }
    expect(tips).toEqual([newer.hash]);
    const latest = client.getLatestBlocks(1);
    await vi.advanceTimersByTimeAsync(0);
    for (const socket of FakeSocket.made) {
      const target = socket.sent.at(-1);
      if (target?.includes('/block/confirmed/')) {
        expect(target).toContain(`/block/confirmed/${String(second)}/`);
        socket.message(JSON.stringify(target.includes('/context') ? {} : newer));
      }
    }
    await expect(latest).resolves.toMatchObject([{ hash: newer.hash }]);
    stop();
  }
);

// The socket whose last read is the target.
const reading = (target: string) => {
  const socket = FakeSocket.made.find((item) => item.sent.at(-1) === target);
  if (!socket) throw new Error(`no socket reads ${target}`);
  return socket;
};

// Answers each socket's last read of the block with the block or its context.
const answerBlock = async (block: { hash: string }) => {
  await vi.advanceTimersByTimeAsync(0);
  for (const socket of FakeSocket.made) {
    const target = socket.sent.at(-1);
    if (target?.includes(block.hash)) {
      socket.message(JSON.stringify(target.includes('/context') ? {} : block));
    }
  }
  await vi.advanceTimersByTimeAsync(0);
};

test('createLibbitcoinClient__first_top__contiguous', async () => {
  vi.useFakeTimers();
  await opened();
  const client = createLibbitcoinClient({ baseUrl: 'http://first.test' });
  const event = vi.fn();
  const stop = client.subscribeToEvents(event);
  const first = { height: 100, hash: 'd'.repeat(64), previous: 'e'.repeat(64), timestamp: 1_700_000_000, bits: 486604799 };
  await settle();
  FakeSocket.made[0].message(JSON.stringify([first]));
  await answerBlock(first);
  expect(event).toHaveBeenCalledExactlyOnceWith(expect.objectContaining({ contiguous: true }));
  stop();
});

const answerConfiguration = () => {
  reading('/v1/configuration?format=json').message(JSON.stringify({
    store: { address: true, filter: false, turbo: true, silent: null },
    node: { network: 'mainnet' }, network: {}, wallet: {}, forks: {},
    prefix: { p2kh: 0, p2sh: 5, witness: 'bc' },
  }));
};

test.each([101, 100, 99])(
  'confirmed address outputs refresh on a new tip at height %i within the cache lifetime',
  async (height) => {
    vi.useFakeTimers();
    await opened();
    const client = createLibbitcoinClient({ baseUrl: `http://balance-${String(height)}.test` });
    const address = 'e'.repeat(64);
    const path = `/v1/address/${address}/confirmed?format=data`;
    const scans = () => FakeSocket.made.flatMap((socket) => socket.sent).filter((p) => p === path);
    const balance = () => client.getAddressUtxos(address, true);
    const first = { height: 100, hash: 'a'.repeat(64), previous: '0'.repeat(64), timestamp: 1_700_000_000, bits: 486604799 };
    const next = { ...first, height, hash: 'b'.repeat(64), previous: height === 101 ? first.hash : 'c'.repeat(64) };
    const stop = client.subscribeToEvents(vi.fn());
    await settle();
    const [stream] = FakeSocket.made;
    stream.message(JSON.stringify([first]));
    await answerBlock(first);

    const initial = balance();
    await vi.advanceTimersByTimeAsync(0);
    answerConfiguration();
    await vi.advanceTimersByTimeAsync(0);
    const output = new ArrayBuffer(44);
    new DataView(output).setUint32(36, 50_000, true);
    reading(path).message(output);
    await expect(initial).resolves.toMatchObject({ total: 50_000, length: 1 });

    await vi.advanceTimersByTimeAsync(5_000);
    stream.message(JSON.stringify({ notify: 'top', data: [first] }));
    await vi.advanceTimersByTimeAsync(0);
    await expect(balance()).resolves.toMatchObject({ total: 50_000 });
    expect(scans()).toHaveLength(1);

    stream.message(JSON.stringify({ notify: 'top', data: [next] }));
    await answerBlock(next);
    const refreshed = Promise.all([balance(), balance()]);
    await vi.advanceTimersByTimeAsync(0);
    expect(scans()).toHaveLength(2);
    reading(path).message('');
    for (const result of await refreshed) expect(result).toMatchObject({ total: 0, length: 0 });
    stop();
  }
);

test('successive tips share a slow balance scan and read the latest balance once it finishes', async () => {
  vi.useFakeTimers();
  await opened();
  const client = createLibbitcoinClient({ baseUrl: 'http://slow-balance.test' });
  const address = '0'.repeat(64);
  const path = `/v1/address/${address}/confirmed?format=data`;
  const scans = () => FakeSocket.made.flatMap((socket) => socket.sent).filter((p) => p === path);
  const balances: ReturnType<typeof client.getAddressUtxos>[] = [];
  const stop = client.subscribeToEvents((event) => {
    if (event.type === 'block.new') balances.push(client.getAddressUtxos(address, true));
  });
  await settle();
  const [stream] = FakeSocket.made;
  let tip = { height: 100, hash: 'a'.repeat(64), previous: '0'.repeat(64), timestamp: 1_700_000_000, bits: 486604799 };
  stream.message(JSON.stringify([tip]));
  await answerBlock(tip);
  answerConfiguration();
  await vi.advanceTimersByTimeAsync(0);
  const first = reading(path);

  // Separate turns, spanning the cache lifetime, while the first read is outstanding.
  for (const digit of 'bcdef') {
    await vi.advanceTimersByTimeAsync(7_000);
    tip = { ...tip, height: tip.height + 1, hash: digit.repeat(64), previous: tip.hash };
    stream.message(JSON.stringify({ notify: 'top', data: [tip] }));
    await answerBlock(tip);
    expect(balances).toHaveLength(tip.height - 99);
    expect(scans()).toHaveLength(1);
  }

  const stale = new ArrayBuffer(44);
  new DataView(stale).setUint32(36, 50_000, true);
  first.message(stale);
  await vi.advanceTimersByTimeAsync(0);
  expect(scans()).toHaveLength(2);
  reading(path).message('');
  // Only the original caller (cancelled by the query layer) gets the old reply.
  const [original, ...refreshed] = await Promise.all(balances);
  expect(original.total).toBe(50_000);
  for (const balance of refreshed) expect(balance.total).toBe(0);
  await expect(client.getAddressUtxos(address, true)).resolves.toMatchObject({ total: 0 });
  expect(scans()).toHaveLength(2);
  stop();
});

test.each(['header', 'inputs'])(
  'a confirmation survives a slow transaction read with %s first',
  async (first) => {
    vi.useFakeTimers();
    await opened();
    const client = createLibbitcoinClient({ baseUrl: `http://tx-${first}-first.test` });
    const stop = client.subscribeToEvents(vi.fn());
    const tip = { height: 100, hash: '1'.repeat(64), previous: '0'.repeat(64), timestamp: 1_700_000_000 };
    const block = { height: 101, hash: '2'.repeat(64), previous: tip.hash, timestamp: tip.timestamp + 600 };
    const id = 'a'.repeat(64);
    const parent = 'b'.repeat(64);
    const body = `/v1/tx/${id}?format=json`;
    const header = `/v1/tx/${id}/header?format=json`;
    const details = `/v1/tx/${id}/details?format=json`;
    const prevout = `/v1/output/${parent}/0?format=json`;
    const tx = JSON.stringify({
      hash: id, version: 2, locktime: 0,
      inputs: [{ point: { hash: parent, index: 0 }, script: '', sequence: 0 }],
      outputs: [{ value: 500, script: '' }],
    });
    const reads = (path: string) => FakeSocket.made.flatMap((s) => s.sent).filter((p) => p === path).length;
    await settle();
    const [stream] = FakeSocket.made;
    stream.message(JSON.stringify([tip]));
    await answerBlock(tip);
    const full = client.getTransaction(id);
    const initial = client.getTransactionHeader(id);
    await vi.advanceTimersByTimeAsync(0);
    answerConfiguration();
    await vi.advanceTimersByTimeAsync(0);
    reading(body).message(tx);
    reading(header).message('Not Found');
    reading(details).message('{"confirmable":true,"time":123}');
    await expect(initial).resolves.toMatchObject({ status: 'unconfirmed' });
    await vi.advanceTimersByTimeAsync(0);
    const inputSocket = reading(prevout);
    stream.message(JSON.stringify({ notify: 'top', data: [block] }));
    await answerBlock(block);

    const release = () => inputSocket.message('{"value":920,"script":""}');
    const confirm = () => {
      reading(header).message(JSON.stringify(block));
      reading(details).message('{"confirmable":false,"confirmed":{"sigops":3}}');
    };
    const refreshed = client.getTransactionHeader(id);
    if (first === 'inputs') release();
    await vi.advanceTimersByTimeAsync(0);
    reading(body).message(tx);
    confirm();
    const confirmed = { status: 'confirmed', blockHeight: 101, blockHash: block.hash, confirmations: 1 };
    await expect(refreshed).resolves.toMatchObject(confirmed);
    if (first === 'header') release();
    await expect(full).resolves.toMatchObject({
      ...confirmed, confirmable: false, receivedTime: block.timestamp, sigops: 3, totalInput: 920, totalOutput: 500,
    });
    expect(reads(body)).toBe(2);
    expect(reads(prevout)).toBe(1);
    expect(reads(header)).toBe(2);
    expect(reads(details)).toBe(2);
    stop();
  }
);

test.each(['Not Found', 'Service Unavailable'])('a superseded first header reply (%s) follows a block and its replacement', async (reply) => {
  vi.useFakeTimers();
  await opened();
  const client = createLibbitcoinClient({ baseUrl: `http://tx-replacement-${reply.split(' ')[0]}.test` });
  const stop = client.subscribeToEvents(vi.fn());
  const tip = { height: 100, hash: '1'.repeat(64), previous: '0'.repeat(64), timestamp: 1_700_000_000 };
  const block = { ...tip, height: 101, hash: '2'.repeat(64), previous: tip.hash };
  const replacement = { ...block, hash: '3'.repeat(64) };
  const id = 'a'.repeat(64);
  const body = `/v1/tx/${id}?format=json`;
  const header = `/v1/tx/${id}/header?format=json`;
  const details = `/v1/tx/${id}/details?format=json`;
  await settle();
  const [stream] = FakeSocket.made;
  stream.message(JSON.stringify([tip]));
  await answerBlock(tip);
  const initial = client.getTransactionHeader(id);
  await vi.advanceTimersByTimeAsync(0);
  answerConfiguration();
  await vi.advanceTimersByTimeAsync(0);
  reading(body).message('{"outputs":[{"value":500,"script":""}]}');
  reading(details).message('{"confirmable":true,"time":123}');
  const original = reading(header);
  stream.message(JSON.stringify({ notify: 'top', data: [block] }));
  await answerBlock(block);
  original.message(reply);
  await vi.advanceTimersByTimeAsync(0);
  const confirming = reading(header);
  reading(details).message('{"confirmable":false,"confirmed":{"sigops":2}}');
  stream.message(JSON.stringify({ notify: 'top', data: [replacement] }));
  await answerBlock(replacement);
  confirming.message(JSON.stringify(block));
  await vi.advanceTimersByTimeAsync(0);
  stream.message(JSON.stringify({ notify: 'top', data: [replacement] }));
  await vi.advanceTimersByTimeAsync(0);
  reading(header).message('Not Found');
  reading(details).message('{"confirmable":true,"time":456}');
  await expect(initial).resolves.toMatchObject({
    status: 'unconfirmed', confirmations: 0, confirmable: true, receivedTime: 456, outputs: [{ valueSats: 500 }],
  });
  const sent = FakeSocket.made.flatMap((socket) => socket.sent);
  expect(sent.filter((target) => target === body)).toHaveLength(1);
  expect(sent.filter((target) => target === header)).toHaveLength(3);
  expect(sent.filter((target) => target === details)).toHaveLength(3);
  stop();
});

test.each([99, 101])('fresh height and transaction reads after a block at height %i', async (height) => {
  vi.useFakeTimers();
  await opened();
  const baseUrl = `http://branch-${String(height)}.test`;
  const client = createLibbitcoinClient({ baseUrl });
  const event = vi.fn();
  const stop = client.subscribeToEvents(event);
  const path = `/v1/tx/${'a'.repeat(64)}/header?format=json`;
  const first = { height: 100, hash: 'd'.repeat(64), previous: 'e'.repeat(64), timestamp: 1_700_000_000, bits: 486604799 };
  const hash = 'b'.repeat(64);
  const header = { ...first, height, hash, previous: height === 101 ? first.hash : 'c'.repeat(64) };
  await settle();
  const [stream] = FakeSocket.made;
  stream.message(JSON.stringify([first]));
  await answerBlock(first);
  const pending = fetchJson(baseUrl, path);
  await vi.advanceTimersByTimeAsync(0);
  const old = reading(path);
  stream.message(JSON.stringify({ notify: 'top', data: [header] }));
  await answerBlock(header);
  expect(event).toHaveBeenLastCalledWith(expect.objectContaining({ contiguous: height === 101 }));

  const current = fetchJson(baseUrl, path);
  const latest = client.getLatestBlocks(1);
  await vi.advanceTimersByTimeAsync(0);
  old.message('{"height":100}');
  await expect(pending).resolves.toEqual({ height: 100 });
  const second = fetchJson(baseUrl, path);
  await vi.advanceTimersByTimeAsync(0);
  const sent = FakeSocket.made.flatMap((socket) => socket.sent);
  expect(sent.filter((target) => target === path)).toHaveLength(2);
  expect(sent).toContain(`/v1/block/confirmed/${String(height)}/header?format=json`);
  for (const socket of FakeSocket.made.filter((socket) => socket !== stream && socket !== old)) {
    const target = socket.sent.at(-1);
    socket.message(JSON.stringify(target === path ? { height: 98 } : target?.includes('/context') ? {} : header));
  }
  await expect(Promise.all([current, second])).resolves.toEqual([{ height: 98 }, { height: 98 }]);
  await expect(latest).resolves.toMatchObject([{ height, hash }]);
  stop();
});

const readBlock = (id: number) => fetchJson('http://stalled.test', '/v1/block/' + String(id));

test('fetchJson__four_silent_sockets__retry_uses_a_new_connection', async () => {
  vi.useFakeTimers();
  await opened();
  const results = Promise.allSettled([1, 2, 3, 4, 5].map((id) => readBlock(id)));
  await vi.advanceTimersByTimeAsync(30_000);
  const settled = await results;
  expect(settled.every((result) => result.status === 'rejected')).toBe(true);
  expect(FakeSocket.made).toHaveLength(4);
  expect(FakeSocket.made.every((socket) => socket.closed)).toBe(true);
  const retry = readBlock(1);
  await settle();
  FakeSocket.made[0].message('0');
  FakeSocket.made[4].message('1');
  await expect(retry).resolves.toBe(1);
});

test('requestPool__abort_before_open__unsent_read_removed', async () => {
  await opened();
  const pool = requestPool('ws://node', 1);
  const controller = new AbortController();
  const canceled = pool('/a', controller.signal);
  const kept = pool('/b');
  controller.abort();
  await expect(canceled).rejects.toBe(controller.signal.reason);
  await settle();
  const socket = FakeSocket.made[0];
  expect(socket.sent).toEqual(['/b']);
  socket.message('b');
  await expect(kept).resolves.toBe('b');
});

test('requestPool__shared_socket_abort_after_send__later_binary_read_stays_aligned', async () => {
  await opened();
  const pool = requestPool('ws://node', 1);
  const controller = new AbortController();
  const canceled = pool('/a', controller.signal);
  const kept = pool('/b');
  await settle();
  const socket = FakeSocket.made[0];
  expect(socket.sent).toEqual(['/a', '/b']);
  controller.abort();
  await expect(canceled).rejects.toBe(controller.signal.reason);
  const data = new ArrayBuffer(8);
  socket.message('late');
  socket.message(data);
  await expect(kept).resolves.toBe(data);
  expect(socket.closed).toBe(false);
});

test('requestPool__page_timeout_behind_wallet_scan__does_not_interrupt_scan_or_send_later', async () => {
  vi.useFakeTimers();
  await opened();
  const pool = requestPool('ws://node', 1);
  const held = holder();
  const lease = pool.lease(held.listener);
  const reply = vi.fn();
  lease.send('/scan', reply, undefined, 600_000);
  const expired = expect(pool('/page')).rejects.toThrow('timed out');
  await vi.advanceTimersByTimeAsync(30_000);
  await expired;
  const socket = FakeSocket.made[0];
  socket.message('account');
  expect(reply).toHaveBeenCalledWith('account');
  expect(held.closes()).toBe(0);
  expect(socket.sent).toEqual(['/scan']);
  lease.release();
});

test('requestPool__missing_stop_acknowledgment__releases_socket_and_rejects_queued_read', async () => {
  vi.useFakeTimers();
  await opened();
  const pool = requestPool('ws://node', 1);
  const lease = pool.lease(holder().listener);
  lease.send('/stop', vi.fn());
  lease.release();
  const expired = expect(pool('/page')).rejects.toThrow('timed out');
  await vi.advanceTimersByTimeAsync(30_000);
  await expired;
  expect(FakeSocket.made[0].closed).toBe(true);
  expect(FakeSocket.made[0].sent).toEqual(['/stop']);
  expect(vi.getTimerCount()).toBe(0);
});

test('requestPool__unsubscribe_behind_address_scan__ack_deadline_starts_when_sent', async () => {
  vi.useFakeTimers();
  await opened();
  const pool = requestPool('ws://node');
  const lease = pool.lease(holder().listener);
  const socket = FakeSocket.made[0];
  await settle();
  const address = '/v1/address/' + 'a'.repeat(64) + '/confirmed?format=data';
  const result = Promise.allSettled([pool(address, undefined, 600_000)]);
  const stop = walletStopTarget('addr(a)');
  lease.send(stop, vi.fn());
  lease.release();

  await vi.advanceTimersByTimeAsync(31_000);
  expect(socket.closed).toBe(false);
  expect(socket.sent).toEqual([address]);
  const outputs = new ArrayBuffer(44);
  socket.message(outputs);
  await expect(result).resolves.toEqual([{ status: 'fulfilled', value: outputs }]);
  expect(socket.sent).toEqual([address, stop]);
  await vi.advanceTimersByTimeAsync(29_999);
  expect(socket.closed).toBe(false);
  await vi.advanceTimersByTimeAsync(1);
  expect(socket.closed).toBe(true);
  expect(vi.getTimerCount()).toBe(0);
});

const accountReply = (descriptor: string) => JSON.stringify({ descriptor, height: 100, branches: [], txs: [] });

test('requestPool__failed_account__shared_socket_reconnect_waits_for_explicit_retry', async () => {
  vi.useFakeTimers();
  await opened();
  const pool = requestPool('ws://node', 1);
  const feed = openAccountFeed({ leaseSocket: pool.lease }, vi.fn(), vi.fn());
  feed.set(['addr(a)', 'addr(b)']);
  await settle();
  FakeSocket.made[0].message(accountReply('addr(a)'));
  feed.cancel('addr(b)');
  await settle();
  const replacement = FakeSocket.made[1];
  replacement.message(accountReply('addr(a)'));
  expect(replacement.sent).toEqual([walletTarget('addr(a)')]);
  feed.retry('addr(b)');
  expect(replacement.sent).toEqual([walletTarget('addr(a)'), walletTarget('addr(b)')]);
  replacement.message(accountReply('addr(b)'));
  feed.close();
});

test('requestPool__unsubscribe_on_shared_wallet_socket__fifth_account_finishes_without_restarting', async () => {
  vi.useFakeTimers();
  await opened();
  const pool = requestPool('ws://node');
  const loaded: string[] = [];
  const feed = openAccountFeed({ leaseSocket: pool.lease }, (frame) => {
    if (frame.kind === 'account') loaded.push(frame.account.descriptor);
  }, vi.fn());
  const accounts = ['addr(a)', 'addr(b)', 'addr(c)', 'addr(d)', 'addr(e)'];
  feed.set(accounts);
  await settle();
  expect(FakeSocket.made).toHaveLength(4);
  const shared = FakeSocket.made[0];
  for (const [index, socket] of FakeSocket.made.entries()) socket.message(accountReply(accounts[index]));
  feed.set(accounts.slice(1));
  await vi.advanceTimersByTimeAsync(31_000);
  expect(shared.closed).toBe(false);
  expect(shared.sent).toEqual([walletTarget(accounts[0]), walletTarget(accounts[4])]);
  shared.message(accountReply(accounts[4]));
  expect(loaded).toEqual(accounts);
  expect(shared.sent.at(-1)).toBe(walletStopTarget(accounts[0]));
  shared.message('');
  await vi.advanceTimersByTimeAsync(30_000);
  expect(shared.closed).toBe(false);
  expect(FakeSocket.made).toHaveLength(4);
  feed.close();
});
