import type { TemplateTransaction } from '@/lib/api/client';
import { RATE_CEILING } from './pool-template';

// The pool in 3D: each cluster is a dodecahedron, a lone tx a bead, at the
// height of the time its oldest tx has been in the pool, the
// newest at the top, so the pool sinks as it ages. Opened, a cluster is a
// strand of beads, one bead per tx in pool order, each at the height of its
// own time in the pool and at least a step above the one before, so a chain
// pooled at once climbs as a spiral. The cluster's distance from the axis
// falls as its fee rate rises: half by the log of the rate, half by the
// rate's rank among the pool's txs, so the many txs of near equal rate
// spread out. Units are scene units, y up.

export const STRAND_RADIUS = 16;
export const STRAND_HEIGHT = 22;
export const FLOOR_RATE = 0.1;
export const STRAND_CLIMB = 0.05;

// Ages are on a log scale from this many seconds.
const AGE_UNIT = 60;
// The most txs a cluster may have.
export const CLUSTER_LIMIT = 64;
// The share of the distance that follows the log of the rate, the rest
// follows its rank.
const LOG_SHARE = 0.5;
const GOLDEN = Math.PI * (3 - Math.sqrt(5));
const TWIST = 0.7;
const COIL = 0.2;
const BEAD = 0.05;

export type StrandTransaction = Pick<TemplateTransaction, 'virtual' | 'fee' | 'cluster' | 'time'>;

export interface StrandCluster {
  transactions: number[];
  size: number;
  fee: number;
  // Seconds since its first tx was pooled.
  age: number;
  // The highest fee rate of a tx of its own, in sat/vB.
  own: number;
  // That of a bead of its size.
  radius: number;
}

export interface StrandLayout {
  // The place of each tx in its cluster's strand.
  x: Float32Array;
  y: Float32Array;
  z: Float32Array;
  // The place of each tx's cluster, where the tx rests while it is closed.
  restX: Float32Array;
  restY: Float32Array;
  restZ: Float32Array;
  radius: Float32Array;
  // Seconds each tx has been pooled.
  age: Float32Array;
  // Fee rate of each tx alone, in sat/vB.
  own: Float32Array;
  clusters: Map<number, StrandCluster>;
  // Seconds the oldest tx has been pooled.
  oldest: number;
  // Cluster rates ascending, and the txs of the clusters below each.
  rates: Float64Array;
  below: Float64Array;
}

// Share of a fee rate, 0 at the floor rate and below, 1 at the ceiling.
export function rateLevel(rate: number): number {
  const level = Math.log(Math.max(rate, FLOOR_RATE) / FLOOR_RATE) / Math.log(RATE_CEILING / FLOOR_RATE);
  return Math.min(1, level);
}

// Distance from the axis of a fee rate, given the share of the pool's txs
// paying less, the floor rate at the rim.
export function rateRadius(rate: number, rank: number): number {
  return STRAND_RADIUS * (1 - LOG_SHARE * rateLevel(rate) - (1 - LOG_SHARE) * rank);
}

// Distance from the axis of a fee rate in the layout's pool.
export function poolRateRadius(layout: StrandLayout, rate: number): number {
  const { rates, below } = layout;
  let [low, high] = [0, rates.length];
  while (low < high) {
    const middle = (low + high) >>> 1;
    if (rates[middle] < rate) low = middle + 1;
    else high = middle;
  }
  const total = layout.x.length;
  return rateRadius(rate, total > 0 ? (low < rates.length ? below[low] : total) / total : 0);
}

// Share of the cluster limit on a log scale, 0 for a lone tx.
export function clusterLevel(count: number): number {
  return Math.min(1, Math.log(Math.max(1, count)) / Math.log(CLUSTER_LIMIT));
}

// Share of the oldest age on a log scale, 0 for the newest, 1 the oldest.
export function ageLevel(age: number, oldest: number): number {
  if (oldest <= 0) return 0;
  return Math.min(1, Math.log1p(Math.max(0, age) / AGE_UNIT) / Math.log1p(oldest / AGE_UNIT));
}

// Height of a tx pooled for age seconds, the newest at the top.
export function ageHeight(age: number, oldest: number): number {
  return STRAND_HEIGHT * (1 - ageLevel(age, oldest));
}

// Radius of the bead of a virtual size, its volume following the size.
const beadRadius = (size: number) => BEAD * Math.cbrt(Math.max(size, 1) / 125);

