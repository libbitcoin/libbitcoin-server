import { useEffect, useState, useSyncExternalStore, type ReactNode } from 'react';
import { Spinner } from '@/components/spinner';
import { ErrorPanel } from '@/components/error-notice';
import { Link } from 'react-router-dom';
import { FitHash } from '@/components/fit-hash';
import { HashrateChart } from '@/components/hashrate-chart';
import {
  DEFAULT_SERVICE,
  MiningSettings,
  protocolName,
  serviceOf,
  type PageSettings,
  type ServiceSettings,
} from '@/components/mining-settings';
import { AddressQRCode } from '@/components/qr-code';
import { addressToScript, isAddress } from '@/lib/api/providers/libbitcoin-mapper';
import { useBlockHeader, useServerConfiguration } from '@/lib/hooks/useBlockchainData';
import { useNow } from '@/lib/hooks/useNow';
import { usePageTitle } from '@/lib/hooks/usePageTitle';
import {
  isPrompted,
  isTemplate,
  miner,
  type MinerProtocol,
  type MinerSettings,
  type MinerState,
  type Share,
} from '@/lib/mining/miner';
import {
  formatDifficulty,
  formatDuration,
  formatHashrate,
  formatShortRelativeTime,
  shareSeconds,
} from '@/lib/mining/format';
import { gpuRefusal } from '@/lib/mining/scan-gpu';
import { formatInteger } from '@/lib/utils/format';
import { addressPath, blockByHashPath, templatePath } from '@/lib/utils/routes';
import { serviceSocketUrl } from '@/lib/utils/services';
import { HEADER_ACTION, PAGE_LABEL, PAGE_SUBTITLE, PAGE_TITLE, TABLE_FRAME, TABLE_HEADER } from '@/lib/utils/styles';

const LINK = 'text-accent hover:text-accentSecondary';

const STORAGE_KEY = 'libbitcoin.miner';

const PROTOCOLS: MinerProtocol[] = ['v1', 'v2', 'sl', 'bitcoind', 'btcd'];

// A share is expected slower than this, in seconds, before a warning shows.
const SLOW = 60 * 60;

function cores(): number {
  return Math.max(1, globalThis.navigator?.hardwareConcurrency || 2);
}

// Browsers report at most one Windows processor group (64), so threads may
// exceed the reported cores.
function maximumThreads(): number {
  return 2 * cores();
}

function defaults(): PageSettings {
  return {
    ...DEFAULT_SERVICE,
    threads: Math.max(1, cores() - 1),
    address: '',
    tag: '',
    protocol: 'v1',
    services: {},
  };
}

// The selected protocol of the tab, else the one last selected in any tab.
const PROTOCOL_KEY = `${STORAGE_KEY}.protocol`;

// Whether to mine on the graphics chip, of the browser for every protocol.
const GPU_KEY = `${STORAGE_KEY}.gpu`;

function serviceKey(protocol: MinerProtocol): string {
  return `${STORAGE_KEY}.${protocol}`;
}

// Settings are a convenience, mining works without them.
function read(storage: () => Storage, key: string): unknown {
  try {
    return JSON.parse(storage().getItem(key) ?? 'null');
  } catch {
    return null;
  }
}

function write(storage: () => Storage, key: string, value: unknown) {
  try {
    storage().setItem(key, JSON.stringify(value));
  } catch {
    // Settings are a convenience, mining works without them.
  }
}

const local = () => globalThis.localStorage;
const session = () => globalThis.sessionStorage;

function toProtocol(value: unknown): MinerProtocol | undefined {
  return PROTOCOLS.find((protocol) => protocol === value);
}

// Threads may be 0 where the graphics chip mines.
function toThreads(value: unknown, fallback: number): number {
  return typeof value === 'number' && value >= 0 ? Math.min(value, maximumThreads()) : fallback;
}

