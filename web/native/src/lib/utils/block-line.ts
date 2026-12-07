// The blocks about the top as boxes on a line: the next template and the
// blocks the pool would fill after it on the left, the confirmed blocks on
// the right. Each is a small block of the 3D block view, a box per rate band
// in place of one per tx. Sizes are virtual bytes, fees satoshis, rates sat/vB.

import { BLOCK_VIRTUAL_SIZE, type TemplateElement } from './pool-templates';
import { squarify, type Rect } from './pool-template';

/** The txs of a block within a range of rates, in a cluster or not. */
export interface RateBand {
  // The fee rate of the band, its fee over its size.
  rate: number;
  size: number;
  fee: number;
  related: boolean;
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

interface Part {
  size: number;
  fee: number;
  related: boolean;
}

// Rate bands of txs, in descending rate, those of txs in a cluster after
// the others of the same rates.
function toBands(parts: Iterable<Part>) {
  const slots = (EDGES.length + 1) * 2;
  const sizes = new Array<number>(slots).fill(0);
  const fees = new Array<number>(slots).fill(0);
  for (const { size, fee, related } of parts) {
    if (size <= 0) continue;
    const slot = bandOf(fee / size) * 2 + Number(!related);
    sizes[slot] += size;
    fees[slot] += fee;
  }

  const bands: RateBand[] = [];
  for (let slot = slots - 1; slot >= 0; slot -= 1)
    if (sizes[slot] > 0)
      bands.push({ rate: fees[slot] / sizes[slot], size: sizes[slot], fee: fees[slot], related: slot % 2 === 0 });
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

function toBlock(parts: readonly Part[], count?: number): LineBlock {
  const size = parts.reduce((sum, part) => sum + part.size, 0);
  const fee = parts.reduce((sum, part) => sum + part.fee, 0);
  return { bands: toBands(parts), size, fee, count, ...toRates(parts, size) };
}

/**
 * A block or template as a line block, its coinbase (the first tx) counted
 * but left out of its bands and rates. A tx is related if its cluster has
 * another tx of the block.
 */
export function blockOf(elements: readonly TemplateElement[]): LineBlock {
  const members = new Map<number, number>();
  for (const { cluster } of elements) members.set(cluster, (members.get(cluster) ?? 0) + 1);
  const parts = elements.slice(1).map((element) => ({
    size: element.virtual,
    fee: element.fee,
    related: (members.get(element.cluster) ?? 0) > 1,
  }));
  return toBlock(parts, elements.length);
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
