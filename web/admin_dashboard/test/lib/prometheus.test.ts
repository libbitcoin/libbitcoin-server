import { expect, test } from 'vitest';
import { parseMetrics, sampleKey } from '@/lib/prometheus';

const TEXT = [
  '# HELP bs_connections Connected channels of a service.',
  '# TYPE bs_connections gauge',
  'bs_connections{service="admin"} 1',
  'bs_connections{service="stratum_sl"} 0',
  '# TYPE bs_mining_channels gauge',
  'bs_mining_channels 3',
  '# TYPE bs_latency histogram',
  'bs_latency_bucket{le="0.5"} 2',
  'bs_latency_bucket{le="+Inf"} 4',
  'bs_latency_sum 1.25',
  'bs_latency_count 4',
  'bs_untyped 7 1700000000000',
  '',
].join('\n');

test('prometheus__parse_metrics__families__in_order', () => {
  expect(parseMetrics(TEXT).map((family) => family.name)).toEqual(['bs_connections', 'bs_mining_channels', 'bs_latency', 'bs_untyped']);
});

test('prometheus__parse_metrics__help_type_and_labels__parsed', () => {
  expect(parseMetrics(TEXT)[0]).toEqual({ name: 'bs_connections', type: 'gauge', help: 'Connected channels of a service.', samples: [{ name: 'bs_connections', labels: { service: 'admin' }, value: 1 }, { name: 'bs_connections', labels: { service: 'stratum_sl' }, value: 0 }] });
});

test('prometheus__parse_metrics__histogram_suffixes__grouped_in_family', () => {
  expect(parseMetrics(TEXT)[2].samples.map((sample) => [sample.name, sample.value])).toEqual([['bs_latency_bucket', 2], ['bs_latency_bucket', 4], ['bs_latency_sum', 1.25], ['bs_latency_count', 4]]);
});

test('prometheus__parse_metrics__timestamp__ignored_and_untyped', () => {
  expect(parseMetrics(TEXT)[3]).toEqual({ name: 'bs_untyped', type: 'untyped', help: '', samples: [{ name: 'bs_untyped', labels: {}, value: 7 }] });
});

test('prometheus__parse_metrics__escaped_label__unescaped', () => {
  expect(parseMetrics('bs_build_info{version="a\\"b\\\\c",os="x"} 1')[0].samples[0].labels).toEqual({ version: 'a"b\\c', os: 'x' });
});

test('prometheus__parse_metrics__special_values__parsed', () => {
  expect(parseMetrics('a +Inf\nb -Inf\nc NaN').map((family) => family.samples[0].value)).toEqual([Infinity, -Infinity, Number.NaN]);
});

test('prometheus__parse_metrics__malformed_lines__skipped', () => {
  expect(parseMetrics('bad{x=1} 2\nbs_ok 1\nbs_bad notanumber').map((family) => family.name)).toEqual(['bs_ok']);
});

test('prometheus__sample_key__name_and_labels', () => {
  expect(sampleKey({ name: 'bs_connections', labels: { service: 'admin' }, value: 1 })).toBe('bs_connections{service="admin"}');
});
