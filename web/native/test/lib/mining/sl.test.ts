import { expect, test } from 'vitest';
import { MESSAGE, parseFrame, payoutOutput, registerRequest, stratumJob, submitShare, type MiningJob } from '@/lib/mining/sl';
import { buildHeader, headerHash, withNonce } from '@/lib/mining/stratum';

const hex = (bytes: Uint8Array) => Array.from(bytes, (byte) => byte.toString(16).padStart(2, '0')).join('');
const bytes = (text: string) => Uint8Array.from(text.match(/../g) ?? [], (pair) => Number.parseInt(pair, 16));

// The wire test vectors of the specification, without the tcp length prefix.
const REGISTER_REQUEST = '00000000090000000000000001000100000000000000000000000000010002000088526a740000000500000032000000050000006a000000617865303100000042697461786520556c74726100000000';
const REGISTER_RESPONSE = '000000000b00000000000000010001000100000000000000000000000100040000000000f9beb4d90d0000003a0000000d000000320000000d000000220000000000000000000000706f6f6c3031000072656164790000000102030400000000';
const MINING_JOB = '000000002400000000000000010001000200000000000000000000000800060065000000e0ffff1f02000000ffffffff00000000010004000000002000f15365978a051740d10c00a04f9b1500000000a04f9b1500000000401f000020000000150000003a000000000000000000000000000000000000000d0000007a01000021000000020200003d000000020100000320a107534cff000000000000000000266a24aa21a9ed000000000000000000000000000000000000000000000000000000000000000000aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaabbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbab948491071265ad552351d0ad625745668da54b017201000000000000000000';
const SUBMIT_SHARE_PAYOUT = '00000000100000000000000001000100030000000000000000000000030003005400010065000000795634120af1536500200020840200000900000042000000090000002a000000090000001201000001020304000002016178653031000000a04f9b15000000001976a914111111111111111111111111111111111111111188ac000000000000';
const SUBMIT_SHARE = '000000000a0000000000000001000100030000000000000000000000030003005300000065000000785634120af1536500200020e80100000900000042000000000000000000000000000000000000000102030400000201';
const SHARE_RESPONSE = '000000000500000000000000010001000400000000000000000000000100010054000000650000000000000000000000';
const SET_TARGET = '000000000800000000000000010001000500000000000000000000000000010001000000020100000000000000000000000000000000000000000000000000000000000000000100';

// The target identifier is not yet in the specification.
const SUBMIT_SHARE_TARGETED = '000000000a0000000000000001000100030000000000000000000000030003005307000065000000785634120af1536500200020e80100000900000042000000000000000000000000000000000000000102030400000201';
const SET_TARGET_IDENTIFIED = '0000000009000000000000000100010005000000000000000000000001000100070000000000000001000000020100000000000000000000000000000000000000000000000000000000000000000100';

const job = (): MiningJob => {
  const message = parseFrame(bytes(MINING_JOB));
  expect(message?.type).toBe('job');
  return message as MiningJob;
};

test('registerRequest encodes the specification vector', () => {
  expect(hex(registerRequest('axe01', 'Bitaxe Ultra', 500_000_000_000))).toBe(REGISTER_REQUEST);
});

test('submitShare encodes the specification vector', () => {
  expect(hex(submitShare({ share: 0x53, job: 0x65, nonce: 0x12345678, ntime: 0x6553f10a, version: 0x20002000, extranonce: bytes('0102030400000201'), weight: 488 }))).toBe(SUBMIT_SHARE);
});

test('parseFrame decodes the register response vector', () => {
  expect(parseFrame(bytes(REGISTER_RESPONSE))).toEqual({ type: 'register_response', status: 'accepted', identity: 'pool01', agent: 'ready', magic: 0xd9b4bef9, extranonce: bytes('01020304'), reason: '' });
});

test('parseFrame decodes the mining job vector', () => {
  expect(parseFrame(bytes(MINING_JOB))).toEqual({ type: 'job', job: 101, versionMask: 0x1fffffe0, coinbaseVersion: 2, coinbaseSequence: 0xffffffff, coinbaseLockTime: 0, scriptSigHead: bytes('0320a107534cff'), templateGraffiti: new Uint8Array(0), scriptSigTail: new Uint8Array(0), templateVoutCount: 1, templateVouts: bytes('0000000000000000266a24aa21a9ed' + '00'.repeat(32)), merklePath: [bytes('aa'.repeat(32)), bytes('bb'.repeat(32))], version: 0x20000000, previous: bytes('ab948491071265ad552351d0ad625745668da54b017201000000000000000000'), ntime: 1700000000, bits: 0x17058a97, height: 840000, totalSats: 362500000n, unallocatedSats: 362500000n, txCount: 4, coinbaseWeightBudget: 8000, graffitiBudget: 32, scriptSigLength: 0 });
});

test('parseFrame decodes the share response vector', () => {
  expect(parseFrame(bytes(SHARE_RESPONSE))).toEqual({ type: 'share_response', share: 0x54, job: 0x65, status: 'accepted', found: false, reason: '' });
});

test('parseFrame decodes the set target vector', () => {
  expect(parseFrame(bytes(SET_TARGET))).toEqual({ type: 'target', target: bytes('00'.repeat(30) + '0100'), id: 0 });
});

test('parseFrame decodes the identified set target', () => {
  expect(parseFrame(bytes(SET_TARGET_IDENTIFIED))).toEqual({ type: 'target', target: bytes('00'.repeat(30) + '0100'), id: 7 });
});

