import { useLayoutEffect, useMemo, useRef } from 'react';
import { Link } from 'react-router-dom';
import { BlockMinerValue } from '@/components/miner-value';
import { RelativeTime } from '@/components/relative-time';
import type { BlockSummary } from '@/lib/api/client';
import {
  useBlocksTransactionDetails,
  useFees,
  useLatestBlocks,
  useTemplate,
  useTemplateNotifications,
} from '@/lib/hooks/useBlockchainData';
import {
  bandTiles,
  blockOf,
  paintOrder,
  projectBlocks,
  type LineBlock,
} from '@/lib/utils/block-line';
import { formatInteger } from '@/lib/utils/format';
import { formatTemplateRate, rateMix, ratePosition } from '@/lib/utils/pool-template';
import { BLOCK_VIRTUAL_SIZE } from '@/lib/utils/pool-templates';
import { blockByHashPath, templatePath } from '@/lib/utils/routes';

// Confirmed blocks on the line, and blocks the pool fills after the template.
const CONFIRMED = 6;
const PROJECTED = 3;
// The target block interval, in minutes.
const INTERVAL = 10;

// Half the width of a platform on the screen, the fall of its edges, the
// height of the highest box and of the platform itself, in pixels.
const HALF = 46;
const SLOPE = 20;
const RISE = 30;
const PLINTH = 5;
// The height of a box at 1 sat/vB, as a share of the highest.
const LOWEST = 0.05;
const WIDE = HALF * 2;
const TALL = RISE + SLOPE * 2 + PLINTH + 1;
// The pitch of the blocks and the divide between the templates and the
// confirmed blocks, in pixels.
const PITCH = 104;
const DIVIDE = 32;
const LABEL = 22;
const HEIGHT = LABEL + TALL + 70;

type Kind = 'confirmed' | 'template' | 'projected';

interface Slot {
  height: number;
  kind: Kind;
  block?: LineBlock;
  summary?: BlockSummary;
  // Blocks after the template, one for the next projected block.
  ahead: number;
}

// The top of the chain as an assembly line: the next template and the
// blocks the pool would fill after it, then the confirmed blocks, each a
// small block of the 3D block view. A new block moves the template across
// the divide and the line to the right.
export function BlockLine() {
  const { data: latest } = useLatestBlocks(CONFIRMED);
  const confirmed = useMemo(() => (latest ?? []).filter((block) => !block.weak), [latest]);
  const top = confirmed.at(0)?.height;

  const next = top === undefined ? 0 : top + 1;
  useTemplateNotifications();
  const { data: template } = useTemplate(next, { enabled: top !== undefined });
  const { data: fees } = useFees();
  const details = useBlocksTransactionDetails(useMemo(() => confirmed.map((block) => block.hash), [confirmed]));

  // A box keeps its last face until its new one is read, as the template
  // crossing the divide does until its block is read.
  const shownBlocks = useRef(new Map<number, LineBlock>());
  const slots = useMemo(() => {
    if (top === undefined) return [];
    const result: Slot[] = [];
    const current = template ? blockOf(template) : undefined;
    const skip = current?.size ?? BLOCK_VIRTUAL_SIZE;
    const after = fees ? projectBlocks(fees.histogram, skip, PROJECTED) : [];
    for (let ahead = PROJECTED; ahead > 0; ahead -= 1)
      result.push({ height: next + ahead, kind: 'projected', block: after.at(ahead - 1), ahead });
    result.push({ height: next, kind: 'template', block: current, ahead: 0 });

    confirmed.forEach((summary, index) => {
      const elements = details.at(index);
      result.push({
        height: summary.height,
        kind: 'confirmed',
        block: elements ? blockOf(elements) : undefined,
        summary,
        ahead: 0,
      });
    });
    const last = shownBlocks.current;
    for (const slot of result) slot.block ??= last.get(slot.height);
    shownBlocks.current = new Map(
      result.flatMap((slot) => (slot.block ? [[slot.height, slot.block] as const] : []))
    );
    return result;
  }, [top, next, template, fees, confirmed, details]);

  // The highest block at the left, so a new block moves the line right.
  const first = slots.at(0)?.height ?? 0;
  const x = (slot: Slot) =>
    (first - slot.height) * PITCH + (slot.kind === 'confirmed' ? DIVIDE : 0);
  const width = slots.length * PITCH + DIVIDE;
  const divide = (PROJECTED + 1) * PITCH + DIVIDE / 2;

  // The divide is kept in view where the line is wider than the page.
  const scroller = useRef<HTMLDivElement>(null);
  const shown = slots.length > 0;
  useLayoutEffect(() => {
    const element = scroller.current;
    if (!element || !shown) return;
    element.scrollLeft = divide - element.clientWidth / 2;
  }, [shown, divide]);

  if (top === undefined || slots.length === 0) return null;
  return (
    <section className="border-accent/30 bg-surface/80 rounded-xl border px-6 py-4">
      <h2 className="text-accent mb-3 text-lg font-semibold">Assembly line</h2>
      <div ref={scroller} className="overflow-x-auto">
        <div className="relative mx-auto" style={{ width, height: HEIGHT }}>
          <div
            aria-hidden="true"
            className="border-accent/50 absolute border-l-2 border-dashed"
            style={{ left: divide, top: 0, height: HEIGHT }}
          />
          {slots.map((slot) => (
            <div
              key={slot.height}
              className="line-enter absolute top-0 transition-transform duration-1000 ease-in-out motion-reduce:transition-none"
              style={{ width: PITCH, transform: `translateX(${String(x(slot))}px)` }}
            >
              <LineBox slot={slot} />
            </div>
          ))}
        </div>
      </div>
      <p className="text-textMuted mt-2 text-xs">
        The next template and the blocks the pool would fill after it, then the
        confirmed blocks. Each is its block as in the 3D block view, its txs
        gathered into a box per fee rate; a full block covers its platform.
      </p>
    </section>
  );
}

