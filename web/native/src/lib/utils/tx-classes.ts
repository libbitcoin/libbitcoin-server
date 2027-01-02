// Classes of txs the pool view can be narrowed to, each read from the tx's
// own bytes alone: its prevouts are not read, so an input is recognized by
// its witness or input script.

export const TxClass = {
  rbf: 1 << 0,
  noRbf: 1 << 1,
  v1: 1 << 2,
  v2: 1 << 3,
  v3: 1 << 4,
  postQuantum: 1 << 5,
  p2pk: 1 << 6,
  p2ms: 1 << 7,
  p2pkh: 1 << 8,
  p2sh: 1 << 9,
  p2wpkh: 1 << 10,
  p2wsh: 1 << 11,
  p2tr: 1 << 12,
  opReturn: 1 << 13,
  fakePubkey: 1 << 14,
  inscription: 1 << 15,
  fakeScripthash: 1 << 16,
  annex: 1 << 17,
  consolidation: 1 << 18,
  batchPayout: 1 << 19,
} as const;

export type TxClassKey = keyof typeof TxClass;

// The classes in their groups, in display order.
export const TX_CLASS_GROUPS: ReadonlyArray<{ label: string; classes: ReadonlyArray<{ id: TxClassKey; label: string }> }> = [
  {
    label: 'Features',
    classes: [
      { id: 'rbf', label: 'RBF enabled' },
      { id: 'noRbf', label: 'RBF disabled' },
      { id: 'v1', label: 'Version 1' },
      { id: 'v2', label: 'Version 2' },
      { id: 'v3', label: 'Version 3' },
      { id: 'postQuantum', label: 'Post-quantum' },
    ],
  },
  {
    label: 'Address types',
    classes: [
      { id: 'p2pk', label: 'P2PK' },
      { id: 'p2ms', label: 'Bare multisig' },
      { id: 'p2pkh', label: 'P2PKH' },
      { id: 'p2sh', label: 'P2SH' },
      { id: 'p2wpkh', label: 'P2WPKH' },
      { id: 'p2wsh', label: 'P2WSH' },
      { id: 'p2tr', label: 'Taproot' },
    ],
  },
  {
    label: 'Data',
    classes: [
      { id: 'opReturn', label: 'OP_RETURN' },
      { id: 'fakePubkey', label: 'Fake pubkey' },
      { id: 'inscription', label: 'Inscription' },
      { id: 'fakeScripthash', label: 'Fake scripthash' },
      { id: 'annex', label: 'Annex' },
    ],
  },
  {
    label: 'Heuristics',
    classes: [
      { id: 'consolidation', label: 'Consolidation' },
      { id: 'batchPayout', label: 'Batch payment' },
    ],
  },
];

export interface RawInput {
  script: Uint8Array;
  witness: Uint8Array[];
  sequence: number;
}

export interface RawTransaction {
  version: number;
  inputs: RawInput[];
  outputs: Uint8Array[];
}

const OUTPOINT = 36;
const SEQUENCE = 4;
const VALUE = 8;
const LOCKTIME = 4;

// A tx in its wire encoding, with or without witnesses, undefined where the
// bytes are not exactly one tx.
export function parseTransaction(bytes: Uint8Array): RawTransaction | undefined {
  let at = 0;
  const take = (size: number) => {
    if (size > bytes.length - at) throw new RangeError('The tx ends early.');
    at += size;
    return bytes.subarray(at - size, at);
  };
  const number = (size: number) => take(size).reduceRight((sum, byte) => sum * 256 + byte, 0);
  const count = () => {
    const [first] = take(1);
    if (first < 0xfd) return first;
    const value = number(first === 0xfd ? 2 : first === 0xfe ? 4 : 8);
    if (value > bytes.length) throw new RangeError('The count exceeds the tx.');
    return value;
  };
  try {
    const version = number(4) | 0;
    const segregated = bytes[at] === 0 && bytes[at + 1] === 1;
    if (segregated) take(2);
    const inputs = Array.from({ length: count() }, () => {
      take(OUTPOINT);
      const script = take(count());
      return { script, witness: [] as Uint8Array[], sequence: number(SEQUENCE) };
    });
    const outputs = Array.from({ length: count() }, () => {
      take(VALUE);
      return take(count());
    });
    if (segregated) for (const input of inputs) input.witness = Array.from({ length: count() }, () => take(count()));
    take(LOCKTIME);
    return at === bytes.length && outputs.length > 0 ? { version, inputs, outputs } : undefined;
  } catch {
    return undefined;
  }
}