// The settings of a protocol, with those not saved from the fallback.
function loadService(value: unknown, fallback: ServiceSettings): ServiceSettings | undefined {
  if (!value || typeof value !== 'object') return undefined;
  const saved = value as Partial<ServiceSettings>;
  return {
    url: typeof saved.url === 'string' ? saved.url : fallback.url,
    worker: typeof saved.worker === 'string' && saved.worker ? saved.worker : fallback.worker,
    password: typeof saved.password === 'string' ? saved.password : fallback.password,
    address: typeof saved.address === 'string' ? saved.address : fallback.address,
    tag: typeof saved.tag === 'string' ? saved.tag : fallback.tag,
    threads: toThreads(saved.threads, fallback.threads),
  };
}

// The settings of each protocol are saved apart. Settings saved before that
// (one object for all protocols) are taken as those of each protocol.
function loadServices(): PageSettings['services'] {
  const legacy = (read(local, STORAGE_KEY) ?? {}) as Partial<PageSettings>;
  const shared = loadService(legacy, serviceOf(defaults())) ?? serviceOf(defaults());
  const services: PageSettings['services'] = {};
  for (const protocol of PROTOCOLS) {
    const saved = read(local, serviceKey(protocol));
    const service =
      loadService(saved, shared) ??
      loadService(legacy.services?.[protocol], shared) ??
      (protocol === toProtocol(legacy.protocol) ? shared : undefined);
    if (service) services[protocol] = service;
  }
  return services;
}

function load(): PageSettings {
  const services = loadServices();
  const protocol =
    toProtocol(read(session, PROTOCOL_KEY)) ??
    toProtocol(read(local, PROTOCOL_KEY)) ??
    toProtocol((read(local, STORAGE_KEY) as Partial<PageSettings> | null)?.protocol) ??
    'v1';
  const gpu = read(local, GPU_KEY) === true;
  const loaded = { ...defaults(), ...services[protocol], protocol, services, gpu };
  return gpu ? loaded : { ...loaded, threads: Math.max(1, loaded.threads) };
}

// Saves the settings of the selected protocol only, so a tab mining another
// protocol is not overwritten.
function save(settings: PageSettings) {
  const protocol = settings.protocol ?? 'v1';
  write(local, serviceKey(protocol), serviceOf(settings));
  write(local, PROTOCOL_KEY, protocol);
  write(session, PROTOCOL_KEY, protocol);
  write(local, GPU_KEY, settings.gpu === true);
}

