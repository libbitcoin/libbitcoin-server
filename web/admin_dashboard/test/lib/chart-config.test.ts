import { expect, test } from 'vitest';
import { CHART_COLORS, chartSignals, createChartFromTemplate, parseChartDefinitions } from '@/lib/chart-config';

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
  expect(signalIds(charts)).toEqual([['event:0', 'event:7', 'event:8', 'event:38']]);
});

test('version 2 layout is not renumbered', () => {
  const charts = parseChartDefinitions({ version: 2, charts: [version1Chart('kept', ['event:10'])] });
  expect(signalIds(charts)).toEqual([['event:10']]);
});

test('removed signals are dropped from a version 2 layout', () => {
  const charts = parseChartDefinitions({ version: 2, charts: [version1Chart('kept', ['mining:accepted', 'mining:rejection-percent'], 'payload-latest'), version1Chart('removed', ['mining:rejection-percent'], 'payload-latest')] });
  expect(signalIds(charts)).toEqual([['mining:accepted']]);
});

test('polled events are dropped from a version 2 layout', () => {
  const charts = parseChartDefinitions({ version: 2, charts: [version1Chart('kept', ['event:38', 'event:39', 'event:40'])] });
  expect(signalIds(charts)).toEqual([['event:38']]);
});

test('chart signals ignore series order and match a template copy', () => {
  const charts = parseChartDefinitions({ version: 2, charts: [version1Chart('a', ['event:3', 'event:0']), version1Chart('b', ['event:0', 'event:3'])] });
  expect(new Set(charts?.map(chartSignals)).size).toBe(1);
  expect(chartSignals(createChartFromTemplate('top-latency'))).toBe(chartSignals(createChartFromTemplate('top-latency')));
});
