import { useEffect, useRef, useState, type PointerEvent } from 'react';

const HEIGHT = 220;
const LEFT = 64;
const RIGHT = 12;
const TOP = 20;
const BOTTOM = 28;
const LABEL = 56;

// The virtual size of a block, in vbytes.
const BLOCK = 1_000_000;

// The lowest rate drawn, in sat/vB, so a zero rate has a height.
const FLOOR = 0.1;

const integer = new Intl.NumberFormat();
const rate = new Intl.NumberFormat(undefined, { maximumFractionDigits: 2 });

function axisSize(size: number): string {
  if (size >= 1_000_000) return `${rate.format(size / 1_000_000)} MvB`;
  if (size >= 1_000) return `${rate.format(size / 1_000)} kvB`;
  return `${integer.format(size)} vB`;
}

interface FeeChartProps {
  histogram: ReadonlyArray<readonly [number, number]>;
  // Where each block ends in the histogram's size, otherwise each block of space.
  ends?: readonly number[];
}

// The pool by fee rate, highest first: a step for each rate bin, as wide as
// its virtual size and as high as its rate (log), with a line at each block.
export function FeeChart({ histogram, ends }: FeeChartProps) {
  const frame = useRef<HTMLDivElement>(null);
  const [width, setWidth] = useState(0);
  const [hover, setHover] = useState<number | null>(null);

  useEffect(() => {
    const element = frame.current;
    if (!element) return;
    const observer = new ResizeObserver(([entry]) => {
      setWidth(entry.contentRect.width);
    });
    observer.observe(element);
    return () => {
      observer.disconnect();
    };
  }, []);

  const count = histogram.length;
  const totals: number[] = [];
  histogram.forEach(([, size], index) => {
    totals.push((totals[index - 1] ?? 0) + size);
  });

  const total = totals.at(-1) ?? 0;
  const peak = Math.max(FLOOR, ...histogram.map(([binRate]) => binRate));
  const low = Math.floor(Math.log10(FLOOR));
  const high = Math.max(low + 1, Math.ceil(Math.log10(peak)));
  const plot = Math.max(0, width - LEFT - RIGHT);
  const x = (size: number) => LEFT + (total > 0 ? (size / total) * plot : 0);
  const y = (value: number) =>
    TOP + ((high - Math.log10(Math.max(FLOOR, value))) / (high - low)) * (HEIGHT - TOP - BOTTOM);
  const base = HEIGHT - BOTTOM;
  const grid = Array.from({ length: high - low + 1 }, (_, index) => 10 ** (low + index));

  const bounds = ends ?? Array.from({ length: Math.ceil(total / BLOCK) }, (_, index) => (index + 1) * BLOCK);
  const blockOf = (size: number) => {
    const index = bounds.findIndex((end) => end >= size);
    return (index < 0 ? bounds.length : index) + 1;
  };

  let shown = -Infinity;
  const blocks = bounds
    .filter((end) => end < total)
    .map((end, index) => {
      const at = x(end);
      const named = at - shown >= LABEL && at + LABEL <= width;
      if (named) shown = at;
      return { block: index + 1, x: at, named };
    });

  const hovered = hover === null ? undefined : histogram.at(hover);
  const first = hover === null ? 0 : blockOf((totals[hover - 1] ?? 0) + 1);
  const last = hover === null ? 0 : Math.max(first, blockOf(totals[hover]));
  const within = first === last ? `Block ${String(first)}` : `Blocks ${String(first)}–${String(last)}`;

  const onMove = (event: PointerEvent<SVGSVGElement>) => {
    if (count === 0 || plot <= 0) return;
    const bounds = event.currentTarget.getBoundingClientRect();
    const size = ((event.clientX - bounds.left - LEFT) / plot) * total;
    const index = size < 0 || size > total ? -1 : totals.findIndex((sum) => sum >= size);
    setHover(index >= 0 ? index : null);
  };

  return (
    <div ref={frame} className="relative">
      {width > 0 && count > 0 && (
        <svg
          width={width}
          height={HEIGHT}
          role="img"
          aria-label={`Pool virtual size by fee rate, ${integer.format(count)} bins, ${axisSize(total)} in all.`}
          className="block touch-none select-none"
          onPointerMove={onMove}
          onPointerDown={onMove}
          onPointerLeave={() => {
            setHover(null);
          }}
        >
          {grid.map((value) => (
            <g key={value}>
              <line
                x1={LEFT}
                x2={width - RIGHT}
                y1={y(value)}
                y2={y(value)}
                className="stroke-textMuted"
                strokeOpacity={0.12}
                strokeWidth={1}
              />
              <text
                x={LEFT - 8}
                y={y(value)}
                textAnchor="end"
                dominantBaseline="middle"
                className="fill-textMuted text-[11px] tabular-nums"
              >
                {rate.format(value)}
              </text>
            </g>
          ))}
          <line x1={LEFT} x2={width - RIGHT} y1={base} y2={base} className="stroke-textMuted" strokeOpacity={0.35} />
          {histogram.map(([binRate, size], index) => (
            <rect
              key={index}
              x={x(totals[index] - size)}
              y={y(binRate)}
              width={Math.max(0.5, x(totals[index]) - x(totals[index] - size))}
              height={Math.max(0, base - y(binRate))}
              className="fill-accent"
              fillOpacity={hover === index ? 1 : 0.75}
            />
          ))}
          {blocks.map(({ block, x: at, named }) => (
            <g key={block} pointerEvents="none">
              <line
                x1={at}
                x2={at}
                y1={named ? TOP - 6 : TOP}
                y2={base}
                className="stroke-accentSecondary"
                strokeDasharray="3 3"
              />
              {named && (
                <text x={at + 4} y={TOP - 8} className="fill-accentSecondary text-[11px]">
                  {`Block ${String(block)}`}
                </text>
              )}
            </g>
          ))}
          <text x={LEFT} y={HEIGHT - 8} className="fill-textMuted text-[11px] tabular-nums">
            0
          </text>
          <text x={width - RIGHT} y={HEIGHT - 8} textAnchor="end" className="fill-textMuted text-[11px] tabular-nums">
            {axisSize(total)}
          </text>
        </svg>
      )}
      {hovered && hover !== null && (
        <div
          className="border-accent/40 bg-surface text-textPrimary pointer-events-none absolute top-2 rounded-md border px-2 py-1 text-xs tabular-nums shadow-lg"
          style={{ left: Math.min(Math.max(x(totals[hover]) + 8, LEFT), Math.max(LEFT, width - 170)) }}
        >
          <p className="font-medium">{`${rate.format(hovered[0])} sat/vB`}</p>
          <p className="text-textMuted">{`${integer.format(hovered[1])} vB`}</p>
          <p className="text-textMuted">{`${axisSize(totals[hover])} at or above`}</p>
          <p className="text-accentSecondary">{within}</p>
        </div>
      )}
      {count === 0 && <p className="text-textMuted py-10 text-center text-sm">The pool is empty.</p>}
    </div>
  );
}