// Mines the node's block templates in this browser, as a client of its stratum
// v1, v2 or local service, or of the templates of its bitcoind or btcd service, each
// over a websocket. Mining continues across page navigation.
export function WebMinerPage() {
  usePageTitle('Web Miner');
  const state = useSyncExternalStore(miner.subscribe, miner.getSnapshot, miner.getSnapshot);
  const [settings, setSettings] = useState<PageSettings>(load);
  const configuration = useServerConfiguration().data;
  // Protocols other than stratum v1 are chosen only where the node advertises
  // them.
  const server = configuration?.server;
  const services = {
    v1: server?.stratum_v1,
    v2: server?.stratum_v2,
    sl: server?.stratum_sl,
    bitcoind: server?.bitcoind,
    btcd: server?.btcd,
  };
  const protocols = PROTOCOLS.filter((value) => value === 'v1' || services[value] !== undefined);
  const protocol = protocols.find((value) => value === settings.protocol) ?? 'v1';
  // The miner allocates the reward of a template, or of a stratum local
  // service that takes miner outputs, and tags one that takes its graffiti.
  const allocates = (value: MinerProtocol) =>
    isTemplate(value) || (value === 'sl' && (services.sl?.miner_outputs ?? 0) > 0);
  const tags = (value: MinerProtocol) =>
    isTemplate(value) || (value === 'sl' && (services.sl?.graffiti_budget ?? 0) > 0);
  const owned = allocates(protocol);
  const service = services[protocol];
  const payout = owned ? undefined : service?.payout_address;
  const coinbaseTag = tags(protocol) ? undefined : service?.coinbase_tag;
  const wallet = configuration?.wallet;
  const [editing, setEditing] = useState(false);
  // Events are newer than the last tick of the clock.
  const now = Math.max(useNow(1_000), Date.now());
  const running = state.status === 'connecting' || state.status === 'waiting' || state.status === 'mining';

  // Why the graphics chip is not usable, checked as the page opens and again
  // as its settings are edited.
  const [noGpu, setNoGpu] = useState<string>();
  useEffect(() => {
    let live = true;
    void gpuRefusal().then((reason) => {
      if (live) setNoGpu(reason);
    });
    return () => {
      live = false;
    };
  }, [editing]);

  // The miner settings of the page's protocol. The node's advertised service
  // and payout take precedence over the page. A stratum identity is the
  // username where the node pays its own address, else the payout address,
  // with any username after a dot. A prompted credential is the browser's, so
  // its identity is the payout.
  const effective = (page: PageSettings): MinerSettings => {
    const chosen = protocols.find((value) => value === page.protocol) ?? 'v1';
    const each = services[chosen];
    const templated = isTemplate(chosen);
    const prompted = isPrompted(chosen);
    const pays = allocates(chosen) ? undefined : each?.payout_address;
    const address = page.address.trim();
    const named = page.worker ? `${address}.${page.worker}` : address;
    const gpu = page.gpu === true && noGpu === undefined;
    return {
      url: serviceSocketUrl(each) ?? page.url,
      worker: prompted ? (pays ? DEFAULT_SERVICE.worker : address) : pays ? page.worker : named,
      password: prompted ? '' : page.password,
      threads: gpu ? page.threads : Math.max(1, page.threads),
      gpu,
      protocol: chosen,
      payout: allocates(chosen) && wallet ? addressToScript(address, wallet)?.scriptHex : undefined,
      tag: tags(chosen) ? page.tag : undefined,
      user: templated && !prompted ? page.worker : undefined,
    };
  };

  const toggle = () => {
    if (running) miner.stop();
    else miner.start(effective(settings));
  };

  const current = effective(settings);

  // Without an advertised payout the account (or the allocated output) is the
  // payout address, which must be one of the node's network.
  const unpaid = !payout && !(wallet && isAddress(settings.address, wallet));

  // Saved settings apply to a running miner by restarting it.
  const onSave = (next: PageSettings) => {
    save(next);
    setSettings(next);
    setEditing(false);
    if (running) miner.start(effective(next));
  };

  return (
    <div className="space-y-8">
      <header className="flex flex-col gap-3 sm:flex-row sm:items-center sm:justify-between">
        <div className="min-w-0">
          <p className={PAGE_LABEL}>Mining</p>
          <h1 tabIndex={-1} className={PAGE_TITLE}>
            Web Miner
          </h1>
          <p className={PAGE_SUBTITLE}>Mines the node&apos;s block templates in this browser.</p>
        </div>
        <div className="flex flex-wrap items-center gap-3">
          <button
            type="button"
            onClick={() => {
              setSettings((current) => ({ ...current, services: loadServices() }));
              setEditing(true);
            }}
            className={`${HEADER_ACTION} disabled:cursor-not-allowed`}
          >
            <CogIcon />
            Settings
          </button>
          <button
            type="button"
            onClick={toggle}
            disabled={!running && (!current.url || !current.worker || unpaid)}
            className={`${HEADER_ACTION} disabled:cursor-not-allowed`}
          >
            {running ? 'Stop' : 'Start'}
          </button>
        </div>
      </header>

      <MinerDetail
        state={state}
        settings={current}
        address={payout ?? settings.address}
        tag={coinbaseTag ?? settings.tag}
        running={running}
        now={now}
      />

      <MiningSettings
        open={editing}
        settings={settings}
        require={(value) => {
          const each = services[value];
          return {
            url: !serviceSocketUrl(each),
            payout: allocates(value) ? undefined : each?.payout_address ?? undefined,
            tag: tags(value) ? undefined : each?.coinbase_tag ?? undefined,
            prompted: isPrompted(value),
          };
        }}
        protocols={protocols}
        noGpu={noGpu}
        wallet={wallet}
        network={configuration?.network}
        maximum={maximumThreads()}
        onSave={onSave}
        onClose={() => {
          setEditing(false);
        }}
      />
    </div>
  );
}

