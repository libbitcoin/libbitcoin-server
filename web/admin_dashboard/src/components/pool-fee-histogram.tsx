import { useLayoutEffect, useMemo, useRef } from 'react';
import uPlot from 'uplot';
import 'uplot/dist/uPlot.min.css';
import type { ChartScale } from '@/lib/chart-config';
import { compressedAxisSplits } from '@/lib/chart-scale';
import { chartColor } from '@/lib/chart-theme';
import { useTheme } from '@/lib/theme';
import {
  feeHistogramBins,
  formatFeeRate,
  formatVirtualSize,
  type FeeHistogramBin,
} from '@/lib/fee-histogram';
import { formatInteger, formatScaled, formatTimestamp } from '@/lib/format';
import { POOL_STALE_AFTER_MS, type NativeFeesSnapshot } from '@/lib/native-contract';

interface PoolFeeHistogramProps {
  snapshot: NativeFeesSnapshot | null;
  now: number;
  color: string;
  scale: ChartScale;
}

export function PoolFeeHistogram({ snapshot, now, color, scale }: PoolFeeHistogramProps) {
  const bins = useMemo(() => feeHistogramBins(snapshot?.data.histogram ?? []), [snapshot]);
  const stale = snapshot !== null && now - snapshot.receivedAt >= POOL_STALE_AFTER_MS;
  const message =
    snapshot === null
      ? 'Waiting for transaction-pool fee data…'
      : stale
        ? 'Fee distribution is stale. Waiting for a fresh pool snapshot…'
        : snapshot.data.count === 0
          ? 'The transaction pool is empty.'
          : bins.length === 0
            ? 'No fee distribution is available for this pool snapshot.'
            : null;

  return (
    <div className="space-y-3">
      {message ? (
        <p
          role="status"
          className="text-textMuted flex min-h-72 items-center justify-center px-4 text-center text-sm"
        >
          {message}
        </p>
      ) : (
        <>
          <HistogramPlot bins={bins} color={color} scale={scale} />
          <p className="text-textMuted text-xs">
            Each bar is a fee-rate group, labeled by its minimum rate. Bar height is virtual size,
            not transaction count. Groups are spaced evenly.
          </p>
          <details className="border-accentSecondary/20 rounded-md border text-xs">
            <summary className="text-textMuted hover:text-accent cursor-pointer px-3 py-2">
              View {formatInteger(bins.length)} fee-rate {bins.length === 1 ? 'group' : 'groups'}
            </summary>
            <div className="border-accentSecondary/20 max-h-56 overflow-auto border-t">
              <table className="w-full text-left tabular-nums">
                <caption className="sr-only">Transaction-pool fee-rate groups</caption>
                <thead className="bg-surface text-textMuted sticky top-0">
                  <tr>
                    <th scope="col" className="px-3 py-2">
                      Minimum rate (sat/vB)
                    </th>
                    <th scope="col" className="px-3 py-2 text-right">
                      Virtual size (vB)
                    </th>
                  </tr>
                </thead>
                <tbody className="divide-accentSecondary/20 divide-y">
                  {bins.map((bin, index) => (
                    <tr key={index}>
                      <td className="px-3 py-2">{formatFeeRate(bin.minimumRate)}</td>
                      <td className="px-3 py-2 text-right">{formatInteger(bin.virtualSize)}</td>
                    </tr>
                  ))}
                </tbody>
              </table>
            </div>
          </details>
        </>
      )}
      {snapshot && (
        <p className="text-textMuted text-xs">
          {stale ? 'Last snapshot' : 'Snapshot'} {formatTimestamp(snapshot.receivedAt)}
          {!stale &&
            ` · ${formatInteger(snapshot.data.count)} transactions · ${formatVirtualSize(snapshot.data.virtual)}`}
        </p>
      )}
    </div>
  );
}

