import type { AdminMiningFrame, MiningRig } from './admin-contract';
import { MINING_SIGNALS, miningSignalKey } from './signal-catalog';

// The mining state is sampled every five seconds while subscribed.
export const MINING_STALE_AFTER_MS = 15_000;

export interface MiningRigOption {
  id: string;
  label: string;
  active: boolean;
}

type Counters = Pick<MiningRig, 'connected' | 'accepted' | 'rejected'>;
type Rates = { accepted: number; rejected: number };
export type MiningPoints = Map<string, number | null>;

function rates(current: Counters, previous: Counters | undefined, elapsed: number): Rates | null {
  if (
    !previous ||
    elapsed <= 0 ||
    elapsed >= MINING_STALE_AFTER_MS ||
    current.connected !== previous.connected ||
    current.accepted < previous.accepted ||
    current.rejected < previous.rejected
  )
    return null;
  return {
    accepted: ((current.accepted - previous.accepted) * 60_000) / elapsed,
    rejected: ((current.rejected - previous.rejected) * 60_000) / elapsed,
  };
}

function pointsFor(
  points: MiningPoints,
  rig: string | undefined,
  hashrate: number | null,
  rate: Rates | null
) {
  const values = {
    hashrate,
    accepted: rate?.accepted ?? null,
    rejected: rate?.rejected ?? null,
  };
  for (const signal of MINING_SIGNALS)
    points.set(miningSignalKey(signal.id, rig), values[signal.field]);
}

// Derive rates from the server's counters. Never subtract fleet totals across
// rig arrivals/departures, or bridge missing snapshots and counter resets.
export class MiningMetricsTracker {
  #previous = new Map<string, Counters>();
  #known = new Map<string, MiningRigOption & { lastSeenAt: number }>();
  #options: readonly MiningRigOption[] | null = null;
  #receivedAt: number | null = null;

  get rigs(): readonly MiningRigOption[] {
    this.#options ??= [...this.#known.values()].map(({ id, label, active }) => ({
      id,
      label,
      active,
    }));
    return this.#options;
  }

  record(frame: AdminMiningFrame, time: number): MiningPoints {
    const points: MiningPoints = new Map();
    if (!Number.isFinite(time) || (this.#receivedAt !== null && time <= this.#receivedAt))
      return points;
    const elapsed = this.#receivedAt === null ? 0 : time - this.#receivedAt;
    const current = new Map<string, Counters>();
    let complete =
      this.#receivedAt !== null &&
      elapsed < MINING_STALE_AFTER_MS &&
      frame.rigs.length === this.#previous.size;
    const fleet: Rates = { accepted: 0, rejected: 0 };
    let hashrate = 0;
    for (const rig of frame.rigs) {
      const rate = rates(rig, this.#previous.get(rig.id), elapsed);
      pointsFor(points, rig.id, rig.hashrate, rate);
      if (rate) {
        fleet.accepted += rate.accepted;
        fleet.rejected += rate.rejected;
      } else complete = false;
      hashrate += rig.hashrate;
      current.set(rig.id, {
        connected: rig.connected,
        accepted: rig.accepted,
        rejected: rig.rejected,
      });
      const name = rig.workers.join(', ') || rig.id;
      const label = `${name} · ${rig.service} · ${rig.id}`;
      const known = this.#known.get(rig.id);
      if (known?.label !== label || !known.active) this.#options = null;
      this.#known.set(rig.id, { id: rig.id, label, lastSeenAt: time, active: true });
    }
    for (const [id, option] of this.#known) {
      if (current.has(id) || !option.active) continue;
      pointsFor(points, id, null, null);
      this.#known.set(id, { ...option, lastSeenAt: time, active: false });
      this.#options = null;
    }
    pointsFor(points, undefined, hashrate, complete ? fleet : null);
    this.#receivedAt = time;
    this.#previous = current;
    return points;
  }

  disconnect(time: number): MiningPoints {
    const points: MiningPoints = new Map();
    if (this.#receivedAt === null) return points;
    pointsFor(points, undefined, null, null);
    for (const [id, option] of this.#known) {
      if (!option.active) continue;
      pointsFor(points, id, null, null);
      this.#known.set(id, { ...option, lastSeenAt: time, active: false });
      this.#options = null;
    }
    this.#previous.clear();
    this.#receivedAt = null;
    return points;
  }

  prune(cutoff: number): string[] {
    const removed: string[] = [];
    for (const [id, option] of this.#known) {
      if (option.lastSeenAt >= cutoff) continue;
      removed.push(id);
      this.#known.delete(id);
      this.#options = null;
      this.#previous.delete(id);
    }
    return removed;
  }
}
