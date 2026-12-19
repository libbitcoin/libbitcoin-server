import { useEffect, useId, useMemo, useState, useSyncExternalStore } from 'react';
import { Spinner } from '@/components/spinner';
import { ErrorPanel } from '@/components/error-notice';
import { FitHash } from '@/components/fit-hash';
import { MetricIcon } from '@/components/metric-item';
import { FleetChart, PinIcon, bandColor } from '@/components/fleet-chart';
import { HashrateChart } from '@/components/hashrate-chart';
import {
  FLEET,
  FLEET_COLORS,
  OTHER,
  assignSlots,
  canPin,
  fleetSeries,
  retain,
  type FleetSlots,
} from '@/lib/mining/fleet';
import type { AdminMiningFrame, MiningRig } from '@/lib/admin-contract';
import { copyTextToClipboard } from '@/lib/clipboard';
import { useCurrentTime } from '@/lib/use-current-time';
import { formatInteger } from '@/lib/format';
import { PAGE_SUBTITLE, PAGE_TITLE, TABLE_FRAME, TABLE_HEADER } from '@/lib/styles';
import type { WorkerMetricsStore } from '@/lib/worker-metrics-store';
import {
  formatDifficulty,
  formatDuration,
  formatHashrate,
  formatShortRelativeTime,
} from '@/lib/mining/format';

