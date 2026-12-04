import { expect, test } from 'vitest';
import {
  STRAND_CLIMB,
  STRAND_HEIGHT,
  STRAND_RADIUS,
  ageHeight,
  ageLevel,
  clusterLevel,
  poolRateRadius,
  rateLevel,
  rateRadius,
  strandChange,
  strandLayout,
  type StrandTransaction,
} from '@/lib/utils/pool-strand';

const now = 10_000;
const txs: StrandTransaction[] = [
  { virtual: 100, fee: 10, cluster: 0, time: now - 3_600 },
  { virtual: 200, fee: 2_000, cluster: 1, time: now },
  { virtual: 100, fee: 10, cluster: 0, time: now - 1_800 },
  { virtual: 100, fee: 10, cluster: 0, time: now - 900 },
];

test('pool_strand__rate_level__floor_and_ceiling__clamped', () => {
  expect(rateLevel(0)).toBe(0);
  expect(rateLevel(0.1)).toBe(0);
  expect(rateLevel(300)).toBeCloseTo(1, 9);
  expect(rateLevel(10_000)).toBe(1);
});

test('pool_strand__rate_radius__floor_at_rim_ceiling_at_axis', () => {
  expect(rateRadius(0.1, 0)).toBe(STRAND_RADIUS);
  expect(rateRadius(300, 1)).toBeCloseTo(0, 9);
});

test('pool_strand__rate_radius__equal_rates__spread_by_rank', () => {
  expect(rateRadius(0.1, 0.8)).toBeLessThan(rateRadius(0.1, 0.2));
});

test('pool_strand__pool_rate_radius__rates__ranked_in_pool', () => {
  const layout = strandLayout(txs, now);
  expect(poolRateRadius(layout, 300)).toBeCloseTo(0, 9);
  expect(poolRateRadius(layout, 0.1)).toBe(STRAND_RADIUS);
  expect(poolRateRadius(layout, 5)).toBeCloseTo(rateRadius(5, 0.75), 9);
});

test('pool_strand__age_level__newest_zero_oldest_one', () => {
  expect(ageLevel(0, 3_600)).toBe(0);
  expect(ageLevel(3_600, 3_600)).toBeCloseTo(1, 9);
  expect(ageLevel(7_200, 3_600)).toBe(1);
  expect(ageLevel(100, 0)).toBe(0);
});

test('pool_strand__age_height__newest_top_oldest_bottom', () => {
  expect(ageHeight(0, 3_600)).toBe(STRAND_HEIGHT);
  expect(ageHeight(3_600, 3_600)).toBeCloseTo(0, 9);
  expect(ageHeight(600, 3_600)).toBeLessThan(ageHeight(60, 3_600));
  expect(ageHeight(100, 0)).toBe(STRAND_HEIGHT);
});

test('pool_strand__strand_layout__clusters__members_in_pool_order', () => {
  const layout = strandLayout(txs, now);
  expect(layout.clusters.get(0)?.transactions).toEqual([0, 2, 3]);
  expect(layout.clusters.get(1)?.transactions).toEqual([1]);
  expect(layout.clusters.get(0)?.age).toBe(3_600);
  expect(layout.oldest).toBe(3_600);
  expect([...layout.age]).toEqual([3_600, 0, 1_800, 900]);
  expect([...layout.own]).toEqual([0.1, 10, 0.1, 0.1].map(Math.fround));
});

test('pool_strand__strand_layout__height__own_age', () => {
  const layout = strandLayout(txs, now);
  expect(layout.y[0]).toBeCloseTo(0, 5);
  expect(layout.y[1]).toBeCloseTo(STRAND_HEIGHT, 5);
  expect(layout.y[2]).toBeGreaterThan(layout.y[0]);
  expect(layout.y[3]).toBeGreaterThan(layout.y[2]);
});

test('pool_strand__strand_layout__distance__cluster_rate', () => {
  const layout = strandLayout(txs, now);
  expect(Math.hypot(layout.x[0], layout.z[0])).toBeCloseTo(rateRadius(0.1, 0.375), 4);
  expect(Math.hypot(layout.x[1], layout.z[1])).toBeCloseTo(rateRadius(10, 0.875), 4);
});

