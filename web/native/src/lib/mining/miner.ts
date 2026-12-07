import GpuWorker from './gpu.worker?worker&inline';
import MinerWorker from './miner.worker?worker&inline';
import type { WorkerRequest, WorkerResponse } from './miner.worker';
import { bytesToHex, headerWork, hexToBytes } from './sha256';
import {
  bitsHex,
  fromU256,
  openStandardMiningChannel,
  parseFrame,
  setupConnection,
  standardHeader,
  submitSharesStandard,
  type ServerMessage,
} from './sv2';
import {
  parseFrame as parseLocal,
  registerRequest,
  shareWeight,
  stratumJob,
  submitShare,
  templateTag,
  type Additions,
  type ServerMessage as LocalMessage,
} from './sl';
import { blockHex, EXTRANONCE_SIZE, isSignedTemplate, parseTemplate, templateJob, type Template } from './template';
import {
  bitsTarget,
  buildHeader,
  coinbaseHeight,
  coinbaseTag,
  difficultyTarget,
  extranonce,
  hashValue,
  headerHash,
  parseJob,
  previousHash,
  rateDifficulty,
  submitParams,
  suggestedDifficulty,
  targetDifficulty,
  THREAD_RATE,
  targetWords,
  withNonce,
  type Job,
} from './stratum';

export type MinerProtocol = 'v1' | 'v2' | 'sl' | 'bitcoind' | 'btcd';

// A protocol of block templates (getblocktemplate), mined to the block target.
export function isTemplate(protocol?: MinerProtocol): boolean {
  return protocol === 'bitcoind' || protocol === 'btcd';
}

/** True if the protocol's credential is prompted by the browser, which sends
 * it with the websocket upgrade, not entered. */
export function isPrompted(protocol?: MinerProtocol): boolean {
  return protocol === 'v2' || protocol === 'sl' || protocol === 'bitcoind';
}

export interface MinerSettings {
  url: string;
  worker: string;
  password: string;
  threads: number;
  protocol?: MinerProtocol;
  // The coinbase output script (hex) and tag of a template protocol.
  payout?: string;
  tag?: string;
  // The username authenticated with the password (btcd).
  user?: string;
  // Also hash on the graphics chip (WebGPU).
  gpu?: boolean;
}

// The graphics chip of a miner that uses one: its worker starting (checking
// and measuring it), hashing, or not usable for the reason given.
export type GpuState =
  | { status: 'starting' }
  | { status: 'ready'; name: string; software: boolean; rate: number }
  | { status: 'unavailable'; reason: string };

export interface HashrateSample {
  time: number;
  rate: number;
}

export type MinerStatus = 'stopped' | 'connecting' | 'waiting' | 'mining' | 'failed';

export type ShareOutcome = 'pending' | 'accepted' | 'rejected' | 'unanswered';

export interface Share {
  key: number;
  time: number;
  job: string;
  height?: number;
  nonce: string;
  hash: string;
  difficulty: number;
  block: boolean;
  outcome: ShareOutcome;
  reason?: string;
}

export interface MinerJob {
  id: string;
  height?: number;
  tag?: string;
  previous: string;
  networkDifficulty: number;
  time: number;
  clean: boolean;
  received: number;
}

export interface MinerState {
  status: MinerStatus;
  message?: string;
  // The address to sign in at, of a service that refused authorization.
  signin?: string;
  settings?: MinerSettings;
  started?: number;
  // The difficulty of the service (share, or block of a template), and the
  // share difficulty mined, higher where the service's would find more than a
  // share per second.
  difficulty?: number;
  shareDifficulty?: number;
  job?: MinerJob;
  jobs: number;
  hashrate: number;
  // True if the processor workers hash with WebAssembly SIMD, false with
  // JavaScript.
  simd?: boolean;
  gpu?: GpuState;
  // The part of the hashrate from the graphics chip.
  gpuHashrate?: number;
  history: HashrateSample[];
  hashes: number;
  accepted: number;
  rejected: number;
  blocks: number;
  shares: Share[];
}

// Shares kept for display.
const SHARES = 50;

// Seconds of hashrate kept for display, one sample per second.
const HISTORY = 300;

// Seconds of hashing averaged by the hashrate.
const WINDOW = 10;

// Nonce space of one unit of work (all of it, per extranonce2).
const NONCES = 2 ** 32;

// Seconds per share at least, at the expected hashrate: easier shares are not
// submitted, as a fast graphics chip would otherwise flood the connection (a
// harder share is valid at any share difficulty). Not for templates, which are
// mined to the block target and stop at the first block.
const SHARE_SECONDS = 1;

// Seconds a share waits for its answer before the connection is taken as lost.
const ANSWER = 30;

// Seconds before reconnecting a lost connection, doubled per attempt to a cap.
const RETRY = 5;
const RETRY_CAP = 60;

// Seconds between template requests, for changes (time, work) not polled.
const REFRESH = 30;

// Seconds between polls of the bitcoind chain height, for a new block.
const POLL = 5;

const SUBSCRIBE = 1;
const AUTHORIZE = 2;
const SUGGEST = 3;
const TEMPLATE = 4;
const RENEW = 5;
const AUTHENTICATE = 6;
const NOTIFY = 7;
const HEIGHT = 8;

const initial: MinerState = {
  status: 'stopped',
  jobs: 0,
  hashrate: 0,
  history: [],
  hashes: 0,
  accepted: 0,
  rejected: 0,
  blocks: 0,
  shares: [],
};