test('submitShare encodes the target identifier', () => {
  expect(hex(submitShare({ share: 0x53, targetId: 7, job: 0x65, nonce: 0x12345678, ntime: 0x6553f10a, version: 0x20002000, extranonce: bytes('0102030400000201'), weight: 488 }))).toBe(SUBMIT_SHARE_TARGETED);
});

test('parseFrame rejects a truncated or multiple segment stream', () => {
  expect(parseFrame(bytes(SET_TARGET.slice(0, -16)))).toBeUndefined();
  expect(parseFrame(bytes('01' + SET_TARGET.slice(2)))).toBeUndefined();
});

test('parseFrame reports an unknown union member', () => {
  expect(parseFrame(bytes('00000000' + '03000000' + '0000000001000100' + '0900000000000000' + '0000000000000000'))).toEqual({ type: 'unknown', message: 9 });
});

test('MESSAGE carries the union discriminants', () => {
  expect([MESSAGE.registerRequest, MESSAGE.registerResponse, MESSAGE.miningJob, MESSAGE.submitShare, MESSAGE.shareResponse, MESSAGE.setTarget]).toEqual([0, 1, 2, 3, 4, 5]);
});

test('stratumJob derives the specification coinbase, header and weight', () => {
  const derived = stratumJob(job(), bytes('01020304'));
  expect(derived?.rolled).toBe(4);
  expect(derived?.weight).toBe(488);
  expect(derived?.job.prefix + '01020304' + '00000201' + derived?.job.suffix).toBe('02000000010000000000000000000000000000000000000000000000000000000000000000ffffffff0f0320a107534cff0102030400000201ffffffff010000000000000000266a24aa21a9ed000000000000000000000000000000000000000000000000000000000000000000000000');
  const rolled = { ...derived!.job, version: '20002000', time: '6553f10a' };
  const header = withNonce(buildHeader(rolled, '01020304', '00000201'), 0x12345678);
  expect(hex(header)).toBe('00200020ab948491071265ad552351d0ad625745668da54b01720100000000000000000097f120af58e61316b0c35cabb85602319693e0d0d1bd8d4d6c903068884bda0d0af15365978a051778563412');
  expect(headerHash(header)).toBe('fb88b52b2d86100ad6b3c1133e7cc646a2bbba47270deb977d5145915dea69e7');
});

test('stratumJob rolls the bytes a closed script leaves to the miner', () => {
  expect(stratumJob({ ...job(), scriptSigLength: 19 }, bytes('01020304'))?.rolled).toBe(8);
});

test('stratumJob refuses a closed script too short for the session extranonce', () => {
  expect(stratumJob({ ...job(), scriptSigLength: 10 }, bytes('01020304'))).toBeUndefined();
});

test('submitShare encodes the miner managed specification vector', () => {
  expect(hex(submitShare({ share: 0x54, job: 0x65, nonce: 0x12345679, ntime: 0x6553f10a, version: 0x20002000, extranonce: bytes('0102030400000201'), weight: 644, graffiti: bytes('6178653031'), vouts: bytes('a04f9b1500000000' + '1976a914111111111111111111111111111111111111111188ac'), count: 1 }))).toBe(SUBMIT_SHARE_PAYOUT);
});

test('payoutOutput serializes the value and script', () => {
  expect(hex(payoutOutput(362500000n, bytes('76a914111111111111111111111111111111111111111188ac')))).toBe('a04f9b1500000000' + '1976a914111111111111111111111111111111111111111188ac');
});

test('stratumJob derives the miner managed specification coinbase, header and weight', () => {
  const derived = stratumJob(job(), bytes('01020304'), bytes('76a914111111111111111111111111111111111111111188ac'), bytes('6178653031'));
  expect(derived?.rolled).toBe(4);
  expect(derived?.weight).toBe(644);
  expect(derived?.additions.count).toBe(1);
  expect(derived?.job.prefix + '01020304' + '00000201' + derived?.job.suffix).toBe('02000000010000000000000000000000000000000000000000000000000000000000000000ffffffff140320a107534cff01020304000002016178653031ffffffff02a04f9b15000000001976a914111111111111111111111111111111111111111188ac0000000000000000266a24aa21a9ed000000000000000000000000000000000000000000000000000000000000000000000000');
  const rolled = { ...derived!.job, version: '20002000', time: '6553f10a' };
  const header = withNonce(buildHeader(rolled, '01020304', '00000201'), 0x12345679);
  expect(hex(header)).toBe('00200020ab948491071265ad552351d0ad625745668da54b017201000000000000000000a762197af5d22068056fcd2d885d3d57d9785c22d8a79808b357a4631b5037240af15365978a051779563412');
  expect(headerHash(header)).toBe('fb70e2b6ea5641194155ff3dc43522ccd4c1469de68b49d983cc4c66a5a0f920');
});

test('stratumJob trims the graffiti to the budget', () => {
  expect(stratumJob({ ...job(), graffitiBudget: 2 }, bytes('01020304'), undefined, bytes('6178653031'))?.additions.graffiti).toEqual(bytes('6178'));
});

test('stratumJob refuses additions over the weight budget', () => {
  expect(stratumJob({ ...job(), coinbaseWeightBudget: 100 }, bytes('01020304'), bytes('76a914111111111111111111111111111111111111111188ac'))).toBeUndefined();
});

test('stratumJob adds neither graffiti nor payout to a closed job', () => {
  expect(stratumJob({ ...job(), scriptSigLength: 19 }, bytes('01020304'), bytes('76a914111111111111111111111111111111111111111188ac'), bytes('6178653031'))?.additions).toEqual({ graffiti: new Uint8Array(0), vouts: new Uint8Array(0), count: 0 });
});