function HistogramPlot({
  bins,
  color,
  scale,
}: {
  bins: FeeHistogramBin[];
  color: string;
  scale: ChartScale;
}) {
  const activeTheme = useTheme();
  const containerReference = useRef<HTMLDivElement>(null);
  const chartReference = useRef<uPlot | null>(null);
  const binsReference = useRef(bins);

  useLayoutEffect(() => {
    binsReference.current = bins;
    const chart = chartReference.current;
    if (!chart) return;
    chart.setData([bins.map((_, index) => index), bins.map((bin) => bin.virtualSize)]);
    // Rates can change while group counts and axis bounds stay the same.
    chart.redraw(false, true);
  }, [bins]);

  useLayoutEffect(() => {
    const container = containerReference.current;
    if (!container) return;
    const theme = getComputedStyle(container);
    const barColor = chartColor(color, theme);
    const font = `12px ${theme.fontFamily}`;
    const label = document.createElement('span');
    const data: uPlot.AlignedData = [
      binsReference.current.map((_, index) => index),
      binsReference.current.map((bin) => bin.virtualSize),
    ];
    const options: uPlot.Options = {
      width: Math.max(240, container.clientWidth),
      height: 280,
      padding: [12, 12, 0, 0],
      cursor: { drag: { x: false, y: false } },
      hooks: {
        setCursor: [
          (chart) => {
            placeValueLabel(chart, label, binsReference.current);
          },
        ],
      },
      legend: { show: false },
      scales: {
        x: { time: false, range: () => [-0.5, binsReference.current.length - 0.5] },
        y: {
          // eslint-disable-next-line @typescript-eslint/no-unsafe-enum-assignment -- uPlot's ambient const enums have no runtime exports for Vite to import.
          distr: scale === 'compressed' ? 4 : 1,
          asinh: 1,
          range: (_self, _min, max) => [0, Math.max(1, max * 1.08)],
        },
      },
      axes: [
        {
          stroke: theme.color,
          font,
          grid: { show: false },
          ticks: { stroke: theme.getPropertyValue('--chart-ticks').trim(), width: 1 },
          // X values are group indexes, not continuous fee-rate intervals.
          splits: (chart) => {
            const groups = binsReference.current;
            const step = Math.max(
              1,
              Math.ceil(groups.length / Math.max(1, Math.floor(chart.width / 80)))
            );
            return groups.map((_, index) => index).filter((index) => index % step === 0);
          },
          values: (_self, values: number[]) =>
            values.map((index) => formatFeeRate(binsReference.current[index].minimumRate)),
        },
        {
          size: 76,
          stroke: theme.color,
          font,
          grid: { stroke: theme.getPropertyValue('--chart-grid').trim(), width: 1 },
          ticks: { stroke: theme.getPropertyValue('--chart-ticks').trim(), width: 1 },
          values: (_self, values: number[]) => values.map((value) => formatScaled(value, 'vB')),
          ...(scale === 'compressed'
            ? { splits: compressedAxisSplits, filter: (_self: uPlot, values: number[]) => values }
            : {}),
        },
      ],
      series: [
        {},
        {
          stroke: barColor,
          fill: `${barColor}90`,
          width: 1,
          points: { show: false },
          paths: uPlot.paths.bars?.({ size: [0.85, 48] }),
        },
      ],
    };
    const chart = new uPlot(options, data, container);
    label.className =
      'pointer-events-none absolute z-20 hidden whitespace-nowrap text-xs font-semibold';
    label.style.color = barColor;
    chart.over.appendChild(label);
    chartReference.current = chart;
    const observer = new ResizeObserver((entries) => {
      const width = entries[0]?.contentRect.width;
      if (width && width > 0) chart.setSize({ width: Math.round(width), height: 280 });
    });
    observer.observe(container);
    return () => {
      observer.disconnect();
      chart.destroy();
      chartReference.current = null;
    };
  }, [color, scale, activeTheme]);

  return (
    <div
      role="img"
      aria-label="Transaction-pool fee distribution: virtual size in vbytes by minimum fee rate in satoshis per vbyte"
    >
      <p className="text-textMuted mb-2 text-xs">Virtual size (vB)</p>
      <div ref={containerReference} className="text-textMuted min-w-0 overflow-hidden" />
    </div>
  );
}

function placeValueLabel(chart: uPlot, label: HTMLSpanElement, bins: readonly FeeHistogramBin[]) {
  const { idx, left } = chart.cursor;
  const bin = idx == null ? undefined : bins.at(idx);
  if (left == null || left < 0 || idx == null || !bin) {
    label.classList.add('hidden');
    return;
  }

  const x = chart.valToPos(idx, 'x');
  const flip = x > chart.over.clientWidth - 160;
  const size = formatVirtualSize(bin.virtualSize);
  const rate = formatFeeRate(bin.minimumRate);
  label.textContent = `${size} at ${rate} sat/vB`;
  label.style.left = `${String(flip ? x - 8 : x + 8)}px`;
  label.style.top = `${String(chart.valToPos(bin.virtualSize, 'y'))}px`;
  label.style.transform = `translate(${flip ? '-100%' : '0'}, -100%)`;
  label.classList.remove('hidden');
}