// The totals, shares and history of a run, kept by a restart of the same
// stratum service and worker.
export function carried(state: MinerState, settings: MinerSettings): Partial<MinerState> {
  if (
    state.settings?.url !== settings.url ||
    state.settings.worker !== settings.worker ||
    (state.settings.protocol ?? 'v1') !== (settings.protocol ?? 'v1')
  )
    return {};
  const { jobs, history, hashes, accepted, rejected, blocks, shares } = state;
  return { jobs, history, hashes, accepted, rejected, blocks, shares };
}

// A stratum v2 standard job, made current by its previous block.
interface StandardJob {
  job: number;
  height?: number;
  version: number;
  merkle: Uint8Array;
  previous: Uint8Array;
  ntime: number;
  bits: number;
}

// A unit of work: the header hashed, and what its share submits.
interface Unit {
  header: Uint8Array;
  id: string;
  bits: string;
  height?: number;
  job?: Job;
  extranonce2?: string;
  standard?: StandardJob;
  template?: Template;
  start: number;
  end: number;
}

// The rules of templates the miner can mine: its coinbase follows bip54 and
// carries the witness commitment, and a signet template is mined only if its
// challenge requires no signature.
const RULES = ['segwit', 'consensuscleanup', 'signet'];

// The fault of a template that requires a signature (a signed signet).
const SIGNED = 'This signet requires block signatures; use stratum (v1 or v2).';

// The fault of an open stratum local job without a payout address, whose
// reward the miner's outputs must allocate.
const UNPAID = 'This service pays the reward to the miner; set a payout address.';

// Stratum local jobs whose coinbase additions are kept for their shares.
const JOBS = 16;

// The user agent of the miner.
const AGENT = 'libbitcoin-web/1.0';

// The fault of a service refusing authorization.
const UNAUTHORIZED = 'Not authorized.';

// The maximum target of a standard channel, any difficulty the server sets.
const MAXIMUM_TARGET = (1n << 256n) - 1n;

// The refusal of a websocket, read from its service's http address, which
// answers a request without authorization with 401 where it is required.
async function refusal(url: string): Promise<{ message: string; signin?: string }> {
  const address = httpUrl(url);
  try {
    const response = await fetch(address);
    if (response.status === 401 || response.status === 403) {
      return { message: UNAUTHORIZED, signin: address };
    }
  } catch {
    // Unreachable, or a response that is not readable cross-origin.
  }
  return { message: `Cannot connect to ${url}.` };
}

function reason(error: unknown): string {
  if (Array.isArray(error)) return String(error[1] ?? error[0] ?? 'rejected');
  if (error && typeof error === 'object' && 'message' in error) {
    return String((error as { message: unknown }).message);
  }
  return typeof error === 'string' ? error : 'rejected';
}

function sameBytes(left: Uint8Array, right: Uint8Array): boolean {
  return left.length === right.length && left.every((value, index) => value === right[index]);
}

// The http url of a service url (ws or wss on the same port).
export function httpUrl(url: string): string {
  return url.replace(/^ws/i, 'http');
}

// The previous block hash of the job of a unit, as shown for the job.
function previousOf(unit: Unit): string | undefined {
  if (unit.standard) return bytesToHex(unit.standard.previous.slice().reverse());
  return unit.job ? previousHash(unit.job) : undefined;
}

class Miner {
  private state: MinerState = initial;
  private listeners = new Set<() => void>();
  private socket?: WebSocket;
  private template?: Template;
  // A block has been found on the template, so it is not mined further.
  private solved = false;
  // A block has been found on the previous block of this hash, so jobs on it
  // are not mined further.
  private spent?: string;
  private height?: number;
  private renewal?: ReturnType<typeof setInterval>;
  private templates = 0;
  private workers: Worker[] = [];
  private gpu?: Worker;
  // Hashes per second of the graphics chip, as measured by its worker.
  private gpuRate = 0;
  // The difficulty suggestion (stratum v1), channel (stratum v2) or
  // registration (stratum local) waits for the graphics chip to be measured.
  private suggesting = false;
  private opening = false;
  private registering = false;
  private units = new Map<number, Unit>();
  private assigned = new Map<Worker, number>();
  private unitCounter = 0;
  private extranonceCounter = 0;
  private extranonce1 = '';
  private extranonce2Size = 4;
  private job?: Job;
  // The target of the service, and the one mined.
  private serviceTarget = difficultyTarget(1);
  private target = difficultyTarget(1);
  private targetId = 0;
  private requestId = 10;
  private pending = new Map<number, { key: number; sent: number; block: boolean }>();
  // Mining is wanted (started and not stopped), so a lost connection retries.
  private wanted = false;
  // The current run has been subscribed, so a lost connection is not a fault
  // of the settings.
  private subscribed = false;
  private attempts = 0;
  private retry?: ReturnType<typeof setTimeout>;
  private shareKey = 0;
  private channel?: number;
  private standardJobs = new Map<number, { version: number; merkle: Uint8Array }>();
  // The miner's additions to the coinbase of each recent stratum local job.
  private additions = new Map<string, Additions>();
  private previous?: { job: number; previous: Uint8Array; ntime: number; bits: number };
  private standard?: StandardJob;
  private timeCounter = 0;
  // Units of the nonce space of a job issued, split among the workers.
  private slice = 0;
  private sequence = 0;
  private samples: { time: number; hashes: number; gpu: number }[] = [];
  private counted = 0;
  private gpuCounted = 0;
  private timer?: ReturnType<typeof setInterval>;
  private buffer = '';

  subscribe = (listener: () => void) => {
    this.listeners.add(listener);
    return () => {
      this.listeners.delete(listener);
    };
  };

  getSnapshot = () => this.state;

  private update(change: Partial<MinerState>) {
    this.state = { ...this.state, ...change };
    for (const listener of this.listeners) listener();
  }

