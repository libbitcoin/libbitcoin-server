import { useMemo, useState, type PointerEvent } from 'react';
import { CHART_COLORS } from '@/lib/chart-config';
import { hashrateAxes, useChartWidth } from './hashrate-chart';
import { FLEET, OTHER, type FleetSeries } from '@/lib/mining/fleet';
import { formatHashrate } from '@/lib/mining/format';

const HEIGHT = 260;
const LEFT = 72;
const TOP = 12;
const BOTTOM = 24;

// The color of a slot, adapted by the theme.
export function slotColor(slot: number): string {
  return `var(--chart-color-${String(slot)}, ${CHART_COLORS[slot] ?? CHART_COLORS[0]})`;
}

// A series color: its slot, else muted for other.
export function bandColor(slot: number | undefined): string {
  return slot === undefined ? 'var(--theme-text-muted)' : slotColor(slot);
}

export function PinIcon({ size = 16 }: { size?: number }) {
  return (
    <svg
      width={size}
      height={size}
      viewBox="0 0 24 24"
      fill="none"
      stroke="currentColor"
      strokeWidth={2}
      strokeLinecap="round"
      strokeLinejoin="round"
      aria-hidden
    >
      <path d="M12 17v5" />
      <path d="M9 10.76a2 2 0 0 1-1.11 1.79l-1.78.9A2 2 0 0 0 5 15.24V16a1 1 0 0 0 1 1h12a1 1 0 0 0 1-1v-.76a2 2 0 0 0-1.11-1.79l-1.78-.9A2 2 0 0 1 15 10.76V7a1 1 0 0 1 1-1 2 2 0 0 0 0-4H8a2 2 0 0 0 0 4 1 1 0 0 1 1 1z" />
    </svg>
  );
}

function fleetPlot(series: FleetSeries, width: number, span: number, stacked: boolean, showFleet: boolean) {
  const { times, bands, total } = series;
  const end = times.at(-1) ?? 0;
  const start = end - span * 1000;
  const first = Math.max(0, times.findIndex((time) => time >= start));
  const shown = times.slice(first);
  const sums = total.slice(first);
  let peak = 0;
  if (stacked || showFleet) for (const rate of sums) peak = Math.max(peak, rate);

  // Adjacent stacked bands share a boundary. Line mode shares the zero baseline.
  let below = shown.map(() => 0);
  const layers = bands.map(({ key, slot, rates }) => {
    const lower = below;
    const upper = rates.slice(first);
    for (let i = 0; i < upper.length; i += 1) {
      upper[i] = lower[i] + upper[i];
      peak = Math.max(peak, upper[i]);
    }
    if (stacked) below = upper;
    return { key, slot, lower, upper, path: '' };
  });

  const axes = hashrateAxes(width, HEIGHT, span, end, peak, shown.length > 0);
  const xs = shown.map((time) => axes.x(time).toFixed(1));
  const points = (values: readonly number[]) =>
    values.map((value, index) => `${xs[index]},${axes.y(value).toFixed(1)}`);
  const line = (values: readonly number[]) => (values.length > 1 ? `M${points(values).join('L')}` : '');
  for (const layer of layers) {
    layer.path = line(layer.upper);
    if (stacked && layer.path) layer.path += `L${points(layer.lower).reverse().join('L')}Z`;
  }
  return { ...axes, shown, sums, layers, fleetLine: showFleet ? line(sums) : '' };
}