function gpuLabel(state: MinerState): string {
  const gpu = state.gpu;
  if (!gpu) return 'WebGPU';
  if (gpu.status === 'starting') return 'graphics chip starting';
  if (gpu.status === 'unavailable') return 'no graphics chip';
  const rate = state.gpuHashrate ? state.gpuHashrate : gpu.rate;
  return `WebGPU ${gpu.name} (${formatHashrate(rate)})`;
}

function Stat({ label, value }: { label: string; value: string }) {
  return (
    <div>
      <dt className="text-accentSecondary text-xs tracking-wide uppercase">{label}</dt>
      <dd className="text-textPrimary mt-0.5 text-xl font-semibold tabular-nums">{value}</dd>
    </div>
  );
}

function MinerDetail({
  state,
  settings,
  address,
  tag,
  running,
  now,
}: {
  state: MinerState;
  settings: MinerSettings;
  address: string;
  tag: string;
  running: boolean;
  now: number;
}) {
  const own =
    state.shareDifficulty !== undefined && state.difficulty !== undefined && state.shareDifficulty > state.difficulty;
  const perShare = shareSeconds(own ? state.shareDifficulty : state.difficulty, state.hashrate);
  const template = isTemplate(settings.protocol);
  const insecure =
    globalThis.location?.protocol === 'https:' && settings.url.trim().toLowerCase().startsWith('ws://');
  return (
    <>
      <JobPanel state={state} settings={settings} address={address} tag={tag} now={now} />

      {state.status === 'failed' && state.message && (
        <ErrorPanel title="Mining stopped" error={state.message}>
          {state.signin && <SignIn address={state.signin} settings={settings} />}
        </ErrorPanel>
      )}
      {state.status === 'connecting' && state.message && (
        <Notice title="Connection lost">{state.message}</Notice>
      )}
      {insecure && !running && (
        <Notice title="Secure websocket required">
          A page served over https can only reach a wss:// service. Bind a safe endpoint with a
          certificate and use its wss:// address.
        </Notice>
      )}
      {settings.gpu && state.gpu?.status === 'unavailable' && (
        <Notice title="No graphics chip">
          {running ? 'Mining continues on the processor threads only: ' : 'The graphics chip was not usable: '}
          {state.gpu.reason}.
        </Notice>
      )}
      {settings.gpu && state.gpu?.status === 'ready' && state.gpu.software && (
        <Notice title="Software graphics chip">
          The browser offers WebGPU only through a software stand-in that runs on the processor, so it
          adds no hashrate. On Linux, enable chrome://flags/#enable-unsafe-webgpu and
          chrome://flags/#enable-vulkan.
        </Notice>
      )}
      {state.status === 'mining' && state.hashrate > 0 && perShare > SLOW && template && (
        <Notice title="Blocks are out of reach">
          At {formatHashrate(state.hashrate)} and network difficulty {formatDifficulty(state.difficulty)}{' '}
          this browser is expected to find a block every {formatDuration(perShare)}. Block templates
          are mined to the network target, with no shares below it.
        </Notice>
      )}
      {state.status === 'mining' && state.hashrate > 0 && perShare > SLOW && !template && (
        <Notice title="Shares are out of reach">
          At {formatHashrate(state.hashrate)} and difficulty {formatDifficulty(state.difficulty)} this
          browser is expected to find a share every {formatDuration(perShare)}. The share difficulty
          never drops below the minimum difficulty of the node&apos;s stratum service.
        </Notice>
      )}

      <div className="border-accent/30 bg-surface/80 space-y-5 rounded-2xl border p-5">
        <dl className="grid grid-cols-2 gap-4 sm:grid-cols-3 lg:grid-cols-6">
          <Stat label="Hashrate" value={running ? formatHashrate(state.hashrate) : '—'} />
          <Stat
            label="Difficulty"
            value={own ? `${formatDifficulty(state.shareDifficulty)} (own)` : formatDifficulty(state.difficulty)}
          />
          <Stat
            label={template ? 'Per block' : 'Per share'}
            value={state.status === 'mining' && state.hashrate > 0 ? formatDuration(perShare) : '—'}
          />
          <Stat label="Accepted" value={formatInteger(state.accepted)} />
          <Stat label="Rejected" value={formatInteger(state.rejected)} />
          <Stat label="Blocks" value={formatInteger(state.blocks)} />
        </dl>
        <HashrateChart history={state.history} />
      </div>

      <div className="border-accent/30 bg-surface/80 rounded-2xl border p-5">
        <h3 className="text-accent mb-3 text-lg font-semibold">{template ? 'Recent blocks' : 'Recent shares'}</h3>
        {state.shares.length === 0 ? (
          <p className="text-textMuted text-sm">
            {running
              ? template
                ? 'No block found yet.'
                : 'No share found yet.'
              : template
                ? 'Start mining to submit blocks.'
                : 'Start mining to submit shares.'}
          </p>
        ) : (
          <div className={TABLE_FRAME}>
            <table className="w-full text-sm tabular-nums">
              <thead className={TABLE_HEADER}>
                <tr>
                  <th className="w-px px-4 py-3 whitespace-nowrap">Found</th>
                  <th className="hidden w-px px-4 py-3 sm:table-cell">Template</th>
                  <th className="hidden w-px px-4 py-3 sm:table-cell">Nonce</th>
                  <th className="w-px px-4 py-3 text-right">Difficulty</th>
                  <th className="hidden px-4 py-3 sm:table-cell">Hash</th>
                  <th className="w-px px-4 py-3 text-right">Result</th>
                </tr>
              </thead>
              <tbody>
                {state.shares.map((share) => (
                  <ShareRow key={share.key} share={share} now={now} />
                ))}
              </tbody>
            </table>
          </div>
        )}
      </div>
    </>
  );
}

