import { scan, type HeaderWork, type Target } from './sha256';

// A WebGPU header scanner: one GPU invocation hashes one nonce. The compute
// shader is generated here from the SHA-256 rounds, with the same folding as
// the SIMD scanner:
//  - values fixed by SHA-256 (padding, initial state, round constants) become
//    shader constants,
//  - values fixed by the unit of work (midstate, tail) are computed here, once
//    per unit, and read by every invocation,
//  - only nonce dependent work runs on the GPU,
//  - the second hash stops after round 60, which fixes the word compared.
// Invocations whose most significant hash word is at or below that of the
// target append their nonce to a list of candidates; each candidate is
// confirmed by the JavaScript scanner.

const K = [
  0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
  0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
  0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
  0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
  0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
  0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
  0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
  0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
];
const IV = [0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19];

// Candidates kept per dispatch, beyond that only their count grows.
export const CAPACITY = 4096;

// Invocations per workgroup.
const WORKGROUP = 256;

// WebGPU flags (GPUBufferUsage, GPUMapMode), as specified.
const MAP_READ = 0x1;
const COPY_SRC = 0x4;
const COPY_DST = 0x8;
const UNIFORM = 0x40;
const STORAGE = 0x80;
const READ = 0x1;

// A value of the generated program: a constant, a value of the unit of work
// (an index into the job values), or a value per nonce (a shader variable).
type Value = { kind: 'c'; value: number } | { kind: 'j'; index: number } | { kind: 'n'; name: string };

export interface GpuProgram {
  // The WGSL compute shader.
  code: string;
  // The per nonce statements and the most significant hash word (unswapped),
  // in WGSL, for evaluating the program without a GPU.
  lines: string[];
  word: string;
  // The values of a unit of work read by the shader.
  jobValues: (work: HeaderWork) => Uint32Array;
}