// Blocks found by the fleet, its rigs by service and the detail of the one chosen.
export function Mining({ metrics, explorer, error }: {
  metrics: Pick<WorkerMetricsStore, 'subscribeMining' | 'getMining'>;
  explorer?: string;
  error?: string | null;
}) {
  const mining = useSyncExternalStore(metrics.subscribeMining, metrics.getMining, metrics.getMining);
  const [chosen, setChosen] = useState<string>();
  const [pinned, setPinned] = useState<ReadonlySet<string>>(new Set());
  const [hidden, setHidden] = useState<ReadonlySet<string>>(new Set());
  const [focus, setFocus] = useState<string | null>(null);
  const now = useCurrentTime();
  const rigs = useMemo(() => mining?.rigs ?? [], [mining]);
  const rig = rigs.find((entry) => entry.id === chosen) ?? rigs.at(0);
  const fleet = rigs.reduce((sum, entry) => sum + entry.hashrate, 0);
  // The list is by hashrate: services by their total, rigs within each.
  const ranked = [...rigs].sort((a, b) => b.hashrate - a.hashrate || a.id.localeCompare(b.id));
  const totals = new Map<string, number>();
  for (const entry of rigs) totals.set(entry.service, (totals.get(entry.service) ?? 0) + entry.hashrate);
  const services = [...totals.keys()].sort(
    (a, b) => (totals.get(b) ?? 0) - (totals.get(a) ?? 0) || a.localeCompare(b)
  );

  // Only a fresh snapshot can confirm that a rig has left.
  const available = mining !== null;
  useEffect(() => {
    if (!available) {
      setFocus(null);
      return;
    }
    setPinned((current) => retain(current, rigs));
    setHidden((current) => retain(current, rigs));
  }, [available, rigs]);

  // Slots persist across frames, so a rig keeps its color while connected.
  const [previous, setPrevious] = useState<FleetSlots>({});
  const slots = useMemo(
    () => (available ? assignSlots(previous, rigs, pinned) : previous),
    [available, previous, rigs, pinned]
  );
  if (slots !== previous) setPrevious(slots);
  const series = useMemo(() => fleetSeries(rigs, slots, hidden), [rigs, slots, hidden]);
  const names = useMemo(() => new Map(rigs.map((entry) => [entry.id, rigName(entry)])), [rigs]);
  const colors = Object.keys(slots).length;
  const toggle = (set: ReadonlySet<string>, key: string) => {
    const next = new Set(set);
    if (!next.delete(key)) next.add(key);
    return next;
  };

  return (
    <div className="space-y-8">
      <header className="flex flex-wrap items-end justify-between gap-4">
        <div>
          <h1 className={PAGE_TITLE}>Mining</h1>
          <p className={PAGE_SUBTITLE}>The rigs of the node&apos;s mining services.</p>
        </div>
        {mining && (
          <p className="text-textMuted text-sm">
            Fleet <strong className="text-textPrimary text-lg tabular-nums">{formatHashrate(fleet)}</strong> ·{' '}
            {formatInteger(rigs.length)} active
          </p>
        )}
      </header>

      {mining && mining.blocks.length > 0 && (
        <Blocks blocks={mining.blocks} names={names} now={now} explorer={explorer} />
      )}

      {!mining && error ? (
        <ErrorPanel title="Mining feed unavailable" error={error} />
      ) : rigs.length === 0 ? (
        <p className="border-accent/30 bg-surface/80 text-textMuted rounded-2xl border p-5 text-sm">
          {mining ? 'No miners connected.' : <Spinner label="Waiting for the mining feed…" />}
        </p>
      ) : (
        <>
          <section
            aria-labelledby="fleet-hashrate-title"
            className="border-accent/30 bg-surface/80 space-y-2 rounded-2xl border p-5"
          >
            <div>
              <h2 id="fleet-hashrate-title" className="text-accent text-lg font-semibold">
                Fleet hashrate
              </h2>
              <p className="text-textMuted text-sm">
                {colors < rigs.length
                  ? `The ${String(FLEET_COLORS)} largest or pinned rigs in color, the other ${String(rigs.length - colors)} summed.`
                  : 'Each rig in color, stacked to the fleet.'}
              </p>
            </div>
            <FleetChart series={series} names={names} hidden={hidden} focus={focus} onFocus={setFocus} />
          </section>

          <div className="flex flex-wrap items-start gap-6">
            <nav
              aria-labelledby="mining-rigs-title"
              className="border-accent/30 bg-surface/80 flex min-w-0 flex-[1_1_380px] flex-col gap-1 rounded-2xl border p-2"
            >
              <h2 id="mining-rigs-title" className="text-accent px-3 pt-3 pb-1 text-lg font-semibold">
                Rigs
              </h2>
              <SeriesRow
                label="Fleet"
                detail={`${String(rigs.length)} rigs`}
                color="var(--theme-text-primary)"
                rate={formatHashrate(fleet)}
                visible={!hidden.has(FLEET)}
                onHide={() => {
                  setHidden((current) => toggle(current, FLEET));
                }}
              />
              {series.others > 0 && (
                <SeriesRow
                  label="Other"
                  detail={`${String(series.others)} rigs`}
                  color="var(--theme-text-muted)"
                  rate={formatHashrate(
                    rigs
                      .filter((entry) => !Object.hasOwn(slots, entry.id) && !hidden.has(entry.id))
                      .reduce((sum, entry) => sum + entry.hashrate, 0)
                  )}
                  dimmed={focus !== null && focus !== OTHER}
                  onFocus={(on) => {
                    setFocus(on ? OTHER : null);
                  }}
                  visible={!hidden.has(OTHER)}
                  onHide={() => {
                    setHidden((current) => toggle(current, OTHER));
                  }}
                />
              )}
              {services.map((service) => (
                <div key={service} className="flex flex-col gap-1">
                  <p className="text-accentSecondary px-3 pt-2 pb-1 text-xs tracking-wide uppercase">{service}</p>
                  {ranked
                    .filter((entry) => entry.service === service)
                    .map((entry) => {
                      const slot = Object.hasOwn(slots, entry.id) ? slots[entry.id] : undefined;
                      const key = slot === undefined ? OTHER : entry.id;
                      const isPinned = pinned.has(entry.id);
                      return (
                        <RigRow
                          key={entry.id}
                          dot={rigDot(entry)}
                          color={bandColor(slot)}
                          current={rig?.id === entry.id}
                          dimmed={hidden.has(entry.id) || (focus !== null && focus !== key)}
                          onClick={() => {
                            setChosen(entry.id);
                          }}
                          onFocus={(on) => {
                            setFocus(on ? key : null);
                          }}
                          name={rigName(entry)}
                          detail={`${entry.client || 'unknown client'} · ${entry.transport}${slot === undefined ? ' · in other' : ''}`}
                          rate={formatHashrate(entry.hashrate)}
                          pinned={isPinned}
                          pinnable={canPin(entry.id, slots, pinned)}
                          onPin={() => {
                            setPinned((current) => toggle(current, entry.id));
                          }}
                          visible={!hidden.has(entry.id)}
                          onHide={() => {
                            setHidden((current) => toggle(current, entry.id));
                          }}
                        />
                      );
                    })}
                </div>
              ))}
            </nav>

            <section className="min-w-0 flex-[999_1_560px] space-y-4">
              {rig && <RigDetail rig={rig} now={now} />}
            </section>
          </div>
        </>
      )}
    </div>
  );
}

