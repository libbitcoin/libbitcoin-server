/** A tx of an account: its outputs to the account and its inputs spending
 * coins of the account. */
export interface WalletTx {
  hash: string;
  height: number | null;
  position: number;
  time: number;
  coinbase: boolean;
  outputs: { index: number; value: number }[];
  inputs: { hash: string; index: number; value: number }[];
}

export const HASH_SIZE = 32;
const UNCONFIRMED = 0xffff_ffff;
const HEX = Array.from({ length: 256 }, (_, byte) => byte.toString(16).padStart(2, '0'));
const HEX_CODES = HEX.flatMap((pair) => [pair.charCodeAt(0), pair.charCodeAt(1)]);
const codes = new Array<number>(2 * HASH_SIZE);

type Column = Uint8Array | Uint32Array | Int32Array | Float64Array;

// The column with room for a size, doubled as it fills.
function grow<Type extends Column>(column: Type, size: number): Type {
  if (size <= column.length) return column;
  const Kind = column.constructor as new (length: number) => Type;
  const next = new Kind(Math.max(size, 2 * column.length, 16));
  next.set(column);
  return next;
}

/** The text of a hash held in its byte order (reversed for display). */
export function hashText(bytes: Uint8Array, at: number): string {
  for (let index = 0; index < HASH_SIZE; index++) {
    const byte = bytes[at + HASH_SIZE - 1 - index];
    codes[2 * index] = HEX_CODES[2 * byte];
    codes[2 * index + 1] = HEX_CODES[2 * byte + 1];
  }
  return String.fromCharCode.apply(null, codes);
}

/** A hash's text written as its bytes, false if the text is not a hash. */
export function writeHash(text: string, bytes: Uint8Array, at: number): boolean {
  if (text.length !== 2 * HASH_SIZE) return false;
  for (let index = 0; index < HASH_SIZE; index++) {
    const byte = Number.parseInt(text.slice(2 * index, 2 * index + 2), 16);
    if (Number.isNaN(byte)) return false;
    bytes[at + HASH_SIZE - 1 - index] = byte;
  }
  return true;
}

const scratch = new Uint8Array(HASH_SIZE);

// A slot of a hash in a table of a power of two size.
function slot(bytes: Uint8Array, at: number, mask: number): number {
  return ((bytes[at] | (bytes[at + 1] << 8) | (bytes[at + 2] << 16) | (bytes[at + 3] << 24)) >>> 0) & mask;
}

function same(left: Uint8Array, from: number, right: Uint8Array, to: number): boolean {
  for (let index = 0; index < HASH_SIZE; index++) if (left[from + index] !== right[to + index]) return false;
  return true;
}

/** The txs of an account as columns, each found by its hash. */
export class AccountTxs {
  readonly length: number;
  readonly hashes: Uint8Array;
  readonly heights: Uint32Array;
  readonly positions: Uint32Array;
  readonly times: Uint32Array;
  readonly coinbases: Uint8Array;
  readonly amounts: Float64Array;
  readonly outStarts: Uint32Array;
  readonly outIndexes: Uint32Array;
  readonly outValues: Float64Array;
  readonly inStarts: Uint32Array;
  readonly inHashes: Uint8Array;
  readonly inIndexes: Uint32Array;
  readonly inValues: Float64Array;
  private readonly table: Int32Array;
  private readonly repeated: Uint8Array;
  private funded?: Int32Array;

  constructor(builder: AccountTxsBuilder) {
    this.length = builder.count;
    this.hashes = builder.hashes;
    this.heights = builder.heights;
    this.positions = builder.positions;
    this.times = builder.times;
    this.coinbases = builder.coinbases;
    this.outStarts = builder.outStarts;
    this.outIndexes = builder.outIndexes;
    this.outValues = builder.outValues;
    this.inStarts = builder.inStarts;
    this.inHashes = builder.inHashes;
    this.inIndexes = builder.inIndexes;
    this.inValues = builder.inValues;

    this.amounts = new Float64Array(this.length);
    for (let tx = 0; tx < this.length; tx++) {
      let amount = 0;
      for (let at = this.outStarts[tx]; at < this.outStarts[tx + 1]; at++) amount += this.outValues[at];
      for (let at = this.inStarts[tx]; at < this.inStarts[tx + 1]; at++) amount -= this.inValues[at];
      this.amounts[tx] = amount;
    }

    let size = 16;
    while (size < 2 * this.length) size *= 2;
    this.table = new Int32Array(size).fill(-1);
    this.repeated = new Uint8Array(this.length);
    for (let tx = 0; tx < this.length; tx++) {
      let at = slot(this.hashes, tx * HASH_SIZE, size - 1);
      while (this.table[at] >= 0 && !same(this.hashes, this.table[at] * HASH_SIZE, this.hashes, tx * HASH_SIZE))
        at = (at + 1) & (size - 1);
      if (this.table[at] >= 0) this.repeated[tx] = 1;
      else this.table[at] = tx;
    }
  }

