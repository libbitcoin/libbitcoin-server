import type { MiningRig } from '@/lib/admin-contract';

// The number of rigs drawn in their own color, the rest summed as other.
export const FLEET_COLORS = 8;

// The series key of the rigs without a color.
export const OTHER = 'other';

// The series key of the fleet total.
export const FLEET = 'fleet';

// The color slot (0 to FLEET_COLORS - 1) of each colored rig, by id.
export type FleetSlots = Readonly<Record<string, number>>;

// Rigs by hash rate, highest first (id breaks ties).
function ranked(rigs: readonly MiningRig[]): MiningRig[] {
  return [...rigs].sort((a, b) => b.hashrate - a.hashrate || a.id.localeCompare(b.id));
}

// The color slots for the rigs. A rig keeps its slot while connected.
// A pinned rig without one takes a free slot, else the slot of the
// unpinned colored rig of lowest hash rate. Free slots then go to the
// uncolored rigs of highest hash rate. Returns the previous object when
// nothing changed.
export function assignSlots(
  previous: FleetSlots,
  rigs: readonly MiningRig[],
  pinned: ReadonlySet<string>
): FleetSlots {
  const present = new Set(rigs.map((rig) => rig.id));
  const slots: Record<string, number> = {};
  for (const [id, slot] of Object.entries(previous)) if (present.has(id)) slots[id] = slot;

  const order = ranked(rigs);
  function lowestUnpinned() {
    for (let i = order.length - 1; i >= 0; i -= 1) {
      const rig = order[i];
      if (rig.id in slots && !pinned.has(rig.id)) return rig;
    }
  }

  const used = new Set(Object.values(slots));
  const free = Array.from({ length: FLEET_COLORS }, (_, i) => i)
    .filter((slot) => !used.has(slot))
    .reverse();

  for (const rig of order) {
    if (!pinned.has(rig.id) || rig.id in slots) continue;
    let slot = free.pop();
    if (slot === undefined) {
      const evict = lowestUnpinned();
      if (!evict) break;
      slot = slots[evict.id];
      delete slots[evict.id];
    }
    slots[rig.id] = slot;
  }

  for (const rig of order) {
    if (rig.id in slots) continue;
    const slot = free.pop();
    if (slot === undefined) break;
    slots[rig.id] = slot;
  }

  const before = Object.entries(previous);
  const after = Object.entries(slots);
  const same = before.length === after.length && after.every(([id, slot]) => previous[id] === slot);
  return same ? previous : slots;
}

// Whether a rig can be pinned: it has a color, or a colored rig is
// not pinned (so its color can be taken).
export function canPin(id: string, slots: FleetSlots, pinned: ReadonlySet<string>): boolean {
  if (pinned.has(id) || id in slots) return true;
  const colored = Object.keys(slots);
  return colored.length < FLEET_COLORS || colored.some((entry) => !pinned.has(entry));
}

// The keys (FLEET, OTHER, rig ids) without the ids of rigs no longer
// connected. Returns the keys object when nothing is removed.
export function retain(
  keys: ReadonlySet<string>,
  rigs: readonly MiningRig[]
): ReadonlySet<string> {
  const present = new Set(rigs.map((rig) => rig.id));
  const kept = [...keys].filter((key) => key === FLEET || key === OTHER || present.has(key));
  return kept.length === keys.size ? keys : new Set(kept);
}

export interface FleetBand {
  // A rig id, or OTHER.
  key: string;
  // The color slot, or undefined for other.
  slot?: number;
  // Hash rate at each time.
  rates: number[];
  // Current hash rate.
  current: number;
}

export interface FleetSeries {
  // Sample times (milliseconds), ascending.
  times: number[];
  // Other (when shown and any) then the shown colored rigs by slot.
  bands: FleetBand[];
  // Sum of the bands at each time.
  total: number[];
  // Sum of the current hash rates of the bands.
  current: number;
  // Number of rigs without a color.
  others: number;
}

// The hash rate of the shown rigs on the union of their sample times
// (the minutes of their history), a rig without a sample at a time
// counting zero.
export function fleetSeries(
  rigs: readonly MiningRig[],
  slots: FleetSlots,
  hidden: ReadonlySet<string>
): FleetSeries {
  const stamps = new Set<number>();
  for (const rig of rigs) for (const [time] of rig.history) stamps.add(time);
  const times = [...stamps].sort((a, b) => a - b);
  const index = new Map(times.map((time, position) => [time, position]));
  const ratesOf = (rig: MiningRig): number[] => {
    const rates = new Array<number>(times.length).fill(0);
    for (const [time, rate] of rig.history) rates[index.get(time) ?? 0] += rate;
    return rates;
  };

  const colored: FleetBand[] = [];
  const other: FleetBand = { key: OTHER, rates: new Array<number>(times.length).fill(0), current: 0 };
  let others = 0;
  for (const rig of rigs) {
    const slot = slots[rig.id];
    if (slot === undefined) others += 1;
    if (hidden.has(rig.id)) continue;
    if (slot === undefined) {
      if (hidden.has(OTHER)) continue;
      ratesOf(rig).forEach((rate, position) => {
        other.rates[position] += rate;
      });
      other.current += rig.hashrate;
    } else {
      colored.push({ key: rig.id, slot, rates: ratesOf(rig), current: rig.hashrate });
    }
  }

  colored.sort((a, b) => (a.slot ?? 0) - (b.slot ?? 0));
  const bands: FleetBand[] = [];
  if (others > 0 && !hidden.has(OTHER)) bands.push(other);
  bands.push(...colored);

  const total = times.map((_, position) => bands.reduce((sum, band) => sum + band.rates[position], 0));
  const current = bands.reduce((sum, band) => sum + band.current, 0);
  return { times, bands, total, current, others };
}

// A share of the rig of the id.
export interface RigShare {
  rig: string;
  share: MiningRig['shares'][number];
}

// The most recent shares of the rigs, newest first, as many as a rig keeps.
export function fleetShares(rigs: readonly MiningRig[]): RigShare[] {
  const limit = Math.max(0, ...rigs.map((rig) => rig.shares.length));
  return rigs
    .flatMap((rig) => rig.shares.map((share) => ({ rig: rig.id, share })))
    .sort((a, b) => b.share.time - a.share.time)
    .slice(0, limit);
}
