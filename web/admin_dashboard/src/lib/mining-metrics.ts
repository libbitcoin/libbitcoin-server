import type { AdminMiningFrame, MiningChannel } from './admin-contract';
import { MINING_SIGNALS, miningSignalKey } from './signal-catalog';

// The server sends a snapshot at least every five seconds while subscribed.
export const MINING_STALE_AFTER_MS = 15_000;

export interface MiningChannelOption {
  id: string;
  label: string;
  active: boolean;
}

type Counters = Pick<MiningChannel, 'connected' | 'accepted' | 'rejected'>;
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
  channel: string | undefined,
  hashrate: number | null,
  rate: Rates | null
) {
  const total = rate ? rate.accepted + rate.rejected : 0;
  const values = {
    hashrate,
    accepted: rate?.accepted ?? null,
    rejected: rate?.rejected ?? null,
    'rejection-percent': rate && total > 0 ? (100 * rate.rejected) / total : null,
  };
  for (const signal of MINING_SIGNALS)
    points.set(miningSignalKey(signal.id, channel), values[signal.field]);
}

// Derive rates from the server's counters. Never subtract fleet totals across
// channel arrivals/departures, or bridge missing snapshots and counter resets.
export class MiningMetricsTracker {
  #previous = new Map<string, Counters>();
  #known = new Map<string, MiningChannelOption & { lastSeenAt: number }>();
  #options: readonly MiningChannelOption[] | null = null;
  #receivedAt: number | null = null;

  get channels(): readonly MiningChannelOption[] {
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
      frame.channels.length === this.#previous.size;
    const fleet: Rates = { accepted: 0, rejected: 0 };
    let hashrate = 0;
    for (const channel of frame.channels) {
      const rate = rates(channel, this.#previous.get(channel.id), elapsed);
      pointsFor(points, channel.id, channel.hashrate, rate);
      if (rate) {
        fleet.accepted += rate.accepted;
        fleet.rejected += rate.rejected;
      } else complete = false;
      hashrate += channel.hashrate;
      current.set(channel.id, {
        connected: channel.connected,
        accepted: channel.accepted,
        rejected: channel.rejected,
      });
      const name = channel.workers.join(', ') || channel.id;
      const label = `${name} · ${channel.service} · ${channel.id}`;
      const known = this.#known.get(channel.id);
      if (known?.label !== label || !known.active) this.#options = null;
      this.#known.set(channel.id, { id: channel.id, label, lastSeenAt: time, active: true });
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
