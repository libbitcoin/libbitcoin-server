import { errorText } from './error-text';
import { useQuery, useQueryClient } from '@tanstack/react-query';
import { useEffect, useMemo, useSyncExternalStore } from 'react';
import { DEFAULT_LOG_FILTER } from './admin-contract';
import { isSameOriginEndpoint } from './endpoints';
import type { ConnectionStatus } from './reconnecting-websocket';
import type { WorkerMetricsStore } from './worker-metrics-store';
import {
  NATIVE_STATE_STALE_AFTER_MS,
  NATIVE_POLL_INTERVAL_MS,
  type NativeLiveState,
} from './native-client';
import {
  fetchNativeSnapshot,
  fetchNativeFees,
  isRelaying,
  POOL_POLL_INTERVAL_MS,
  POOL_STALE_AFTER_MS,
  type NativeSnapshot,
  type NativeFeesSnapshot,
} from './native-contract';

export interface NativeTelemetry {
  status: ConnectionStatus;
  live: NativeLiveState;
  top: number | null;
  tops: NativeLiveState['tops'];
  branch: NativeLiveState['branch'];
  topHeader: NativeLiveState['topHeader'];
  configuration: NativeLiveState['configuration'];
  receivedAt: number | null;
  transport: 'websocket' | 'rest' | 'none';
  restError: string | null;
}

type NativeTelemetrySelection = Pick<
  NativeTelemetry,
  'top' | 'tops' | 'branch' | 'topHeader' | 'configuration' | 'receivedAt' | 'transport'
>;

export function useAdminTelemetry(
  endpoint: string,
  nativeEndpoint: string,
  metrics: WorkerMetricsStore,
  logFilter = DEFAULT_LOG_FILTER
): ConnectionStatus {
  const status = useSyncExternalStore(
    metrics.subscribeStatus,
    metrics.getStatus,
    metrics.getStatus
  );

  // Apply preferences before start and update the existing socket on control changes.
  useEffect(() => {
    // This synchronizes the external server subscription, not React parent state.
    metrics.configure(endpoint, nativeEndpoint, logFilter);
  }, [endpoint, nativeEndpoint, metrics, logFilter]);

  useEffect(() => {
    metrics.start();

    return () => {
      metrics.stop();
    };
  }, [metrics]);

  return status;
}

export function useNativeTelemetry(
  endpoint: string,
  metrics: Pick<
    WorkerMetricsStore,
    | 'recordNativeTop'
    | 'recordNativeFees'
    | 'subscribeNative'
    | 'getNativeStatus'
    | 'getNativeLive'
  >,
  now: number
): NativeTelemetry {
  const canUseRestFallback = useMemo(() => isSameOriginEndpoint(endpoint), [endpoint]);
  const queryClient = useQueryClient();
  const status = useSyncExternalStore(
    metrics.subscribeNative,
    metrics.getNativeStatus,
    metrics.getNativeStatus
  );
  const live = useSyncExternalStore(
    metrics.subscribeNative,
    metrics.getNativeLive,
    metrics.getNativeLive
  );
  const rest = useQuery({
    queryKey: ['native-snapshot', endpoint],
    queryFn: ({ signal }) => fetchNativeSnapshot(endpoint, signal),
    enabled: canUseRestFallback && shouldPollNativeSnapshot(status, live, now),
    refetchInterval: NATIVE_POLL_INTERVAL_MS,
    retry: false,
  });

  // A recovered stream ends this fallback session. Cancel any slow response
  // and discard its cache so another outage always requests a new top.
  const liveReady = hasFreshNativeLiveState(status, live, now);
  useEffect(() => {
    if (liveReady) {
      void queryClient.resetQueries({ queryKey: ['native-snapshot', endpoint], exact: true });
    }
  }, [endpoint, liveReady, queryClient]);

  const selection = selectNativeTelemetrySource(status, live, rest.data ?? null, now);
  const liveFees = selectNativeFeesSource(status, live, null, now);
  const restFees = useQuery({
    queryKey: ['native-fees', endpoint],
    queryFn: ({ signal }) => fetchNativeFees(endpoint, signal),
    enabled:
      canUseRestFallback &&
      status.phase === 'reconnecting' &&
      liveFees === null &&
      isRelaying(selection.configuration),
    refetchInterval: POOL_POLL_INTERVAL_MS,
    retry: false,
  });
  const fees = selectNativeFeesSource(status, live, restFees.data ?? null, now);

  useEffect(() => {
    if (fees !== null) {
      // eslint-disable-next-line react-you-might-not-need-an-effect/no-pass-data-to-parent
      metrics.recordNativeFees(fees.data, fees.receivedAt);
    }
  }, [fees, metrics]);

  // The transport owns canonical top updates; mirror them into the external
  // metrics store so the chart can retain a bounded session history.
  useEffect(() => {
    if (selection.top !== null) {
      // eslint-disable-next-line react-you-might-not-need-an-effect/no-pass-data-to-parent
      metrics.recordNativeTop(selection.top, selection.receivedAt ?? Date.now());
    }
  }, [metrics, selection.receivedAt, selection.top]);

  return {
    status,
    live,
    ...selection,
    restError: rest.error ? errorText(rest.error) : null,
  };
}

