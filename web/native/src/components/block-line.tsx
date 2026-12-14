import { ArrowPathIcon, ForwardIcon } from '@heroicons/react/24/outline';
import {
  memo,
  useCallback,
  useEffect,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
  type KeyboardEvent,
  type MouseEvent,
  type PointerEvent,
} from 'react';
import { Link } from 'react-router-dom';
import { BlockMinerValue } from '@/components/miner-value';
import { RelativeTime } from '@/components/relative-time';
import type { BlockSummary, BlockTransaction } from '@/lib/api/client';
import {
  useBlockRuns,
  useBlocksTransactionDetails,
  useLatestBlocks,
  useTemplateNotifications,
  useTemplates,
} from '@/lib/hooks/useBlockchainData';
import { bandTiles, blockOf, lineWindow, paintOrder, runEnds, type LineBlock } from '@/lib/utils/block-line';
import { hasWitnessSizes } from '@/lib/api/providers/libbitcoin-mapper';
import { formatInteger } from '@/lib/utils/format';
import { formatTemplateRate, rateMix, ratePosition } from '@/lib/utils/pool-template';
import { blockByHashPath, templatePath } from '@/lib/utils/routes';
import { DEPTH, WIDTH } from '@/lib/utils/template-scene';

// The latest blocks, which follow the top, and the blocks of a run of those
// below them.
const LATEST = 24;
const RUN = 12;
// The time a new block takes to move the line on and the time the line
// rests before its blocks are read, in milliseconds.
const MOVE = 1000;
const REST = 150;
// The slide of a wheel line and the slack of a click, in pixels.
const LINE = 40;
const SLACK = 5;
// The target block interval, in minutes.
const INTERVAL = 10;

// The depth of a platform as a share of its width, as in the 3D block view.
const DEEP = DEPTH / WIDTH;
// The screen run and fall of a platform edge of unit length, the height of
// the highest box and of the platform itself, in pixels.
const HALF = 56;
const SLOPE = 24;
const RISE = 30;
const PLINTH = 5;
// The height of a box at 1 sat/vB, as a share of the highest.
const LOWEST = 0.05;
const WIDE = HALF * (1 + DEEP);
const TALL = RISE + SLOPE * (1 + DEEP) + PLINTH + 1;
// The pitch of the blocks and the divide between the templates and the
// confirmed blocks, in pixels.
const PITCH = 104;
const DIVIDE = 32;
const LABEL = 22;
const HEIGHT = LABEL + TALL + 70;

const STORAGE_KEY = 'block-line-direction';
const POSITION_KEY = 'block-line-position';

type Kind = 'confirmed' | 'template';
// The way blocks move along the line.
type Direction = 'right' | 'left';

function loadDirection(): Direction {
  try {
    return globalThis.localStorage.getItem(STORAGE_KEY) === 'right' ? 'right' : 'left';
  } catch {
    return 'left';
  }
}

// The height at the middle of the view, none at home.
function loadPosition(): number | undefined {
  try {
    const value = Number.parseFloat(globalThis.localStorage.getItem(POSITION_KEY) ?? '');
    return Number.isFinite(value) ? value : undefined;
  } catch {
    return undefined;
  }
}

function savePosition(height: number | undefined) {
  try {
    if (height === undefined) globalThis.localStorage.removeItem(POSITION_KEY);
    else globalThis.localStorage.setItem(POSITION_KEY, String(height));
  } catch {
    // The position is a convenience, the line works without it.
  }
}

function saveDirection(direction: Direction) {
  try {
    globalThis.localStorage.setItem(STORAGE_KEY, direction);
  } catch {
    // The direction is a convenience, the line works without it.
  }
}

type Face = LineBlock | { count: number; pruned: true };

interface SlotProps {
  height: number;
  kind: Kind;
  block?: Face;
  summary?: BlockSummary;
  // Blocks after the next template.
  ahead: number;
}

// The face of a block is derived once from its txs.
const faces = new WeakMap<BlockTransaction[], Face>();
const faceOf = (elements: BlockTransaction[]) => {
  let face = faces.get(elements);
  if (!face) {
    face = hasWitnessSizes(elements) ? blockOf(elements) : { count: elements.length, pruned: true };
    faces.set(elements, face);
  }
  return face;
};

