import { useCallback, useEffect, useId, useMemo, useState } from 'react';
import { Link } from 'react-router-dom';
import { ChevronDownIcon, ChevronLeftIcon, ChevronRightIcon } from '@heroicons/react/24/outline';
import { Spinner } from '@/components/spinner';
import { Toggle } from '@/components/toggle';
import { TxFilter, type FilterMatch } from '@/components/tx-filter';
import { useTxClasses } from '@/lib/hooks/useTxClasses';
import { TX_CLASS_GROUPS, TxClass, type TxClassKey } from '@/lib/utils/tx-classes';
import { formatInteger } from '@/lib/utils/format';
import {
  chunkRate,
  describePlacement,
  featuredTransaction,
  formatBitcoin,
  formatTemplateRate,
  RATE_CEILING,
  rateGradient,
  rateMix,
  ratePosition,
  shortHash,
  transactionRate,
  type PoolTemplates,
} from '@/lib/utils/pool-template';
import { blockVirtualSize, toPoolTemplates, type TemplateElement } from '@/lib/utils/pool-templates';
import type { HeightMode } from '@/lib/utils/template-scene';
import {
  loadHeightMode,
  loadSectionExpanded,
  loadTemplateDisplay,
  saveHeightMode,
  saveSectionExpanded,
  saveTemplateDisplay,
  type TemplateDisplay,
} from '@/lib/utils/template-settings';
import { MOVE } from '@/lib/utils/template-follow';
import { TemplateSceneView } from './template-scene-view';
import { TemplateTreemap } from './template-treemap';

const displays: Array<{ id: TemplateDisplay; label: string }> = [
  { id: '2d', label: '2D' },
  { id: '3d', label: '3D' },
  { id: '4d', label: '4D' },
];

const heights: Array<{ id: HeightMode; label: string; legend: string }> = [
  { id: 'chunk', label: 'Cluster rate', legend: 'cluster fee rate (log)' },
  { id: 'own', label: 'Own rate', legend: 'own fee rate (log)' },
  { id: 'fee', label: 'Fee', legend: 'absolute fee (log)' },
];

const ticks = [1, 2, 5, 10, 20, 50, 100, RATE_CEILING];

// A tx of the view by its index, or the coinbase, which is not of the view.
type Selection = number | 'coinbase';