// A busy shared socket can still be missing tops. Give the first response a
// full polling window before querying on a separate socket.
export function shouldPollNativeSnapshot(
  status: ConnectionStatus,
  live: NativeLiveState,
  now: number
): boolean {
  if (status.phase === 'reconnecting') return true;
  return (
    status.phase === 'connected' &&
    status.connectedAt !== null &&
    !isNativeStateFresh(status.connectedAt, now) &&
    !hasFreshNativeLiveState(status, live, now)
  );
}

export function hasFreshNativeLiveState(
  status: ConnectionStatus,
  live: NativeLiveState,
  now: number
): boolean {
  return (
    status.phase === 'connected' &&
    live.tops !== null &&
    live.topReceivedAt !== null &&
    live.configuration !== null &&
    live.configurationReceivedAt !== null &&
    isNativeStateFresh(live.topReceivedAt, now)
  );
}

export function selectNativeTelemetrySource(
  status: ConnectionStatus,
  live: NativeLiveState,
  rest: NativeSnapshot | null,
  now: number
): NativeTelemetrySelection {
  if (hasFreshNativeLiveState(status, live, now) && live.tops !== null) {
    return {
      top: live.tops.confirmed.height,
      tops: live.tops,
      branch:
        live.branchReceivedAt !== null && isNativeStateFresh(live.branchReceivedAt, now)
          ? live.branch
          : null,
      topHeader: live.topHeader,
      configuration: live.configuration,
      receivedAt: live.topReceivedAt,
      transport: 'websocket',
    };
  }

  if (rest && isNativeStateFresh(rest.receivedAt, now)) {
    return {
      top: rest.tops.confirmed.height,
      tops: rest.tops,
      branch: rest.branch,
      topHeader: rest.topHeader,
      configuration: rest.configuration,
      receivedAt: rest.receivedAt,
      transport: 'rest',
    };
  }

  return {
    top: null,
    tops: null,
    branch: null,
    topHeader: null,
    configuration: null,
    receivedAt: null,
    transport: 'none',
  };
}

export function selectNativeFeesSource(
  status: ConnectionStatus,
  live: NativeLiveState,
  rest: NativeFeesSnapshot | null,
  now: number
): NativeFeesSnapshot | null {
  if (
    status.phase === 'connected' &&
    live.fees !== null &&
    now - live.fees.receivedAt < POOL_STALE_AFTER_MS
  )
    return live.fees;
  return rest !== null && now - rest.receivedAt < POOL_STALE_AFTER_MS ? rest : null;
}

function isNativeStateFresh(receivedAt: number, now: number): boolean {
  return now - receivedAt < NATIVE_STATE_STALE_AFTER_MS;
}