  start(settings: MinerSettings) {
    this.stop();
    this.update({
      ...initial,
      ...carried(this.state, settings),
      status: 'connecting',
      signin: undefined,
      settings,
      started: Date.now(),
      gpu: settings.gpu ? { status: 'starting' } : undefined,
    });
    this.extranonceCounter = 0;
    this.slice = 0;
    this.samples = [];
    this.counted = 0;
    this.gpuCounted = 0;
    this.gpuRate = 0;
    this.wanted = true;
    this.subscribed = false;
    this.attempts = 0;
    this.connect(settings);
  }

  private connect(settings: MinerSettings) {
    this.buffer = '';
    this.channel = undefined;
    this.standardJobs.clear();
    this.additions.clear();
    this.previous = undefined;
    this.standard = undefined;
    this.template = undefined;
    this.spent = undefined;
    this.startGpu(settings);
    if (isTemplate(settings.protocol)) {
      this.connectTemplate(settings);
      return;
    }

    let socket: WebSocket;
    try {
      socket = new WebSocket(settings.url);
    } catch (error) {
      this.fail(error instanceof Error ? error.message : 'Invalid stratum URL.');
      return;
    }

    const v2 = settings.protocol === 'v2';
    const local = settings.protocol === 'sl';
    if (v2 || local) socket.binaryType = 'arraybuffer';
    this.socket = socket;
    socket.onopen = () => {
      if (local) {
        if (this.measuring()) this.registering = true;
        else this.register();
        return;
      }

      if (v2) {
        const url = new URL(settings.url);
        const port = Number(url.port) || (url.protocol === 'wss:' ? 443 : 80);
        socket.send(setupConnection(url.hostname, port, AGENT));
        return;
      }

      this.send(SUBSCRIBE, 'mining.subscribe', [AGENT]);
      this.send(AUTHORIZE, 'mining.authorize', [settings.worker, settings.password]);
    };
    socket.onmessage = (event: MessageEvent) => {
      if (typeof event.data === 'string') this.receive(event.data);
      else if (event.data instanceof ArrayBuffer) this.receiveFrame(new Uint8Array(event.data));
    };
    socket.onerror = () => {
      this.refused(socket, settings.url);
    };
    socket.onclose = (event) => {
      if (this.socket !== socket) return;
      this.lose(event.reason ? `Disconnected: ${event.reason}` : 'Disconnected by the server.');
    };

    this.clock();
  }

  private clock() {
    if (!this.timer) {
      this.timer = setInterval(() => {
        this.sample();
      }, 1000);
    }
  }

  // Templates are requested over a websocket: btcd's authenticated in band
  // and notified of each block, bitcoind's authorized by its upgrade and polled
  // for the chain height. Templates are also requested again at an interval.
  private connectTemplate(settings: MinerSettings) {
    let socket: WebSocket;
    try {
      socket = new WebSocket(settings.url);
    } catch (error) {
      this.fail(error instanceof Error ? error.message : 'Invalid service URL.');
      return;
    }

    const btcd = settings.protocol === 'btcd';
    this.socket = socket;
    socket.onopen = () => {
      if (!btcd) this.request(socket, TEMPLATE, 'getblocktemplate', [{ rules: RULES }]);
      else if (settings.password) this.request(socket, AUTHENTICATE, 'authenticate', [settings.user ?? '', settings.password]);
      else this.notify(socket);
    };
    socket.onmessage = (event: MessageEvent) => {
      if (typeof event.data === 'string') this.receiveTemplate(socket, event.data);
    };
    socket.onerror = () => {
      this.refused(socket, settings.url);
    };
    socket.onclose = (event) => {
      if (this.socket !== socket) return;
      this.lose(event.reason ? `Disconnected: ${event.reason}` : 'Disconnected by the server.');
    };

    let polls = 0;
    this.renewal = setInterval(() => {
      polls += 1;
      if (polls % (REFRESH / POLL) === 0) this.request(socket, RENEW, 'getblocktemplate', [{ rules: RULES }]);
      else if (!btcd) this.request(socket, HEIGHT, 'getmininginfo', []);
    }, POLL * 1000);
    this.clock();
  }

  // A websocket that fails is refused for authorization where the http
  // address of its service refuses so, else the service is unreachable.
  private refused(socket: WebSocket, url: string) {
    if (this.socket !== socket) return;
    this.socket = undefined;
    socket.close();
    void refusal(url).then(({ message, signin }) => {
      if (this.wanted && !this.socket) this.lose(message, signin);
    });
  }

  private notify(socket: WebSocket) {
    this.request(socket, NOTIFY, 'notifyblocks', []);
    this.request(socket, TEMPLATE, 'getblocktemplate', [{ rules: RULES }]);
  }

  private request(socket: WebSocket | undefined, id: number, method: string, params: unknown[]) {
    if (socket?.readyState === WebSocket.OPEN) socket.send(JSON.stringify({ jsonrpc: '1.0', id, method, params }));
  }

  // Each frame is one json-rpc response or notification.
  private receiveTemplate(socket: WebSocket, data: string) {
    let message: unknown;
    try {
      message = JSON.parse(data);
    } catch {
      return;
    }

    if (!message || typeof message !== 'object') return;
    const value = message as Record<string, unknown>;
    if (value.method === 'blockconnected') {
      this.request(socket, RENEW, 'getblocktemplate', [{ rules: RULES }]);
      return;
    }

    if (value.id === AUTHENTICATE) {
      if (value.error) this.fail(UNAUTHORIZED);
      else this.notify(socket);
      return;
    }

    // bitcoind "blocks" is the height of the chain top.
    if (value.id === HEIGHT) {
      const blocks = (value.result as { blocks?: unknown } | undefined)?.blocks;
      const height = this.template?.height;
      if (typeof blocks === 'number' && height !== undefined && blocks + 1 !== height)
        this.request(socket, RENEW, 'getblocktemplate', [{ rules: RULES }]);
      return;
    }

    if (value.id === NOTIFY) return;
    if (value.id === TEMPLATE || value.id === RENEW) {
      this.templated(value.id, value);
      return;
    }

    this.submitted(Number(value.id), value);
  }