  static from(txs: readonly WalletTx[]): AccountTxs {
    const builder = new AccountTxsBuilder();
    for (const tx of txs) builder.push(tx);
    return builder.build();
  }

  /** Whether a tx repeats an earlier tx of its hash. */
  repeats(tx: number): boolean {
    return this.repeated[tx] !== 0;
  }

  /** The tx of a hash held at an offset of bytes, -1 if none. */
  findAt(bytes: Uint8Array, at: number): number {
    const mask = this.table.length - 1;
    for (let index = slot(bytes, at, mask); ; index = (index + 1) & mask) {
      const tx = this.table[index];
      if (tx < 0) return -1;
      if (same(this.hashes, tx * HASH_SIZE, bytes, at)) return tx;
    }
  }

  /** The tx of a hash, -1 if none. */
  find(hash: string): number {
    return writeHash(hash, scratch, 0) ? this.findAt(scratch, 0) : -1;
  }

  hash(tx: number): string {
    return hashText(this.hashes, tx * HASH_SIZE);
  }

  height(tx: number): number | null {
    return this.heights[tx] === UNCONFIRMED ? null : this.heights[tx];
  }

  inputHash(input: number): string {
    return hashText(this.inHashes, input * HASH_SIZE);
  }

  tx(tx: number): WalletTx {
    const outputs: WalletTx['outputs'] = [];
    for (let at = this.outStarts[tx]; at < this.outStarts[tx + 1]; at++)
      outputs.push({ index: this.outIndexes[at], value: this.outValues[at] });
    const inputs: WalletTx['inputs'] = [];
    for (let at = this.inStarts[tx]; at < this.inStarts[tx + 1]; at++)
      inputs.push({ hash: this.inputHash(at), index: this.inIndexes[at], value: this.inValues[at] });
    return {
      hash: this.hash(tx),
      height: this.height(tx),
      position: this.positions[tx],
      time: this.times[tx],
      coinbase: this.coinbases[tx] !== 0,
      outputs,
      inputs,
    };
  }

  /** The tx of the account each input spends a coin of, -1 if none. */
  funding(): Int32Array {
    if (this.funded) return this.funded;
    const inputs = this.inStarts[this.length];
    const funded = new Int32Array(inputs);
    for (let input = 0; input < inputs; input++) funded[input] = this.findAt(this.inHashes, input * HASH_SIZE);
    this.funded = funded;
    return funded;
  }

  /** The output of a tx of an index, -1 if the account has none. */
  output(tx: number, index: number): number {
    for (let at = this.outStarts[tx]; at < this.outStarts[tx + 1]; at++) if (this.outIndexes[at] === index) return at;
    return -1;
  }

  /** The txs as updated: each changed tx in place of any it has by that hash,
   * each dropped tx removed unless changed, then the other changed txs. */
  merge(changed: readonly WalletTx[], dropped: ReadonlySet<string>): AccountTxs {
    const replaced = new Map<number, WalletTx>();
    const added: WalletTx[] = [];
    for (const tx of changed) {
      const known = this.find(tx.hash);
      if (known < 0) added.push(tx);
      else replaced.set(known, tx);
    }
    const removed = new Set<number>();
    for (const hash of dropped) {
      const known = this.find(hash);
      if (known >= 0 && !replaced.has(known)) removed.add(known);
    }

    const builder = new AccountTxsBuilder();
    for (let tx = 0; tx < this.length; tx++) {
      const replacement = replaced.get(tx);
      if (replacement) builder.push(replacement);
      else if (!removed.has(tx)) builder.copy(this, tx);
    }
    for (const tx of added) builder.push(tx);
    return builder.build();
  }
}