export function gpuProgram(): GpuProgram {
  const steps: ((job: Uint32Array) => void)[] = [];
  const lines: string[] = [];
  // Job values 0..7 are the midstate, 8..10 the tail.
  let jobs = 11;
  let names = 0;

  const constant = (value: number): Value => ({ kind: 'c', value: value >>> 0 });
  const rank = { c: 0, j: 1, n: 2 };
  const kindOf = (values: Value[]) =>
    values.reduce<Value['kind']>((kind, value) => (rank[value.kind] > rank[kind] ? value.kind : kind), 'c');
  const number = (value: Value, job: Uint32Array) =>
    value.kind === 'c' ? value.value : value.kind === 'j' ? job[value.index] : 0;
  const wgsl = (value: Value) =>
    value.kind === 'c'
      ? `0x${value.value.toString(16)}u`
      : value.kind === 'j'
        ? `jb[${String(value.index)}]`
        : value.name;
  const job = (compute: (job: Uint32Array) => number): Value => {
    const index = jobs++;
    steps.push((values) => {
      values[index] = compute(values) >>> 0;
    });
    return { kind: 'j', index };
  };
  const variable = (expression: string): Value => {
    const name = `v${String(names++)}`;
    lines.push(`  let ${name} = ${expression};`);
    return { kind: 'n', name };
  };

  // An operation on values, folded to a constant or a job value where it can be.
  const op = (
    fixed: (...values: number[]) => number,
    expression: (...values: string[]) => string,
    ...inputs: Value[]
  ): Value => {
    const kind = kindOf(inputs);
    if (kind === 'c') return constant(fixed(...inputs.map((input) => number(input, new Uint32Array()))));
    if (kind === 'j') return job((values) => fixed(...inputs.map((input) => number(input, values))));
    return variable(expression(...inputs.map(wgsl)));
  };

  const rotate = (x: number, n: number) => ((x >>> n) | (x << (32 - n))) >>> 0;
  const rotation = (x: string, n: number) => `((${x} >> ${String(n)}u) | (${x} << ${String(32 - n)}u))`;
  const s0 = (x: Value) =>
    op(
      (x) => rotate(x, 7) ^ rotate(x, 18) ^ (x >>> 3),
      (x) => `(${rotation(x, 7)} ^ ${rotation(x, 18)} ^ (${x} >> 3u))`,
      x
    );
  const s1 = (x: Value) =>
    op(
      (x) => rotate(x, 17) ^ rotate(x, 19) ^ (x >>> 10),
      (x) => `(${rotation(x, 17)} ^ ${rotation(x, 19)} ^ (${x} >> 10u))`,
      x
    );
  const S0 = (x: Value) =>
    op(
      (x) => rotate(x, 2) ^ rotate(x, 13) ^ rotate(x, 22),
      (x) => `(${rotation(x, 2)} ^ ${rotation(x, 13)} ^ ${rotation(x, 22)})`,
      x
    );
  const S1 = (x: Value) =>
    op(
      (x) => rotate(x, 6) ^ rotate(x, 11) ^ rotate(x, 25),
      (x) => `(${rotation(x, 6)} ^ ${rotation(x, 11)} ^ ${rotation(x, 25)})`,
      x
    );
  const ch = (e: Value, f: Value, g: Value) =>
    op((e, f, g) => (e & f) ^ (~e & g), (e, f, g) => `(((${f} ^ ${g}) & ${e}) ^ ${g})`, e, f, g);
  const maj = (a: Value, b: Value, c: Value) =>
    op((a, b, c) => (a & b) ^ (a & c) ^ (b & c), (a, b, c) => `((${a} & ${b}) | (${c} & (${a} | ${b})))`, a, b, c);

  // A sum, with its constant and job value terms each folded into one.
  const add = (...values: Value[]): Value => {
    let fixed = 0;
    const known: Value[] = [];
    const nonce: Value[] = [];
    for (const value of values) {
      if (value.kind === 'c') fixed = (fixed + value.value) >>> 0;
      else (value.kind === 'j' ? known : nonce).push(value);
    }
    let part: Value | undefined;
    if (known.length) {
      part =
        known.length === 1 && !fixed
          ? known[0]
          : job((values) => known.reduce((sum, value) => sum + number(value, values), fixed));
    }
    if (!nonce.length) return part ?? constant(fixed);
    const terms = nonce.map(wgsl);
    if (part) terms.push(wgsl(part));
    else if (fixed) terms.push(wgsl(constant(fixed)));
    return terms.length === 1 ? nonce[0] : variable(terms.join(' + '));
  };

  const compress = (state: Value[], w: Value[], last: number, needA: (round: number) => boolean) => {
    for (let i = 16; i <= last; i++) w[i] = add(s1(w[i - 2]), w[i - 7], s0(w[i - 15]), w[i - 16]);
    let [a, b, c, d, e, f, g, h] = state;
    for (let i = 0; i <= last; i++) {
      const t1 = add(h, S1(e), ch(e, f, g), constant(K[i]), w[i]);
      const next = needA(i) ? add(t1, S0(a), maj(a, b, c)) : constant(0);
      h = g;
      g = f;
      f = e;
      e = add(d, t1);
      d = c;
      c = b;
      b = a;
      a = next;
    }
    return [a, b, c, d, e, f, g, h];
  };

  const mid: Value[] = [0, 1, 2, 3, 4, 5, 6, 7].map((index) => ({ kind: 'j', index }));
  const first: Value[] = [
    { kind: 'j', index: 8 },
    { kind: 'j', index: 9 },
    { kind: 'j', index: 10 },
    { kind: 'n', name: 'n' },
    constant(0x80000000),
    ...Array<Value>(10).fill(constant(0)),
    constant(640),
  ];
  const state = compress(mid, first, 63, () => true);
  const digest = state.map((value, i) => add(mid[i], value));
  const second = [...digest, constant(0x80000000), ...Array<Value>(6).fill(constant(0)), constant(256)];

  // The last word of the hash is e after round 60 (it becomes h after 63),
  // plus the initial h; a is not needed after round 57.
  const final = compress(IV.map(constant), second, 60, (round) => round <= 57);
  const word = wgsl(add(constant(IV[7]), final[4]));

  const code = `
struct Params { start: u32, top: u32, count: u32, width: u32 }
@group(0) @binding(0) var<uniform> params: Params;
@group(0) @binding(1) var<storage, read> jb: array<u32, ${String(jobs)}>;
@group(0) @binding(2) var<storage, read_write> found: array<atomic<u32>>;

fn swap(x: u32) -> u32 {
  return (x << 24u) | ((x & 0xff00u) << 8u) | ((x >> 8u) & 0xff00u) | (x >> 24u);
}

@compute @workgroup_size(${String(WORKGROUP)})
fn main(@builtin(global_invocation_id) id: vec3<u32>) {
  let index = id.x + id.y * params.width;
  if (index >= params.count) { return; }
  let nonce = params.start + index;
  let n = swap(nonce);
${lines.join('\n')}
  if (swap(${word}) <= params.top) {
    let slot = atomicAdd(&found[0], 1u);
    if (slot < ${String(CAPACITY)}u) { atomicStore(&found[slot + 1u], nonce); }
  }
}
`;

  const jobValues = (work: HeaderWork) => {
    const values = new Uint32Array(jobs);
    values.set(work.midstate, 0);
    values.set(work.tail, 8);
    for (const step of steps) step(values);
    return values;
  };

  return { code, lines, word, jobValues };
}

