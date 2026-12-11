import { expect, test } from 'vitest';
import { parseMetrics, sampleKey } from '@/lib/metric-families';

const JSON_TEXT = JSON.stringify([
  { name: 'bs_connections', type: 'gauge', samples: [{ name: 'bs_connections', labels: { service: 'admin' }, value: 1 }, { name: 'bs_connections', labels: { service: 'stratum_sl' }, value: 0 }] },
  { name: 'bs_fee_estimate', type: 'gauge', samples: [] },
  { name: 'bs_tx_dropped', type: 'summary', samples: [{ name: 'bs_tx_dropped_sum', labels: {}, value: 5 }, { name: 'bs_tx_dropped_count', labels: {}, value: 2 }] },
]);

test('metric_families__parse_metrics__families_with_samples__in_order', () => {
  expect(parseMetrics(JSON_TEXT).map((family) => family.name)).toEqual(['bs_connections', 'bs_tx_dropped']);
});

test('metric_families__parse_metrics__family__parsed', () => {
  expect(parseMetrics(JSON_TEXT)[0]).toEqual({ name: 'bs_connections', type: 'gauge', samples: [{ name: 'bs_connections', labels: { service: 'admin' }, value: 1 }, { name: 'bs_connections', labels: { service: 'stratum_sl' }, value: 0 }] });
});

test('metric_families__parse_metrics__malformed__throws', () => {
  expect(() => parseMetrics('[{"name":"x","type":"gauge","samples":[{"name":"x","labels":{},"value":"1"}]}]')).toThrow();
});

test('metric_families__sample_key__labels__keyed', () => {
  expect(sampleKey({ name: 'bs_connections', labels: { service: 'admin' }, value: 1 })).toBe('bs_connections{service="admin"}');
});
