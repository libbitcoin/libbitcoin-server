import { afterEach, expect, test, vi } from 'vitest';
import { replyStatus, requestPool, type PoolListener } from '@/lib/api/request-pool';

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
  message(data: string) {
    this.dispatchEvent(new MessageEvent('message', { data }));
  }
}

const opened = async () => {
  vi.stubGlobal('WebSocket', FakeSocket);
  FakeSocket.made = [];
  await Promise.resolve();
};

afterEach(() => {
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
