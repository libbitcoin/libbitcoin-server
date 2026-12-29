import { expect, test } from 'vitest';
import { AdminMetricsTracker, serverIdentity } from '@/lib/admin-metrics';
import { parseMetrics } from '@/lib/metric-families';

const host = { accounts: {}, cores: 4, memory: 1_000, disk: 2_000 };

type Labels = Record<string, string>;
type Sample = { name: string; labels: Labels; value: number };
type Family = { name: string; type: string; samples: Sample[] };

// The json families of samples, a family per name in order.
function families(samples: [string, Labels, number][]) {
  const named = new Map<string, Family>();
  for (const [name, labels, value] of samples) {
    const family = named.get(name) ?? { name, type: 'gauge', samples: [] };
    family.samples.push({ name, labels, value });
    named.set(name, family);
  }
  return JSON.stringify([...named.values()]);
}

test('server identity reads the build label and converts the node start to milliseconds', () => {
  const snapshot = parseMetrics(
    families([
      ['bs_build_info', { version: '4.0' }, 1],
      ['process_start_time_seconds', {}, 1_800_000_000],
      ['bs_system_cores', {}, 12],
      ['process_max_fds', {}, 65_536],
    ])
  );
  expect(serverIdentity(snapshot)).toEqual({
    version: '4.0',
    startedAt: 1_800_000_000_000,
    cores: 12,
    fileDescriptorLimit: 65_536,
  });
});

test('server identity tolerates missing platform metrics and ignores ambiguous samples', () => {
  const snapshot = parseMetrics(
    families([
      ['bs_build_info', { version: '4.0' }, 1],
      ['bs_build_info', { version: '4.1' }, 1],
      ['process_start_time_seconds', {}, 100],
      ['bs_system_cores', {}, 0],
    ])
  );
  expect(serverIdentity(snapshot)).toEqual({
    version: null,
    startedAt: 100_000,
    cores: null,
    fileDescriptorLimit: null,
  });
  expect(serverIdentity(parseMetrics(families([['bs_build_info', {}, 1]]))).version).toBeNull();
});

test('server identity rejects invalid dates and counts without losing other fields', () => {
  for (const seconds of [0, -1, 0.5, Number.MAX_SAFE_INTEGER]) {
    const snapshot = parseMetrics(
      families([
        ['bs_build_info', { version: '  ' }, 1],
        ['process_start_time_seconds', {}, seconds],
        ['bs_system_cores', {}, 4],
        ['process_max_fds', {}, -1],
      ])
    );
    expect(serverIdentity(snapshot)).toEqual({
      version: null,
      startedAt: null,
      cores: 4,
      fileDescriptorLimit: null,
    });
  }
});

function metrics(sent: number, closed: number, cpu: number) {
  return parseMetrics(
    families([
      ['process_start_time_seconds', {}, 100],
      ['process_cpu_seconds_total', {}, cpu],
      ['process_resident_memory_bytes', {}, 250],
      ['bs_bytes_sent_total', {}, sent],
      ['bs_peers', { direction: 'outbound' }, 10],
      ['bs_peer_ping_seconds', { stat: 'average' }, 0.125],
      ['bs_channel_closed_total', { reason: 'timeout' }, closed],
      ['bs_channel_closed_total', { reason: 'stalled' }, 1],
      ['bs_connections', { service: 'native' }, 3],
      ['bs_connections', { service: 'admin' }, 2],
      ['bs_connections_limit', { service: 'admin' }, 10],
      ['bs_connections_limit', { service: 'esplora' }, 0],
    ])
  );
}

test('admin_metrics__record__first_poll__gauges_without_rates', () => {
  const points = new AdminMetricsTracker().record(metrics(1_000, 2, 10), 0, host);
  expect(points.get('metrics:resident')).toBe(25);
  expect(points.get('metrics:peers-outbound')).toBe(10);
  expect(points.get('metrics:peers-inbound')).toBeNull();
  expect(points.get('metrics:ping-average')).toBe(125);
  expect(points.get('metrics:connections')).toBe(5);
  expect(points.get('metrics:connections-limit-admin')).toBe(10);
  expect(points.get('metrics:connections-limit-esplora')).toBe(0);
  expect(points.get('metrics:bytes-sent')).toBeNull();
  expect(points.get('metrics:cpu')).toBeNull();
});

test('admin_metrics__record__second_poll__counter_rates', () => {
  const tracker = new AdminMetricsTracker();
  tracker.record(metrics(1_000, 2, 10), 0, host);
  const points = tracker.record(metrics(6_000, 3, 12), 5_000, host);
  expect(points.get('metrics:bytes-sent')).toBe(1_000);
  expect(points.get('metrics:peers-closed-timeout')).toBe(1);
  expect(points.get('metrics:peers-closed')).toBe(1);
  expect(points.get('metrics:cpu')).toBe(10);
});

test('admin_metrics__record__failed_poll__resets_rates', () => {
  const tracker = new AdminMetricsTracker();
  tracker.record(metrics(1_000, 2, 10), 0, host);
  tracker.record(null, 2_500, host);
  expect(tracker.record(metrics(6_000, 3, 12), 5_000, host).get('metrics:bytes-sent')).toBeNull();
});

test('selectors match samples across families and reject ambiguous labels only for gauges', () => {
  const snapshot = parseMetrics(families([
    ['bs_connections', { service: 'native' }, 3],
    ['bs_connections', { service: 'admin' }, 2],
  ]));
  snapshot.push({
    name: 'other',
    type: 'gauge',
    samples: [{ name: 'bs_connections', labels: { service: 'native' }, value: 1 }],
  });
  const points = new AdminMetricsTracker().record(snapshot, 0);
  expect(points.get('metrics:connections-native')).toBeNull();
  expect(points.get('metrics:connections-admin')).toBe(2);
  expect(points.get('metrics:connections')).toBe(6);
});