// The hash rate of the fleet over the span (seconds) ending at its last
// sample: the colored rigs and other stacked (or as lines), their sum the
// fleet. The rig list is its legend: hovering a band highlights it there.
export function FleetChart({
  series,
  names,
  hidden,
  focus,
  onFocus,
  span = 1800,
}: {
  series: FleetSeries;
  names: ReadonlyMap<string, string>;
  hidden: ReadonlySet<string>;
  focus: string | null;
  onFocus: (key: string | null) => void;
  span?: number;
}) {
  const { frame, width } = useChartWidth();
  const [hover, setHover] = useState<number | null>(null);
  const [stacked, setStacked] = useState(true);

  const showFleet = !hidden.has(FLEET);
  const { shown, sums, layers, fleetLine, gridLines, x, base, plot, start, top } = useMemo(
    () => fleetPlot(series, width, span, stacked, showFleet),
    [series, width, span, stacked, showFleet]
  );
  const { others } = series;
  const faded = (key: string) => focus !== null && focus !== key;
  const name = (key: string) => (key === OTHER ? `Other (${String(others)})` : (names.get(key) ?? key));

  const onMove = (event: PointerEvent<SVGSVGElement>) => {
    if (shown.length === 0 || plot <= 0) return;
    const bounds = event.currentTarget.getBoundingClientRect();
    const time = start + ((event.clientX - bounds.left - LEFT) / plot) * span * 1000;
    let nearest = 0;
    for (let index = 1; index < shown.length; index += 1)
      if (Math.abs(shown[index] - time) < Math.abs(shown[nearest] - time)) nearest = index;
    setHover(nearest);
    if (!stacked) return;
    const value = top * (1 - (event.clientY - bounds.top - TOP) / (HEIGHT - TOP - BOTTOM));
    const hit = layers.find((layer) => value >= layer.lower[nearest] && value < layer.upper[nearest]);
    const key = hit?.key ?? null;
    if (key !== focus) onFocus(key);
  };

  const hovered = hover === null ? undefined : shown.at(hover);
  const latest = sums.at(-1);

  return (
    <div className="space-y-3">
      <div className="flex justify-end gap-1.5" role="group" aria-label="Chart form">
        {[
          { label: 'Stacked', on: stacked, value: true },
          { label: 'Lines', on: !stacked, value: false },
        ].map((option) => (
          <button
            key={option.label}
            type="button"
            aria-pressed={option.on}
            onClick={() => {
              setStacked(option.value);
              onFocus(null);
            }}
            className={`rounded-md border px-2.5 py-1 text-xs transition ${
              option.on
                ? 'border-accent/50 bg-accent/15 text-accent'
                : 'text-textPrimary hover:bg-accentSecondary/10 border-transparent'
            }`}
          >
            {option.label}
          </button>
        ))}
      </div>
      <div ref={frame} className="relative">
        {width > 0 && (
          <svg
            width={width}
            height={HEIGHT}
            role="img"
            aria-label={
              latest === undefined
                ? `Fleet hashrate over the last ${String(span / 60)} minutes, no samples yet.`
                : `Fleet hashrate over the last ${String(span / 60)} minutes, now ${formatHashrate(latest)}.`
            }
            className="block touch-none select-none"
            onPointerMove={onMove}
            onPointerDown={onMove}
            onPointerLeave={() => {
              setHover(null);
              onFocus(null);
            }}
          >
            {gridLines}
            {stacked &&
              layers.map((layer) => (
                <path
                  key={`area-${layer.key}`}
                  d={layer.path}
                  fill={bandColor(layer.slot)}
                  fillOpacity={faded(layer.key) ? 0.06 : layer.slot === undefined ? 0.2 : 0.3}
                />
              ))}
            {!stacked &&
              layers.map((layer) => (
                <path
                  key={`line-${layer.key}`}
                  d={layer.path}
                  fill="none"
                  stroke={bandColor(layer.slot)}
                  strokeOpacity={faded(layer.key) ? 0.2 : 1}
                  strokeWidth={2}
                  strokeLinejoin="round"
                  strokeLinecap="round"
                />
              ))}
            {showFleet && (
              <path
                d={fleetLine}
                fill="none"
                className="stroke-textPrimary"
                strokeOpacity={focus === null ? 1 : 0.5}
                strokeWidth={2}
                strokeDasharray={stacked ? undefined : '6 4'}
                strokeLinejoin="round"
                strokeLinecap="round"
              />
            )}
            {hovered !== undefined && (
              <line
                pointerEvents="none"
                x1={x(hovered)}
                x2={x(hovered)}
                y1={TOP}
                y2={base}
                className="stroke-textMuted"
                strokeOpacity={0.5}
                strokeWidth={1}
              />
            )}
          </svg>
        )}
        {hovered !== undefined && hover !== null && (
          <div
            className="border-accent/40 bg-surface text-textPrimary pointer-events-none absolute top-2 min-w-56 rounded-md border px-2 py-1 text-xs tabular-nums shadow-lg"
            style={{
              left: Math.min(Math.max(x(hovered) + 10, LEFT), Math.max(LEFT, width - 240)),
            }}
          >
            <p className="text-textMuted mb-1">{new Date(hovered).toLocaleTimeString()}</p>
            {[...layers].reverse().map((layer) => {
              const rate = layer.upper[hover] - layer.lower[hover];
              return (
                <p
                  key={layer.key}
                  className={`flex items-center gap-1.5 ${focus === layer.key ? 'font-semibold' : focus !== null ? 'opacity-60' : ''}`}
                >
                  <span
                    className="inline-block h-2.5 w-2.5 shrink-0 rounded-sm"
                    style={{ background: bandColor(layer.slot) }}
                  />
                  <span className="min-w-0 flex-1 truncate">{name(layer.key)}</span>
                  <span>{rate > 0 ? formatHashrate(rate) : '—'}</span>
                </p>
              );
            })}
            <p className="border-accent/20 mt-1 flex gap-3 border-t pt-1 font-semibold">
              <span className="flex-1">Fleet</span>
              <span>{formatHashrate(sums[hover] ?? 0)}</span>
            </p>
          </div>
        )}
        {shown.length === 0 && (
          <p className="text-textMuted absolute inset-0 flex items-center justify-center text-sm">
            The fleet hashrate is drawn here while mining.
          </p>
        )}
      </div>
    </div>
  );
}
