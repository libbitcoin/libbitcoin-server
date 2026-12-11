import { expect, test } from 'vitest';
import { getLogLevel, isAdminMiningEventFrame, isAdminMiningFrame, parseAdminFrame } from '@/lib/admin-contract';

test('admin_contract__get_log_level__fault__fault', () => {
  expect(getLogLevel(6).name).toBe('fault');
});

test('admin_contract__get_log_level__verbose__verbose', () => {
  expect(getLogLevel(9).name).toBe('verbose');
});

test('admin_contract__get_log_level__unlisted__numbered', () => {
  expect(getLogLevel(8)).toEqual({ id: 8, name: 'level_8', label: 'Level 8' });
});

const RIG = {
  id: '7',
  service: 'stratum_v2',
  transport: 'ws',
  address: '[127.0.0.1]:42',
  client: 'libbitcoin-web/1.0',
  workers: ['browser'],
  connected: 1764200000000,
  difficulty: 0.02,
  hashrate: 0,
  accepted: 1,
  rejected: 0,
  blocks: 0,
  last_share: 1764200001000,
  shares: [{ time: 1764200001000, height: 42, difficulty: 0.02, result: 'accepted' }],
  history: [[1764199980000, 1.5]],
};

test('admin_contract__parse_admin_frame__mining__mining_frame', () => {
  const frame = parseAdminFrame(JSON.stringify({ rigs: [RIG], blocks: [], next: 1 }));
  expect(frame).not.toBeNull();
  expect(frame !== null && isAdminMiningFrame(frame)).toBe(true);
});

test('admin_contract__parse_admin_frame__mining_without_last_share__mining_frame', () => {
  const frame = parseAdminFrame(JSON.stringify({ rigs: [{ ...RIG, last_share: null, shares: [] }], blocks: [], next: 0 }));
  expect(frame !== null && isAdminMiningFrame(frame)).toBe(true);
});

test('admin_contract__parse_admin_frame__mining_invalid_rig__null', () => {
  expect(parseAdminFrame(JSON.stringify({ rigs: [{ id: 'x' }], blocks: [], next: 0 }))).toBeNull();
});

test('admin_contract__parse_admin_frame__mining_without_next__null', () => {
  expect(parseAdminFrame(JSON.stringify({ rigs: [RIG], blocks: [] }))).toBeNull();
});

const IDENTITY = {
  id: '7',
  service: 'stratum_v2',
  transport: 'ws',
  address: '[127.0.0.1]:42',
  client: 'libbitcoin-web/1.0',
  workers: [],
  connected: 1764200000000,
  rejected: 0,
};

const CREDIT = { share: 3, rig: '7', worker: 'browser', time: 1764200001000, height: 42, difficulty: 0.02, result: 'accepted' };

test('admin_contract__parse_admin_frame__registered__mining_event_frame', () => {
  const frame = parseAdminFrame(JSON.stringify({ registered: IDENTITY }));
  expect(frame !== null && isAdminMiningEventFrame(frame)).toBe(true);
});

test('admin_contract__parse_admin_frame__deregistered__mining_event_frame', () => {
  const frame = parseAdminFrame(JSON.stringify({ deregistered: { rig: '7', reason: 'channel stopped' } }));
  expect(frame !== null && isAdminMiningEventFrame(frame)).toBe(true);
});

test('admin_contract__parse_admin_frame__accepted__mining_event_frame', () => {
  const frame = parseAdminFrame(JSON.stringify({ accepted: CREDIT }));
  expect(frame !== null && isAdminMiningEventFrame(frame)).toBe(true);
});

test('admin_contract__parse_admin_frame__rejected__mining_event_frame', () => {
  const frame = parseAdminFrame(JSON.stringify({ rejected: { rig: '7', count: 2 } }));
  expect(frame !== null && isAdminMiningEventFrame(frame)).toBe(true);
});

test('admin_contract__parse_admin_frame__found__mining_event_frame', () => {
  const frame = parseAdminFrame(JSON.stringify({ found: { ...CREDIT, result: 'submitted', hash: 'ab' } }));
  expect(frame !== null && isAdminMiningEventFrame(frame)).toBe(true);
});

test('admin_contract__parse_admin_frame__accepted_without_share__null', () => {
  expect(parseAdminFrame(JSON.stringify({ accepted: { rig: '7' } }))).toBeNull();
});

test('admin_contract__parse_admin_frame__mining__not_mining_event_frame', () => {
  const frame = parseAdminFrame(JSON.stringify({ rigs: [], blocks: [], next: 0 }));
  expect(frame !== null && isAdminMiningEventFrame(frame)).toBe(false);
});

test('parseAdminFrame__log_notification__unwrapped', () => {
  expect(parseAdminFrame(JSON.stringify({ notify: 'log', data: { level: 1, time: 2, message: 'm' } }))).toEqual({ level: 1, time: 2, message: 'm' });
});

test('parseAdminFrame__ack_response__unchanged', () => {
  expect(parseAdminFrame(JSON.stringify({ previous: 0 }))).toEqual({ previous: 0 });
});