  // The template of a response, else the response is a fault of the service.
  private templated(id: number, message: Record<string, unknown>): Template | undefined {
    const template = message.error ? undefined : parseTemplate(message.result);
    if (!template) {
      if (id === RENEW) return undefined;
      const refusal = reason(message.error ?? 'invalid template');
      const why = refusal === 'unauthorized' ? UNAUTHORIZED : `Template refused: ${refusal}`;
      if (this.subscribed) this.lose(why);
      else this.fail(why);
      return undefined;
    }

    if (isSignedTemplate(template)) {
      this.fail(SIGNED);
      return undefined;
    }

    this.setTemplate(template);
    return template;
  }

  // bip22: a submitted block is accepted by a null result, else its reason.
  private submitted(id: number, message: Record<string, unknown>) {
    const entry = this.pending.get(id);
    if (entry === undefined) return;
    const key = entry.key;
    this.pending.delete(id);
    const { result, error } = message;
    const accepted = !error && result === null;
    const why = typeof result === 'string' ? result : reason(error);
    this.update({
      blocks: this.state.blocks + (accepted && entry.block ? 1 : 0),
      accepted: this.state.accepted + (accepted ? 1 : 0),
      rejected: this.state.rejected + (accepted ? 0 : 1),
      shares: this.state.shares.map((share) =>
        share.key === key
          ? { ...share, outcome: accepted ? 'accepted' : 'rejected', reason: accepted ? undefined : why }
          : share
      ),
    });
  }

  private submitBlock(id: number, hex: string) {
    this.request(this.socket, id, 'submitblock', [hex]);
  }

  // A template is mined to its block target, as a job of the coinbase that
  // pays the payout script. A renewal of the same work within the refresh
  // interval keeps the current job.
  private setTemplate(template: Template) {
    const settings = this.state.settings;
    const current = this.template;
    if (
      current &&
      current.longpollid === template.longpollid &&
      current.bits === template.bits &&
      current.previous === template.previous &&
      template.time - current.time < REFRESH
    )
      return;

    this.template = template;
    this.solved = false;
    this.extranonce1 = '';
    this.extranonce2Size = EXTRANONCE_SIZE;
    this.subscribed = true;
    this.attempts = 0;
    this.setTarget(bitsTarget(template.bits));
    const id = (++this.templates).toString(16).padStart(8, '0');
    this.setJob(templateJob(template, id, settings?.payout ?? '', settings?.tag ?? ''), template.height);
  }

  stop() {
    this.wanted = false;
    if (this.retry) clearTimeout(this.retry);
    this.retry = undefined;
    this.close();
    this.unanswered();
    this.halt();
    if (this.state.status !== 'stopped' && this.state.status !== 'failed') {
      this.update({ status: 'stopped', message: undefined, hashrate: 0 });
    }
  }

  // Closes the socket of the connection.
  private close() {
    if (this.renewal) clearInterval(this.renewal);
    this.renewal = undefined;
    const socket = this.socket;
    this.socket = undefined;
    socket?.close();
  }

  // Shares awaiting an answer are given up on.
  private unanswered() {
    if (this.pending.size === 0) return;
    const keys = new Set([...this.pending.values()].map((entry) => entry.key));
    this.pending.clear();
    this.update({
      shares: this.state.shares.map((share) =>
        keys.has(share.key) ? { ...share, outcome: 'unanswered' } : share
      ),
    });
  }

  // A connection that had worked is retried while mining is wanted, a first
  // connection that fails or one refused authorization is a fault of the
  // settings.
  private lose(message: string, signin?: string) {
    if (!this.subscribed || !this.wanted || message === UNAUTHORIZED) {
      this.fail(message, signin);
      return;
    }

    this.close();
    this.unanswered();
    this.halt(false);
    const seconds = Math.min(RETRY_CAP, RETRY * 2 ** this.attempts);
    this.attempts += 1;
    this.update({
      status: 'connecting',
      message: `${message} Reconnecting in ${String(seconds)} seconds.`,
      hashrate: 0,
    });
    this.retry = setTimeout(() => {
      this.retry = undefined;
      const settings = this.state.settings;
      if (this.wanted && settings) this.connect(settings);
    }, seconds * 1000);
  }

  // Stops hashing, and the clock unless a reconnect keeps sampling.
  private halt(clock = true) {
    if (clock && this.timer) clearInterval(this.timer);
    if (clock) this.timer = undefined;
    for (const worker of this.workers) worker.terminate();
    this.workers = [];
    this.gpu?.terminate();
    this.gpu = undefined;
    // A graphics chip still starting does not start once mining has stopped.
    if (clock && this.state.gpu?.status === 'starting') this.update({ gpu: undefined });
    this.suggesting = false;
    this.opening = false;
    this.registering = false;
    this.assigned.clear();
    this.units.clear();
    this.pending.clear();
    this.job = undefined;
  }

  private fail(message: string, signin?: string) {
    this.wanted = false;
    if (this.retry) clearTimeout(this.retry);
    this.retry = undefined;
    this.close();
    this.unanswered();
    this.halt();
    this.update({ status: 'failed', message, signin, hashrate: 0 });
  }