// The color of a share result: accepted blue, submitted green, an invalid
// share (a fault) red, and any other rejection amber.
function resultColor(result: string): string {
  if (result === 'accepted') return 'text-sky-300';
  if (result === 'submitted') return 'text-emerald-300';
  return result === 'invalid' ? 'text-rose-300' : 'text-amber-300';
}

// The status of a rig, green once it has submitted a block, else as its
// most recent share.
function rigDot(rig: MiningRig): string {
  if (rig.blocks > 0) return 'bg-emerald-300';
  const result = rig.shares[0]?.result ?? 'accepted';
  if (result === 'accepted' || result === 'submitted') return 'bg-sky-300';
  return result === 'invalid' ? 'bg-rose-300' : 'bg-amber-300';
}

// The workers of a rig, or its address without any.
function rigName(rig: MiningRig): string {
  return rig.workers.length > 0 ? rig.workers.join(', ') : rig.address;
}

function EyeIcon({ open }: { open: boolean }) {
  return (
    <svg
      width={16}
      height={16}
      viewBox="0 0 24 24"
      fill="none"
      stroke="currentColor"
      strokeWidth={2}
      strokeLinecap="round"
      strokeLinejoin="round"
      aria-hidden
    >
      {open ? (
        <>
          <path d="M2 12s3.5-7 10-7 10 7 10 7-3.5 7-10 7S2 12 2 12z" />
          <circle cx="12" cy="12" r="3" />
        </>
      ) : (
        <>
          <path d="M3 3l18 18" />
          <path d="M10.6 5.1A10.9 10.9 0 0 1 12 5c6.5 0 10 7 10 7a17.6 17.6 0 0 1-3.2 4.2" />
          <path d="M6.6 6.6C3.9 8.3 2 12 2 12s3.5 7 10 7a9.7 9.7 0 0 0 5.4-1.6" />
        </>
      )}
    </svg>
  );
}

const ICON_BUTTON = 'flex h-8 w-8 shrink-0 items-center justify-center rounded-lg border transition';

