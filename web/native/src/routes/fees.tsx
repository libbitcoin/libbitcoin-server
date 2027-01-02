import { ErrorPanel, errorText } from '@/components/error-notice';
import { Spinner } from '@/components/spinner';
import { useMemo, useState } from 'react';
import { FeeChart } from '@/components/fee-chart';
import { PoolStrand } from '@/components/pool-strand';
import { Toggle } from '@/components/toggle';
import type { EstimateMode, PoolFees } from '@/lib/api/client';
import { errorStatus } from '@/lib/api/errors';
import { useFees, useUnconfirmedPool } from '@/lib/hooks/useBlockchainData';
import { usePageTitle } from '@/lib/hooks/usePageTitle';
import { lowestRate, recommendFees, type RecommendedFees } from '@/lib/utils/recommended-fees';
import { PAGE_LABEL, PAGE_SUBTITLE, PAGE_TITLE } from '@/lib/utils/styles';

const integer = new Intl.NumberFormat();
const rate = new Intl.NumberFormat(undefined, { maximumFractionDigits: 2 });

const STORAGE_KEY = 'libbitcoin.fees.mode';

const MODES: ReadonlyArray<{ id: EstimateMode; label: string }> = [
  { id: 'economical', label: 'Economical' },
  { id: 'conservative', label: 'Conservative' },
  { id: 'geometric', label: 'Geometric' },
  { id: 'basic', label: 'Basic' },
];

// Confirmation targets (blocks) of the node's estimates.
const TARGETS: ReadonlyArray<readonly [string, string]> = [
  ['1', 'Next block'],
  ['3', '~30 min'],
  ['6', '~1 hour'],
  ['12', '~2 hours'],
  ['144', '~1 day'],
];

function loadMode(): EstimateMode {
  try {
    const saved = globalThis.localStorage.getItem(STORAGE_KEY);
    return MODES.find((mode) => mode.id === saved)?.id ?? 'economical';
  } catch {
    return 'economical';
  }
}

function saveMode(mode: EstimateMode) {
  try {
    globalThis.localStorage.setItem(STORAGE_KEY, mode);
  } catch {
    // The mode is a convenience, the page works without it.
  }
}

// The virtual size of a typical native segwit tx, to show what a rate costs.
const TYPICAL = 140;

// The recommended rates by priority, lowest first.
const PRIORITIES: ReadonlyArray<{ key: keyof RecommendedFees; label: string; detail: string }> = [
  { key: 'economy', label: 'No priority', detail: 'Twice the lowest rate, or the low priority rate where lower.' },
  { key: 'hour', label: 'Low priority', detail: 'Usually places the tx between the second and third projected blocks.' },
  { key: 'half_hour', label: 'Medium priority', detail: 'Usually places the tx between the first and second projected blocks.' },
  { key: 'fastest', label: 'High priority', detail: 'Places the tx in the first projected block.' },
];

// The recommended rates from the projected blocks, not below the lowest rate
// paid in them. Absent without a projection or without a paying tx in it.
function recommend(fees?: PoolFees) {
  const floor = fees?.projection ? lowestRate(fees.projection) : undefined;
  return fees?.projection && floor !== undefined ? recommendFees(fees.projection, floor) : undefined;
}

// The bins of the projected blocks in turn, and where each block ends.
function project(blocks?: ReadonlyArray<ReadonlyArray<readonly [number, number]>> | null) {
  if (!blocks || blocks.length === 0) return undefined;
  let size = 0;
  const ends = blocks.map((bins) => (size += bins.reduce((sum, [, bin]) => sum + bin, 0)));
  return { histogram: blocks.flat(), ends };
}

function unavailable(error: unknown): string {
  const status = errorStatus(error);
  if (status === 501) return 'Relay is disabled, so the node keeps no pool.';
  if (status === 503) return 'The pool is not open yet.';
  return errorText(error);
}