// The txs of a block or template, the coinbase (if any) left out of the view.
// A tx is identified by its block position, linked when a path is given.
export function BlockViewer({
  elements,
  height,
  coinbase,
  hashes,
  positionPath,
  forceExpanded = false,
  focus,
  reservation = false,
  departing = false,
}: {
  elements: readonly TemplateElement[];
  height: number;
  coinbase: boolean;
  // The tx hashes in the order of the elements, which the filter reads.
  hashes?: readonly string[];
  positionPath?: (position: number) => string;
  forceExpanded?: boolean;
  // A request, new by its key, to select and show the tx at a position.
  focus?: { position: number; key: number };
  // The coinbase is the space reserved for it, as of a template.
  reservation?: boolean;
  // The 3D template moves out of its scene (to the left), the next pool set
  // moving in (from the right).
  departing?: boolean;
}) {
  const [expanded, setExpanded] = useState(() => forceExpanded || loadSectionExpanded('details'));
  const regionId = useId();
  const headingId = useId();
  const txs = useMemo(() => (coinbase ? elements.slice(1) : elements), [coinbase, elements]);
  const pool = useMemo(() => toPoolTemplates([txs], height), [txs, height]);
  const size = useMemo(() => blockVirtualSize(txs), [txs]);
  const [display, setDisplay] = useState(loadTemplateDisplay);
  const [mode, setMode] = useState<HeightMode>(loadHeightMode);
  const coinbaseElement = coinbase ? elements.at(0) : undefined;
  const viewHashes = useMemo(
    () => (hashes?.length === elements.length ? (coinbase ? hashes.slice(1) : hashes) : undefined),
    [hashes, elements, coinbase]
  );
  const [filter, setFilter] = useState<ReadonlySet<TxClassKey>>(() => new Set());
  const [match, setMatch] = useState<FilterMatch>('any');
  const mask = [...filter].reduce((sum, key) => sum | TxClass[key], 0);
  const classes = useTxClasses(viewHashes, expanded && mask !== 0);
  const filtered = useMemo(() => {
    if (mask === 0 || !viewHashes) return null;
    const kept = new Set<number>();
    viewHashes.forEach((hash, index) => {
      const flags = classes.flags.get(hash) ?? 0;
      if (match === 'any' ? (flags & mask) !== 0 : (flags & mask) === mask) kept.add(index);
    });
    return kept;
    // The flags are read in place, renewed as more are read.
  }, [mask, match, viewHashes, classes.flags, classes.read]);
  const filteredSize = filtered ? [...filtered].reduce((sum, index) => sum + txs[index].virtual, 0) : 0;
  const [selection, setSelection] = useState<Selection | null>(null);
  // A new height (as followed in place) starts without a selection.
  const [shown, setShown] = useState(height);
  if (shown !== height) {
    setShown(height);
    setSelection(null);
  }
  const valid =
    selection === 'coinbase'
      ? coinbaseElement !== undefined
      : selection !== null && selection < pool.transactions.length;
  const selected = valid ? selection : featuredTransaction(pool, 0);
  const viewed = typeof selected === 'number' ? selected : null;
  const current = pool.templates.at(0);
  const fees = current?.fee ?? 0;

  const select = useCallback((transaction: Selection) => {
    setSelection(transaction);
  }, []);

  useEffect(() => {
    if (!focus) return;
    const index = pool.transactions.findIndex((entry) => entry.position === focus.position);
    const transaction = focus.position === 0 && coinbaseElement ? 'coinbase' : index;
    if (transaction === -1) return;
    setSelection(transaction);
    setExpanded(true);
    requestAnimationFrame(() => {
      document.getElementById('details')?.scrollIntoView({ block: 'start', behavior: 'smooth' });
    });
    // A focus request is acted on once, when made.
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [focus?.key]);

  function updateDisplay(next: TemplateDisplay) {
    saveTemplateDisplay(next);
    setDisplay(next);
  }

  function updateMode(next: HeightMode) {
    saveHeightMode(next);
    setMode(next);
  }

  return (
    <section
      id="details"
      className="border-accent/30 bg-surface/80 scroll-mt-24 rounded-xl border"
      aria-labelledby={headingId}
    >
      <h2 id={headingId}>
        <button
          type="button"
          aria-expanded={expanded}
          aria-controls={regionId}
          onClick={() => {
            saveSectionExpanded('details', !expanded);
            setExpanded(!expanded);
          }}
          className="text-accent flex w-full items-center justify-between gap-4 rounded-xl px-6 py-4 text-left font-semibold"
        >
          Block reward
          <ChevronDownIcon
            aria-hidden="true"
            className={`h-5 w-5 shrink-0 transition-transform ${expanded ? 'rotate-180' : ''}`}
          />
        </button>
      </h2>
      <div id={regionId} hidden={!expanded}>
        {expanded && (
          <div className="border-accent/20 space-y-4 border-t p-6">
      <header className="flex flex-wrap items-end justify-end gap-4">
        <div className="flex flex-wrap gap-2 text-sm">
          {viewHashes && (
            <TxFilter groups={TX_CLASS_GROUPS} selected={filter} match={match} onChange={setFilter} onMatch={setMatch} />
          )}
          {display !== '2d' && (
            <Toggle label="Box height" options={heights} value={mode} onChange={updateMode} />
          )}
          <Toggle label="Display" options={displays} value={display} onChange={updateDisplay} />
        </div>
      </header>

      <div className="flex flex-wrap items-start gap-6">
        <div className="min-w-0 flex-[999_1_560px] space-y-3">
          {current && (
            <p className="text-textMuted text-xs tabular-nums">
              {formatInteger(current.count)} txs · {formatInteger(size)} of{' '}
              {formatInteger(pool.capacity)} vB · {formatBitcoin(current.fee)}
              {filtered &&
                ` · ${formatInteger(filtered.size)} txs · ${formatInteger(filteredSize)} vB match`}
            </p>
          )}
          {display !== '2d' ? (
            <TemplateSceneView
              pool={pool}
              template={0}
              selected={viewed}
              mode={mode}
              orbit={display === '4d'}
              onSelect={select}
              kept
              departing={departing ? MOVE : undefined}
              filtered={filtered}
            />
          ) : (
            <TemplateTreemap
              pool={pool}
              template={0}
              selected={viewed}
              onSelect={select}
              filtered={filtered}
            />
          )}
          {filtered && viewHashes && classes.read < viewHashes.length && (
            <Spinner
              label={`Classifying the block: ${formatInteger(classes.read)} of ${formatInteger(viewHashes.length)} txs…`}
            />
          )}
          <Legend
            height={display !== '2d' ? heights.find((entry) => entry.id === mode)?.legend : undefined}
          />
          <p className="text-textMuted text-sm">
            Each transaction of the block, less its coinbase, is a tile whose area is its virtual
            size and whose color is its own fee rate. In 3D each is a box, its height the measure
            chosen as box height, and 4D turns the view. Click a transaction to show it beside the view.
            The filter dims the txs of none, or not all, of the chosen classes;
            each tx is read and classified in the browser from its own bytes.
          </p>
        </div>
        <TransactionPanel
          pool={pool}
          coinbase={coinbaseElement}
          reservation={reservation}
          fees={fees}
          selected={selected}
          onSelect={select}
          positionPath={positionPath}
        />
      </div>
          </div>
        )}
      </div>
    </section>
  );
}

function Legend({ height }: { height?: string }) {
  return (
    <div className="flex max-w-sm flex-col gap-1">
      <div className="h-2.5 rounded" style={{ background: rateGradient() }} />
      <div className="text-textMuted relative h-4 text-[11px] tabular-nums">
        {ticks.map((tick) => (
          <span
            key={tick}
            className="absolute -translate-x-1/2"
            style={{ left: `${(ratePosition(tick) * 100).toFixed(1)}%` }}
          >
            {tick}
          </span>
        ))}
      </div>
      <span className="text-textMuted text-[11px]">
        Color: own fee rate, sat/vB (log), amber in a cluster{height ? ` · Height: ${height}` : ''}
      </span>
    </div>
  );
}

function TransactionPanel({
  pool,
  coinbase,
  reservation,
  fees,
  selected,
  onSelect,
  positionPath,
}: {
  pool: PoolTemplates;
  coinbase?: TemplateElement;
  reservation: boolean;
  fees: number;
  selected: Selection | null;
  onSelect: (transaction: Selection) => void;
  positionPath?: (position: number) => string;
}) {
  const [membersShown, setMembersShown] = useState(() => loadSectionExpanded('members'));
  const membersId = useId();

  // The coinbase then the txs of the view in block order, for stepping.
  const ordered = useMemo<Selection[]>(
    () => [
      ...(coinbase ? ['coinbase' as const] : []),
      ...pool.transactions
        .map((entry, index) => ({ position: entry.position, index }))
        .sort((left, right) => left.position - right.position)
        .map((entry) => entry.index),
    ],
    [coinbase, pool]
  );
  if (selected === null) {
    return <EmptyPanel reservation={reservation} next={ordered.at(0)} onSelect={onSelect} />;
  }
  const order = ordered.indexOf(selected);
  const previous = order > 0 ? ordered[order - 1] : undefined;
  const next = order + 1 < ordered.length ? ordered[order + 1] : undefined;
  const header = (position: number) => (
    <PanelHeader
      position={position}
      previous={previous}
      next={next}
      onSelect={onSelect}
      positionPath={positionPath}
    />
  );

  if (selected === 'coinbase') {
    if (!coinbase) return null;
    const reward = coinbase.value;
    const subsidy = reward === undefined ? undefined : reward - fees;
    const claim = coinbase.spend;
    const amount = (value?: number) => (value === undefined ? '—' : formatBitcoin(value));
    const rows: PanelRow[] = [
      ['Fees', amount(fees)],
      ['Subsidy', amount(subsidy)],
      ['Reward (fees + subsidy)', amount(reward)],
      ['Claim', amount(claim), reward !== undefined && claim !== undefined && claim !== reward],
    ];
    return (
      <aside className="border-accent/30 bg-surface/80 min-w-0 flex-[1_1_300px] space-y-4 rounded-2xl border p-5">
        {header(0)}
        <PanelRows rows={rows} />
        <p className="border-accentSecondary/20 text-textMuted border-t pt-3 text-sm">
          {reservation
            ? 'The space reserved for the coinbase, by which the miner claims the block reward.'
            : 'The coinbase, by which the miner claims the block reward.'}
        </p>
      </aside>
    );
  }

  const transaction = pool.transactions[selected];
  if (!transaction) {
    return <EmptyPanel reservation={reservation} next={ordered.at(0)} onSelect={onSelect} />;
  }
  const chunk = pool.chunks[transaction.chunk];
  const own = transactionRate(transaction);
  const rows: PanelRow[] = [
    ['Fee rate', `${formatTemplateRate(own)} sat/vB`],
    ['Cluster rate', `${formatTemplateRate(chunkRate(chunk))} sat/vB`],
    ['Fee', `${formatInteger(transaction.fee)} sat`],
    ['Virtual size', `${formatInteger(transaction.size)} vB`],
    ['Cluster', `${formatInteger(chunk.transactions.length)} tx · ${formatInteger(chunk.size)} vB`],
  ];

  return (
    <aside className="border-accent/30 bg-surface/80 min-w-0 flex-[1_1_300px] space-y-4 rounded-2xl border p-5">
      {header(transaction.position)}
      <PanelRows rows={rows} />
      <p className="border-accentSecondary/20 text-textMuted border-t pt-3 text-sm">
        {describePlacement(chunk, own)}
      </p>
      <div className="space-y-1">
        <button
          type="button"
          aria-expanded={membersShown}
          aria-controls={membersId}
          onClick={() => {
            saveSectionExpanded('members', !membersShown);
            setMembersShown(!membersShown);
          }}
          className="text-accentSecondary hover:text-accent flex w-full items-center justify-between gap-2 text-left text-xs tracking-wide uppercase"
        >
          <span>Cluster members, in mining order</span>
          <ChevronDownIcon
            aria-hidden="true"
            className={`h-4 w-4 shrink-0 transition-transform ${membersShown ? 'rotate-180' : ''}`}
          />
        </button>
        <ul id={membersId} hidden={!membersShown} className="space-y-0.5">
          {chunk.transactions.map((member) => {
            const entry = pool.transactions[member];
            const rate = transactionRate(entry);
            return (
              <li key={member}>
                <button
                  type="button"
                  aria-current={member === selected}
                  onClick={() => {
                    onSelect(member);
                  }}
                  className={`hover:bg-accentSecondary/10 flex w-full items-center justify-between gap-3 rounded-md px-2 py-2 text-left text-xs ${
                    member === selected ? 'bg-accentSecondary/20' : ''
                  }`}
                >
                  <span className="flex min-w-0 items-center gap-2">
                    <span
                      aria-hidden="true"
                      className="size-2.5 shrink-0 rounded-sm"
                      style={{ background: rateMix(rate) }}
                    />
                    <span className="text-textPrimary truncate font-mono">{shortHash(entry.hash)}</span>
                  </span>
                  <span className="text-textMuted shrink-0 whitespace-nowrap tabular-nums">
                    {formatTemplateRate(rate)} sat/vB · {formatInteger(entry.size)} vB
                  </span>
                </button>
              </li>
            );
          })}
        </ul>
      </div>
    </aside>
  );
}

// The panel without a tx (a block or template holding only its coinbase),
// keeping the layout of one. It steps to the coinbase, if any.
function EmptyPanel({
  reservation,
  next,
  onSelect,
}: {
  reservation: boolean;
  next?: Selection;
  onSelect: (transaction: Selection) => void;
}) {
  const rows: PanelRow[] = [
    ['Fee rate', '—'],
    ['Cluster rate', '—'],
    ['Fee', '—'],
    ['Virtual size', '—'],
    ['Cluster', '—'],
  ];
  return (
    <aside className="border-accent/30 bg-surface/80 min-w-0 flex-[1_1_300px] space-y-4 rounded-2xl border p-5">
      <div className="space-y-1">
        <div className="flex items-center justify-between gap-2">
          <p className="text-accentSecondary text-xs tracking-wide uppercase">Transaction</p>
          <div className="flex gap-1">
            <StepButton label="Previous position" Icon={ChevronLeftIcon} target={undefined} onSelect={onSelect} />
            <StepButton label="Next position" Icon={ChevronRightIcon} target={next} onSelect={onSelect} />
          </div>
        </div>
        <p className="text-textMuted font-mono text-sm">No position</p>
      </div>
      <PanelRows rows={rows} />
      <p className="border-accentSecondary/20 text-textMuted border-t pt-3 text-sm">
        {reservation
          ? 'No transactions in this template yet, only the space reserved for its coinbase.'
          : 'No transactions besides the coinbase.'}
      </p>
    </aside>
  );
}

export function StepButton<Target>({
  label,
  Icon,
  target,
  onSelect,
}: {
  label: string;
  Icon: typeof ChevronLeftIcon;
  target: Target | undefined;
  onSelect: (transaction: Target) => void;
}) {
  return (
    <button
      type="button"
      aria-label={label}
      title={label}
      disabled={target === undefined}
      onClick={() => {
        if (target !== undefined) onSelect(target);
      }}
      className="border-accent/40 text-textPrimary hover:border-accent hover:text-accent rounded-md border p-1 disabled:cursor-not-allowed disabled:opacity-40 disabled:hover:border-accent/40 disabled:hover:text-textPrimary"
    >
      <Icon aria-hidden="true" strokeWidth={2} className="h-4 w-4" />
    </button>
  );
}

function PanelHeader({
  position,
  previous,
  next,
  onSelect,
  positionPath,
}: {
  position: number;
  previous?: Selection;
  next?: Selection;
  onSelect: (transaction: Selection) => void;
  positionPath?: (position: number) => string;
}) {
  return (
    <div className="space-y-1">
      <div className="flex items-center justify-between gap-2">
        <p className="text-accentSecondary text-xs tracking-wide uppercase">Transaction</p>
        <div className="flex gap-1">
          <StepButton label="Previous position" Icon={ChevronLeftIcon} target={previous} onSelect={onSelect} />
          <StepButton label="Next position" Icon={ChevronRightIcon} target={next} onSelect={onSelect} />
        </div>
      </div>
      {positionPath ? (
        <Link
          to={positionPath(position)}
          className="text-accent hover:text-accentSecondary font-mono text-sm"
        >
          Position {formatInteger(position)}
        </Link>
      ) : (
        <p className="text-accent font-mono text-sm">Position {formatInteger(position)}</p>
      )}
    </div>
  );
}

// A label and value, the value flagged where it is not as expected.
export type PanelRow = [string, string] | [string, string, boolean];

export function PanelRows({ rows }: { rows: PanelRow[] }) {
  return (
    <dl className="grid grid-cols-[auto_1fr] gap-x-4 gap-y-1.5 text-sm tabular-nums">
      {rows.map(([label, value, flagged]) => (
        <div key={label} className="contents">
          <dt className="text-textMuted">{label}</dt>
          <dd className={`text-right ${flagged ? 'font-semibold text-red-500' : 'text-textPrimary'}`}>
            {value}
          </dd>
        </div>
      ))}
    </dl>
  );
}