// The part of WebGPU used here.
interface GpuBuffer {
  size: number;
  mapAsync(mode: number): Promise<void>;
  getMappedRange(): ArrayBuffer;
  unmap(): void;
  destroy(): void;
}

interface GpuPass {
  setPipeline(pipeline: unknown): void;
  setBindGroup(index: number, group: unknown): void;
  dispatchWorkgroups(x: number, y: number): void;
  end(): void;
}

interface GpuEncoder {
  clearBuffer(buffer: GpuBuffer, offset: number, size: number): void;
  beginComputePass(): GpuPass;
  copyBufferToBuffer(source: GpuBuffer, sourceOffset: number, target: GpuBuffer, targetOffset: number, size: number): void;
  finish(): unknown;
}

export interface GpuDevice {
  limits: { maxComputeWorkgroupsPerDimension: number };
  lost: Promise<{ message: string }>;
  queue: {
    writeBuffer(buffer: GpuBuffer, offset: number, data: Uint32Array): void;
    submit(commands: unknown[]): void;
  };
  createShaderModule(descriptor: { code: string }): {
    getCompilationInfo?(): Promise<{ messages: readonly { type: string; message: string }[] }>;
  };
  createComputePipelineAsync(descriptor: {
    layout: 'auto';
    compute: { module: unknown; entryPoint: string };
  }): Promise<{ getBindGroupLayout(index: number): unknown }>;
  createBuffer(descriptor: { size: number; usage: number }): GpuBuffer;
  createBindGroup(descriptor: {
    layout: unknown;
    entries: { binding: number; resource: { buffer: GpuBuffer } }[];
  }): unknown;
  createCommandEncoder(): GpuEncoder;
  destroy(): void;
}

export interface GpuAdapter {
  isFallbackAdapter?: boolean;
  info?: { vendor?: string; architecture?: string; description?: string };
  requestDevice(): Promise<GpuDevice>;
}

// The graphics chip offered to this page, if any (WebGPU, or its compatibility
// mode where only that is offered), with its name and whether it is a software
// stand-in that runs on the processor.
export async function gpuAdapter(): Promise<
  { adapter: GpuAdapter; name: string; software: boolean } | { reason: string }
> {
  const gpu = (globalThis.navigator as { gpu?: { requestAdapter(options: object): Promise<GpuAdapter | null> } }).gpu;
  if (!gpu)
    return {
      reason: globalThis.isSecureContext
        ? 'this browser has no WebGPU'
        : 'WebGPU is offered only to a secure page, so open this page over https or as localhost',
    };
  const adapter =
    (await gpu.requestAdapter({ powerPreference: 'high-performance' })) ??
    (await gpu.requestAdapter({ featureLevel: 'compatibility', powerPreference: 'high-performance' }));
  if (!adapter)
    return {
      reason:
        'the browser offers WebGPU no graphics chip. On Linux, Chrome offers one only with ' +
        'chrome://flags/#enable-unsafe-webgpu and chrome://flags/#enable-vulkan enabled',
    };
  const info = adapter.info ?? {};
  const name = [info.vendor, info.architecture, info.description].filter(Boolean).join(' ') || 'graphics chip';
  return { adapter, name, software: adapter.isFallbackAdapter === true || info.architecture === 'swiftshader' };
}