const OP_0 = 0x00;
const OP_PUSHDATA1 = 0x4c;
const OP_PUSHDATA2 = 0x4d;
const OP_PUSHDATA4 = 0x4e;
const OP_1 = 0x51;
const OP_16 = 0x60;
const OP_IF = 0x63;
const OP_OVER = 0x78;
const OP_PICK = 0x79;
const OP_SIZE = 0x82;
const OP_EQUAL = 0x87;
const OP_EQUALVERIFY = 0x88;
const OP_RIPEMD160 = 0xa6;
const OP_SHA1 = 0xa7;
const OP_SHA256 = 0xa8;
const OP_HASH160 = 0xa9;
const OP_HASH256 = 0xaa;
const OP_CODESEPARATOR = 0xab;
const OP_CHECKSIG = 0xac;
const OP_CHECKSIGVERIFY = 0xad;
const OP_CHECKMULTISIG = 0xae;
const OP_CHECKMULTISIGVERIFY = 0xaf;
const OP_RETURN = 0x6a;

interface Op {
  op: number;
  data: Uint8Array | null;
}

// The ops of a script, up to a push that runs past its end.
export function scriptOps(bytes: Uint8Array): Op[] {
  const ops: Op[] = [];
  let at = 0;
  while (at < bytes.length) {
    const op = bytes[at++];
    if (op === OP_0 || op > OP_PUSHDATA4) {
      ops.push({ op, data: null });
      continue;
    }
    const width = op === OP_PUSHDATA1 ? 1 : op === OP_PUSHDATA2 ? 2 : op === OP_PUSHDATA4 ? 4 : 0;
    if (at + width > bytes.length) break;
    const size = width === 0 ? op : bytes.subarray(at, at + width).reduceRight((sum, byte) => sum * 256 + byte, 0);
    at += width;
    if (size > bytes.length - at) break;
    ops.push({ op, data: bytes.subarray(at, at + size) });
    at += size;
  }
  return ops;
}

const isOp = (op: Op | undefined, code: number) => op !== undefined && op.data === null && op.op === code;

// A number of an op or a little endian push of at most width bytes.
function smallNumber(op: Op | undefined, width: number): number | null {
  if (!op) return null;
  if (!op.data) return op.op >= OP_1 && op.op <= OP_16 ? op.op - OP_1 + 1 : null;
  if (op.data.length < 1 || op.data.length > width) return null;
  return op.data.reduceRight((sum, byte) => sum * 256 + byte, 0);
}

const LEAF_MASK = 0xfe;
const TAPSCRIPT = 0xc0;
const ANNEX = 0x50;
const CONTROL = 33;
const NODE = 32;

// The leaf script of a tapscript spend, the annex dropped.
export function tapscriptLeaf(witness: readonly Uint8Array[]): Uint8Array | undefined {
  const end = witness.length >= 2 && witness[witness.length - 1][0] === ANNEX ? witness.length - 1 : witness.length;
  if (end < 2) return undefined;
  const control = witness[end - 1];
  if (control.length < CONTROL || (control.length - CONTROL) % NODE !== 0) return undefined;
  return (control[0] & LEAF_MASK) === TAPSCRIPT ? witness[end - 2] : undefined;
}

// Binohash family (PQB, QSB and variants): pools of minimal DER dummy
// signatures, a digest round, hash commitments and a puzzle.
const MIN_POOL = 50;
const MIN_COMMITMENTS = 8;
const DUMMY_MIN = 9;
const DUMMY_MAX = 12;
const PUZZLE_REACH = 3;
const COMMITMENT = 20;
const HASH_OPS = new Set([OP_RIPEMD160, OP_SHA1, OP_SHA256, OP_HASH160, OP_HASH256]);

const isDummy = ({ data }: Op) =>
  data !== null && data.length >= DUMMY_MIN && data.length <= DUMMY_MAX && data[0] === 0x30 && data[1] === data.length - 3 && data[2] === 0x02;