const clamp = (value: number, most: number) => Math.min(Math.max(value, 0), most);

// The chain as an assembly line: the templates the node holds, then the
// confirmed blocks down to genesis, each a small block of the 3D block view.
// A new block moves the next template across the divide and the line on.
// Only the blocks in view are placed and read.
export function BlockLine() {
  const { data: latest } = useLatestBlocks(LATEST);
  const strong = useMemo(() => (latest ?? []).filter((block) => !block.weak), [latest]);
  const top = strong.at(0)?.height;
  const next = top === undefined ? 0 : top + 1;

  useTemplateNotifications();
  const { templates, settled } = useTemplates(next, { enabled: top !== undefined });
  // The templates in place keep theirs until those of a new top are known.
  const [held, setHeld] = useState<number>();
  if (settled && held !== templates.length) setHeld(templates.length);
  const first = next + (held ?? 0) - 1;

  const [direction, setDirection] = useState(loadDirection);
  const right = direction === 'right';

  // The line starts at the highest projected block and ends at genesis. Its
  // position is that of the start of the view on it, at home the divide
  // centered.
  const [view, setView] = useState<HTMLDivElement | null>(null);
  const [span, setSpan] = useState(0);
  useLayoutEffect(() => {
    if (!view) return;
    const measure = () => {
      setSpan(view.clientWidth);
    };
    measure();
    const observer = new ResizeObserver(measure);
    observer.observe(view);
    return () => {
      observer.disconnect();
    };
  }, [view]);

  const length = (first + 1) * PITCH + DIVIDE;
  const divide = (held ?? 0) * PITCH + DIVIDE / 2;
  const end = Math.max(0, length - span);
  const margin = Math.max(0, (span - length) / 2);
  const [scroll, setScroll] = useState<number>();
  const position = clamp(scroll ?? divide - span / 2, end);

  // The position is kept as the height at the middle of the view.
  const offsetOf = (height: number) =>
    (first - height) * PITCH + (top !== undefined && height <= top ? DIVIDE : 0) + PITCH / 2;
  const heightAt = (offset: number) => first - (offset - (offset > divide ? DIVIDE : 0) - PITCH / 2) / PITCH;
  const [saved] = useState(loadPosition);
  const [restored, setRestored] = useState(false);
  if (!restored && span > 0 && held !== undefined) {
    setRestored(true);
    if (saved !== undefined) setScroll(offsetOf(saved) - span / 2);
  }

  // A new block moves the line on, as turning the line does, unless the divide is out of view: there
  // the blocks in view stay in place.
  const [moving, setMoving] = useState(false);
  const [placed, setPlaced] = useState<number>();
  if (top !== undefined && placed !== first) {
    setPlaced(first);
    if (placed !== undefined) {
      if (scroll !== undefined && position > divide) setScroll(scroll + (first - placed) * PITCH);
      else setMoving(true);
    }
  }
  useEffect(() => {
    if (!moving) return;
    const timer = setTimeout(() => {
      setMoving(false);
    }, MOVE);
    return () => {
      clearTimeout(timer);
    };
  }, [moving, first]);

  // Slides are gathered into one per frame.
  const live = useRef({ position, end, right });
  useLayoutEffect(() => {
    live.current = { position, end, right };
  });
  const pending = useRef(0);
  const frame = useRef(0);
  const slide = useCallback((delta: number) => {
    pending.current += delta;
    if (frame.current) return;
    frame.current = requestAnimationFrame(() => {
      frame.current = 0;
      const target = clamp(live.current.position + pending.current, live.current.end);
      pending.current = 0;
      setMoving(false);
      setScroll(target);
    });
  }, []);
  useEffect(() => () => {
    cancelAnimationFrame(frame.current);
  }, []);

  // The wheel slides the line, the page where the line is at its end.
  useEffect(() => {
    if (!view) return;
    const onWheel = (event: WheelEvent) => {
      if (event.ctrlKey) return;
      const raw = Math.abs(event.deltaX) > Math.abs(event.deltaY) ? event.deltaX : event.deltaY;
      const pixels =
        event.deltaMode === WheelEvent.DOM_DELTA_PIXEL
          ? raw
          : raw * (event.deltaMode === WheelEvent.DOM_DELTA_LINE ? LINE : view.clientWidth);
      const delta = live.current.right ? pixels : -pixels;
      const from = live.current.position + pending.current;
      if (clamp(from + delta, live.current.end) === from) return;
      event.preventDefault();
      slide(delta);
    };
    view.addEventListener('wheel', onWheel, { passive: false });
    return () => {
      view.removeEventListener('wheel', onWheel);
    };
  }, [view, slide]);

  // The line is dragged along; a drag is not a click on a block.
  const drag = useRef<{ x: number; from: number; moved: boolean } | null>(null);
  const onPointerDown = (event: PointerEvent<HTMLDivElement>) => {
    if (event.button !== 0) return;
    drag.current = { x: event.clientX, from: position, moved: false };
  };
  const onPointerMove = (event: PointerEvent<HTMLDivElement>) => {
    const held = drag.current;
    if (!held) return;
    const moved = event.clientX - held.x;
    if (!held.moved && Math.abs(moved) < SLACK) return;
    if (!held.moved) event.currentTarget.setPointerCapture(event.pointerId);
    held.moved = true;
    const target = clamp(held.from + (right ? -moved : moved), end);
    slide(target - live.current.position - pending.current);
  };
  const onPointerUp = () => {
    // The click of a drag follows its release.
    const held = drag.current;
    setTimeout(() => {
      if (drag.current === held) drag.current = null;
    });
  };
  const onClickCapture = (event: MouseEvent<HTMLDivElement>) => {
    if (!drag.current?.moved) return;
    event.preventDefault();
    event.stopPropagation();
  };
  const onKeyDown = (event: KeyboardEvent<HTMLDivElement>) => {
    if (event.key === 'ArrowLeft') slide(right ? -PITCH : PITCH);
    else if (event.key === 'ArrowRight') slide(right ? PITCH : -PITCH);
    else if (event.key === 'Home') setScroll(undefined);
    else if (event.key === 'End') setScroll(end);
    else return;
    event.preventDefault();
  };

  // Blocks are read once the line rests, so not those passed on the way.
  const [rest, setRest] = useState(position);
  useEffect(() => {
    const timer = setTimeout(() => {
      setRest(position);
    }, REST);
    return () => {
      clearTimeout(timer);
    };
  }, [position]);

  const resting = scroll === undefined ? undefined : heightAt(rest + span / 2);
  useEffect(() => {
    if (restored) savePosition(resting);
  }, [restored, resting]);

  const shown = lineWindow(first, position, span, PITCH, DIVIDE);
  const read = lineWindow(first, rest, span, PITCH, DIVIDE);
  const { highest, lowest } = read;

  // The latest blocks follow the top, those below them are read in runs.
  const ends = useMemo(
    () => (top === undefined ? [] : runEnds(lowest, Math.min(highest, top - LATEST), RUN)),
    [top, lowest, highest]
  );
  const older = useBlockRuns(ends, RUN);
  const summaries = useMemo(() => {
    const result = new Map<number, BlockSummary>();
    for (const summary of older) result.set(summary.height, summary);
    for (const summary of strong) result.set(summary.height, summary);
    return result;
  }, [older, strong]);

  const heights = useMemo(() => {
    const result: number[] = [];
    for (let height = Math.min(highest, top ?? -1); height >= lowest; height -= 1)
      if (summaries.has(height)) result.push(height);
    return result;
  }, [top, highest, lowest, summaries]);
  const details = useBlocksTransactionDetails(
    useMemo(() => heights.flatMap((height) => summaries.get(height)?.hash ?? []), [heights, summaries])
  );

  // A box keeps its last face until its new one is read, as the template
  // crossing the divide does until its block is read.
  const kept = useRef(new Map<number, Face>());
  const slots = useMemo(() => {
    if (top === undefined) return [];
    const faced = new Map<number, Face>();
    heights.forEach((height, index) => {
      const elements = details.at(index);
      if (elements) faced.set(height, faceOf(elements));
    });

    const result: SlotProps[] = [];
    for (let height = shown.highest; height >= shown.lowest; height -= 1) {
      const ahead = Math.max(0, height - next);
      const template = height >= next ? templates.at(ahead) : undefined;
      const block =
        (height >= next ? template && faceOf(template) : faced.get(height)) ?? kept.current.get(height);
      result.push({
        height,
        kind: height >= next ? 'template' : 'confirmed',
        block,
        summary: summaries.get(height),
        ahead,
      });
    }

    kept.current = new Map(
      result.flatMap((slot) => (slot.block ? [[slot.height, slot.block] as const] : []))
    );
    return result;
  }, [top, next, templates, heights, details, summaries, shown.highest, shown.lowest]);

  // The line runs from the left edge of the view, or mirrored from its right.
  const across = (offset: number, width: number) => {
    const x = margin + offset - position;
    return right ? x : span - width - x;
  };

  if (top === undefined || held === undefined) return null;
  const moved = moving ? 'transition-transform ease-in-out motion-reduce:transition-none' : '';
  const home = clamp(divide - span / 2, end);
  const toward = across(divide, 0) < span / 2;
  return (
    <section className="border-accent/30 bg-surface/80 rounded-xl border px-6 py-4">
      <header className="mb-3 flex items-center justify-between gap-4">
        <h2 className="text-accent text-lg font-semibold">Assembly line</h2>
        <div className="flex">
          <button
            type="button"
            onClick={() => {
              const turned = right ? 'left' : 'right';
              saveDirection(turned);
              setDirection(turned);
              setScroll(undefined);
              setMoving(true);
            }}
            aria-label={right ? 'Move blocks left' : 'Move blocks right'}
            title={right ? 'Move blocks left' : 'Move blocks right'}
            className="border-accent/30 text-textMuted hover:text-accent hover:bg-accentSecondary/10 rounded-l-md border p-1.5"
          >
            <ArrowPathIcon aria-hidden="true" className={`h-5 w-5 ${right ? '' : '-scale-x-100'}`} />
          </button>
          <button
            type="button"
            disabled={position === home}
            onClick={() => {
              setScroll(undefined);
              setMoving(true);
            }}
            aria-label="Center the divide"
            title="Center the divide"
            className="border-accent/30 text-textMuted hover:text-accent hover:bg-accentSecondary/10 rounded-r-md border border-l-0 p-1.5 disabled:pointer-events-none disabled:opacity-40"
          >
            <ForwardIcon aria-hidden="true" className={`h-5 w-5 ${toward ? '-scale-x-100' : ''}`} />
          </button>
        </div>
      </header>
      <div
        ref={setView}
        role="group"
        aria-label="Blocks by height"
        tabIndex={0}
        onPointerDown={onPointerDown}
        onPointerMove={onPointerMove}
        onPointerUp={onPointerUp}
        onPointerCancel={onPointerUp}
        onClickCapture={onClickCapture}
        onKeyDown={onKeyDown}
        className="relative cursor-grab touch-pan-y overflow-hidden select-none active:cursor-grabbing"
        style={{ height: HEIGHT }}
      >
        <div
          aria-hidden="true"
          className={`border-accent/50 absolute top-0 left-0 border-l-2 border-dashed ${moved}`}
          style={{
            height: HEIGHT,
            transitionDuration: moving ? `${String(MOVE)}ms` : undefined,
            transform: `translateX(${String(across(divide, 0))}px)`,
          }}
        />
        {slots.map((slot) => (
          <div
            key={slot.height}
            className={`absolute top-0 left-0 ${moved} ${moving ? 'line-enter' : ''}`}
            style={{
              width: PITCH,
              transitionDuration: moving ? `${String(MOVE)}ms` : undefined,
              transform: `translateX(${String(across((first - slot.height) * PITCH + (slot.kind === 'confirmed' ? DIVIDE : 0), PITCH))}px)`,
            }}
          >
            <LineBox {...slot} />
          </div>
        ))}
      </div>
    </section>
  );
}