// A summed series of the fleet chart (the fleet, or other), laid out as a
// rig: its name in its chart color, its detail and rate, and a button to
// hide it from the chart.
function SeriesRow({
  label,
  detail,
  color,
  rate,
  dimmed = false,
  onFocus,
  visible,
  onHide,
}: {
  label: string;
  detail: string;
  color: string;
  rate: string;
  dimmed?: boolean;
  onFocus?: (on: boolean) => void;
  visible: boolean;
  onHide: () => void;
}) {
  return (
    <div
      onMouseEnter={() => onFocus?.(true)}
      onMouseLeave={() => onFocus?.(false)}
      className={`flex items-center gap-2 rounded-xl border border-transparent py-1 pr-1.5 pl-3 transition ${dimmed ? 'opacity-50' : ''}`}
    >
      <span className="flex min-w-0 flex-1 items-center gap-3 py-1.5">
        <span className="h-2.5 w-2.5 shrink-0" aria-hidden />
        <span className="min-w-0 flex-1">
          <span
            className={`block truncate font-semibold ${visible ? '' : 'line-through opacity-50'}`}
            style={{ color }}
          >
            {label}
          </span>
          <span className="text-textMuted block truncate text-xs">{detail}</span>
        </span>
        <span className="text-textPrimary text-sm font-medium whitespace-nowrap tabular-nums">{rate}</span>
      </span>
      <span className="h-8 w-8 shrink-0" aria-hidden />
      <button
        type="button"
        onClick={onHide}
        aria-pressed={!visible}
        aria-label={visible ? `Hide ${label} from the fleet chart` : `Show ${label} in the fleet chart`}
        title={visible ? 'Hide from the fleet chart' : 'Show in the fleet chart'}
        className={`${ICON_BUTTON} text-textMuted hover:text-accent border-transparent`}
      >
        <EyeIcon open={visible} />
      </button>
    </div>
  );
}

// A rig of the list, its name in its chart color (the list is the chart's
// legend): its status, detail and rate (choosing it), and buttons to pin its
// color and to hide it from the fleet chart.
function RigRow({
  dot,
  color,
  current,
  dimmed,
  onClick,
  onFocus,
  name,
  detail,
  rate,
  pinned,
  pinnable,
  onPin,
  visible,
  onHide,
}: {
  dot: string;
  color: string;
  current: boolean;
  dimmed: boolean;
  onClick: () => void;
  onFocus: (on: boolean) => void;
  name: string;
  detail: string;
  rate: string;
  pinned: boolean;
  pinnable: boolean;
  onPin: () => void;
  visible: boolean;
  onHide: () => void;
}) {
  return (
    <div
      onMouseEnter={() => {
        onFocus(true);
      }}
      onMouseLeave={() => {
        onFocus(false);
      }}
      className={`flex items-center gap-2 rounded-xl border py-1 pr-1.5 pl-3 transition ${
        current ? 'border-accent/50 bg-accentSecondary/20' : 'hover:bg-accentSecondary/10 border-transparent'
      } ${dimmed ? 'opacity-50' : ''}`}
    >
      <button
        type="button"
        onClick={onClick}
        aria-current={current ? 'true' : undefined}
        className="flex min-w-0 flex-1 items-center gap-3 py-1.5 text-left"
      >
        <span className={`h-2.5 w-2.5 shrink-0 rounded-full ${dot}`} aria-hidden />
        <span className="min-w-0 flex-1">
          <span
            className={`block truncate font-semibold ${visible ? '' : 'line-through'}`}
            style={{ color }}
          >
            {name}
          </span>
          <span className="text-textMuted block truncate text-xs">{detail}</span>
        </span>
        <span className="text-textPrimary text-sm font-medium whitespace-nowrap tabular-nums">{rate}</span>
      </button>
      <button
        type="button"
        onClick={onPin}
        disabled={!pinnable}
        aria-pressed={pinned}
        aria-label={pinned ? `Unpin ${name}` : `Pin ${name} in color`}
        title={pinnable ? (pinned ? 'Unpin' : 'Pin in color') : 'All colors are pinned'}
        className={`${ICON_BUTTON} disabled:opacity-30 ${
          pinned ? 'border-accent/50 bg-accent/15 text-accent' : 'text-textMuted hover:text-accent border-transparent'
        }`}
      >
        <PinIcon />
      </button>
      <button
        type="button"
        onClick={onHide}
        aria-pressed={!visible}
        aria-label={visible ? `Hide ${name} from the fleet chart` : `Show ${name} in the fleet chart`}
        title={visible ? 'Hide from the fleet chart' : 'Show in the fleet chart'}
        className={`${ICON_BUTTON} text-textMuted hover:text-accent border-transparent`}
      >
        <EyeIcon open={visible} />
      </button>
    </div>
  );
}

