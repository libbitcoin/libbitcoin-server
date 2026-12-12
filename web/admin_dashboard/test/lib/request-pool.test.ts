import { afterEach, beforeEach, expect, test, vi } from 'vitest';
import { requestPool } from '@/lib/request-pool';
import { socketQuery } from '@/lib/socket-query';
import { fetchNativeFees } from '@/lib/native-contract';

class FakeSocket extends EventTarget {
  static made: FakeSocket[] = [];
  sent: string[] = [];
  closed = false;

  constructor() {
    super();
    FakeSocket.made.push(this);
    queueMicrotask(() => this.dispatchEvent(new Event('open')));
  }

  send(target: string) {
    this.sent.push(target);
  }

  close() {
    this.closed = true;
  }

  message(data: string) {
    this.dispatchEvent(new MessageEvent('message', { data }));
  }
}

beforeEach(() => {
  FakeSocket.made = [];
  vi.useFakeTimers();
  vi.stubGlobal('WebSocket', FakeSocket);
});

afterEach(() => {
  vi.useRealTimers();
  vi.unstubAllGlobals();
});

const read = (signal: AbortSignal) => socketQuery('http://metrics.test', '/v1/metrics?format=json', signal);

test('socketQuery__four_timed_out_polls__retry_uses_a_new_connection', async () => {
  for (let attempt = 0; attempt < 4; attempt += 1) {
    const controller = new AbortController();
    const poll = read(controller.signal);
    await vi.advanceTimersByTimeAsync(10_000);
    controller.abort();
    await expect(poll).rejects.toBe(controller.signal.reason);
  }
  expect(FakeSocket.made.every((socket) => socket.closed)).toBe(true);
  const retry = read(new AbortController().signal);
  await vi.advanceTimersByTimeAsync(0);
  FakeSocket.made[0].message('stale');
  FakeSocket.made[4].message('[]');
  await expect(retry).resolves.toBe('[]');
});

test('requestPool__handshake_fails__rejects_once_and_allows_reconnect', async () => {
  const pool = requestPool('ws://node');
  const failed = pool('/a');
  FakeSocket.made[0].dispatchEvent(new Event('error'));
  await expect(failed).rejects.toThrow('Cannot connect');
  const retry = pool('/b');
  await vi.advanceTimersByTimeAsync(0);
  FakeSocket.made[1].message('b');
  await expect(retry).resolves.toBe('b');
});

test('fetchNativeFees__silent_socket__next_poll_recovers', async () => {
  const endpoint = 'http://native.test';
  const expired = expect(fetchNativeFees(endpoint)).rejects.toThrow('Native request timed out');
  await vi.advanceTimersByTimeAsync(30_000);
  await expired;
  expect(FakeSocket.made[0].closed).toBe(true);
  const retry = fetchNativeFees(endpoint);
  await vi.advanceTimersByTimeAsync(0);
  FakeSocket.made[1].message('{"count":1,"virtual":100,"fee":300,"histogram":[[3,100]]}');
  await expect(retry).resolves.toMatchObject({ data: { count: 1 } });
});

test('requestPool__timeout__settles_all_in_flight_requests_on_that_socket', async () => {
  const pool = requestPool('ws://node', 1);
  const first = expect(pool('/first')).rejects.toThrow('timed out');
  await vi.advanceTimersByTimeAsync(20_000);
  const second = expect(pool('/second')).rejects.toThrow('timed out');
  await vi.advanceTimersByTimeAsync(10_000);
  await Promise.all([first, second]);
  expect(FakeSocket.made[0].closed).toBe(true);
  expect(vi.getTimerCount()).toBe(0);
});

test('requestPool__abort_before_and_after_open__preserves_other_reads', async () => {
  const pool = requestPool('ws://node', 1);
  const before = new AbortController();
  const after = new AbortController();
  const unsent = pool('/unsent', before.signal);
  const sent = pool('/sent', after.signal);
  const kept = pool('/kept');
  before.abort();
  await expect(unsent).rejects.toBe(before.signal.reason);
  await vi.advanceTimersByTimeAsync(0);
  const socket = FakeSocket.made[0];
  expect(socket.sent).toEqual(['/sent', '/kept']);
  after.abort();
  await expect(sent).rejects.toBe(after.signal.reason);
  socket.message('discard');
  socket.message('keep');
  await expect(kept).resolves.toBe('keep');
  await vi.advanceTimersByTimeAsync(30_000);
  expect(socket.closed).toBe(false);
  await vi.advanceTimersByTimeAsync(30_000);
  expect(socket.closed).toBe(true);
});