test('pool_strand__strand_layout__empty__empty', () => {
  const layout = strandLayout([], now);
  expect(layout.x).toHaveLength(0);
  expect(layout.restX).toHaveLength(0);
  expect(layout.oldest).toBe(0);
});

test('pool_strand__strand_change__stayed_entered_left__by_hash', () => {
  const change = strandChange(['a', 'b', 'c', 'd'], ['c', 'e', 'a']);
  expect([...change.previous]).toEqual([2, -1, 0]);
  expect(change.left).toEqual([1, 3]);
});

test('pool_strand__strand_change__empty_previous__all_entered', () => {
  const change = strandChange([], ['a', 'b']);
  expect([...change.previous]).toEqual([-1, -1]);
  expect(change.left).toEqual([]);
});

test('pool_strand__strand_layout__chain_pooled_at_once__climbs', () => {
  const chain: StrandTransaction[] = [
    { virtual: 125, fee: 15, cluster: 0, time: now - 3_600 },
    { virtual: 125, fee: 15, cluster: 0, time: now - 3_600 },
    { virtual: 125, fee: 15, cluster: 0, time: now - 3_600 },
  ];
  const layout = strandLayout(chain, now);
  expect(layout.y[1] - layout.y[0]).toBeCloseTo(STRAND_CLIMB, 5);
  expect(layout.y[2] - layout.y[1]).toBeCloseTo(STRAND_CLIMB, 5);
});

test('pool_strand__cluster_level__lone_zero_limit_one', () => {
  expect(clusterLevel(1)).toBe(0);
  expect(clusterLevel(8)).toBeCloseTo(0.5, 9);
  expect(clusterLevel(64)).toBeCloseTo(1, 9);
  expect(clusterLevel(100)).toBe(1);
});

test('pool_strand__layout__clock_behind_newest_tx__ages_from_newest', () => {
  const layout = strandLayout(txs, now - 600);
  expect(layout.age[1]).toBe(0);
  expect(layout.age[3]).toBe(900);
  expect(layout.oldest).toBe(3_600);
});

test('pool_strand__layout__clusters_relabelled__strands_keep_their_place', () => {
  const hashes = ['1a'.repeat(32), '2b'.repeat(32), '3c'.repeat(32), '4d'.repeat(32)];
  const relabelled = txs.map((tx) => ({ ...tx, cluster: tx.cluster + 5 }));
  const [before, after] = [strandLayout(txs, now, hashes), strandLayout(relabelled, now, hashes)];
  expect(Array.from(after.x)).toEqual(Array.from(before.x));
  expect(Array.from(after.z)).toEqual(Array.from(before.z));
});

test('pool_strand__layout__without_hashes__strands_turn_with_their_label', () => {
  const relabelled = txs.map((tx) => ({ ...tx, cluster: tx.cluster + 5 }));
  expect(strandLayout(relabelled, now).x[0]).not.toBeCloseTo(strandLayout(txs, now).x[0], 3);
});

test('pool_strand__layout__closed_cluster__txs_rest_at_its_oldest', () => {
  const layout = strandLayout(txs, now);
  expect(layout.restY[0]).toBeCloseTo(ageHeight(3_600, 3_600), 5);
  expect(layout.restY[3]).toBe(layout.restY[0]);
  expect(layout.restX[2]).toBe(layout.restX[0]);
  expect(layout.restZ[3]).toBe(layout.restZ[0]);
});

test('pool_strand__layout__cluster__radius_of_a_bead_of_its_size_and_highest_own_rate', () => {
  const layout = strandLayout(txs, now);
  expect(layout.clusters.get(1)?.radius).toBeCloseTo(layout.radius[1], 6);
  expect(layout.clusters.get(0)?.radius).toBeGreaterThan(layout.radius[0]);
  expect(layout.clusters.get(1)?.own).toBe(10);
});