const LineBox = memo(function LineBox({ height, kind, block: face, summary, ahead }: SlotProps) {
  const block = face && 'pruned' in face ? undefined : face;
  const box = <BlockShape block={block} />;
  const label = `${kind === 'confirmed' ? 'Block' : 'Template'} ${formatInteger(height)}`;
  return (
    <div className="flex flex-col items-center px-1 text-center text-xs">
      <span
        className={`tabular-nums ${kind === 'confirmed' ? 'text-accent' : 'text-textMuted'}`}
        style={{ height: LABEL }}
      >
        {formatInteger(height)}
      </span>
      {kind === 'confirmed' && summary ? (
        <Link to={blockByHashPath(summary.hash)} draggable={false} aria-label={label} title={label}>
          {box}
        </Link>
      ) : kind === 'template' ? (
        <Link to={templatePath(height)} draggable={false} aria-label={label} title={label}>
          {box}
        </Link>
      ) : (
        <div role="img" aria-label={label} title={label}>
          {box}
        </div>
      )}
      <div className="mt-1 w-full space-y-0.5 leading-tight">
        <p className="text-textPrimary tabular-nums">
          {block ? `~${formatTemplateRate(block.median)} sat/vB` : face ? 'Pruned' : '…'}
        </p>
        <p className="text-textMuted tabular-nums">
          {face?.count !== undefined
            ? `${formatInteger(face.count)} txs`
            : block
              ? `${formatTemplateRate(block.minimum)} – ${formatTemplateRate(block.maximum)}`
              : ''}
        </p>
        <p className="text-textMuted truncate">
          {summary ? (
            <RelativeTime timestamp={summary.timestamp} short />
          ) : kind === 'template' ? (
            ahead === 0 ? 'next' : `in ~${String(ahead * INTERVAL)} min`
          ) : (
            ''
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
});

// A point of the platform (x right, 0 to 1, y toward the viewer, 0 to DEEP)
// at a height in pixels, on the screen: seen from above its near corner.
const at = (x: number, y: number, height = 0) =>
  `${((x + y) * HALF).toFixed(1)},${(RISE + (y - x + 1) * SLOPE - height).toFixed(1)}`;

const quad = (...points: string[]) => points.join(' ');
const shade = (color: string, share: number) => `color-mix(in srgb, black ${String(share)}%, ${color})`;
const PLATFORM = 'color-mix(in srgb, var(--theme-accent) 22%, var(--theme-surface))';

// A small block of the 3D block view: a platform, a box per rate band on it,
// its footprint the size of the band and its height and color the rate.
function BlockShape({ block }: { block?: LineBlock }) {
  const boxes = useMemo(() => {
    if (!block) return [];
    // Turned half a turn, the highest rates at the far corner.
    const tiles = bandTiles(block, 1, DEEP).map(({ band, rect }) => ({
      band,
      rect: { ...rect, x: 1 - rect.x - rect.width, y: DEEP - rect.y - rect.height },
    }));
    return paintOrder(tiles.map((tile) => tile.rect)).map((index) => tiles[index]);
  }, [block]);
  return (
    <svg width={WIDE} height={TALL} viewBox={`0 0 ${String(WIDE)} ${String(TALL)}`} aria-hidden="true">
      <g stroke="var(--theme-accent)" strokeOpacity={0.5} strokeWidth={0.75} strokeLinejoin="round">
        <polygon points={quad(at(0, 0), at(0, DEEP), at(0, DEEP, -PLINTH), at(0, 0, -PLINTH))} fill={shade(PLATFORM, 20)} />
        <polygon points={quad(at(0, DEEP), at(1, DEEP), at(1, DEEP, -PLINTH), at(0, DEEP, -PLINTH))} fill={shade(PLATFORM, 40)} />
        <polygon points={quad(at(0, 0), at(1, 0), at(1, DEEP), at(0, DEEP))} fill={PLATFORM} />
      </g>
      <g stroke="var(--theme-surface)" strokeWidth={0.4} strokeLinejoin="round">
        {boxes.map(({ band, rect }, index) => {
          const x0 = rect.x;
          const x1 = rect.x + rect.width;
          const y0 = rect.y;
          const y1 = rect.y + rect.height;
          const height = RISE * (LOWEST + (1 - LOWEST) * ratePosition(band.rate));
          const color = rateMix(band.rate, band.related);
          return (
            <g key={index}>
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
