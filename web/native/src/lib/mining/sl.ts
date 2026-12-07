import { bytesToHex, hexToBytes } from './sha256';
import { swapWords, type Job } from './stratum';
import { varint } from './template';

// Stratum local mining protocol, as binary websocket frames: one unpacked,
// single segment Cap'n Proto StratumMessage to each frame.

const WORD = 8;

export const MESSAGE = {
  registerRequest: 0,
  registerResponse: 1,
  miningJob: 2,
  submitShare: 3,
  shareResponse: 4,
  setTarget: 5,
} as const;

export type RegisterStatus = 'accepted' | 'unauthorized' | 'rejected';
export type ShareStatus = 'accepted' | 'stale' | 'rejected';

const REGISTER_STATUS: RegisterStatus[] = ['accepted', 'unauthorized', 'rejected'];
const SHARE_STATUS: ShareStatus[] = ['accepted', 'stale', 'rejected'];

export interface MiningJob {
  job: number;
  versionMask: number;
  coinbaseVersion: number;
  coinbaseSequence: number;
  coinbaseLockTime: number;
  scriptSigHead: Uint8Array;
  templateGraffiti: Uint8Array;
  scriptSigTail: Uint8Array;
  templateVoutCount: number;
  templateVouts: Uint8Array;
  merklePath: Uint8Array[];
  version: number;
  previous: Uint8Array;
  ntime: number;
  bits: number;
  height: number;
  totalSats: bigint;
  unallocatedSats: bigint;
  txCount: number;
  coinbaseWeightBudget: number;
  graffitiBudget: number;
  scriptSigLength: number;
}

export type ServerMessage =
  | {
      type: 'register_response';
      status: RegisterStatus;
      identity: string;
      agent: string;
      magic: number;
      extranonce: Uint8Array;
      reason: string;
    }
  | ({ type: 'job' } & MiningJob)
  | { type: 'share_response'; share: number; job: number; status: ShareStatus; found: boolean; reason: string }
  | { type: 'target'; target: Uint8Array; id: number }
  | { type: 'unknown'; message: number };

export interface SubmitShare {
  share: number;
  job: number;
  nonce: number;
  ntime: number;
  version: number;
  extranonce: Uint8Array;
  weight: number;
  graffiti?: Uint8Array;
  vouts?: Uint8Array;
  count?: number;
  targetId?: number;
}

// The miner's additions to an open coinbase: its graffiti and outputs.
export interface Additions {
  graffiti: Uint8Array;
  vouts: Uint8Array;
  count: number;
}

// A struct of the segment: its data section and pointer section, in words.
interface Struct {
  data: number;
  size: number;
  pointers: number;
  count: number;
}

class Segment {
  private readonly view: DataView;
  constructor(private readonly bytes: Uint8Array) {
    this.view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  }

  // The struct of the pointer at the word, undefined if null or invalid.
  struct(word: number): Struct | undefined {
    const low = this.low(word);
    const high = this.view.getUint32(word * WORD + 4, true);
    if (low === 0 && high === 0) return undefined;
    if ((low & 3) !== 0) throw new RangeError('not a struct');
    const data = word + 1 + (low >> 2);
    const size = high & 0xffff;
    const count = high >>> 16;
    if (data < 0 || (data + size + count) * WORD > this.bytes.length) throw new RangeError('struct bounds');
    return { data, size, pointers: data + size, count };
  }

  // The bytes of the byte list pointer at the word, empty if null.
  list(word: number): Uint8Array {
    const low = this.low(word);
    const high = this.view.getUint32(word * WORD + 4, true);
    if (low === 0 && high === 0) return new Uint8Array(0);
    if ((low & 3) !== 1 || (high & 7) !== 2) throw new RangeError('not a byte list');
    const start = (word + 1 + (low >> 2)) * WORD;
    const end = start + (high >>> 3);
    if (start < 0 || end > this.bytes.length) throw new RangeError('list bounds');
    return this.bytes.slice(start, end);
  }

  private low(word: number): number {
    if (word < 0 || (word + 1) * WORD > this.bytes.length) throw new RangeError('pointer bounds');
    return this.view.getInt32(word * WORD, true);
  }

