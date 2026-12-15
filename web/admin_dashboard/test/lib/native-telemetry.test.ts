import { expect, test } from 'vitest';
import { INITIAL_LIVE_STATE, NATIVE_STATE_STALE_AFTER_MS } from '@/lib/native-client';
import { topHeaderOf, type NativeSnapshot } from '@/lib/native-contract';
import type { ConnectionStatus } from '@/lib/reconnecting-websocket';
import { chainSync } from '@/lib/sync-status';
import {
  selectNativeFeesSource,
  selectNativeTelemetrySource,
  shouldPollNativeSnapshot,
} from '@/lib/use-telemetry';

const now = 1_800_000_000_000;
const expired = now - NATIVE_STATE_STALE_AFTER_MS;
const busy: ConnectionStatus = {
  phase: 'connected',
  attempt: 1,
  reconnects: 0,
  connectedAt: expired,
  lastMessageAt: now,
  error: null,
  refused: null,
};

function snapshot(height: number, receivedAt: number): NativeSnapshot {
  const top = { hash: 'a'.repeat(64), height, header: { timestamp: now / 1000 } };
  const tops = { candidate: top, confirmed: top };
  return {
    configuration: {
      store: { address: true, filter: false, silent: null, turbo: true, pruned: 0 },
      node: { network: 'mainnet' },
      forks: [],
    },
    tops,
    topHeader: topHeaderOf(tops),
    branch: null,
    receivedAt,
  };
}

const prior = snapshot(100, expired);
const live = {
  ...INITIAL_LIVE_STATE,
  configuration: prior.configuration,
  configurationReceivedAt: expired,
  tops: prior.tops,
  topHeader: prior.topHeader,
  topReceivedAt: expired,
  fees: { data: { count: 0, virtual: 0, fee: 0, histogram: [] }, receivedAt: now },
};

test('native_telemetry__busy_socket__fees_do_not_extend_top_freshness', () => {
  const unavailable = selectNativeTelemetrySource(busy, live, null, now);
  expect(unavailable).toMatchObject({ top: null, topHeader: null, transport: 'none' });
  expect(chainSync(unavailable.tops, unavailable.branch)).toBeNull();
  expect(selectNativeFeesSource(busy, live, null, now)).toBe(live.fees);
  expect(shouldPollNativeSnapshot(busy, live, now)).toBe(true);
});

test('native_telemetry__stalled_top__prefers_fresh_query_until_valid_top_returns', () => {
  const fallback = snapshot(102, now);
  expect(selectNativeTelemetrySource(busy, live, fallback, now).top).toBe(102);
  expect(selectNativeTelemetrySource(busy, live, prior, now).top).toBeNull();

  // A valid reply renews freshness even if the height did not increase.
  const refreshed = { ...live, topReceivedAt: now };
  expect(shouldPollNativeSnapshot(busy, refreshed, now)).toBe(false);
  expect(selectNativeTelemetrySource(busy, refreshed, fallback, now)).toMatchObject({
    top: 100,
    transport: 'websocket',
  });
});

test('native_telemetry__missing_first_top__waits_for_deadline_unless_reconnecting', () => {
  expect(shouldPollNativeSnapshot(busy, INITIAL_LIVE_STATE, now - 1)).toBe(false);
  expect(shouldPollNativeSnapshot(busy, INITIAL_LIVE_STATE, now)).toBe(true);
  expect(shouldPollNativeSnapshot({ ...busy, phase: 'connecting' }, INITIAL_LIVE_STATE, now)).toBe(
    false
  );
  expect(
    shouldPollNativeSnapshot({ ...busy, phase: 'reconnecting' }, INITIAL_LIVE_STATE, now - 1)
  ).toBe(true);
});
