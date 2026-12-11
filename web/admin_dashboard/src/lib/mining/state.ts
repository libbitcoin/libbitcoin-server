import type {
  AdminMiningEventFrame,
  AdminMiningFrame,
  MiningCredit,
  MiningIdentity,
  MiningRig,
} from '@/lib/admin-contract';

// Shares listed per rig, minutes of hash rate history per rig and blocks
// listed, as in the snapshot of the server.
const MAXIMUM_SHARES = 20;
const HISTORY_MINUTES = 30;
const MAXIMUM_BLOCKS = 10;
const MINUTE = 60_000;

// The hashes expected of a share of difficulty one.
const HASHES_PER_DIFFICULTY = 4_294_967_296;

function toMinute(time: number): number {
  return time - (time % MINUTE);
}

// The mining pool as of its snapshot and the events since. A rig holds the
// work (hashes) of each of its minutes, from which its history is derived.
export class MiningState {
  #rigs = new Map<string, MiningRig>();
  #work = new Map<string, Map<number, number>>();
  #blocks: AdminMiningFrame['blocks'] = [];
  #next: number | null = null;

  get ready(): boolean {
    return this.#next !== null;
  }

  clear(): void {
    this.#rigs.clear();
    this.#work.clear();
    this.#blocks = [];
    this.#next = null;
  }

  reset(frame: AdminMiningFrame): void {
    this.clear();
    this.#blocks = [...frame.blocks];
    this.#next = frame.next;
    for (const rig of frame.rigs) {
      this.#rigs.set(rig.id, rig);
      this.#work.set(rig.id, new Map(rig.history.map(([time, rate]) => [time, (rate * MINUTE) / 1000])));
    }
  }

  // True if the event changes which rigs or blocks are listed.
  apply(frame: AdminMiningEventFrame): boolean {
    if (this.#next === null) return false;
    if ('registered' in frame) return this.#identify(frame.registered);
    if ('deregistered' in frame) return this.#remove(frame.deregistered.rig);
    if ('accepted' in frame) return this.#accept(frame.accepted);
    if ('found' in frame) return this.#find(frame.found);
    const rig = this.#rigs.get(frame.rejected.rig);
    if (rig) this.#rigs.set(rig.id, { ...rig, rejected: frame.rejected.count });
    return false;
  }

  // The rigs with their histories as of the time, and the blocks.
  snapshot(now: number): AdminMiningFrame {
    const current = toMinute(now);
    const oldest = current - HISTORY_MINUTES * MINUTE;
    const rigs: MiningRig[] = [];
    for (const rig of this.#rigs.values()) {
      const work = this.#work.get(rig.id) ?? new Map<number, number>();
      for (const time of work.keys()) if (time < oldest) work.delete(time);
      const history: [number, number][] = [];
      let total = 0;
      for (let time = Math.max(toMinute(rig.connected), oldest); time < current; time += MINUTE) {
        const rate = ((work.get(time) ?? 0) * 1000) / MINUTE;
        history.push([time, rate]);
        total += rate;
      }
      rigs.push({ ...rig, history, hashrate: history.length === 0 ? 0 : total / history.length });
    }
    return { rigs, blocks: this.#blocks, next: this.#next ?? 0 };
  }

  #identify(identity: MiningIdentity): boolean {
    const rig = this.#rigs.get(identity.id);
    if (rig && rig.connected === identity.connected) {
      this.#rigs.set(rig.id, { ...rig, ...identity });
      return true;
    }
    this.#work.set(identity.id, new Map());
    this.#rigs.set(identity.id, {
      ...identity,
      difficulty: 0,
      hashrate: 0,
      accepted: 0,
      blocks: 0,
      last_share: null,
      shares: [],
      history: [],
    });
    return true;
  }

  #remove(id: string): boolean {
    this.#work.delete(id);
    return this.#rigs.delete(id);
  }

  // A share below next is counted by the snapshot.
  #credit(credit: MiningCredit): MiningRig | null {
    if (this.#next === null || credit.share < this.#next) return null;
    this.#next = credit.share + 1;
    const rig = this.#rigs.get(credit.rig);
    if (!rig) return null;
    const { time, height, difficulty, result } = credit;
    return {
      ...rig,
      workers: !credit.worker || rig.workers.includes(credit.worker) ? rig.workers : [...rig.workers, credit.worker],
      last_share: time,
      shares: [{ time, height, difficulty, result }, ...rig.shares].slice(0, MAXIMUM_SHARES),
    };
  }

  #share(credit: MiningCredit): MiningRig | null {
    const rig = this.#credit(credit);
    if (!rig) return null;
    const work = this.#work.get(rig.id) ?? new Map<number, number>();
    const minute = toMinute(credit.time);
    work.set(minute, (work.get(minute) ?? 0) + credit.difficulty * HASHES_PER_DIFFICULTY);
    this.#work.set(rig.id, work);
    const accepted = { ...rig, accepted: rig.accepted + 1, difficulty: credit.difficulty };
    this.#rigs.set(rig.id, accepted);
    return accepted;
  }

  #accept(credit: MiningCredit): boolean {
    this.#share(credit);
    return false;
  }

  // A block found is the share that found it.
  #find(credit: MiningCredit): boolean {
    const counted = this.#next !== null && credit.share < this.#next;
    const rig = this.#share(credit);
    if (rig) this.#rigs.set(rig.id, { ...rig, blocks: rig.blocks + 1 });
    if (counted || credit.hash === undefined) return false;
    const block = { hash: credit.hash, height: credit.height, time: credit.time, rig: credit.rig };
    this.#blocks = [block, ...this.#blocks].slice(0, MAXIMUM_BLOCKS);
    return true;
  }
}