  private send(id: number, method: string, params: unknown[]) {
    this.socket?.send(JSON.stringify({ id, method, params }));
  }

  // Messages may be split across or combined within frames, so complete json
  // values are taken from the text received, the rest kept for more. A json
  // array is a batch of messages.
  private receive(data: string) {
    this.buffer += data;
    for (const text of takeJson(this)) {
      let message: unknown;
      try {
        message = JSON.parse(text);
      } catch {
        continue;
      }
      for (const entry of Array.isArray(message) ? message : [message]) {
        if (entry && typeof entry === 'object') this.handle(entry as Record<string, unknown>);
      }
    }
  }

  // The buffer, for takeJson.
  get text(): string {
    return this.buffer;
  }

  set text(value: string) {
    this.buffer = value.length > 1_000_000 ? '' : value;
  }

  private handle(message: Record<string, unknown>) {
    const method = message.method;
    if (typeof method === 'string') {
      const params = message.params;
      if (method === 'mining.set_difficulty' && Array.isArray(params)) {
        const difficulty = Number(params[0]);
        if (difficulty > 0) this.setDifficulty(difficulty);
      } else if (method === 'mining.notify') {
        const job = parseJob(params);
        if (job) this.setJob(job);
      }
      return;
    }

    const id = Number(message.id);
    const error = message.error;
    if (id === SUBSCRIBE) {
      const result = message.result;
      if (error || !Array.isArray(result) || typeof result[1] !== 'string') {
        this.fail(`Subscribe failed: ${reason(error)}`);
        return;
      }
      this.extranonce1 = result[1];
      this.extranonce2Size = typeof result[2] === 'number' ? result[2] : 4;
      if (this.measuring()) this.suggesting = true;
      else this.suggest();
      this.subscribed = true;
      this.attempts = 0;
      if (this.state.status === 'connecting') this.update({ status: 'waiting', message: undefined });
      return;
    }

    if (id === AUTHORIZE) {
      if (error || message.result !== true) this.fail(UNAUTHORIZED);
      return;
    }

    const entry = this.pending.get(id);
    if (entry === undefined) return;
    const key = entry.key;
    this.pending.delete(id);
    const accepted = message.result === true && !error;
    this.update({
      blocks: this.state.blocks + (accepted && entry.block ? 1 : 0),
      accepted: this.state.accepted + (accepted ? 1 : 0),
      rejected: this.state.rejected + (accepted ? 0 : 1),
      shares: this.state.shares.map((share) =>
        share.key === key
          ? {
              ...share,
              outcome: accepted ? 'accepted' : 'rejected',
              reason: accepted ? undefined : reason(error),
            }
          : share
      ),
    });
  }

  private setDifficulty(difficulty: number) {
    this.setTarget(difficultyTarget(difficulty));
  }

  private setTarget(target: bigint) {
    this.serviceTarget = target;
    this.update({ difficulty: targetDifficulty(target) });
    this.retarget();
  }

  // Hashes per second expected of the processor threads and graphics chip.
  private expected(): number {
    return (this.state.settings?.threads ?? 1) * THREAD_RATE + this.gpuRate;
  }

  // Mines the service's target, or a harder one where a share protocol would
  // find more than a share per SHARE_SECONDS at the expected hashrate.
  private retarget() {
    const rate = this.expected();
    const floor =
      !isTemplate(this.state.settings?.protocol) && rate > 0
        ? difficultyTarget(rateDifficulty(rate, SHARE_SECONDS))
        : this.serviceTarget;
    this.target = floor < this.serviceTarget ? floor : this.serviceTarget;
    this.update({ shareDifficulty: targetDifficulty(this.target) });
    const words = targetWords(this.target);
    for (const worker of this.all()) this.post(worker, { type: 'target', target: words });
  }

  // The graphics chip is to be measured before its rate is given to the
  // service.
  private measuring(): boolean {
    return this.state.settings?.gpu === true && this.gpuRate === 0 && this.state.gpu?.status !== 'unavailable';
  }

  // Suggests the share difficulty found about every ten seconds by the
  // processor threads and graphics chip, so a browser need not wait out the
  // vardiff of the server.
  private suggest() {
    this.suggesting = false;
    const threads = this.state.settings?.threads ?? 1;
    this.send(SUGGEST, 'mining.suggest_difficulty', [suggestedDifficulty(threads) + rateDifficulty(this.gpuRate)]);
  }

  // Opens the stratum v2 channel at the expected hashrate.
  private open() {
    this.opening = false;
    const request = ++this.requestId;
    const frame = openStandardMiningChannel(request, this.state.settings?.worker ?? '', this.expected(), MAXIMUM_TARGET);
    this.socket?.send(frame);
  }

  // Registers the stratum local session at the expected hashrate.
  private register() {
    this.registering = false;
    this.socket?.send(registerRequest(this.state.settings?.worker ?? '', AGENT, this.expected()));
  }

  // The graphics chip worker checks and measures the chip, then hashes the
  // work assigned with the other workers.
  private startGpu(settings: MinerSettings) {
    if (!settings.gpu || this.gpu || this.state.gpu?.status === 'unavailable') return;
    this.gpu = this.spawn(new GpuWorker());
    this.update({ gpu: { status: 'starting' } });
  }

  private all(): Worker[] {
    return this.gpu ? [...this.workers, this.gpu] : this.workers;
  }

  // A stratum v2 or stratum local frame, one to each binary websocket message.
  private receiveFrame(data: Uint8Array) {
    if (this.state.settings?.protocol === 'sl') {
      const message = parseLocal(data);
      if (message) this.handleLocal(message);
      return;
    }

    const message = parseFrame(data);
    if (message) this.handleFrame(message);
  }

