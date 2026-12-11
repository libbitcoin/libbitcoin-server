import { describe, expect, test } from 'vitest';
import type { AdminMiningFrame, MiningCredit, MiningIdentity } from '@/lib/admin-contract';
import { MiningState } from '@/lib/mining/state';

const MINUTE = 60_000;
const START = 1_764_199_980_000;
const ONE_SHARE_RATE = (4_294_967_296 * 1000) / MINUTE;

function identity(id: string, workers: string[] = []): MiningIdentity {
  return {
    id,
    service: 'stratum_v1',
    transport: 'tcp',
    address: '1.2.3.4:5',
    client: 'client',
    workers,
    connected: START,
    rejected: 0,
  };
}

function credit(share: number, rig: string, seconds = 1, result = 'accepted'): MiningCredit {
  return { share, rig, worker: 'worker', time: START + seconds * 1000, height: 10, difficulty: 1, result };
}

function empty(next = 0): AdminMiningFrame {
  return { rigs: [], blocks: [], next };
}

// A state of the snapshot with the rig registered.
function registered(next = 0): MiningState {
  const state = new MiningState();
  state.reset(empty(next));
  state.apply({ registered: identity('7') });
  return state;
}

describe('MiningState', () => {
  test('is not ready before a snapshot', () => {
    expect(new MiningState().ready).toBe(false);
  });

  test('ignores an event before a snapshot', () => {
    const state = new MiningState();
    expect(state.apply({ registered: identity('7') })).toBe(false);
    expect(state.snapshot(START).rigs).toEqual([]);
  });

  test('lists a registered rig without shares', () => {
    const rig = registered().snapshot(START).rigs[0];
    expect(rig).toMatchObject({ id: '7', accepted: 0, blocks: 0, last_share: null, shares: [], hashrate: 0 });
  });

  test('replaces a rig of the same id connected at another time', () => {
    const state = registered();
    state.apply({ accepted: credit(0, '7') });
    state.apply({ registered: { ...identity('7'), connected: START + 1000 } });
    expect(state.snapshot(START).rigs[0]).toMatchObject({ accepted: 0, connected: START + 1000 });
  });

  test('removes a deregistered rig', () => {
    const state = registered();
    expect(state.apply({ deregistered: { rig: '7', reason: 'channel stopped' } })).toBe(true);
    expect(state.snapshot(START).rigs).toEqual([]);
  });

  test('counts an accepted share and lists it first', () => {
    const state = registered();
    state.apply({ accepted: credit(0, '7', 1) });
    state.apply({ accepted: credit(1, '7', 2) });
    const rig = state.snapshot(START).rigs[0];
    expect(rig).toMatchObject({ accepted: 2, difficulty: 1, last_share: START + 2000, workers: ['worker'] });
    expect(rig?.shares.map((share) => share.time)).toEqual([START + 2000, START + 1000]);
  });

  test('ignores a share counted by the snapshot', () => {
    const state = registered(5);
    state.apply({ accepted: credit(4, '7') });
    expect(state.snapshot(START).rigs[0]?.accepted).toBe(0);
  });

  test('ignores a share notified twice', () => {
    const state = registered();
    state.apply({ accepted: credit(0, '7') });
    state.apply({ accepted: credit(0, '7') });
    expect(state.snapshot(START).rigs[0]?.accepted).toBe(1);
  });

  test('lists at most twenty shares', () => {
    const state = registered();
    for (let share = 0; share < 25; share++) state.apply({ accepted: credit(share, '7', share) });
    const rig = state.snapshot(START).rigs[0];
    expect(rig?.accepted).toBe(25);
    expect(rig?.shares.length).toBe(20);
  });

  test('sets the rejected count of a rig', () => {
    const state = registered();
    state.apply({ rejected: { rig: '7', count: 3 } });
    expect(state.snapshot(START).rigs[0]?.rejected).toBe(3);
  });

  test('counts a found block of the rig and lists it', () => {
    const state = registered();
    state.apply({ accepted: credit(0, '7') });
    expect(state.apply({ found: { ...credit(1, '7', 2, 'submitted'), hash: 'ab' } })).toBe(true);
    const mining = state.snapshot(START);
    expect(mining.rigs[0]).toMatchObject({ accepted: 2, blocks: 1 });
    expect(mining.rigs[0]?.shares[0]?.result).toBe('submitted');
    expect(mining.blocks).toEqual([{ hash: 'ab', height: 10, time: START + 2000, rig: '7' }]);
  });

  test('lists the found block of a rig no longer registered', () => {
    const state = new MiningState();
    state.reset(empty());
    state.apply({ found: { ...credit(0, '7', 2, 'submitted'), hash: 'ab' } });
    expect(state.snapshot(START).blocks.length).toBe(1);
  });

  test('derives no history within the open minute', () => {
    const state = registered();
    state.apply({ accepted: credit(0, '7', 1) });
    expect(state.snapshot(START + 59_000).rigs[0]).toMatchObject({ history: [], hashrate: 0 });
  });

  test('derives the rate of a closed minute from its work', () => {
    const state = registered();
    state.apply({ accepted: credit(0, '7', 1) });
    const rig = state.snapshot(START + MINUTE).rigs[0];
    expect(rig?.history).toEqual([[START, ONE_SHARE_RATE]]);
    expect(rig?.hashrate).toBe(ONE_SHARE_RATE);
  });

  test('averages the rate over idle minutes', () => {
    const state = registered();
    state.apply({ accepted: credit(0, '7', 1) });
    const rig = state.snapshot(START + 2 * MINUTE).rigs[0];
    expect(rig?.history.length).toBe(2);
    expect(rig?.hashrate).toBe(ONE_SHARE_RATE / 2);
  });

  test('keeps the work of the history of a snapshot', () => {
    const state = new MiningState();
    const rig = { ...identity('7'), difficulty: 1, hashrate: 2, accepted: 1, blocks: 0, last_share: START, shares: [], history: [[START, 2]] as [number, number][] };
    state.reset({ rigs: [rig], blocks: [], next: 1 });
    expect(state.snapshot(START + MINUTE).rigs[0]?.history).toEqual([[START, 2]]);
  });

  test('drops the minutes beyond the history', () => {
    const state = registered();
    state.apply({ accepted: credit(0, '7', 1) });
    const rig = state.snapshot(START + 31 * MINUTE).rigs[0];
    expect(rig?.history.length).toBe(30);
    expect(rig?.hashrate).toBe(0);
  });

  test('is not ready once cleared', () => {
    const state = registered();
    state.clear();
    expect(state.ready).toBe(false);
  });
});