export function FeesPage() {
  usePageTitle('Fees');
  const [mode, setMode] = useState<EstimateMode>(loadMode);
  const { data: fees, isLoading, isError, error } = useFees();
  const { data: pool } = useUnconfirmedPool();
  const projection = useMemo(() => project(fees?.projection), [fees?.projection]);
  const recommended = useMemo(() => recommend(fees), [fees]);

  const onMode = (next: EstimateMode) => {
    setMode(next);
    saveMode(next);
  };

  return (
    <div className="space-y-8">
      <header className="flex flex-wrap items-end justify-between gap-4">
        <div>
          <p className={PAGE_LABEL}>Transaction Pool</p>
          <h1 tabIndex={-1} className={PAGE_TITLE}>
            Fees
          </h1>
          <p className={PAGE_SUBTITLE}>The fee rates of the pool, and the rates it projects to confirm.</p>
        </div>
      </header>

      {isError && (
        <ErrorPanel title="Could not load fees" error={unavailable(error)} />
      )}
      {isLoading && (
        <div className="py-10">
          <Spinner label="Loading fees…" />
        </div>
      )}

      {fees && (
        <>
          {recommended && <Priorities fees={recommended} />}
          <section className="border-accent/30 bg-surface/80 space-y-8 rounded-xl border p-6 text-sm">
            <header className="flex justify-start">
              <Toggle label="Estimate mode" options={MODES} value={mode} onChange={onMode} />
            </header>
            <div className="grid gap-4 sm:grid-cols-2 lg:grid-cols-4">
              {TARGETS.map(([target, label]) => {
                const value = fees.estimates?.[mode]?.[target];
                return (
                  <Item
                    key={target}
                    label={label}
                    value={typeof value === 'number' ? `${rate.format(value)} sat/vB` : '—'}
                  />
                );
              })}
              <Item label="Transactions" value={integer.format(fees.count)} />
              <Item label="Virtual size" value={`${integer.format(fees.virtual)} vB`} />
              <Item label="Fees" value={`${integer.format(fees.fee)} sat`} />
            </div>
          </section>
          {fees.estimates === null && (
            <p className="text-textMuted text-sm">The node has no estimates until its pool opens.</p>
          )}

          <section className="border-accent/30 bg-surface/80 rounded-2xl border p-5">
            <h2 className="text-accent text-lg font-semibold">Pool by fee rate</h2>
            <p className="text-textMuted mb-3 text-sm">
              {projection
                ? 'The rate each chunk of the pool is selected at in sat/vB (log), over its size, as the coming blocks are projected, with a dashed line where each block ends.'
                : 'Fee rate in sat/vB (log) over the virtual size of the pool, highest first, with a dashed line where each block of space fills.'}
            </p>
            <FeeChart histogram={projection?.histogram ?? fees.histogram} ends={projection?.ends} />
          </section>
        </>
      )}

      {pool && pool.txs.length > 0 && <PoolStrand txs={pool.txs} hashes={pool.hashes} />}
    </div>
  );
}

// The recommended rates as a band from no priority to high priority.
function Priorities({ fees }: { fees: RecommendedFees }) {
  return (
    <section className="border-accent/30 bg-surface/80 space-y-4 rounded-xl border p-6 text-sm">
      <h2 className="text-accent text-lg font-semibold">Recommended fees</h2>
      <div className="grid grid-cols-4 gap-x-4 gap-y-2">
        <div className="bg-textMuted/30 h-1.5 rounded-full" />
        <div className="from-accent/30 to-accent col-span-3 h-1.5 rounded-full bg-gradient-to-r" />
        {PRIORITIES.map(({ key, label, detail }) => (
          <div key={key} title={detail}>
            <p className="text-textMuted text-xs tracking-wide uppercase">{label}</p>
            <p className="text-textPrimary mt-1 font-medium tabular-nums">{`${rate.format(fees[key])} sat/vB`}</p>
            <p className="text-textMuted text-xs tabular-nums">{`${integer.format(Math.ceil(fees[key] * TYPICAL))} sat`}</p>
          </div>
        ))}
      </div>
      <p className="text-textMuted text-xs">
        {`From the projected blocks, with the cost of a ${integer.format(TYPICAL)} vB native segwit tx. The lowest rate in the projected blocks is ${rate.format(fees.minimum)} sat/vB.`}
      </p>
    </section>
  );
}

function Item({ label, value }: { label: string; value: string }) {
  return (
    <div>
      <p className="text-textMuted text-xs tracking-wide uppercase">{label}</p>
      <p className="text-textPrimary mt-1 font-medium tabular-nums">{value}</p>
    </div>
  );
}