// The current job of the miner, and the payout address its coinbase pays.
function JobPanel({
  state,
  settings,
  address,
  tag,
  now,
}: {
  state: MinerState;
  settings: MinerSettings;
  address: string;
  tag: string;
  now: number;
}) {
  const job = state.job;
  const unknown = job !== undefined && job.height === undefined;
  const previous = useBlockHeader(job?.previous ?? '', { enabled: unknown });
  const height = previous.data?.height;
  useEffect(() => {
    if (job && unknown && height !== undefined) miner.setHeight(job.previous, height + 1);
  }, [job, unknown, height]);

  return (
    <section className="grid gap-6 lg:grid-cols-[minmax(0,1fr)_auto]">
      <div className="border-accent/30 bg-surface/80 space-y-4 rounded-xl border p-6">
        <div className="min-w-0">
          <h2 className="text-accent text-lg font-semibold">{protocolName(settings.protocol)}</h2>
          <p className="text-textMuted text-sm break-all">
            <span className="font-mono">{settings.url || '—'}</span> · {formatInteger(settings.threads)} threads
            {state.simd !== undefined && <> · {state.simd ? 'WebAssembly SIMD' : 'JavaScript'}</>}
            {settings.gpu && <> · {gpuLabel(state)}</>}
          </p>
        </div>
        {job ? (
          <dl className="grid grid-cols-2 gap-4 text-sm lg:grid-cols-3">
            <Item label="Template">
              {job.height === undefined ? (
                '—'
              ) : (
                <Link to={templatePath(job.height)} className={LINK}>
                  {formatInteger(job.height)}
                </Link>
              )}
            </Item>
            <Item label="Coinbase tag">{job.tag ?? (tag || '—')}</Item>
            <Item label="Network difficulty">{formatDifficulty(job.networkDifficulty)}</Item>
            <Item label="Job">
              <span className="font-mono">{job.id}</span>
              {job.clean && (settings.protocol ?? 'v1') === 'v1' && <span className="text-textMuted"> · clean</span>}
            </Item>
            <Item label="Received">{formatShortRelativeTime(Math.floor(job.received / 1000), now)}</Item>
            <Item label="Previous block" wide>
              <Link to={blockByHashPath(job.previous)} className={`${LINK} font-mono break-all`}>
                {job.previous}
              </Link>
            </Item>
            <Item label="Payout address" wide>
              {address ? (
                <Link to={addressPath(address)} className={`${LINK} font-mono break-all`}>
                  {address}
                </Link>
              ) : (
                '—'
              )}
            </Item>
          </dl>
        ) : (
          <p className="text-textMuted text-sm">Start mining to receive a job.</p>
        )}
      </div>
      {address && (
        <Link to={addressPath(address)} className="block w-40 place-self-start" title={address}>
          <AddressQRCode value={address} />
        </Link>
      )}
    </section>
  );
}