  // A data field, zero (its default) beyond the data section.
  u8(value: Struct, byte: number): number {
    return byte < value.size * WORD ? this.view.getUint8(value.data * WORD + byte) : 0;
  }
  u16(value: Struct, byte: number): number {
    return byte + 2 <= value.size * WORD ? this.view.getUint16(value.data * WORD + byte, true) : 0;
  }
  u32(value: Struct, byte: number): number {
    return byte + 4 <= value.size * WORD ? this.view.getUint32(value.data * WORD + byte, true) : 0;
  }
  u64(value: Struct, byte: number): bigint {
    return byte + 8 <= value.size * WORD ? this.view.getBigUint64(value.data * WORD + byte, true) : 0n;
  }
  bit(value: Struct, bit: number): boolean {
    return (this.u8(value, bit >>> 3) & (1 << (bit & 7))) !== 0;
  }

  // A pointer field, null beyond the pointer section.
  data(value: Struct, pointer: number): Uint8Array {
    return pointer < value.count ? this.list(value.pointers + pointer) : new Uint8Array(0);
  }
  text(value: Struct, pointer: number): string {
    const bytes = this.data(value, pointer);
    const end = bytes.length > 0 && bytes[bytes.length - 1] === 0 ? bytes.length - 1 : bytes.length;
    return new TextDecoder().decode(bytes.subarray(0, end));
  }
}

// Builds a message: the root pointer, the StratumMessage union, the member
// struct, then the pointed bytes of the member in pointer order.
class Builder {
  private words: Uint8Array;
  private view: DataView;
  private used = 0;

  constructor() {
    this.words = new Uint8Array(64 * WORD);
    this.view = new DataView(this.words.buffer);
  }

  private allocate(count: number): number {
    const at = this.used;
    this.used += count;
    if (this.used * WORD > this.words.length) {
      const grown = new Uint8Array(Math.max(this.words.length * 2, this.used * WORD));
      grown.set(this.words);
      this.words = grown;
      this.view = new DataView(grown.buffer);
    }
    return at;
  }

  private structPointer(word: number, target: number, size: number, count: number) {
    this.view.setInt32(word * WORD, (target - word - 1) << 2, true);
    this.view.setUint32(word * WORD + 4, (count << 16) | size, true);
  }

  // The member struct of the union, by its discriminant.
  member(discriminant: number, size: number, count: number): Struct {
    const root = this.allocate(1);
    const envelope = this.allocate(2);
    this.structPointer(root, envelope, 1, 1);
    this.view.setUint16(envelope * WORD, discriminant, true);
    const data = this.allocate(size + count);
    this.structPointer(envelope + 1, data, size, count);
    return { data, size, pointers: data + size, count };
  }

  u8(value: Struct, byte: number, field: number) {
    this.view.setUint8(value.data * WORD + byte, field);
  }
  u16(value: Struct, byte: number, field: number) {
    this.view.setUint16(value.data * WORD + byte, field, true);
  }
  u32(value: Struct, byte: number, field: number) {
    this.view.setUint32(value.data * WORD + byte, field >>> 0, true);
  }
  u64(value: Struct, byte: number, field: bigint) {
    this.view.setBigUint64(value.data * WORD + byte, field, true);
  }

  // A byte list, null when empty.
  data(value: Struct, pointer: number, bytes: Uint8Array) {
    if (bytes.length === 0) return;
    const word = value.pointers + pointer;
    const at = this.allocate(Math.ceil(bytes.length / WORD));
    this.view.setInt32(word * WORD, ((at - word - 1) << 2) | 1, true);
    this.view.setUint32(word * WORD + 4, (bytes.length << 3) | 2, true);
    this.words.set(bytes, at * WORD);
  }
  text(value: Struct, pointer: number, text: string) {
    if (text === '') return;
    const encoded = new TextEncoder().encode(text);
    const bytes = new Uint8Array(encoded.length + 1);
    bytes.set(encoded);
    this.data(value, pointer, bytes);
  }

  // The stream: the segment table (one segment) and the segment.
  done(): Uint8Array {
    const out = new Uint8Array(WORD + this.used * WORD);
    const view = new DataView(out.buffer);
    view.setUint32(0, 0, true);
    view.setUint32(4, this.used, true);
    out.set(this.words.subarray(0, this.used * WORD), WORD);
    return out;
  }
}

