import { expect, test } from 'vitest';
import { CAPACITY, confirm, gpuProgram } from '@/lib/mining/scan-gpu';
import { headerWork, hexToBytes, scan, type HeaderWork, type Target } from '@/lib/mining/sha256';

const GENESIS =
  '0100000000000000000000000000000000000000000000000000000000000000000000003ba3edfd7a7b12b27ac72c3e67768f617fc81bc3888a51323a9fb8aa4b1e5e4a29ab5f49ffff001d1dac2b7c';
const NONCE = 2083236893;

function header(seed: number): Uint8Array {
  const out = new Uint8Array(80);
  let x = (seed * 2654435761) >>> 0;
  for (let i = 0; i < 80; i++) {
    x ^= x << 13;
    x >>>= 0;
    x ^= x >>> 17;
    x ^= x << 5;
    x >>>= 0;
    out[i] = x & 0xff;
  }
  return out;
}

function target(top: number): Target {
  const out = new Uint32Array(8).fill(0xffffffff);
  out[0] = top;
  return out;
}

const swap = (x: number) => (((x << 24) | ((x & 0xff00) << 8) | ((x >>> 8) & 0xff00) | (x >>> 24)) >>> 0);

// The shader's per nonce statements as JavaScript: WGSL u32 arithmetic, with
// each value reduced to 32 bits.
const program = gpuProgram();
const javascript = (wgsl: string) => wgsl.replace(/\b(0x[0-9a-f]+|\d+)u\b/g, '$1').replace(/>>/g, '>>>');
const body = program.lines
  .map((line) => line.replace(/^\s*let (\w+) = (.*);$/, (_, name: string, expression: string) => `const ${name} = (${javascript(expression)}) >>> 0;`))
  .join('\n');
const evaluate = new Function('jb', 'n', `${body}\nreturn (${javascript(program.word)}) >>> 0;`) as (
  jb: Uint32Array,
  n: number
) => number;

// The nonces of a range that the shader would report as candidates.
function candidates(work: HeaderWork, top: number, start: number, end: number): number[] {
  const values = program.jobValues(work);
  const out: number[] = [];
  for (let nonce = start; nonce < end; nonce++) if (swap(evaluate(values, swap(nonce))) <= top) out.push(nonce);
  return out;
}

function found(work: HeaderWork, goal: Target, start: number, end: number): number[] {
  const out: number[] = [];
  scan(work, goal, start, end, (nonce) => out.push(nonce));
  return out;
}

test('gpuProgram is a compute shader of nonce dependent work only', () => {
  expect(program.code).toContain('@compute @workgroup_size(256)');
  expect(program.code).toContain(`if (slot < ${String(CAPACITY)}u)`);
  expect(program.lines.every((line) => /^ {2}let v\d+ = .*;$/.test(line))).toBe(true);
  expect(program.lines.join('\n')).not.toContain('NaN');
});

test('gpuProgram finds the genesis nonce', () => {
  const work = headerWork(hexToBytes(GENESIS));
  const goal = target(0);
  expect(candidates(work, goal[0], NONCE - 64, NONCE + 64)).toEqual([NONCE]);
  expect(found(work, goal, NONCE - 64, NONCE + 64)).toEqual([NONCE]);
});

test('gpuProgram agrees with the JavaScript scanner', () => {
  for (let seed = 1; seed <= 2; seed++) {
    const work = headerWork(header(seed));
    const top = 0x0fffffff;
    const start = seed * 1_000_003;
    const expected = found(work, target(top), start, start + 2_000);
    expect(expected.length).toBeGreaterThan(0);
    expect(candidates(work, top, start, start + 2_000)).toEqual(expected);
  }
});

test('confirm keeps the candidates at or below the whole target', () => {
  const work = headerWork(header(7));
  const easy = found(work, target(0x0fffffff), 0, 20_000);
  const goal = new Uint32Array(8);
  goal[0] = 0x0fffffff;
  const out: number[] = [];
  confirm(work, goal, Uint32Array.from(easy), (nonce) => out.push(nonce));
  expect(out.length).toBeLessThanOrEqual(easy.length);
  expect(out).toEqual(found(work, goal, 0, 20_000));
});