  // The registration is answered with the target and first job. A job is
  // mined as the stratum v1 job of the session's extranonce.
  private handleLocal(message: LocalMessage) {
    switch (message.type) {
      case 'register_response':
        if (message.status !== 'accepted') {
          this.fail(message.status === 'unauthorized' ? UNAUTHORIZED : `Worker not authorized: ${message.reason || message.status}`);
          return;
        }
        this.extranonce1 = bytesToHex(message.extranonce);
        this.subscribed = true;
        this.attempts = 0;
        if (this.state.status === 'connecting') this.update({ status: 'waiting', message: undefined });
        return;
      case 'target':
        this.targetId = message.id;
        this.setTarget(fromU256(message.target));
        return;
      case 'job': {
        const settings = this.state.settings;
        const payout = settings?.payout ? hexToBytes(settings.payout) : undefined;
        if (message.scriptSigLength === 0 && message.unallocatedSats > 0n && !payout) {
          this.fail(UNPAID);
          return;
        }
        const graffiti = new TextEncoder().encode(settings?.tag ?? '');
        const derived = stratumJob(message, hexToBytes(this.extranonce1), payout, graffiti);
        if (!derived) {
          this.fail('Job refused: its coinbase cannot hold the extranonce and additions.');
          return;
        }
        this.additions.set(derived.job.id, derived.additions);
        while (this.additions.size > JOBS) this.additions.delete(this.additions.keys().next().value ?? '');
        this.extranonce2Size = derived.rolled;
        this.setJob(derived.job, message.height, templateTag(message));
        return;
      }
      case 'share_response':
        this.answer((share) => share === message.share, message.status === 'accepted', message.reason || message.status);
        return;
      default:
        return;
    }
  }

  private handleFrame(message: ServerMessage) {
    switch (message.type) {
      case 'setup_success':
        if (this.measuring()) this.opening = true;
        else this.open();
        return;
      case 'setup_error':
        this.fail(`Setup refused: ${message.code}`);
        return;
      case 'open_success':
        this.channel = message.channel;
        this.setTarget(message.target);
        this.subscribed = true;
        this.attempts = 0;
        if (this.state.status === 'connecting') this.update({ status: 'waiting', message: undefined });
        return;
      case 'open_error':
        this.fail(`Worker not authorized: ${message.code}`);
        return;
      case 'job':
        if (message.channel !== this.channel) return;
        this.standardJobs.set(message.job, { version: message.version, merkle: message.merkle });
        if (message.ntime !== undefined && this.previous) this.activate(message.job, message.ntime);
        return;
      case 'prev_hash':
        if (message.channel !== this.channel) return;
        this.previous = { job: message.job, previous: message.previous, ntime: message.ntime, bits: message.bits };
        this.activate(message.job, message.ntime);
        return;
      case 'target':
        if (message.channel === this.channel) this.setTarget(message.target);
        return;
      case 'shares_success':
        this.answer((sequence) => sequence <= message.last, true);
        return;
      case 'shares_error':
        this.answer((sequence) => sequence === message.sequence, false, message.code);
        return;
      case 'close':
        if (message.channel === this.channel) this.lose(`Channel closed: ${message.code}`);
        return;
      default:
        return;
    }
  }

  // Shares pending by sequence are answered.
  private answer(matches: (sequence: number) => boolean, accepted: boolean, why?: string) {
    const keys = new Set<number>();
    let blocks = 0;
    for (const [sequence, entry] of this.pending) {
      if (!matches(sequence)) continue;
      keys.add(entry.key);
      if (entry.block) blocks += 1;
      this.pending.delete(sequence);
    }

    if (keys.size === 0) return;
    this.update({
      blocks: this.state.blocks + (accepted ? blocks : 0),
      accepted: this.state.accepted + (accepted ? keys.size : 0),
      rejected: this.state.rejected + (accepted ? 0 : keys.size),
      shares: this.state.shares.map((share) =>
        keys.has(share.key)
          ? { ...share, outcome: accepted ? 'accepted' : 'rejected', reason: accepted ? undefined : why }
          : share
      ),
    });
  }

  // The standard job becomes current with its previous block. A job of the
  // same header fields as the last, at a later time (as issued again for a
  // new difficulty), is searched from after the last time searched, as its
  // nonce spaces at earlier times have been.
  private activate(job: number, ntime: number) {
    const known = this.standardJobs.get(job);
    const previous = this.previous;
    if (!known || !previous) return;
    const last = this.standard;
    const same =
      last !== undefined &&
      last.version === known.version &&
      last.bits === previous.bits &&
      sameBytes(last.merkle, known.merkle) &&
      sameBytes(last.previous, previous.previous);
    const searched = this.timeCounter + (this.slice > 0 ? 1 : 0);
    const base = same ? Math.max(ntime, last.ntime + searched) : ntime;
    this.standard = { job, version: known.version, merkle: known.merkle, previous: previous.previous, ntime: base, bits: previous.bits };
    this.timeCounter = 0;
    this.slice = 0;
    this.update({
      status: 'mining',
      jobs: this.state.jobs + 1,
      job: {
        id: job.toString(16).padStart(8, '0'),
        previous: bytesToHex(previous.previous.slice().reverse()),
        networkDifficulty: targetDifficulty(bitsTarget(bitsHex(previous.bits))),
        time: ntime,
        clean: true,
        received: Date.now(),
      },
    });

    this.hire();
  }

  // Processor workers to the threads set, and every worker to the latest work.
  private hire() {
    const threads = this.state.settings?.threads ?? 1;
    while (this.workers.length < threads) this.workers.push(this.spawn(new MinerWorker()));
    for (const worker of this.all()) this.assign(worker);
  }

