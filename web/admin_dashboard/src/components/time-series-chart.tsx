import uPlot from 'uplot';
import { useEffect, useLayoutEffect, useMemo, useRef, type ReactNode } from 'react';
import { Spinner } from '@/components/spinner';
import 'uplot/dist/uPlot.min.css';
import type { ChartType } from '@/lib/signal-catalog';
import type { ChartScale } from '@/lib/chart-config';
import { compressedAxisSplits } from '@/lib/chart-scale';
import { chartColor } from '@/lib/chart-theme';
import { useTheme } from '@/lib/theme';

export interface ChartSeries {
  label: string;
  color: string;
  fill?: string;
  width?: number;
  points?: boolean;
}
interface TimeSeriesChartProps {
  data: uPlot.AlignedData;
  series: readonly ChartSeries[];
  height?: number;
  emptyMessage?: ReactNode;
  valueSuffix?: string;
  zeroBased?: boolean;
  valueFormatter?: (value: number) => string;
  // Formats hover values, otherwise the value formatter with its suffix.
  hoverFormatter?: (value: number) => string;
  // The least top of a zero based value axis.
  ceiling?: number;
  visualization?: ChartType;
  scale?: ChartScale;
  forceEmpty?: boolean;
}

export function TimeSeriesChart({
  data,
  series,
  height = 280,
  emptyMessage = <Spinner label="Waiting for live data…" />,
  valueSuffix = '',
  zeroBased = true,
  valueFormatter = formatAxisValue,
  hoverFormatter,
  ceiling,
  visualization = 'line',
  scale = 'linear',
  forceEmpty = false,
}: TimeSeriesChartProps) {
  const activeTheme = useTheme();
  const containerReference = useRef<HTMLDivElement>(null);
  const chartReference = useRef<uPlot | null>(null);
  const isZoomedReference = useRef(false);
  const zoomReference = useRef<{ min: number; max: number } | null>(null);
  const visibilityReference = useRef(new Map<string, boolean>());
  const normalizedData = useMemo(() => ensureTwoPoints(data), [data]);
  const latestDataReference = useRef(normalizedData);
  const hasData = !forceEmpty && data[0]?.length > 0;

  useLayoutEffect(() => {
    latestDataReference.current = normalizedData;
  }, [normalizedData]);

  useLayoutEffect(() => {
    const container = containerReference.current;
    if (!container) return;

    const theme = getComputedStyle(container);
    const axisFont = `12px ${theme.fontFamily}`;
    const labels: HTMLSpanElement[] = [];
    const options: uPlot.Options = {
      width: Math.max(240, container.clientWidth),
      height,
      padding: [12, 8, 0, 0],
      cursor: {
        drag: { x: true, y: false, setScale: true },
        focus: { prox: 8 },
      },
      hooks: {
        setSelect: [
          (chart) => {
            if (chart.select.width > 0) isZoomedReference.current = true;
          },
        ],
        setCursor: [
          (chart) => {
            placeValueLabels(chart, labels, hoverFormatter ?? ((value) => `${valueFormatter(value)}${valueSuffix}`));
          },
        ],
        setSeries: [
          (chart, index) => {
            const item = index === null ? undefined : chart.series[index];
            if (typeof item?.label === 'string') {
              visibilityReference.current.set(item.label, item.show !== false);
            }
          },
        ],
      },
      legend: {
        show: series.length > 1,
        live: false,
      },
      scales: {
        x: { time: true },
        y: {
          auto: true,
          // Asinh is linear near zero and logarithmic for large magnitudes.
          // Keep raw data so legends, gaps, and bar baselines retain their meaning.
          // eslint-disable-next-line @typescript-eslint/no-unsafe-enum-assignment -- uPlot's ambient const enums have no runtime exports for Vite to import.
          distr: scale === 'compressed' ? 4 : 1,
          asinh: 1,
          ...(zeroBased
            ? {
                range: (_self: uPlot, minimum: number | null, maximum: number | null) =>
                  minimum === null || maximum === null
                    ? [0, 1]
                    : [Math.min(0, minimum), Math.max(ceiling ?? 0, maximum === 0 ? 1 : maximum * 1.08)],
              }
            : {
                range: (_self: uPlot, minimum: number | null, maximum: number | null) => {
                  if (minimum === null || maximum === null) return [0, 1];
                  const span = maximum - minimum;
                  const padding =
                    span === 0 ? Math.max(1, Math.abs(maximum) * 0.0005) : span * 0.08;
                  const floor = minimum - padding;
                  return [minimum >= 0 ? Math.max(0, floor) : floor, maximum + padding];
                },
              }),
        },
      },
      axes: [
        {
          stroke: theme.color,
          grid: { stroke: theme.getPropertyValue('--chart-grid').trim(), width: 1 },
          ticks: { stroke: theme.getPropertyValue('--chart-ticks').trim(), width: 1 },
          font: axisFont,
          space: 72,
          values: timeAxisValues,
        },
        {
          size: (chart, values) => valueAxisSize(chart, values, axisFont),
          stroke: theme.color,
          grid: { stroke: theme.getPropertyValue('--chart-grid').trim(), width: 1 },
          ticks: { stroke: theme.getPropertyValue('--chart-ticks').trim(), width: 1 },
          font: axisFont,
          values: (_self, values: Array<number | null>) =>
            values.map((value) =>
              value === null ? null : `${valueFormatter(value)}${valueSuffix}`
            ),
          ...(scale === 'compressed'
            ? {
                splits: compressedAxisSplits,
                filter: (_self: uPlot, splits: number[]) => splits,
              }
            : {}),
        },
      ],
      series: [
        {},
        ...series.map((item, seriesIndex) => {
          const color = chartColor(item.color, theme);
          const paths =
            visualization === 'step'
              ? uPlot.paths.stepped?.({ align: 1 })
              : visualization === 'bar'
                ? groupedBarPaths(seriesIndex, series.length)
                : undefined;
          return {
            label: item.label,
            show: visibilityReference.current.get(item.label) ?? true,
            stroke: color,
            fill:
              visualization === 'area' || visualization === 'bar'
                ? (item.fill ?? `${color}24`)
                : item.fill,
            width: item.width ?? 2,
            paths,
            points:
              visualization === 'line' || visualization === 'step'
                ? { show: true, filter: item.points ? null : isolatedPoints }
                : { show: false },
          };
        }),
      ],
    };

    const chart = new uPlot(options, latestDataReference.current, container);
    chart.root.querySelectorAll<HTMLElement>('.u-legend .u-label').forEach((label) => {
      const item = series.find((candidate) => candidate.label === label.textContent);
      if (item) label.style.color = chartColor(item.color, theme);
    });
    for (const item of series) {
      const label = document.createElement('span');
      label.className =
        'pointer-events-none absolute z-20 hidden whitespace-nowrap text-xs font-semibold';
      label.style.color = chartColor(item.color, theme);
      chart.over.appendChild(label);
      labels.push(label);
    }
    const zoom = zoomReference.current;
    if (zoom) chart.setScale('x', zoom);
    chartReference.current = chart;
    const observer = new ResizeObserver((entries) => {
      const width = entries[0]?.contentRect.width;
      if (width && width > 0) chart.setSize({ width: Math.round(width), height });
    });
    observer.observe(container);

    return () => {
      zoomReference.current =
        isZoomedReference.current && chart.scales.x.min != null && chart.scales.x.max != null
          ? { min: chart.scales.x.min, max: chart.scales.x.max }
          : null;
      observer.disconnect();
      chart.destroy();
      chartReference.current = null;
    };
  }, [height, series, valueFormatter, valueSuffix, hoverFormatter, ceiling, visualization, zeroBased, scale, activeTheme]);

  useEffect(() => {
    const chart = chartReference.current;
    if (!chart) return;

    const shouldResetScales = !isZoomedReference.current;
    chart.setData(normalizedData, shouldResetScales);
    if (!shouldResetScales && chart.status === 1) chart.redraw();
  }, [normalizedData]);

  return (
    <div className="relative min-w-0">
      <div ref={containerReference} className="text-textMuted min-w-0 overflow-hidden" />
      {!hasData && (
        <div className="bg-surface text-textMuted pointer-events-none absolute inset-0 z-10 flex items-center justify-center text-sm">
          {emptyMessage}
        </div>
      )}
    </div>
  );
}