export function registerRequest(identity: string, agent: string, hashrate: number): Uint8Array {
  const build = new Builder();
  const value = build.member(MESSAGE.registerRequest, 1, 2);
  build.u64(value, 0, BigInt(Math.max(0, Math.round(hashrate))));
  build.text(value, 0, identity);
  build.text(value, 1, agent);
  return build.done();
}

export function submitShare(share: SubmitShare): Uint8Array {
  const build = new Builder();
  const value = build.member(MESSAGE.submitShare, 3, 3);
  build.u8(value, 0, share.share);
  build.u8(value, 1, share.targetId ?? 0);
  build.u16(value, 2, share.count ?? 0);
  build.u32(value, 4, share.job);
  build.u32(value, 8, share.nonce);
  build.u32(value, 12, share.ntime);
  build.u32(value, 16, share.version);
  build.u32(value, 20, share.weight);
  build.data(value, 0, share.extranonce);
  build.data(value, 1, share.graffiti ?? new Uint8Array(0));
  build.data(value, 2, share.vouts ?? new Uint8Array(0));
  return build.done();
}

// The server message of one frame, undefined if malformed.
export function parseFrame(data: Uint8Array): ServerMessage | undefined {
  if (data.length < 2 * WORD) return undefined;
  const view = new DataView(data.buffer, data.byteOffset, data.byteLength);
  const words = view.getUint32(4, true);
  if (view.getUint32(0, true) !== 0 || data.length !== WORD + words * WORD) return undefined;
  const segment = new Segment(data.subarray(WORD));
  try {
    const envelope = segment.struct(0);
    if (!envelope) return undefined;
    const message = segment.u16(envelope, 0);
    const value = envelope.count > 0 ? segment.struct(envelope.pointers) : undefined;
    if (!value) return { type: 'unknown', message };
    switch (message) {
      case MESSAGE.registerResponse:
        return {
          type: 'register_response',
          status: REGISTER_STATUS[segment.u16(value, 0)] ?? 'rejected',
          identity: segment.text(value, 0),
          agent: segment.text(value, 1),
          magic: segment.u32(value, 4),
          extranonce: segment.data(value, 2),
          reason: segment.text(value, 3),
        };
      case MESSAGE.miningJob: {
        const path = segment.data(value, 4);
        const previous = segment.data(value, 5);
        if (path.length % 32 !== 0 || previous.length !== 32) return undefined;
        const merklePath: Uint8Array[] = [];
        for (let at = 0; at < path.length; at += 32) merklePath.push(path.slice(at, at + 32));
        return {
          type: 'job',
          job: segment.u32(value, 0),
          versionMask: segment.u32(value, 4),
          coinbaseVersion: segment.u32(value, 8),
          coinbaseSequence: segment.u32(value, 12),
          coinbaseLockTime: segment.u32(value, 16),
          scriptSigHead: segment.data(value, 0),
          templateGraffiti: segment.data(value, 1),
          scriptSigTail: segment.data(value, 2),
          templateVoutCount: segment.u16(value, 20),
          templateVouts: segment.data(value, 3),
          merklePath,
          version: segment.u32(value, 24),
          previous,
          ntime: segment.u32(value, 28),
          bits: segment.u32(value, 32),
          height: segment.u32(value, 36),
          totalSats: segment.u64(value, 40),
          unallocatedSats: segment.u64(value, 48),
          txCount: segment.u16(value, 22),
          coinbaseWeightBudget: segment.u32(value, 56),
          graffitiBudget: segment.u8(value, 60),
          scriptSigLength: segment.u8(value, 61),
        };
      }
      case MESSAGE.shareResponse:
        return {
          type: 'share_response',
          share: segment.u8(value, 0),
          job: segment.u32(value, 4),
          status: SHARE_STATUS[segment.u16(value, 2)] ?? 'rejected',
          found: segment.bit(value, 8),
          reason: segment.text(value, 0),
        };
      case MESSAGE.setTarget: {
        const target = segment.data(value, 0);
        return target.length === 32 ? { type: 'target', target, id: segment.u8(value, 0) } : undefined;
      }
      default:
        return { type: 'unknown', message };
    }
  } catch {
    return undefined;
  }
}