function isBinohash(script: Uint8Array): boolean {
  if (script.length < MIN_POOL * DUMMY_MIN || script[0] === OP_RETURN) return false;
  const ops = scriptOps(script);
  let [pool, run] = [0, 0];
  for (const op of ops) {
    if (isDummy(op)) run += 1;
    else if (op.data?.length !== COMMITMENT && !isOp(op, OP_1)) {
      if (run >= MIN_POOL / 2) pool += run;
      run = 0;
    }
  }
  if (run >= MIN_POOL / 2) pool += run;
  if (pool < MIN_POOL) return false;

  let [digest, commitments, puzzle] = [false, 0, false];
  ops.forEach((op, at) => {
    if (op.data) return;
    if (op.op === OP_CHECKMULTISIG || op.op === OP_CHECKMULTISIGVERIFY) digest ||= (smallNumber(ops[at - 1], 1) ?? 0) >= 2;
    if (HASH_OPS.has(op.op)) {
      if (isOp(ops[at + 1], OP_EQUALVERIFY)) commitments += 1;
      puzzle ||= ops.slice(at + 1, at + 1 + PUZZLE_REACH).some((next) => isOp(next, OP_CHECKSIG) || isOp(next, OP_CHECKSIGVERIFY));
    }
    if (op.op === OP_SIZE) puzzle ||= Boolean(ops.at(at + 1)?.data) && isOp(ops[at + 2], OP_EQUALVERIFY);
  });
  return digest && commitments >= MIN_COMMITMENTS && puzzle;
}

// PQSB (Practical Quantum Safe Bitcoin): its separator swap round, or its
// structure in a large script.
const ROUND = 14;
const ROUND_TAIL = [OP_OVER, OP_CHECKSIGVERIFY, OP_CODESEPARATOR, OP_CHECKSIGVERIFY, OP_CHECKSIGVERIFY];
const MIN_STRUCTURAL = 1000;
const MIN_COMMITMENTS_PQSB = 20;

const hasRun = (script: Uint8Array, run: readonly number[]) =>
  script.some((_, at) => run.every((byte, offset) => script[at + offset] === byte));

function isRound(ops: readonly Op[], at: number): boolean {
  const small = (offset: number) => smallNumber(ops[at + offset], 2) !== null;
  const codes: Array<[number, number]> = [
    [0, OP_OVER], [2, OP_PICK], [3, OP_CHECKSIGVERIFY], [5, OP_PICK], [6, OP_SIZE], [8, OP_EQUALVERIFY],
    [9, OP_OVER], [10, OP_CHECKSIGVERIFY], [11, OP_CODESEPARATOR], [12, OP_CHECKSIGVERIFY], [13, OP_CHECKSIGVERIFY],
  ];
  return small(1) && small(4) && small(7) && codes.every(([offset, code]) => isOp(ops[at + offset], code));
}

function isPqsb(script: Uint8Array): boolean {
  if (script.length < ROUND || script[0] === OP_RETURN) return false;
  const round = hasRun(script, ROUND_TAIL);
  const structural = script.length >= MIN_STRUCTURAL;
  if (!round && !structural) return false;
  const ops = scriptOps(script);
  if (round && ops.some((_, at) => at + ROUND <= ops.length && isRound(ops, at))) return true;
  if (!structural) return false;
  const commitments = ops.filter((op) => op.data?.length === COMMITMENT).length;
  const separator = ops.some((op) => isOp(op, OP_CODESEPARATOR));
  const verify = ops.some((op) => isOp(op, OP_CHECKSIGVERIFY) || isOp(op, OP_CHECKMULTISIGVERIFY));
  const size = ops.some((op, at) => isOp(op, OP_SIZE) && smallNumber(ops[at + 1], 2) !== null && isOp(ops[at + 2], OP_EQUALVERIFY));
  return commitments >= MIN_COMMITMENTS_PQSB && separator && size && verify;
}

export const isPostQuantumScript = (script: Uint8Array | undefined) =>
  script !== undefined && (isBinohash(script) || isPqsb(script));