function ShareRow({ share, now }: { share: Share; now: number }) {
  return (
    <tr className="border-accent/10 border-t">
      <td className="px-4 py-2 whitespace-nowrap">{formatShortRelativeTime(Math.floor(share.time / 1000), now)}</td>
      <td className="hidden px-4 py-2 whitespace-nowrap sm:table-cell">{share.height === undefined ? '—' : formatInteger(share.height)}</td>
      <td className="hidden px-4 py-2 font-mono sm:table-cell">{share.nonce}</td>
      <td className="px-4 py-2 text-right">{formatDifficulty(share.difficulty)}</td>
      <td
        data-fit
        className="hidden max-w-0 overflow-hidden px-4 py-2 font-mono whitespace-nowrap sm:table-cell"
        title={share.hash}
      >
        {share.block ? (
          <Link to={blockByHashPath(share.hash)} className={LINK}>
            <FitHash value={share.hash} />
          </Link>
        ) : (
          <FitHash value={share.hash} />
        )}
      </td>
      <td className="px-4 py-2 text-right whitespace-nowrap">
        <Outcome share={share} />
      </td>
    </tr>
  );
}

function Outcome({ share }: { share: Share }) {
  if (share.outcome === 'pending') return <Spinner label="Pending…" className="text-textMuted" />;
  if (share.outcome === 'unanswered') return <span className="text-amber-300">Timeout</span>;
  if (share.outcome === 'rejected') {
    const text = `Rejected${share.reason ? `: ${share.reason}` : ''}`;
    return (
      <span className="text-rose-300" title={text}>
        {text}
      </span>
    );
  }
  if (share.block) return <span className="text-emerald-300">Block</span>;
  return <span className="text-sky-300">Accepted</span>;
}

function Notice({ title, children }: { title: string; children: ReactNode }) {
  return (
    <div className="border-accentSecondary/40 bg-accentSecondary/10 text-textPrimary rounded-xl border px-4 py-3 text-sm">
      <p className="text-accent font-semibold">{title}</p>
      <p className="text-textMuted mt-1 break-words">{children}</p>
    </div>
  );
}

// Seconds between attempts to open the service's websocket while signing in.
const SIGNIN_POLL = 2;