  // The height of the standard job, which its messages do not carry, from
  // its previous block.
  setHeight(previous: string, height: number) {
    const standard = this.standard;
    const job = this.state.job;
    if (!standard || !job || job.previous !== previous || job.height !== undefined) return;
    this.standard = { ...standard, height };
    for (const unit of this.units.values()) {
      if (unit.standard?.job === standard.job) unit.height = height;
    }

    this.update({
      job: { ...job, height },
      shares: this.state.shares.map((share) =>
        share.job === job.id && share.height === undefined ? { ...share, height } : share
      ),
    });
  }

  private setJob(job: Job, height = coinbaseHeight(job), tag = coinbaseTag(job)) {
    this.job = job;
    this.height = height;
    this.slice = 0;
    this.update({
      status: 'mining',
      jobs: this.state.jobs + 1,
      job: {
        id: job.id,
        height,
        tag,
        previous: previousHash(job),
        networkDifficulty: targetDifficulty(bitsTarget(job.bits)),
        time: Number.parseInt(job.time, 16),
        clean: job.clean,
        received: Date.now(),
      },
    });

    this.hire();
  }

  private spawn(worker: Worker): Worker {
    worker.onmessage = (event: MessageEvent<WorkerResponse>) => {
      this.fromWorker(worker, event.data);
    };
    worker.addEventListener('error', (event) => {
      if (!this.hasWorker(worker)) return;
      event.preventDefault();
      const engine = worker === this.gpu ? 'Graphics' : 'Processor';
      this.fail(`${engine} worker failed${event.message ? `: ${event.message}` : '.'}`);
    });
    worker.addEventListener('messageerror', () => {
      if (this.hasWorker(worker)) this.fail('Unable to read a mining worker message.');
    });
    return worker;
  }

  private hasWorker(worker: Worker): boolean {
    return worker === this.gpu || this.workers.includes(worker);
  }

  private post(worker: Worker, request: WorkerRequest) {
    worker.postMessage(request);
  }

  // The nonce range of the next slice of a nonce space split among workers.
  private range(): { start: number; end: number } {
    const parts = Math.max(1, this.all().length);
    const span = Math.ceil(NONCES / parts);
    const part = this.slice % parts;
    this.slice++;
    return { start: part * span, end: Math.min(NONCES, (part + 1) * span) };
  }

  // A unit of a standard job is a slice of its nonce space, at a later time
  // once the whole space at a time is issued. A job without extranonce (a
  // signed signet job) is only its nonce space, so it ends when issued.
  private unitOf(): Unit | undefined {
    if (this.spent !== undefined && this.state.job?.previous === this.spent) return undefined;
    const parts = Math.max(1, this.all().length);
    const standard = this.standard;
    if (standard) {
      const ntime = standard.ntime + this.timeCounter;
      const { start, end } = this.range();
      if (this.slice % parts === 0) this.timeCounter++;
      return {
        header: standardHeader(standard.version, standard.previous, standard.merkle, ntime, standard.bits),
        id: standard.job.toString(16).padStart(8, '0'),
        bits: bitsHex(standard.bits),
        height: standard.height,
        standard: { ...standard, ntime },
        start,
        end,
      };
    }

    const job = this.job;
    if (!job || this.solved) return undefined;
    const whole = this.extranonce2Size === 0;
    if (whole && this.slice >= parts) return undefined;
    const extranonce2 = whole ? '' : extranonce(this.extranonceCounter++, this.extranonce2Size);
    const { start, end } = whole ? this.range() : { start: 0, end: NONCES };
    return {
      header: buildHeader(job, this.extranonce1, extranonce2),
      id: job.id,
      bits: job.bits,
      height: this.height,
      job,
      extranonce2,
      template: this.template,
      start,
      end,
    };
  }

  private assign(worker: Worker) {
    const value = this.unitOf();
    if (!value) return;
    const previous = this.assigned.get(worker);
    if (previous !== undefined) this.units.delete(previous);

    const header = value.header;
    const unit = ++this.unitCounter;
    this.units.set(unit, value);
    this.assigned.set(worker, unit);
    this.post(worker, {
      type: 'work',
      unit,
      work: headerWork(header),
      target: targetWords(this.target),
      start: value.start,
      end: value.end,
    });
  }

  private fromWorker(worker: Worker, response: WorkerResponse) {
    // Terminated workers may have queued events from before a stop or restart.
    if (!this.hasWorker(worker)) return;
    if (response.type === 'progress') {
      this.counted += response.hashes;
      if (response.engine === 'gpu') this.gpuCounted += response.hashes;
      else if (this.state.simd !== (response.engine === 'simd')) this.update({ simd: response.engine === 'simd' });
      return;
    }

    if (response.type === 'ready') {
      if (worker !== this.gpu) return;
      this.gpuRate = response.rate;
      this.update({ gpu: { status: 'ready', name: response.name, software: response.software, rate: response.rate } });
      this.settled();
      return;
    }

    if (response.type === 'unavailable') {
      this.unusable(worker, response.reason);
      return;
    }

    const unit = this.units.get(response.unit);
    if (!unit) return;
    if (response.type === 'done') {
      this.assign(worker);
      return;
    }

    this.found(unit, response.nonce);
  }

  // With the rate of the graphics chip known (or none), the target is set for
  // it, which starts its hashing, and the service is given the rate.
  private settled() {
    this.retarget();
    if (this.suggesting) this.suggest();
    if (this.opening) this.open();
    if (this.registering) this.register();
  }