function Stat({ label, value }: { label: string; value: string }) {
  return (
    <div>
      <dt className="text-accentSecondary text-xs tracking-wide uppercase">{label}</dt>
      <dd className="text-textPrimary mt-0.5 text-xl font-semibold tabular-nums">{value}</dd>
    </div>
  );
}

function Detail({
  label,
  value,
  mono = false,
  wide = false,
}: {
  label: string;
  value: string;
  mono?: boolean;
  wide?: boolean;
}) {
  return (
    <div className={`min-w-0 ${wide ? 'col-span-full' : ''}`}>
      <dt className="text-textMuted text-xs tracking-wide uppercase">{label}</dt>
      <dd className={`text-textPrimary mt-0.5 break-words ${mono ? 'font-mono' : ''}`}>{value}</dd>
    </div>
  );
}

// A template (gbt) rig submits blocks, not shares, so has no hashrate.
function isTemplate(rig: MiningRig): boolean {
  return rig.service === 'bitcoind' || rig.service === 'btcd';
}

function RigDetail({ rig, now }: { rig: MiningRig; now: number }) {
  const history = rig.history.map(([time, rate]) => ({ time, rate }));
  const template = isTemplate(rig);
  return (
    <>
      <div className="border-accent/30 bg-surface/80 space-y-5 rounded-2xl border p-5">
        <div className="min-w-0">
          <h3 className="text-accent truncate text-xl font-semibold">{rigName(rig)}</h3>
        </div>
        <dl className="grid grid-cols-2 gap-x-6 gap-y-3 text-sm sm:grid-cols-4">
          <Detail label="Service" value={rig.service} />
          <Detail label="Transport" value={rig.transport} />
          <Detail label="Address" value={rig.address} mono />
          <Detail label="Connected" value={`${formatDuration((now - rig.connected) / 1000)} ago`} />
          <Detail label="Client" value={rig.client || 'unknown'} wide />
        </dl>
        <dl className="grid grid-cols-2 gap-4 sm:grid-cols-3 lg:grid-cols-5">
          <Stat label="Hashrate" value={formatHashrate(rig.hashrate)} />
          <Stat label="Difficulty" value={formatDifficulty(rig.difficulty)} />
          <Stat label="Accepted" value={formatInteger(rig.accepted)} />
          <Stat label="Rejected" value={formatInteger(rig.rejected)} />
          <Stat label="Blocks" value={formatInteger(rig.blocks)} />
        </dl>
        {!template && <HashrateChart history={history} span={1800} />}
      </div>

      <div className="border-accent/30 bg-surface/80 rounded-2xl border p-5">
        <h3 className="text-accent mb-3 text-lg font-semibold">{template ? 'Recent blocks' : 'Recent shares'}</h3>
        {rig.shares.length === 0 ? (
          <p className="text-textMuted text-sm">{template ? 'No block submitted yet.' : 'No share submitted yet.'}</p>
        ) : (
          <div className={TABLE_FRAME}>
            <table className="w-full text-sm tabular-nums">
              <thead className={TABLE_HEADER}>
                <tr>
                  <th className="px-4 py-3">Found</th>
                  <th className="px-4 py-3">Template</th>
                  <th className="px-4 py-3 text-right">Difficulty</th>
                  <th className="px-4 py-3">Result</th>
                </tr>
              </thead>
              <tbody>
                {rig.shares.map((share, index) => (
                  <tr key={`${String(share.time)}-${String(index)}`} className="border-accent/10 border-t">
                    <td className="px-4 py-2 whitespace-nowrap">{formatShortRelativeTime(share.time / 1000, now)}</td>
                    <td className="px-4 py-2">{share.height === 0 ? '—' : formatInteger(share.height)}</td>
                    <td className="px-4 py-2 text-right">{formatDifficulty(share.difficulty)}</td>
                    <td className="px-4 py-2">
                      <span className={resultColor(share.result)}>
                        {share.result === 'accepted'
                          ? 'Accepted'
                          : share.result === 'submitted'
                            ? 'Block'
                            : `Rejected: ${share.result}`}
                      </span>
                    </td>
                  </tr>
                ))}
              </tbody>
            </table>
          </div>
        )}
      </div>
    </>
  );
}

