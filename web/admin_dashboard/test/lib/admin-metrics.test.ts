import { expect, test } from 'vitest';
import { AdminMetricsTracker } from '@/lib/admin-metrics';
import { parseMetrics } from '@/lib/prometheus';

const host = { accounts: [], cores: 4, memory: 1_000, disk: 2_000 };

function metrics(sent: number, closed: number, cpu: number) {
  return parseMetrics(
    [
      'process_start_time_seconds 100',
      `process_cpu_seconds_total ${String(cpu)}`,
      'process_resident_memory_bytes 250',
      `bs_bytes_sent_total ${String(sent)}`,
      'bs_peers{direction="outbound"} 10',
      'bs_peer_ping_seconds{stat="average"} 0.125',
      `bs_channel_closed_total{reason="timeout"} ${String(closed)}`,
      'bs_channel_closed_total{reason="stalled"} 1',
      'bs_connections{service="native"} 3',
      'bs_connections{service="admin"} 2',
      'bs_connections_limit{service="admin"} 10',
      'bs_connections_limit{service="esplora"} 0',
      '',
    ].join('\n')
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