export function clusterRate(cluster: StrandCluster): number {
  return cluster.size > 0 ? cluster.fee / cluster.size : 0;
}

// A cluster's label is its order in the pool, which shifts as others leave,
// so with the hashes of the txs its strand turns about the axis by the hash
// of its first tx and stays in place.
const hashTurn = (hash: string) => (Number.parseInt(hash.slice(0, 8), 16) / 2 ** 32) * 2 * Math.PI;

export function strandLayout(
  txs: readonly StrandTransaction[],
  now: number,
  hashes?: readonly string[]
): StrandLayout {
  // The present is no earlier than the newest tx, whatever the local clock.
  const present = txs.reduce((latest, tx) => Math.max(latest, tx.time ?? latest), now);
  const clusters = new Map<number, StrandCluster>();
  const ages = new Float64Array(txs.length);
  let oldest = 0;
  txs.forEach((tx, index) => {
    let cluster = clusters.get(tx.cluster);
    if (!cluster) {
      cluster = { transactions: [], size: 0, fee: 0, age: 0, own: 0, radius: 0 };
      clusters.set(tx.cluster, cluster);
    }
    cluster.transactions.push(index);
    cluster.size += tx.virtual;
    cluster.fee += tx.fee;
    ages[index] = present - (tx.time ?? present);
    cluster.age = Math.max(cluster.age, ages[index]);
    oldest = Math.max(oldest, ages[index]);
  });

  const count = txs.length;
  const layout: StrandLayout = {
    x: new Float32Array(count),
    y: new Float32Array(count),
    z: new Float32Array(count),
    restX: new Float32Array(count),
    restY: new Float32Array(count),
    restZ: new Float32Array(count),
    radius: new Float32Array(count),
    age: new Float32Array(count),
    own: new Float32Array(count),
    clusters,
    oldest,
    rates: new Float64Array(clusters.size),
    below: new Float64Array(clusters.size),
  };

  // Clusters by rate, equal rates by id, each ranked at its middle tx.
  const ranked = [...clusters].sort(
    ([left, a], [right, b]) => clusterRate(a) - clusterRate(b) || left - right
  );
  const ranks = new Map<number, number>();
  let counted = 0;
  ranked.forEach(([id, cluster], position) => {
    layout.rates[position] = clusterRate(cluster);
    layout.below[position] = counted;
    ranks.set(id, count > 0 ? (counted + cluster.transactions.length / 2) / count : 0);
    counted += cluster.transactions.length;
  });

  for (const [id, cluster] of clusters) {
    const angle = hashes ? hashTurn(hashes[cluster.transactions[0]]) : id * GOLDEN;
    const rate = clusterRate(cluster);
    const distance = rateRadius(rate, ranks.get(id) ?? 0);
    const [ax, az] = [distance * Math.cos(angle), distance * Math.sin(angle)];
    const rest = ageHeight(cluster.age, oldest);
    cluster.radius = beadRadius(cluster.size);
    let floor = -Infinity;
    cluster.transactions.forEach((index, position) => {
      const turn = angle + position * TWIST;
      const coil = position > 0 ? COIL : 0;
      layout.x[index] = ax + coil * Math.cos(turn);
      layout.y[index] = Math.max(ageHeight(ages[index], oldest), floor);
      floor = layout.y[index] + STRAND_CLIMB;
      layout.z[index] = az + coil * Math.sin(turn);
      layout.restX[index] = ax;
      layout.restY[index] = rest;
      layout.restZ[index] = az;
      layout.radius[index] = beadRadius(txs[index].virtual);
      layout.age[index] = ages[index];
      layout.own[index] = txs[index].virtual > 0 ? txs[index].fee / txs[index].virtual : 0;
      cluster.own = Math.max(cluster.own, layout.own[index]);
    });
  }

  return layout;
}

export interface StrandChange {
  // Index in the previous pool of each tx, or -1 where it entered.
  previous: Int32Array;
  // Indexes in the previous pool of the txs that left it.
  left: number[];
}

// The txs that stayed, entered and left between two pools, by hash.
export function strandChange(previous: readonly string[], next: readonly string[]): StrandChange {
  const indexes = new Map(previous.map((hash, index) => [hash, index]));
  const change: StrandChange = { previous: new Int32Array(next.length), left: [] };
  next.forEach((hash, index) => {
    change.previous[index] = indexes.get(hash) ?? -1;
    indexes.delete(hash);
  });
  change.left = [...indexes.values()].sort((left, right) => left - right);
  return change;
}