function LineBox({ slot }: { slot: Slot }) {
  const { height, kind, block, summary } = slot;
  const box = <BlockShape block={block} kind={kind} />;
  const label = `${kind === 'confirmed' ? 'Block' : kind === 'template' ? 'Template' : 'Projected block'} ${formatInteger(height)}`;
  return (
    <div className="flex flex-col items-center px-1 text-center text-xs">
      <span
        className={`tabular-nums ${kind === 'confirmed' ? 'text-accent' : 'text-textMuted'}`}
        style={{ height: LABEL }}
      >
        {formatInteger(height)}
      </span>
      {kind === 'confirmed' && summary ? (
        <Link to={blockByHashPath(summary.hash)} aria-label={label} title={label}>
          {box}
        </Link>
      ) : kind === 'template' ? (
        <Link to={templatePath(height)} aria-label={label} title={label}>
          {box}
        </Link>
      ) : (
        <div role="img" aria-label={label} title={label}>
          {box}
        </div>
      )}
      <div className="mt-1 w-full space-y-0.5 leading-tight">
        <p className="text-textPrimary tabular-nums">
          {block ? `~${formatTemplateRate(block.median)} sat/vB` : '…'}
        </p>
        <p className="text-textMuted tabular-nums">
          {block?.count !== undefined
            ? `${formatInteger(block.count)} txs`
            : block
              ? `${formatTemplateRate(block.minimum)} – ${formatTemplateRate(block.maximum)}`
              : ''}
        </p>
        <p className="text-textMuted truncate">
          {summary ? (
            <RelativeTime timestamp={summary.timestamp} short />
          ) : kind === 'template' ? (
            'next'
          ) : (
            `in ~${String((slot.ahead + 1) * INTERVAL)} min`
          )}
        </p>
        {summary && (
          <p className="text-textPrimary truncate">
            <BlockMinerValue hash={summary.hash} />
          </p>
        )}
      </div>
    </div>
  );
}

// A point of the platform (x right, y toward the viewer, each 0 to 1) at a
// height in pixels, on the screen: seen from above its near corner.
const at = (x: number, y: number, height = 0) =>
  `${((x + y) * HALF).toFixed(1)},${(RISE + (y - x + 1) * SLOPE - height).toFixed(1)}`;

const quad = (...points: string[]) => points.join(' ');
const shade = (color: string, share: number) => `color-mix(in srgb, black ${String(share)}%, ${color})`;
const PLATFORM = 'color-mix(in srgb, var(--theme-accent) 22%, var(--theme-surface))';

// A small block of the 3D block view: a platform, a box per rate band on it,
// its footprint the size of the band and its height and color the rate.
function BlockShape({ block, kind }: { block?: LineBlock; kind: Kind }) {
  const boxes = useMemo(() => {
    if (!block) return [];
    const tiles = bandTiles(block, 1);
    return paintOrder(tiles.map((tile) => tile.rect)).map((index) => tiles[index]);
  }, [block]);
  const projected = kind === 'projected';
  return (
    <svg
      width={WIDE}
      height={TALL}
      viewBox={`0 0 ${String(WIDE)} ${String(TALL)}`}
      aria-hidden="true"
      className={projected ? 'opacity-70' : undefined}
    >
      <g
        stroke="var(--theme-accent)"
        strokeOpacity={0.5}
        strokeWidth={0.75}
        strokeLinejoin="round"
        strokeDasharray={projected ? '3 2' : undefined}
      >
        <polygon points={quad(at(0, 0), at(0, 1), at(0, 1, -PLINTH), at(0, 0, -PLINTH))} fill={shade(PLATFORM, 20)} />
        <polygon points={quad(at(0, 1), at(1, 1), at(1, 1, -PLINTH), at(0, 1, -PLINTH))} fill={shade(PLATFORM, 40)} />
        <polygon points={quad(at(0, 0), at(1, 0), at(1, 1), at(0, 1))} fill={PLATFORM} />
      </g>
      <g stroke="var(--theme-surface)" strokeWidth={0.4} strokeLinejoin="round">
        {boxes.map(({ band, rect }) => {
          const x0 = rect.x;
          const x1 = rect.x + rect.width;
          const y0 = rect.y;
          const y1 = rect.y + rect.height;
          const height = RISE * (LOWEST + (1 - LOWEST) * ratePosition(band.rate));
          const color = rateMix(band.rate);
          return (
            <g key={band.rate}>
              <polygon
                points={quad(at(x0, y0, height), at(x0, y1, height), at(x0, y1), at(x0, y0))}
                fill={shade(color, 25)}
              />
              <polygon
                points={quad(at(x0, y1, height), at(x1, y1, height), at(x1, y1), at(x0, y1))}
                fill={shade(color, 45)}
              />
              <polygon
                points={quad(at(x0, y0, height), at(x1, y0, height), at(x1, y1, height), at(x0, y1, height))}
                fill={color}
              />
            </g>
          );
        })}
      </g>
    </svg>
  );
}