function BlockDetails({
  block,
  name,
  latest,
  now,
  explorer,
}: {
  block: AdminMiningFrame['blocks'][number];
  name: string;
  latest: boolean;
  now: number;
  explorer?: string;
}) {
  const id = useId();
  const heightStyle = latest
    ? 'text-[21px] leading-snug tracking-tight max-[365px]:text-lg sm:text-[27px]'
    : 'text-accent text-base';

  // On narrow screens the hash gets its own line, with room for the copy button.
  const details = (
    <span className="grid grid-cols-[auto_auto_minmax(0,1fr)] items-center gap-x-3 gap-y-1 text-sm max-[365px]:gap-x-2 sm:text-[15px] md:grid-cols-[9rem_8rem_minmax(7rem,14%)_minmax(0,1fr)] md:gap-x-4">
      <span className={`flex items-center gap-1 font-semibold group-hover:underline ${heightStyle}`}>
        {formatInteger(block.height)}
        {explorer && <MetricIcon name="link" className="text-accent" />}
      </span>
      <span
        id={`${id}-time`}
        className="flex items-center gap-1.5 whitespace-nowrap max-sm:text-[13px] max-sm:text-textMuted max-[365px]:text-xs"
        title={new Date(block.time).toLocaleString()}
      >
        <MetricIcon name="clock" className="text-textMuted max-sm:hidden" />
        {formatShortRelativeTime(block.time / 1000, now)}
      </span>
      <span id={`${id}-rig`} className="flex min-w-0 items-center gap-1.5 max-md:justify-end">
        <span className="text-textMuted max-[365px]:sr-only">Rig</span>
        <span className="truncate font-medium" title={name}>{name}</span>
      </span>
      <span
        data-fit
        className="text-textMuted mr-8 min-w-0 overflow-hidden font-mono text-[13px]/10 whitespace-nowrap max-md:col-span-full sm:text-sm/10 md:text-right md:leading-9"
      >
        <FitHash value={block.hash} />
      </span>
    </span>
  );

  return explorer ? (
    <a
      href={`${explorer}/v1/block/hash/${encodeURIComponent(block.hash)}`}
      target="_blank"
      rel="noopener noreferrer"
      aria-label={`View block ${String(block.height)} in explorer (opens in a new tab)`}
      aria-describedby={`${id}-time ${id}-rig`}
      className="group block"
    >
      {details}
    </a>
  ) : details;
}

