import { expect, test } from 'vitest';
import type { Retarget, RetargetState } from '@/lib/utils/retarget';
import {
  difficultyChange,
  estimateRetarget,
  formatChange,
  formatSpacing,
  retargetBar,
  retargetHeights,
} from '@/lib/utils/retarget';

const STATE: RetargetState = { height: 20_260, start: 1_000_000, window: 758_200, top: 1_059_400, previous: 0 };

const RETARGET: Retarget = {
  height: 20_260,
  interval: 2016,
  next: 22_176,
  remaining: 1916,
  progress: (100 * 100) / 2016,
  change: 1.5,
  previous: -2.25,
  start: 1_000_000,
  estimate: 2_149_600,
  expected: 90,
  average: 600,
  adjusted: 600,
  offset: 0,
};

test('retarget__retarget_heights__below_window__start_only', () => {
  expect(retargetHeights(9)).toEqual({ start: 0, window: undefined, prior: undefined });
});

test('retarget__retarget_heights__first_period__window_without_prior', () => {
  expect(retargetHeights(1000)).toEqual({ start: 0, window: 497, prior: undefined });
});

test('retarget__retarget_heights__early_in_period__window_in_prior_period', () => {
  expect(retargetHeights(20_260)).toEqual({ start: 20_160, window: 19_757, prior: 18_144 });
});

test('retarget__difficulty_change__same_bits__zero', () => {
  expect(difficultyChange(0x1d00ffff, 0x1d00ffff)).toBe(0);
});

test('retarget__difficulty_change__half_target__doubled', () => {
  expect(difficultyChange(0x1c7fff80, 0x1d00ffff)).toBeCloseTo(100, 10);
});

test('retarget__difficulty_change__sixteenth_target__maximum', () => {
  expect(difficultyChange(0x1c0ffff0, 0x1d00ffff)).toBe(300);
});

test('retarget__difficulty_change__sixteenfold_target__minimum', () => {
  expect(difficultyChange(0x1d00ffff, 0x1c0ffff0)).toBe(-75);
});

test('retarget__estimate_retarget__window_on_schedule__unchanged_spacing', () => {
  const retarget = estimateRetarget(STATE, 1_060_000);
  expect(retarget.height).toBe(20_260);
  expect(retarget.interval).toBe(2016);
  expect(retarget.next).toBe(22_176);
  expect(retarget.remaining).toBe(1916);
  expect(retarget.progress).toBe((100 * 100) / 2016);
  expect(retarget.expected).toBe(100);
  expect(retarget.average).toBe(600);
  expect(retarget.adjusted).toBe(600);
  expect(retarget.change).toBe((600 / (301_800 / 504) - 1) * 100);
  expect(retarget.estimate).toBe(1_060_000 + 1916 * 600);
  expect(retarget.offset).toBe(0);
});

test('retarget__estimate_retarget__window_previous_change__scaled_prior', () => {
  const retarget = estimateRetarget({ ...STATE, top: 0, previous: 10 }, 1_060_000);
  const span = 60_000 + 241_800 * (1 + 10 / 100);
  expect(retarget.previous).toBe(10);
  expect(retarget.adjusted).toBe(span / 503);
  expect(retarget.change).toBe((600 / (span / 504) - 1) * 100);
});

test('retarget__estimate_retarget__past_window__period_average', () => {
  const retarget = estimateRetarget({ height: 21_160, start: 1_000_000, window: 1_300_000, top: 0, previous: 0 }, 1_500_000);
  expect(retarget.remaining).toBe(1016);
  expect(retarget.average).toBe(500);
  expect(retarget.adjusted).toBe(500);
  expect(retarget.change).toBe((600 / (500_000 / 1001) - 1) * 100);
});

test('retarget__estimate_retarget__last_block__top_timestamp', () => {
  const retarget = estimateRetarget({ height: 22_175, start: 1_000_000, window: 1_900_000, top: 2_209_000, previous: 0 }, 3_000_000);
  expect(retarget.remaining).toBe(1);
  expect(retarget.average).toBe(2_000_000 / 2015);
  expect(retarget.change).toBe((600 / (1_209_000 / 2016) - 1) * 100);
});

test('retarget__estimate_retarget__first_block_no_time__spacing_maximum_change', () => {
  const retarget = estimateRetarget({ height: 20_160, start: 1_000_000, window: 0, top: 1_000_000, previous: 0 }, 1_000_000);
  expect(retarget.progress).toBe(0);
  expect(retarget.remaining).toBe(2016);
  expect(retarget.expected).toBe(0);
  expect(retarget.average).toBe(600);
  expect(retarget.change).toBe(300);
});

test('retarget__estimate_retarget__slow_period__minimum_change', () => {
  const retarget = estimateRetarget({ height: 9, start: 1_000_000, window: 0, top: 1_000_000, previous: 0 }, 2_000_000_000);
  expect(retarget.change).toBe(-75);
  expect(retarget.offset).toBe(0);
});

test('retarget__estimate_retarget__not_difficult_recent_top__average_offset', () => {
  const retarget = estimateRetarget({ height: 9, start: 1_000_000, window: 0, top: 1_005_000, previous: 0 }, 1_010_000, false);
  expect(retarget.average).toBe(10_000 / 9);
  expect(retarget.offset).toBe(-1200);
});

test('retarget__estimate_retarget__not_difficult_slow_period__capped_average', () => {
  const retarget = estimateRetarget({ height: 9, start: 1_000_000, window: 0, top: 1_899_950, previous: 0 }, 1_900_000, false);
  expect(retarget.average).toBe(1200);
  expect(retarget.adjusted).toBe(900_000 / 9);
  expect(retarget.offset).toBe(-50);
});

test('retarget__retarget_bar__ahead__mined_above_expected', () => {
  expect(retargetBar(RETARGET)).toEqual({ mined: (100 / 2016) * 100, expected: (90 / 2016) * 100 });
});

test('retarget__retarget_bar__expected_beyond_period__clamped', () => {
  expect(retargetBar({ ...RETARGET, expected: 5000 }).expected).toBe(100);
});

test('retarget__retarget_bar__zero_interval__zeros', () => {
  expect(retargetBar({ ...RETARGET, interval: 0 })).toEqual({ mined: 0, expected: 0 });
});

test('retarget__format_change__positive__signed', () => {
  expect(formatChange(1.234)).toBe('+1.23 %');
});

test('retarget__format_change__negative__signed', () => {
  expect(formatChange(-75)).toBe('-75 %');
});

test('retarget__format_change__zero__unsigned', () => {
  expect(formatChange(0)).toBe('0 %');
});

test('retarget__format_spacing__seconds__minutes', () => {
  expect(formatSpacing(590)).toBe('9.83 min');
});
