import type { WorkerRequest, WorkerResponse } from './miner.worker';
import { confirm, gpuAdapter, gpuScanner, type GpuScanner } from './scan-gpu';
import { headerWork, scan, type HeaderWork, type Target } from './sha256';

// Hashes units of work on the graphics chip (WebGPU), with the requests and
// responses of the processor workers. It first checks the GPU scanner against
// the JavaScript scanner and measures its rate, then answers ready (and hashes
// from the next target), or unavailable if there is no usable graphics chip.

const scope = globalThis as unknown as {
  postMessage(message: WorkerResponse): void;
  onmessage: ((event: MessageEvent<WorkerRequest>) => void) | null;
};

// Ranges in flight on the GPU.
const FLIGHT = 2;

// Nonces per range: grown or shrunk to take about this many milliseconds, so
// the GPU stays busy without holding off the display for long.
const RANGE_MS = 10;
const RANGE_MIN = 1 << 16;
// Leave room for fast GPUs to reach the time budget; range adaptation keeps
// slower GPUs on smaller batches.
const RANGE_MAX = 1 << 26;

// Milliseconds the rate is measured before mining.
const MEASURE_MS = 500;

interface Unit {
  unit: number;
  work: HeaderWork;
  next: number;
  end: number;
  queued: number;
}

let scanner: GpuScanner | undefined;
let current: Unit | undefined;
let worked: HeaderWork | undefined;
let target: Target | undefined;
let flight = 0;
let range = RANGE_MIN;

// Scans one range of the unit, adapting the range to its time.
async function launch(unit: Unit, top: number, start: number, count: number) {
  const gpu = scanner;
  if (!gpu) return { total: 0, nonces: new Uint32Array() };
  if (worked !== unit.work) {
    gpu.setWork(unit.work);
    worked = unit.work;
  }
  const time = performance.now();
  flight++;
  try {
    return await gpu.scan(top, start, count);
  } finally {
    flight--;
    // With ranges in flight back to back, each waits on the one before.
    const each = (performance.now() - time) / FLIGHT;
    if (count === range && each < RANGE_MS / 2) range = Math.min(RANGE_MAX, range * 2);
    else if (count === range && each > RANGE_MS * 2) range = Math.max(RANGE_MIN, range / 2);
  }
}

function pump() {
  while (scanner && target && current && flight < FLIGHT && current.next < current.end) {
    const unit = current;
    const goal = target;
    const start = unit.next;
    const count = Math.min(range, unit.end - start);
    unit.next += count;
    unit.queued++;
    void launch(unit, goal[0], start, count).then(
      ({ nonces }) => {
        unit.queued--;
        confirm(unit.work, target ?? goal, nonces, (nonce) => {
          scope.postMessage({ type: 'found', unit: unit.unit, nonce });
        });
        scope.postMessage({ type: 'progress', unit: unit.unit, hashes: count, engine: 'gpu' });
        if (unit.next >= unit.end && unit.queued === 0) {
          if (current === unit) current = undefined;
          scope.postMessage({ type: 'done', unit: unit.unit });
        }
        pump();
      },
      (error: unknown) => {
        unavailable(error);
      }
    );
  }
}

function unavailable(error: unknown) {
  scanner = undefined;
  current = undefined;
  scope.postMessage({ type: 'unavailable', reason: error instanceof Error ? error.message : String(error) });
}

// Scans a fixed range with an easy target on both scanners, then measures.
async function check(gpu: GpuScanner): Promise<number> {
  const header = new Uint8Array(80).map((_, i) => (i * 29 + 5) & 0xff);
  const work = headerWork(header);
  const easy = new Uint32Array(8).fill(0xffffffff);
  easy[0] = 0x000fffff;
  gpu.setWork(work);
  const { nonces } = await gpu.scan(easy[0], 0, 1 << 18);
  const gpuFound: number[] = [];
  confirm(work, easy, nonces, (nonce) => gpuFound.push(nonce));
  const cpuFound: number[] = [];
  scan(work, easy, 0, 1 << 18, (nonce) => cpuFound.push(nonce));
  gpuFound.sort((a, b) => a - b);
  if (gpuFound.length === 0 || gpuFound.join() !== cpuFound.join()) {
    throw new Error('the graphics chip hashes differently from the processor');
  }

  // Unreachable target, so that only the rate counts.
  const unit: Unit = { unit: 0, work, next: 0, end: 2 ** 32, queued: 0 };
  const none = 0;
  let hashes = 0;
  const start = performance.now();
  const running: Promise<unknown>[] = [];
  while (performance.now() - start < MEASURE_MS) {
    while (running.length < FLIGHT) {
      const count = range;
      const from = unit.next;
      unit.next += count;
      running.push(
        launch(unit, none, from, count).then(() => {
          hashes += count;
        })
      );
    }
    await running.shift();
  }
  await Promise.all(running);
  return hashes / ((performance.now() - start) / 1000);
}

async function start() {
  try {
    const found = await gpuAdapter();
    if ('reason' in found) throw new Error(found.reason);
    const device = await found.adapter.requestDevice();
    void device.lost.then((lost) => {
      if (scanner) unavailable(new Error(`graphics chip lost: ${lost.message}`));
    });
    const gpu = await gpuScanner(device);
    scanner = gpu;
    const rate = await check(gpu);
    worked = undefined;

    // Hashing waits for a target set knowing the rate, as one set before would
    // find too many shares on a fast graphics chip.
    target = undefined;
    scope.postMessage({ type: 'ready', name: found.name, software: found.software, rate });
  } catch (error) {
    unavailable(error);
  }
}

scope.onmessage = (event) => {
  const request = event.data;
  if (request.type === 'stop') {
    current = undefined;
    return;
  }
  target = request.target;
  if (request.type === 'work') {
    current = { unit: request.unit, work: request.work, next: request.start, end: request.end, queued: 0 };
    pump();
  }
};

void start();