// The bytes of the miner's extranonce rolled where the script length is open.
const OPEN_ROLLED = 4;

// The largest coinbase script (consensus).
const MAXIMUM_SCRIPT = 100;

// The witness weight of a coinbase that commits to witnesses: marker, flag,
// and its one 32 byte reserved value.
const WITNESS_WEIGHT = 2 + 1 + 1 + 32;

const WITNESS_COMMITMENT = '6a24aa21a9ed';

// The output paying the value to the script.
export function payoutOutput(value: bigint, script: Uint8Array): Uint8Array {
  const out = new Uint8Array(8);
  new DataView(out.buffer).setBigUint64(0, value, true);
  return Uint8Array.from([...out, ...varint(script.length), ...script]);
}

// A mining job as the stratum v1 job of the session's extranonce, the bytes of
// the extranonce rolled by the miner, the coinbase weight a share needs, and
// the miner's additions. An open job takes the graffiti within its budget, and
// pays its unallocated value to the payout script. Undefined if the script
// cannot hold the extranonce or the additions exceed the weight budget.
export function stratumJob(
  job: MiningJob,
  session: Uint8Array,
  payout?: Uint8Array,
  graffiti: Uint8Array = new Uint8Array(0)
): { job: Job; rolled: number; weight: number; additions: Additions } | undefined {
  const open = job.scriptSigLength === 0;
  const pays = open && job.unallocatedSats > 0n && payout !== undefined;
  const additions: Additions = {
    graffiti: open ? graffiti.slice(0, job.graffitiBudget) : new Uint8Array(0),
    vouts: pays ? payoutOutput(job.unallocatedSats, payout) : new Uint8Array(0),
    count: pays ? 1 : 0,
  };
  const fixed =
    job.scriptSigHead.length +
    job.templateGraffiti.length +
    additions.graffiti.length +
    job.scriptSigTail.length +
    session.length;
  const script = open ? Math.min(MAXIMUM_SCRIPT, fixed + OPEN_ROLLED) : job.scriptSigLength;
  const rolled = script - fixed;
  if (rolled < 0) return undefined;

  const count = job.templateVoutCount + additions.count;
  const delta = varint(count).length - varint(job.templateVoutCount).length;
  const added = session.length + rolled + additions.graffiti.length + additions.vouts.length + delta;
  if (open && 4 * added > job.coinbaseWeightBudget) return undefined;

  const word = (value: number) => (value >>> 0).toString(16).padStart(8, '0');
  const little = (value: number) => bytesToHex(hexToBytes(word(value)).reverse());
  const prefix =
    little(job.coinbaseVersion) +
    '01' +
    '00'.repeat(32) +
    'ffffffff' +
    bytesToHex(varint(script)) +
    bytesToHex(job.scriptSigHead);
  const suffix =
    bytesToHex(job.templateGraffiti) +
    bytesToHex(additions.graffiti) +
    bytesToHex(job.scriptSigTail) +
    little(job.coinbaseSequence) +
    bytesToHex(varint(count)) +
    bytesToHex(additions.vouts) +
    bytesToHex(job.templateVouts) +
    little(job.coinbaseLockTime);
  const stratum: Job = {
    id: word(job.job),
    previous: bytesToHex(swapWords(job.previous)),
    prefix,
    suffix,
    branch: job.merklePath.map(bytesToHex),
    version: word(job.version),
    bits: word(job.bits),
    time: word(job.ntime),
    clean: true,
  };
  return { job: stratum, rolled, weight: shareWeight(stratum, bytesToHex(session), '00'.repeat(rolled)), additions };
}

// The visible text of a job's template graffiti, undefined if none.
export function templateTag(job: MiningJob): string | undefined {
  let text = '';
  for (const byte of job.templateGraffiti) {
    text += byte >= 0x20 && byte <= 0x7e ? String.fromCodePoint(byte) : '';
  }
  return text || undefined;
}

// The coinbase weight of a share of a job and its extranonce.
export function shareWeight(job: Job, extranonce1: string, extranonce2: string): number {
  const size = (job.prefix.length + extranonce1.length + extranonce2.length + job.suffix.length) / 2;
  return 4 * size + (job.suffix.includes(WITNESS_COMMITMENT) ? WITNESS_WEIGHT : 0);
}
