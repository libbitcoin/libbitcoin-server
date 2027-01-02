import { expect, test } from 'vitest';
import { lowestRate, recommendFees } from '@/lib/utils/recommended-fees';

test('recommended_fees__recommend_fees__no_blocks__ceilinged_minimum', () => {
  expect(recommendFees([], 0.1, 1000)).toEqual({ fastest: 1, half_hour: 1, hour: 1, economy: 1, minimum: 1 });
});

test('recommended_fees__recommend_fees__no_blocks_unit_increment__minimum', () => {
  const fees = recommendFees([], 0.1);
  expect(fees.fastest).toBe(0.1);
  expect(fees.minimum).toBe(0.1);
});

test('recommended_fees__recommend_fees__half_block__minimum', () => {
  expect(recommendFees([[[50, 500_000]]], 0.1).fastest).toBe(0.1);
});

test('recommended_fees__recommend_fees__median_below_minimum__minimum', () => {
  expect(recommendFees([[[0.05, 1_000_000]]], 0.1).fastest).toBe(0.1);
});

test('recommended_fees__recommend_fees__full_blocks__means_of_medians', () => {
  const blocks = [[[10, 1_000_000]], [[5, 1_000_000]], [[2, 1_000_000]], [[1, 1_000_000]]] as const;
  expect(recommendFees(blocks, 0.1, 1000)).toEqual({ fastest: 10, half_hour: 8, hour: 5, economy: 2, minimum: 1 });
});

test('recommended_fees__recommend_fees__partial_last_block__discounted', () => {
  expect(recommendFees([[[4, 750_000]]], 0.1, 1000)).toEqual({ fastest: 2, half_hour: 1, hour: 1, economy: 1, minimum: 1 });
});

test('recommended_fees__recommend_fees__weighted_median__heaviest_rate', () => {
  const blocks = [[[9, 250_000], [1, 750_000]]] as const;
  expect(recommendFees(blocks, 0.1).fastest).toBe(1);
});

test('recommended_fees__recommend_fees__rising_rates__not_rising_by_priority', () => {
  const blocks = [[[2, 1_000_000]], [[6, 1_000_000]]] as const;
  expect(recommendFees(blocks, 0.1, 1000)).toEqual({ fastest: 4, half_hour: 4, hour: 1, economy: 1, minimum: 1 });
});

test('recommended_fees__lowest_rate__no_blocks__undefined', () => {
  expect(lowestRate([])).toBeUndefined();
});

test('recommended_fees__lowest_rate__blocks__lowest_of_all', () => {
  expect(lowestRate([[[3, 100], [1, 10]], [[0.2, 50], [0.5, 10]]])).toBe(0.2);
});

test('recommended_fees__lowest_rate__zero_rate__excluded', () => {
  expect(lowestRate([[[1, 100], [0, 153]]])).toBe(1);
});

test('recommended_fees__lowest_rate__zero_rates_only__undefined', () => {
  expect(lowestRate([[[0, 153]]])).toBeUndefined();
});