function isolatedPoints(chart: uPlot, seriesIndex: number): number[] {
  const values = chart.data[seriesIndex] ?? [];
  const isolated: number[] = [];
  for (let index = 0; index < values.length; index++) {
    const empty = (at: number) => values[at] === null || values[at] === undefined;
    if (!empty(index) && empty(index - 1) && empty(index + 1)) isolated.push(index);
  }
  return isolated;
}

function placeValueLabels(chart: uPlot, labels: readonly HTMLSpanElement[], formatter: (value: number) => string) {
  const { idx, left } = chart.cursor;
  const width = chart.over.clientWidth;
  labels.forEach((label, index) => {
    const series = chart.series.at(index + 1);
    const value = idx == null ? null : chart.data[index + 1]?.[idx];
    if (left == null || left < 0 || series?.show === false || value == null) {
      label.classList.add('hidden');
      return;
    }

    const flip = left > width - 96;
    label.textContent = formatter(value);
    label.style.left = `${String(flip ? left - 8 : left + 8)}px`;
    label.style.top = `${String(chart.valToPos(value, 'y'))}px`;
    label.style.transform = `translate(${flip ? '-100%' : '0'}, -100%)`;
    label.classList.remove('hidden');
  });
}

function groupedBarPaths(seriesIndex: number, seriesCount: number) {
  const count = Math.max(1, seriesCount);

  return uPlot.paths.bars?.({
    size: [1, 48 / count, 0],
    disp: {
      x0: {
        // eslint-disable-next-line @typescript-eslint/no-unsafe-enum-assignment -- uPlot's type-only ScaleValue enum member is 1.
        unit: 1,
        values: (chart) => {
          const layout = groupedBarLayout(chart, count);
          const offset = -layout.groupWidth / 2 + layout.barWidth * seriesIndex;
          return Array.from(chart.data[0], (value) => value + offset);
        },
      },
      size: {
        // eslint-disable-next-line @typescript-eslint/no-unsafe-enum-assignment -- uPlot's type-only ScaleValue enum member is 1.
        unit: 1,
        values: (chart) => [groupedBarLayout(chart, count).barWidth],
      },
    },
  });
}

