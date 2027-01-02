import { formatNumber } from '@/lib/utils/format';

/** The confirmed chain as read for a retarget estimate, times in seconds. */
export interface RetargetState {
  /** Height of the confirmed top. */
  height: number;
  /** Timestamps of the first block of the period, of the first block of the
   * sliding window (zero if below it), and of the top. */
  start: number;
  window: number;
  top: number;
  /** Difficulty change at the first block of the period, percent. */
  previous: number;
}

/** Estimate of the next retarget at the confirmed top, times in seconds. */
export interface Retarget {
  height: number;
  interval: number;
  next: number;
  remaining: number;
  /** Percent of the period mined. */
  progress: number;
  /** Estimated and previous difficulty change, percent. */
  change: number;
  previous: number;
  /** Timestamps of the first block of the period and of the estimated retarget. */
  start: number;
  estimate: number;
  /** Blocks expected in the period by now. */
  expected: number;
  /** Seconds per block in the period, and as adjusted early in the period. */
  average: number;
  adjusted: number;
  offset: number;
}

// Consensus of every network that retargets.
export const RETARGET_INTERVAL = 2016;
const SPACING = 600;
const FACTOR = 4;

// The sliding window is a quarter period of blocks ending at the top, so its
// first block is this many blocks below the top.
export const RETARGET_WINDOW = RETARGET_INTERVAL / 4 - 1;

/** The heights of the headers read for the state at the top height. */
export function retargetHeights(height: number) {
  const start = height - (height % RETARGET_INTERVAL);
  return {
    start,
    window: height >= RETARGET_WINDOW ? height - RETARGET_WINDOW : undefined,
    prior: start >= RETARGET_INTERVAL ? start - RETARGET_INTERVAL : undefined,
  };
}

// The target of compact bits, as a float.
function target(bits: number) {
  return (bits & 0x007fffff) * 2 ** (8 * ((bits >>> 24) - 3));
}

// A difficulty change (percent) within the retargeting factor.
function toChange(ratio: number) {
  return Math.min(Math.max((ratio - 1) * 100, (1 / FACTOR - 1) * 100), (FACTOR - 1) * 100);
}

/** The difficulty change (percent) from the prior bits to the bits. */
export function difficultyChange(bits: number, prior: number) {
  return toChange(target(prior) / target(bits));
}

/**
 * Progress and difficulty change of the retarget period at the time now, over
 * a sliding window of a quarter period early in the period. Where minimum
 * difficulty blocks are allowed (not difficult) the average is not above twice
 * the spacing.
 */
export function estimateRetarget(state: RetargetState, now: number, difficult = true): Retarget {
  const mined = state.height % RETARGET_INTERVAL;
  const remaining = RETARGET_INTERVAL - mined;
  const elapsed = Math.max(0, now - state.start);
  let average = mined === 0 ? SPACING : elapsed / mined;
  let adjusted: number;
  let change: number;
  let offset = 0;

  // Early in the period the window spans the end of the prior period, its
  // time scaled by the prior change to the difficulty of this period.
  if (state.window !== 0 && mined < RETARGET_WINDOW) {
    const prior = state.start - state.window;
    const span = elapsed + prior * (1 + state.previous / 100);
    adjusted = span / RETARGET_WINDOW;
    change = toChange(SPACING / (span / (RETARGET_WINDOW + 1)));
  } else {
    // The last block of the period closes it at its own timestamp.
    const end = mined === RETARGET_INTERVAL - 1 ? state.top : now;
    adjusted = average;
    change = toChange(SPACING / ((end - state.start) / (mined + 1)));
  }

  if (!difficult) {
    const easy = 2 * SPACING;
    const since = now - state.top;
    average = Math.min(average, easy);
    if (since + average > easy) offset = -Math.min(since, easy);
  }

  return {
    height: state.height,
    interval: RETARGET_INTERVAL,
    next: state.height + remaining,
    remaining,
    progress: (mined * 100) / RETARGET_INTERVAL,
    change,
    previous: state.previous,
    start: state.start,
    estimate: Math.floor(now + remaining * adjusted),
    expected: elapsed / SPACING,
    average,
    adjusted,
    offset,
  };
}

function percent(part: number, whole: number) {
  return whole > 0 ? Math.min(100, Math.max(0, (part / whole) * 100)) : 0;
}

// The blocks mined in the period and the blocks expected by now, as percents
// of the period.
export function retargetBar(retarget: Retarget) {
  return {
    mined: percent(retarget.interval - retarget.remaining, retarget.interval),
    expected: percent(retarget.expected, retarget.interval),
  };
}

export function formatChange(change: number) {
  return `${formatNumber(change, { maximumFractionDigits: 2, signDisplay: 'exceptZero' })} %`;
}

export function formatSpacing(seconds: number) {
  return `${formatNumber(seconds / 60, { maximumFractionDigits: 2 })} min`;
}