// A spend of a post-quantum lock: its witness script, its tapscript leaf, or
// without witness the last push of its input script.
function isPostQuantumInput({ script, witness }: RawInput): boolean {
  if (witness.length > 0) return isPostQuantumScript(witness[witness.length - 1]) || isPostQuantumScript(tapscriptLeaf(witness));
  return script.length >= ROUND && isPostQuantumScript(scriptOps(script).at(-1)?.data ?? undefined);
}

// An ord envelope, OP_FALSE OP_IF, in a tapscript leaf.
function isInscription({ witness }: RawInput): boolean {
  const leaf = tapscriptLeaf(witness);
  if (!leaf) return false;
  const ops = scriptOps(leaf);
  return ops.some((op, at) => isOp(op, OP_0) && isOp(ops[at + 1], OP_IF));
}

const CURVE = 2n ** 256n - 2n ** 32n - 977n;

function power(base: bigint, exponent: bigint): bigint {
  let [result, square, rest] = [1n, base % CURVE, exponent];
  while (rest > 0n) {
    if (rest & 1n) result = (result * square) % CURVE;
    square = (square * square) % CURVE;
    rest >>= 1n;
  }
  return result;
}

const toBig = (bytes: Uint8Array) => bytes.reduce((sum, byte) => (sum << 8n) | BigInt(byte), 0n);

// A public key on secp256k1, compressed or not.
export function isPoint(key: Uint8Array): boolean {
  const compressed = key.length === 33 && (key[0] === 2 || key[0] === 3);
  if (!compressed && !(key.length === 65 && key[0] === 4)) return false;
  const x = toBig(key.subarray(1, 33));
  if (x >= CURVE) return false;
  const square = (power(x, 3n) + 7n) % CURVE;
  if (compressed) return power(power(square, (CURVE + 1n) / 4n), 2n) === square;
  const y = toBig(key.subarray(33));
  return y < CURVE && (y * y) % CURVE === square;
}

const BURN_KEYS = new Set([`02${'22'.repeat(32)}`, `03${'33'.repeat(32)}`, `02${'02'.repeat(32)}`, `03${'03'.repeat(32)}`]);
const HEX = Array.from({ length: 256 }, (_, byte) => byte.toString(16).padStart(2, '0'));
const toHex = (bytes: Uint8Array) => Array.from(bytes, (byte) => HEX[byte]).join('');

const isKey = (data: Uint8Array | null) =>
  data !== null && ((data.length === 33 && (data[0] === 2 || data[0] === 3)) || (data.length === 65 && data[0] === 4));
const isSignature = (data: Uint8Array | null) => data !== null && data.length > 8 && data[0] === 0x30;
const isP2pk = (script: Uint8Array) =>
  (script[0] === 33 || script[0] === 65) && script.length === script[0] + 2 && script[script[0] + 1] === OP_CHECKSIG;

// The keys of a bare multisig output script, undefined if it is not one.
function multisigKeys(script: Uint8Array): Uint8Array[] | undefined {
  const ops = scriptOps(script);
  const n = ops.length - 3;
  if (n < 1 || !isOp(ops.at(-1), OP_CHECKMULTISIG) || smallNumber(ops.at(-2), 0) !== n || smallNumber(ops[0], 0) === null) return undefined;
  const keys = ops.slice(1, -2).map((op) => op.data);
  return keys.every((key) => key?.length === 33 || key?.length === 65) ? (keys as Uint8Array[]) : undefined;
}

// A key of a P2PK or bare multisig output that is not a point, or a known
// burn key in a multisig.
function hasFakePubkey(script: Uint8Array): boolean {
  if (isP2pk(script)) return !isPoint(script.subarray(1, -1));
  return multisigKeys(script)?.some((key) => BURN_KEYS.has(toHex(key)) || !isPoint(key)) ?? false;
}

const isWitnessScriptHash = (script: Uint8Array) => script.length === 34 && script[0] === OP_0 && script[1] === 32;

// OLGA: data in a run of P2WSH outputs, its length in the first two bytes and
// zeros to the end of the last.
function hasFakeScripthash(outputs: readonly Uint8Array[]): boolean {
  let [run, size] = [0, 0];
  return outputs.some((script) => {
    if (!isWitnessScriptHash(script)) {
      run = 0;
      return false;
    }
    if (run === 0) size = (script[2] << 8) | script[3];
    run += 1;
    if (run !== Math.ceil((size + 2) / 32)) return false;
    return script.subarray(script.length - (run * 32 - size - 2)).every((byte) => byte === 0);
  });
}

