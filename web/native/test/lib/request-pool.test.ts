import { afterEach, expect, test, vi } from 'vitest';
import { replyStatus, requestPool, type PoolListener } from '@/lib/api/request-pool';
import { fetchJson } from '@/lib/api/providers/libbitcoin';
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
