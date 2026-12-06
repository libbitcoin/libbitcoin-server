// The blocks about the top as boxes on a line: the next template and the
// blocks the pool would fill after it on the left, the confirmed blocks on
// the right. Each is a small block of the 3D block view, a box per rate band
// in place of one per tx. Sizes are virtual bytes, fees satoshis, rates sat/vB.

import { BLOCK_VIRTUAL_SIZE, type TemplateElement } from './pool-templates';
import { squarify, type Rect } from './pool-template';

/** The txs of a block within a range of rates. */
export interface RateBand {
  // The fee rate of the band, its fee over its size.
  rate: number;
  size: number;
  fee: number;
}

/** A block of the line, as its rate bands in descending rate. */
export interface LineBlock {
  bands: RateBand[];
  size: number;
  fee: number;
  count?: number;
  minimum: number;
  median: number;
  maximum: number;
}

// Band edges, log spaced from 1 sat/vB; a tx at or above an edge is in the
// band above it.
export const EDGES = [1, 1.5, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64, 100, 150, 300] as const;

const bandOf = (rate: number) => {
  let band = 0;
  while (band < EDGES.length && rate >= EDGES[band]) band += 1;
  return band;
};

// Rate bands of txs (size and fee each), in descending rate.
function toBands(parts: Iterable<{ size: number; fee: number }>) {
  const sizes = new Array<number>(EDGES.length + 1).fill(0);
  const fees = new Array<number>(EDGES.length + 1).fill(0);
  for (const { size, fee } of parts) {
    if (size <= 0) continue;
    const band = bandOf(fee / size);
    sizes[band] += size;
    fees[band] += fee;
  }

  const bands: RateBand[] = [];
  for (let band = EDGES.length; band >= 0; band -= 1)
    if (sizes[band] > 0) bands.push({ rate: fees[band] / sizes[band], size: sizes[band], fee: fees[band] });
  return bands;
}

// The rates of the parts at the ends and at the middle virtual byte, in
// descending rate.
function toRates(parts: readonly { size: number; fee: number }[], total: number) {
  const sorted = parts
    .filter((part) => part.size > 0)
    .map((part) => ({ rate: part.fee / part.size, size: part.size }))
    .sort((left, right) => right.rate - left.rate);
  if (sorted.length === 0) return { minimum: 0, median: 0, maximum: 0 };
  let median = sorted[sorted.length - 1].rate;
  let covered = 0;
  for (const part of sorted) {
    covered += part.size;
    if (covered * 2 >= total) {
      median = part.rate;
      break;
    }
  }

  return { minimum: sorted[sorted.length - 1].rate, median, maximum: sorted[0].rate };
}

function toBlock(parts: readonly { size: number; fee: number }[], count?: number): LineBlock {
  const size = parts.reduce((sum, part) => sum + part.size, 0);
  const fee = parts.reduce((sum, part) => sum + part.fee, 0);
  return { bands: toBands(parts), size, fee, count, ...toRates(parts, size) };
}

/**
 * A block or template as a line block, its coinbase (the first tx) counted
 * but left out of its bands and rates.
 */
export function blockOf(elements: readonly TemplateElement[]): LineBlock {
  const parts = elements.slice(1).map((element) => ({ size: element.virtual, fee: element.fee }));
  return toBlock(parts, elements.length);
}

/**
 * The blocks the pool would fill after a template of the given size, from
 * its fee histogram ([rate, size] in descending rate). A histogram entry
 * spans blocks where it does not fit, the last block is the rest of the
 * pool, so may not be full.
 */
export function projectBlocks(
  histogram: readonly (readonly [number, number])[],
  skip: number,
  count: number,
  capacity = BLOCK_VIRTUAL_SIZE
): LineBlock[] {
  const blocks: { size: number; fee: number }[][] = [];
  let current: { size: number; fee: number }[] = [];
  let free = capacity;
  let skipped = skip;
  for (const [rate, entry] of histogram) {
    let left = entry;
    const taken = Math.min(left, skipped);
    left -= taken;
    skipped -= taken;
    while (left > 0 && blocks.length < count) {
      const size = Math.min(left, free);
      current.push({ size, fee: size * rate });
      left -= size;
      free -= size;
      if (free <= 0) {
        blocks.push(current);
        current = [];
        free = capacity;
      }
    }
  }

  if (current.length > 0 && blocks.length < count) blocks.push(current);
  return blocks.map((parts) => toBlock(parts));
}

/**
 * The heights of the slots in view on a line of slots at a pitch, the
 * highest height at its start: a line scrolled to a position, in a view of
 * a width. The gap is that of the divide, which some of the slots are past.
 */
export function lineWindow(
  first: number,
  position: number,
  width: number,
  pitch: number,
  gap: number
): { highest: number; lowest: number } {
  const nearest = Math.max(0, Math.floor((position - gap) / pitch));
  const farthest = Math.ceil((position + width) / pitch);
  return { highest: first - nearest, lowest: Math.max(0, first - farthest) };
}

/** The last heights of the runs of a length, aligned to it, that cover heights. */
export function runEnds(lowest: number, highest: number, length: number): number[] {
  const ends: number[] = [];
  for (let run = Math.floor(lowest / length); run * length <= highest; run += 1)
    ends.push(run * length + length - 1);
  return ends;
}

/** A band's tile on a platform of the given width and depth, a full block covering it. */
export interface BandTile {
  band: RateBand;
  rect: Rect;
}

export function bandTiles(
  block: LineBlock,
  width: number,
  depth: number,
  capacity = BLOCK_VIRTUAL_SIZE
): BandTile[] {
  // A block over the capacity (rounded sizes) still fits its platform.
  const scale = (width * depth) / Math.max(capacity, block.size);
  const rects = squarify(
    block.bands.map((band) => band.size * scale),
    width,
    depth
  );
  return block.bands.map((band, index) => ({ band, rect: rects[index] }));
}

// Whether a tile is behind another as seen from the corner at the least x
// and greatest y: wholly above it or wholly right of it.
const behind = (back: Rect, front: Rect) =>
  back.y + back.height <= front.y + 1e-9 || back.x >= front.x + front.width - 1e-9;

/**
 * The order to draw the boxes of the tiles in, each after those behind it
 * as seen from the corner at the least x and greatest y.
 */
export function paintOrder(rects: readonly Rect[]): number[] {
  const order: number[] = [];
  const left = new Set(rects.keys());
  while (left.size > 0) {
    // The first tile with none of the rest behind it alone, else any.
    let pick: number | undefined;
    for (const index of left) {
      let free = true;
      for (const other of left)
        if (other !== index && behind(rects[other], rects[index]) && !behind(rects[index], rects[other]))
          free = false;
      if (free) {
        pick = index;
        break;
      }
    }

    const next = pick ?? (left.values().next().value as number);
    order.push(next);
    left.delete(next);
  }

  return order;
}