// The class of an output script, 0 for none of the address types.
function outputClass(script: Uint8Array): number {
  const [first, second] = script;
  if (script.length === 25 && first === 0x76 && second === OP_HASH160 && script[2] === 20 && script[23] === OP_EQUALVERIFY && script[24] === OP_CHECKSIG)
    return TxClass.p2pkh;
  if (script.length === 23 && first === OP_HASH160 && second === 20 && script[22] === OP_EQUAL) return TxClass.p2sh;
  if (script.length === 22 && first === OP_0 && second === 20) return TxClass.p2wpkh;
  if (isWitnessScriptHash(script)) return TxClass.p2wsh;
  if (script.length === 34 && first === OP_1 && second === 32) return TxClass.p2tr;
  if (first === OP_RETURN) return TxClass.opReturn;
  if (isP2pk(script)) return TxClass.p2pk;
  return multisigKeys(script) ? TxClass.p2ms : 0;
}

const SCHNORR = 64;
const SCHNORR_TYPED = 65;

// The class of the output an input spends, as its scripts show it, 0 where
// they do not.
function inputClass({ script, witness }: RawInput): number {
  if (witness.length > 0) {
    if (script.length > 0) return TxClass.p2sh;
    const annexed = witness.length >= 2 && witness[witness.length - 1][0] === ANNEX;
    const stack = annexed ? witness.slice(0, -1) : witness;
    const [first] = stack;
    if (stack.length === 1 && (first.length === SCHNORR || first.length === SCHNORR_TYPED)) return TxClass.p2tr;
    if (tapscriptLeaf(witness)) return TxClass.p2tr;
    if (witness.length === 2 && isSignature(witness[0]) && isKey(witness[1])) return TxClass.p2wpkh;
    return TxClass.p2wsh;
  }
  const ops = scriptOps(script);
  if (ops.length === 0 || ops.some((op) => op.data === null && op.op !== OP_0 && (op.op < OP_1 || op.op > OP_16))) return 0;
  const datas = ops.map((op) => op.data);
  if (datas.length === 1 && isSignature(datas[0])) return TxClass.p2pk;
  if (datas.length === 2 && isSignature(datas[0]) && isKey(datas[1])) return TxClass.p2pkh;
  if (isOp(ops[0], OP_0) && datas.length > 1 && datas.slice(1).every(isSignature)) return TxClass.p2ms;
  return TxClass.p2sh;
}

// An annex in a witness that spends a taproot output.
const hasAnnex = (input: RawInput) =>
  input.witness.length >= 2 && input.witness[input.witness.length - 1][0] === ANNEX && inputClass(input) === TxClass.p2tr;

const VERSIONS: Record<number, number> = { 1: TxClass.v1, 2: TxClass.v2, 3: TxClass.v3 };
const FINAL = 0xfffffffe;
const CONSOLIDATION = 5;
const BATCH = 0.2;

export function transactionClasses(tx: RawTransaction): number {
  const { version, inputs, outputs } = tx;
  let flags = VERSIONS[version] ?? 0;
  flags |= inputs.some((input) => input.sequence < FINAL) ? TxClass.rbf : TxClass.noRbf;
  for (const input of inputs) flags |= inputClass(input);
  for (const script of outputs) flags |= outputClass(script);
  if (inputs.length / outputs.length >= CONSOLIDATION) flags |= TxClass.consolidation;
  if (inputs.length / outputs.length <= BATCH) flags |= TxClass.batchPayout;
  if (inputs.some(isPostQuantumInput) || outputs.some((script) => script[0] !== OP_RETURN && isPostQuantumScript(script)))
    flags |= TxClass.postQuantum;
  if (inputs.some(isInscription)) flags |= TxClass.inscription;
  if (inputs.some(hasAnnex)) flags |= TxClass.annex;
  if (outputs.some(hasFakePubkey)) flags |= TxClass.fakePubkey;
  if (hasFakeScripthash(outputs)) flags |= TxClass.fakeScripthash;
  return flags;
}