  // A graphics chip that cannot hash is dropped, and mining fails if it was
  // the only worker.
  private unusable(worker: Worker, reason: string) {
    if (worker !== this.gpu) return;
    worker.terminate();
    this.gpu = undefined;
    const previous = this.assigned.get(worker);
    if (previous !== undefined) this.units.delete(previous);
    this.assigned.delete(worker);
    this.update({ gpu: { status: 'unavailable', reason } });
    if ((this.state.settings?.threads ?? 1) === 0) {
      this.fail(`No graphics chip to mine with: ${reason}.`);
      return;
    }
    this.settled();
  }

  private found(unit: Unit, nonce: number) {
    const header = withNonce(unit.header, nonce);
    const value = hashValue(header);

    // Checked here too, as the target may have changed since.
    if (value > this.target) return;
    const block = value <= bitsTarget(unit.bits);

    // The workers stop on the first block of a template, until the next.
    if (unit.template) {
      if (unit.template !== this.template || this.solved) return;
      this.solved = true;
      for (const worker of this.all()) this.post(worker, { type: 'stop' });
      this.units.clear();
      this.assigned.clear();
    }

    // The workers stop on the first block of a job, until a job of the next
    // block.
    if (block && !unit.template) {
      const previous = previousOf(unit);
      if (previous === undefined || previous === this.spent) return;
      this.spent = previous;
      for (const worker of this.all()) this.post(worker, { type: 'stop' });
      this.units.clear();
      this.assigned.clear();
    }

    const key = ++this.shareKey;
    const standard = unit.standard;
    if (unit.template && unit.job && unit.extranonce2 !== undefined) {
      const id = ++this.requestId;
      this.pending.set(id, { key, sent: Date.now(), block });
      this.submitBlock(id, blockHex(header, unit.job, unit.extranonce2, unit.template));
    } else if (standard && this.channel !== undefined) {
      const sequence = ++this.sequence;
      this.pending.set(sequence, { key, sent: Date.now(), block });
      this.socket?.send(submitSharesStandard(this.channel, sequence, standard.job, nonce, standard.ntime, standard.version));
    } else if (unit.job && unit.extranonce2 !== undefined && this.state.settings?.protocol === 'sl') {
      const share = ++this.sequence & 0xff;
      const additions = this.additions.get(unit.job.id);
      this.pending.set(share, { key, sent: Date.now(), block });
      this.socket?.send(
        submitShare({
          ...additions,
          share,
          targetId: this.targetId,
          job: Number.parseInt(unit.job.id, 16),
          nonce,
          ntime: Number.parseInt(unit.job.time, 16),
          version: Number.parseInt(unit.job.version, 16),
          extranonce: hexToBytes(this.extranonce1 + unit.extranonce2),
          weight: shareWeight(unit.job, this.extranonce1, unit.extranonce2),
        })
      );
    } else if (unit.job && unit.extranonce2 !== undefined) {
      const id = ++this.requestId;
      this.pending.set(id, { key, sent: Date.now(), block });
      this.send(id, 'mining.submit', submitParams(this.state.settings?.worker ?? '', unit.job, unit.extranonce2, nonce));
    } else {
      return;
    }

    const share: Share = {
      key,
      time: Date.now(),
      job: unit.id,
      height: unit.height,
      nonce: (nonce >>> 0).toString(16).padStart(8, '0'),
      hash: headerHash(header),
      difficulty: targetDifficulty(value),
      block,
      outcome: 'pending',
    };
    this.update({
      shares: [share, ...this.state.shares].slice(0, SHARES),
    });
  }

  private sample() {
    const time = Date.now();
    for (const entry of this.pending.values()) {
      if (time - entry.sent > ANSWER * 1000) {
        this.lose(`No answer from the service for ${String(ANSWER)} seconds.`);
        return;
      }
    }

    this.samples.push({ time, hashes: this.counted, gpu: this.gpuCounted });
    while (this.samples.length > WINDOW + 1) this.samples.shift();
    const first = this.samples[0];
    const seconds = (time - first.time) / 1000;
    const hashrate = seconds > 0 ? (this.counted - first.hashes) / seconds : 0;
    const gpuHashrate = seconds > 0 ? (this.gpuCounted - first.gpu) / seconds : 0;
    const history = [...this.state.history, { time, rate: hashrate }].slice(-HISTORY);
    this.update({ hashrate, gpuHashrate, history, hashes: this.counted });
  }
}

export const miner = new Miner();

// A page kept by the browser to go back to is frozen with its connection
// open, so the miner stops as the page is hidden.
if (typeof window !== 'undefined')
  window.addEventListener('pagehide', (event) => {
    if (event.persisted) miner.stop();
  });

// Takes the complete json values (objects or arrays) from the text of the
// holder, leaving any incomplete value as its text.
export function takeJson(holder: { text: string }): string[] {
  const text = holder.text;
  const values: string[] = [];
  let depth = 0;
  let start = -1;
  let quoted = false;
  let escaped = false;
  let consumed = 0;
  for (let index = 0; index < text.length; index++) {
    const character = text[index];
    if (quoted) {
      if (escaped) escaped = false;
      else if (character === '\\') escaped = true;
      else if (character === '"') quoted = false;
      continue;
    }

    if (character === '"') {
      quoted = depth > 0;
    } else if (character === '{' || character === '[') {
      if (depth === 0) start = index;
      depth++;
    } else if (character === '}' || character === ']') {
      if (depth === 0) {
        consumed = index + 1;
        continue;
      }
      depth--;
      if (depth === 0) {
        values.push(text.slice(start, index + 1));
        consumed = index + 1;
      }
    } else if (depth === 0) {
      consumed = index + 1;
    }
  }

  holder.text = text.slice(consumed);
  return values;
}