// Why no graphics chip is usable by this page, or undefined where one is.
export async function gpuRefusal(): Promise<string | undefined> {
  try {
    const found = await gpuAdapter();
    if ('reason' in found) return found.reason;
    return found.software
      ? 'the browser offers WebGPU only a software stand-in that runs on the processor'
      : undefined;
  } catch (error) {
    return error instanceof Error ? error.message : String(error);
  }
}

export interface GpuScanner {
  // The unit of work scanned by the following ranges.
  setWork(work: HeaderWork): void;
  // Queues the nonces [start, start + count) of the current work, resolving to
  // its candidates (unordered) and how many there were.
  scan(top: number, start: number, count: number): Promise<{ total: number; nonces: Uint32Array }>;
}

// A scanner on the device, with two ranges in flight at most.
export async function gpuScanner(device: GpuDevice): Promise<GpuScanner> {
  const { code, jobValues } = gpuProgram();
  const module = device.createShaderModule({ code });
  const info = await module.getCompilationInfo?.();
  const errors = (info?.messages ?? []).filter((message) => message.type === 'error');
  if (errors.length) throw new Error(`WGSL: ${errors.map((error) => error.message).join('; ')}`);
  const pipeline = await device.createComputePipelineAsync({ layout: 'auto', compute: { module, entryPoint: 'main' } });
  const params = device.createBuffer({ size: 16, usage: UNIFORM | COPY_DST });
  const size = (CAPACITY + 1) * 4;
  const found = device.createBuffer({ size, usage: STORAGE | COPY_SRC | COPY_DST });
  const staging = [0, 1].map(() => device.createBuffer({ size, usage: MAP_READ | COPY_DST }));
  const maxX = device.limits.maxComputeWorkgroupsPerDimension;
  let jobs: GpuBuffer | undefined;
  let group: unknown;
  let flip = 0;

  return {
    setWork(work) {
      const values = jobValues(work);
      if (!jobs || jobs.size < values.byteLength) {
        jobs?.destroy();
        jobs = device.createBuffer({ size: values.byteLength, usage: STORAGE | COPY_DST });
        group = device.createBindGroup({
          layout: pipeline.getBindGroupLayout(0),
          entries: [
            { binding: 0, resource: { buffer: params } },
            { binding: 1, resource: { buffer: jobs } },
            { binding: 2, resource: { buffer: found } },
          ],
        });
      }
      device.queue.writeBuffer(jobs, 0, values);
    },
    async scan(top, start, count) {
      const groups = Math.ceil(count / WORKGROUP);
      const x = Math.min(groups, maxX);
      const y = Math.ceil(groups / x);
      device.queue.writeBuffer(params, 0, new Uint32Array([start >>> 0, top >>> 0, count, x * WORKGROUP]));
      const out = staging[flip];
      flip ^= 1;
      const encoder = device.createCommandEncoder();
      encoder.clearBuffer(found, 0, 4);
      const pass = encoder.beginComputePass();
      pass.setPipeline(pipeline);
      pass.setBindGroup(0, group);
      pass.dispatchWorkgroups(x, y);
      pass.end();
      encoder.copyBufferToBuffer(found, 0, out, 0, size);
      device.queue.submit([encoder.finish()]);
      await out.mapAsync(READ);
      const words = new Uint32Array(out.getMappedRange());
      const total = words[0];
      // Copy only the candidates, before unmapping detaches the readback.
      // Most mining batches have none; retaining all CAPACITY slots would
      // allocate and copy 16 KiB on every batch regardless.
      const nonces = words.slice(1, 1 + Math.min(total, CAPACITY));
      out.unmap();
      return { total, nonces };
    },
  };
}

// The candidates of a range that are at or below the whole target.
export function confirm(work: HeaderWork, target: Target, nonces: Uint32Array, found: (nonce: number) => void) {
  for (const nonce of nonces) scan(work, target, nonce, nonce + 1, found);
}