function groupedBarLayout(chart: uPlot, seriesCount: number) {
  const columnWidth = minimumPositiveSpacing(chart.data[0]);
  const pixels = (width: number) => Math.abs(chart.posToVal(width, 'x') - chart.posToVal(0, 'x'));
  const groupWidth = Math.min(Math.max(columnWidth * 0.72, pixels(8)), pixels(48));

  return {
    groupWidth,
    barWidth: groupWidth / seriesCount,
  };
}

const MINUTE = 60;
const DAY = 86_400;
const formatSeconds = uPlot.fmtDate('{h}:{mm}:{ss}{aa}');
const formatMinutes = uPlot.fmtDate('{h}:{mm}{aa}');
const formatDays = uPlot.fmtDate('{M}/{D}');

// One line per time tick, as precise as the tick spacing.
function timeAxisValues(_chart: uPlot, splits: number[], _axis: number, _space: number, increment: number): string[] {
  const format = increment < MINUTE ? formatSeconds : increment < DAY ? formatMinutes : formatDays;
  return splits.map((split) => format(new Date(split * 1_000)));
}

const VALUE_AXIS_MINIMUM = 72;
const VALUE_AXIS_PADDING = 18;

// The width of the value axis, wide enough for its longest label.
// uPlot caches the context font, so the measuring font must not outlive it.
function valueAxisSize(chart: uPlot, values: readonly string[] | null, font: string): number {
  chart.ctx.save();
  chart.ctx.font = font;
  const widest = (values ?? []).reduce((width, value) => Math.max(width, chart.ctx.measureText(value).width), 0);
  chart.ctx.restore();
  return Math.max(VALUE_AXIS_MINIMUM, Math.ceil(widest + VALUE_AXIS_PADDING));
}

function minimumPositiveSpacing(values: Iterable<number>): number {
  let minimum = Number.POSITIVE_INFINITY;
  let previous: number | undefined;

  for (const value of values) {
    if (!Number.isFinite(value)) continue;
    if (previous !== undefined) {
      const spacing = Math.abs(value - previous);
      if (spacing > 0 && spacing < minimum) minimum = spacing;
    }
    previous = value;
  }

  return Number.isFinite(minimum) ? minimum : 1;
}

function ensureTwoPoints(data: uPlot.AlignedData): uPlot.AlignedData {
  const xValues = data[0];
  if (xValues.length >= 2) return data;

  const nowSeconds = Date.now() / 1_000;
  const first = xValues[0] ?? nowSeconds;
  const x = [first - 1, first];
  const values = data.slice(1).map((series) => {
    const value = series[0] ?? null;
    return [value, value];
  });
  return [x, ...values] as uPlot.AlignedData;
}

function formatAxisValue(value: number): string {
  if (Math.abs(value) >= 1_000_000) return `${(value / 1_000_000).toFixed(1)}m`;
  if (Math.abs(value) >= 1_000) return `${(value / 1_000).toFixed(1)}k`;
  if (Math.abs(value) >= 10) return value.toFixed(0);
  if (Math.abs(value) >= 1) return value.toFixed(1);
  return value.toFixed(2);
}