/** Txs as they are read, into columns. */
export class AccountTxsBuilder {
  count = 0;
  hashes = new Uint8Array(0);
  heights = new Uint32Array(0);
  positions = new Uint32Array(0);
  times = new Uint32Array(0);
  coinbases = new Uint8Array(0);
  outStarts = new Uint32Array(1);
  outIndexes = new Uint32Array(0);
  outValues = new Float64Array(0);
  inStarts = new Uint32Array(1);
  inHashes = new Uint8Array(0);
  inIndexes = new Uint32Array(0);
  inValues = new Float64Array(0);
  private outputs = 0;
  private inputs = 0;

  /** Starts a tx, its hash held at an offset of bytes. */
  begin(bytes: Uint8Array, at: number, height: number | null, position: number, time: number, coinbase: boolean): void {
    const tx = this.count++;
    this.hashes = grow(this.hashes, this.count * HASH_SIZE);
    this.hashes.set(bytes.subarray(at, at + HASH_SIZE), tx * HASH_SIZE);
    this.heights = grow(this.heights, this.count);
    this.heights[tx] = height ?? UNCONFIRMED;
    this.positions = grow(this.positions, this.count);
    this.positions[tx] = position;
    this.times = grow(this.times, this.count);
    this.times[tx] = time;
    this.coinbases = grow(this.coinbases, this.count);
    this.coinbases[tx] = coinbase ? 1 : 0;
    this.outStarts = grow(this.outStarts, this.count + 1);
    this.inStarts = grow(this.inStarts, this.count + 1);
    this.outStarts[this.count] = this.outputs;
    this.inStarts[this.count] = this.inputs;
  }

  output(index: number, value: number): void {
    const at = this.outputs++;
    this.outIndexes = grow(this.outIndexes, this.outputs);
    this.outValues = grow(this.outValues, this.outputs);
    this.outIndexes[at] = index;
    this.outValues[at] = value;
    this.outStarts[this.count] = this.outputs;
  }

  /** Adds an input to the tx, the hash of its coin held at an offset of bytes
   * (or written later), returning the input. */
  input(bytes: Uint8Array | null, at: number, index: number, value: number): number {
    const input = this.inputs++;
    this.inHashes = grow(this.inHashes, this.inputs * HASH_SIZE);
    if (bytes) this.inHashes.set(bytes.subarray(at, at + HASH_SIZE), input * HASH_SIZE);
    this.inIndexes = grow(this.inIndexes, this.inputs);
    this.inValues = grow(this.inValues, this.inputs);
    this.inIndexes[input] = index;
    this.inValues[input] = value;
    this.inStarts[this.count] = this.inputs;
    return input;
  }

  /** Writes the hash of a tx of the builder as the coin of an input. */
  link(input: number, tx: number): void {
    this.inHashes.set(this.hashes.subarray(tx * HASH_SIZE, (tx + 1) * HASH_SIZE), input * HASH_SIZE);
  }

  push(tx: WalletTx): void {
    if (!writeHash(tx.hash, scratch, 0)) throw new RangeError(`Invalid tx hash ${tx.hash}.`);
    this.begin(scratch, 0, tx.height, tx.position, tx.time, tx.coinbase);
    for (const output of tx.outputs) this.output(output.index, output.value);
    for (const input of tx.inputs) {
      if (!writeHash(input.hash, scratch, 0)) throw new RangeError(`Invalid coin hash ${input.hash}.`);
      this.input(scratch, 0, input.index, input.value);
    }
  }

  copy(from: AccountTxs, tx: number): void {
    this.begin(from.hashes, tx * HASH_SIZE, from.height(tx), from.positions[tx], from.times[tx], from.coinbases[tx] !== 0);
    for (let at = from.outStarts[tx]; at < from.outStarts[tx + 1]; at++) this.output(from.outIndexes[at], from.outValues[at]);
    for (let at = from.inStarts[tx]; at < from.inStarts[tx + 1]; at++)
      this.input(from.inHashes, at * HASH_SIZE, from.inIndexes[at], from.inValues[at]);
  }

  build(): AccountTxs {
    return new AccountTxs(this);
  }
}
