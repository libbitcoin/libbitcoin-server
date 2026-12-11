import { expect, test } from 'vitest';
import { CHART_COLORS, CHART_TEMPLATES, LAYOUT_VERSION, TEMPLATE_CATEGORIES, chartSignals, createChartFromTemplate, defaultChartDefinitions, metricsOnly, parseChartDefinitions } from '@/lib/chart-config';
import { chartSeriesLimits, limitedChart } from '@/lib/chart-data';

function version1Chart(id: string, signalIds: readonly string[], measure = 'occurrence-rate') {
  return {
    id,
    title: id,
    visualization: 'line',
    scale: 'linear',
    range: 900,
    series: signalIds.map((signalId, index) => ({
      id: `${id}-${String(index)}`,
      signalId,
      measure,
      color: CHART_COLORS[0],
    })),
  };
}

test('chart_data__limited_chart__limits__labeled_and_zero_excluded', () => {
  const chart = createChartFromTemplate('service-connections');
  const snapshot = {
    miningRigs: [],
    signalLatest: {
      'metrics:connections-limit-admin': { value: 10, time: 0 },
      'metrics:connections-limit-native': { value: 0, time: 0 },
    },
  };
  const limited = 'series' in chart ? limitedChart(chart, chartSeriesLimits(chart, snapshot), snapshot) : chart;
  expect('series' in limited ? limited.series.map((item) => item.label) : []).toEqual(['Admin (10)', 'Electrum', 'Sparrow', 'Esplora', 'bitcoind', 'btcd', 'Stratum v1', 'Stratum v2', 'Stratum SL', 'ZMQ']);
});

function signalIds(charts: ReturnType<typeof parseChartDefinitions>) {
  return charts?.map((chart) => ('series' in chart ? chart.series.map((item) => item.signalId) : []));
}

test('version 1 layout renumbers events and drops removed ones', () => {
  const charts = parseChartDefinitions({
    version: 1,
    charts: [
      version1Chart('kept', ['event:0', 'event:4', 'event:10', 'event:13', 'event:41']),
      version1Chart('removed', ['event:11', 'event:12']),
    ],
  });
  expect(signalIds(charts)).toEqual([['event:0', 'event:9', 'event:7', 'event:12']]);
});

test('store reload series is dropped from a layout', () => {
  const charts = parseChartDefinitions({ version: 2, charts: [version1Chart('kept', ['event:12', 'event:13'], 'payload-maximum')] });
  expect(signalIds(charts)).toEqual([['event:23']]);
});

test('version 2 layout renumbers events', () => {
  const charts = parseChartDefinitions({ version: 2, charts: [version1Chart('kept', ['event:10'])] });
  expect(signalIds(charts)).toEqual([['event:15']]);
});

test('version 3 layout is not renumbered', () => {
  const charts = parseChartDefinitions({ version: 3, charts: [version1Chart('kept', ['event:15'])] });
  expect(signalIds(charts)).toEqual([['event:15']]);
});

test('removed signals are dropped from a version 2 layout', () => {
  const charts = parseChartDefinitions({ version: 2, charts: [version1Chart('kept', ['mining:accepted', 'mining:rejection-percent'], 'payload-latest'), version1Chart('removed', ['mining:rejection-percent'], 'payload-latest')] });
  expect(signalIds(charts)).toEqual([['mining:accepted']]);
});

test('polled events are dropped from a version 2 layout', () => {
  const charts = parseChartDefinitions({ version: 2, charts: [version1Chart('kept', ['event:38', 'event:39', 'event:40'])] });
  expect(signalIds(charts)).toEqual([['event:12']]);
});

test('chart signals ignore series order and match a template copy', () => {
  const charts = parseChartDefinitions({ version: 2, charts: [version1Chart('a', ['event:3', 'event:0']), version1Chart('b', ['event:0', 'event:3'])] });
  expect(new Set(charts?.map(chartSignals)).size).toBe(1);
  expect(chartSignals(createChartFromTemplate('top-latency'))).toBe(chartSignals(createChartFromTemplate('top-latency')));
});

test('chart_config__default_charts__every_template_in_picker_order', () => {
  const picker = TEMPLATE_CATEGORIES.flatMap((category) => CHART_TEMPLATES.filter((template) => template.category === category).map((template) => template.chart.id));
  expect(defaultChartDefinitions().map((chart) => chart.id)).toEqual(picker);
});

test('chart_config__default_charts__distinct_ids', () => {
  const ids = defaultChartDefinitions().map((chart) => chart.id);
  expect(new Set(ids).size).toBe(ids.length);
});

test('chart_config__default_charts__layout_valid', () => {
  expect(parseChartDefinitions({ version: LAYOUT_VERSION, charts: defaultChartDefinitions() })).not.toBeNull();
});

test('chart_config__metrics_only__metric_and_event_templates__distinguished', () => {
  const charts = defaultChartDefinitions();
  expect(metricsOnly(charts.find((chart) => chart.title === 'Peer connections') ?? charts[0])).toBe(true);
  expect(metricsOnly(charts.find((chart) => chart.title === 'Sync pipeline') ?? charts[0])).toBe(false);
  expect(metricsOnly(charts.find((chart) => chart.title === 'Pool fee distribution') ?? charts[0])).toBe(false);
});