function Blocks({
  blocks,
  names,
  now,
  explorer,
}: {
  blocks: AdminMiningFrame['blocks'];
  names: ReadonlyMap<string, string>;
  now: number;
  explorer?: string;
}) {
  const [expanded, setExpanded] = useState(false);
  const earlier = blocks.length - 1;
  const [copy, setCopy] = useState<{
    hash: string;
    status: 'copying' | 'copied' | 'failed';
  } | null>(null);

  useEffect(() => {
    if (copy?.status !== 'copied') return;
    const timer = setTimeout(() => {
      setCopy(null);
    }, 2000);
    return () => {
      clearTimeout(timer);
    };
  }, [copy]);

  async function copyHash(hash: string) {
    setCopy({ hash, status: 'copying' });
    const copied = await copyTextToClipboard(hash);
    setCopy({ hash, status: copied ? 'copied' : 'failed' });
  }

  return (
    <section
      aria-labelledby="found-blocks-title"
      className="bg-surface rounded-2xl border border-emerald-300/40 bg-linear-to-r from-emerald-300/8 to-transparent to-55% px-4 py-3 tabular-nums sm:px-5 sm:py-4"
    >
      <div className="flex min-h-9 flex-wrap items-center justify-between gap-x-2">
        <h2 id="found-blocks-title" className="flex items-center gap-2 text-[17px] font-semibold text-emerald-300 max-[365px]:text-base sm:text-lg">
          <svg
            viewBox="0 0 32 32"
            className="size-5.5 sm:size-7"
            fill="none"
            stroke="currentColor"
            strokeWidth="1.6"
            strokeLinejoin="round"
            strokeLinecap="round"
            aria-hidden
          >
            <path d="M3 10.5 14 4l11 6.5L14 17Z" fill="currentColor" fillOpacity=".25" />
            <path d="M3 10.5V23l11 6.5L25 23V10.5M14 17v12.5" />
            <path d="M3 10.5V23l11 6.5V17Z" fill="currentColor" fillOpacity=".1" stroke="none" />
            <path d="M25.5 1v5M23 3.5h5M29.5 9v2M28.5 10h2" />
          </svg>
          Blocks found
        </h2>
        {earlier > 0 && (
          <button
            type="button"
            aria-expanded={expanded}
            aria-controls="found-blocks"
            className="text-accent flex items-center gap-1 py-2 text-[13px] underline-offset-4 hover:underline max-[365px]:text-xs sm:text-sm"
            onClick={() => {
              setExpanded(!expanded);
            }}
          >
            {expanded ? 'Hide history' : `${formatInteger(earlier)} earlier ${earlier === 1 ? 'block' : 'blocks'}`}
            <MetricIcon name="chevron" className={expanded ? 'rotate-180' : ''} />
          </button>
        )}
      </div>
      <ol id="found-blocks" className="divide-textMuted/20 mt-1 divide-y">
        {(expanded ? blocks : blocks.slice(0, 1)).map((block, index) => {
          const copied = copy?.hash === block.hash && copy.status === 'copied';
          return (
            <li key={block.hash} className="py-2 first:pt-0 last:pb-0">
              <div className="relative" title={block.hash}>
                <BlockDetails
                  block={block}
                  name={names.get(block.rig) ?? block.rig}
                  latest={index === 0}
                  now={now}
                  explorer={explorer}
                />
                <button
                  type="button"
                  aria-label={`Copy full hash of block ${String(block.height)}`}
                  title={copied ? 'Copied' : 'Copy full block hash'}
                  disabled={copy?.status === 'copying'}
                  onClick={() => {
                    void copyHash(block.hash);
                  }}
                  className="text-textMuted hover:text-accent absolute right-0 bottom-0 -mr-2 grid size-10 place-items-center rounded disabled:opacity-50 md:size-9"
                >
                  <svg
                    width="16"
                    height="16"
                    viewBox="0 0 24 24"
                    fill="none"
                    stroke="currentColor"
                    strokeWidth="2"
                    strokeLinecap="round"
                    strokeLinejoin="round"
                    aria-hidden="true"
                  >
                    {copied ? (
                      <path d="m5 12 4 4L19 6" />
                    ) : (
                      <>
                        <rect x="8" y="8" width="12" height="12" rx="2" />
                        <path d="M16 8V4H4v12h4" />
                      </>
                    )}
                  </svg>
                </button>
              </div>
            </li>
          );
        })}
      </ol>
      <div role="status" className="text-textMuted text-xs">
        {copy && (
          <p className="mt-3">
            {copy.status === 'copying' ? (
              <Spinner label="Copying block hash…" className="" />
            ) : copy.status === 'copied' ? (
              'Full block hash copied.'
            ) : (
              <>
                Could not copy. Select and copy the full hash:{' '}
                <code className="break-all select-text">{copy.hash}</code>
              </>
            )}
          </p>
        )}
      </div>
    </section>
  );
}
