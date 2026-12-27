/** Recommended rates in sat/vB, from the projected blocks of the pool. */
export interface RecommendedFees {
  fastest: number;
  half_hour: number;
  hour: number;
  economy: number;
  minimum: number;
}

/** The rate (sat/vB) and virtual size bins of a projected block. */
export type ProjectedBlock = ReadonlyArray<readonly [number, number]>;

// Virtual sizes of a block, of half a block and of a block taken as partial.
const BLOCK = 1_000_000;
const HALF = BLOCK / 2;
const PARTIAL = BLOCK - BLOCK / 20;

// Rates are computed in whole sat per virtual kilobyte.
const PER_VBYTE = 1000;

function toSize(block: ProjectedBlock) {
  return block.reduce((size, bin) => size + bin[1], 0);
}

// The rate at which the bins of the block reach half of its size.
function toMedianRate(block: ProjectedBlock) {
  const bins = [...block].sort((left, right) => left[0] - right[0]);
  const half = toSize(block) / 2;
  let size = 0;
  for (const [rate, bytes] of bins) {
    size += bytes;
    if (size >= half) return Math.round(rate * PER_VBYTE);
  }
  return 0;
}

// A block of up to half size takes the minimum, and a last block of up to 95%
// size is discounted by its fill above half. The rate is otherwise the mean of
// the median and the rate of the previous block, if any.
function toBlockRate(block: ProjectedBlock, last: boolean, previous: number, minimum: number, increment: number) {
  const size = toSize(block);
  const median = toMedianRate(block);
  if (size <= HALF || median < minimum) return minimum;

  const mean = (previous === 0 ? 2 * median : median + previous) / 2;
  const steps = last && size <= PARTIAL ? Math.round((mean * ((size - HALF) / HALF)) / increment) : Math.ceil(mean / increment);
  return Math.max(steps * increment, minimum);
}

/**
 * Rates for the first three projected blocks from their median rates, in
 * multiples of the increment (sat/kvB), not below the minimum (sat/vB) and not
 * rising as priority falls.
 */
export function recommendFees(blocks: ReadonlyArray<ProjectedBlock>, minimum: number, increment = 1): RecommendedFees {
  const steps = Math.ceil(Math.round(minimum * PER_VBYTE) / increment);
  const least = Math.max(steps * increment, increment);
  const rate = (index: number, previous: number) =>
    index >= blocks.length ? least : toBlockRate(blocks[index], index + 1 === blocks.length, previous, least, increment);

  const first = rate(0, 0);
  const second = rate(1, first);
  const third = rate(2, second);
  const economy = Math.max(least, Math.min(2 * least, third));
  const hour = Math.max(third, economy);
  const halfHour = Math.max(second, hour);
  return {
    fastest: Math.max(first, halfHour) / PER_VBYTE,
    half_hour: halfHour / PER_VBYTE,
    hour: hour / PER_VBYTE,
    economy: economy / PER_VBYTE,
    minimum: least / PER_VBYTE,
  };
}

/** The lowest rate (sat/vB) paid in the projected blocks, undefined if none. */
export function lowestRate(blocks: ReadonlyArray<ProjectedBlock>) {
  const rates = blocks.flatMap((block) => block.map((bin) => bin[0])).filter((rate) => rate > 0);
  return rates.length === 0 ? undefined : Math.min(...rates);
}