// Signs in at a service in a popup, where the browser prompts for its
// credential, which it then sends with the service's websocket upgrade. The
// popup closes once a websocket of the service is accepted, and mining starts
// again, as it does when the popup is closed.
function signIn(address: string, settings: MinerSettings) {
  const popup = globalThis.open('', 'libbitcoin-signin', 'popup,width=480,height=360');
  if (!popup) {
    globalThis.open(address, '_blank', 'noreferrer');
    return;
  }

  // A popup left at the service from an earlier sign in is not readable.
  try {
    const note = popup.document.createElement('p');
    note.style.cssText = 'font: 14px system-ui, sans-serif; margin: 24px;';
    note.textContent = `Sign in to ${address} when the browser asks. This window closes once you are signed in.`;
    popup.document.title = 'Sign in';
    popup.document.body.replaceChildren(note);
  } catch {
    // The browser's own prompt names the service.
  }

  popup.location.href = address;

  let done = false;
  const finish = () => {
    if (done) return;
    done = true;
    clearInterval(timer);
    if (!popup.closed) popup.close();
    miner.start(settings);
  };

  const timer = setInterval(() => {
    if (popup.closed) {
      finish();
      return;
    }

    const probe = new WebSocket(settings.url);
    probe.onopen = () => {
      probe.close();
      finish();
    };
    probe.onerror = () => {
      probe.close();
    };
  }, SIGNIN_POLL * 1000);
}

// A link to sign in at a service (see signIn).
function SignIn({ address, settings }: { address: string; settings: MinerSettings }) {
  return (
    <>
      {' '}
      Sign in at{' '}
      <a
        href={address}
        target="_blank"
        rel="noreferrer"
        onClick={(event) => {
          event.preventDefault();
          signIn(address, settings);
        }}
        className="text-accent underline"
      >
        {address}
      </a>
      , then start again.
    </>
  );
}

function Item({ label, wide = false, children }: { label: string; wide?: boolean; children: ReactNode }) {
  return (
    <div className={wide ? 'col-span-full' : undefined}>
      <dt className="text-textMuted text-xs tracking-wide uppercase">{label}</dt>
      <dd className="text-textPrimary mt-1 font-medium tabular-nums">{children}</dd>
    </div>
  );
}

function CogIcon() {
  return (
    <svg viewBox="0 0 24 24" className="h-4 w-4" fill="none" stroke="currentColor" strokeWidth={1.5} aria-hidden="true">
      <path
        strokeLinecap="round"
        strokeLinejoin="round"
        d="M10.343 3.94c.09-.542.56-.94 1.11-.94h1.093c.55 0 1.02.398 1.11.94l.149.894c.07.424.384.764.78.93.398.164.855.142 1.205-.108l.737-.527a1.125 1.125 0 0 1 1.45.12l.773.774c.39.389.44 1.002.12 1.45l-.527.737c-.25.35-.272.806-.107 1.204.165.397.505.71.93.78l.893.15c.543.09.94.559.94 1.109v1.094c0 .55-.397 1.02-.94 1.11l-.894.149c-.424.07-.764.383-.929.78-.165.398-.143.854.107 1.204l.527.738c.32.447.269 1.06-.12 1.45l-.774.773a1.125 1.125 0 0 1-1.449.12l-.738-.527c-.35-.25-.806-.272-1.203-.107-.398.165-.71.505-.781.929l-.149.894c-.09.542-.56.94-1.11.94h-1.094c-.55 0-1.019-.398-1.11-.94l-.148-.894c-.071-.424-.384-.764-.781-.93-.398-.164-.854-.142-1.204.108l-.738.527c-.447.32-1.06.269-1.45-.12l-.773-.774a1.125 1.125 0 0 1-.12-1.45l.527-.737c.25-.35.272-.806.108-1.204-.165-.397-.506-.71-.93-.78l-.894-.15c-.542-.09-.94-.56-.94-1.109v-1.094c0-.55.398-1.02.94-1.11l.894-.149c.424-.07.765-.383.93-.78.165-.398.143-.854-.108-1.204l-.526-.738a1.125 1.125 0 0 1 .12-1.45l.773-.773a1.125 1.125 0 0 1 1.45-.12l.737.527c.35.25.807.272 1.204.107.397-.165.71-.505.78-.929l.15-.894Z"
      />
      <path strokeLinecap="round" strokeLinejoin="round" d="M15 12a3 3 0 1 1-6 0 3 3 0 0 1 6 0Z" />
    </svg>
  );
}
