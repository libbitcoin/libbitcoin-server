import { useId, useMemo, useState } from 'react';
import { Spinner } from '@/components/spinner';
import { Link } from 'react-router-dom';
import { ChevronDownIcon, ChevronLeftIcon, ChevronRightIcon } from '@heroicons/react/24/outline';
import type { TemplateTransaction } from '@/lib/api/client';
import {
  useBlocksTransactionHashes,
  useLatestBlocks,
  useTemplateNotifications,
  useTemplateTransactionHashes,
  useTransaction,
} from '@/lib/hooks/useBlockchainData';
import { formatHash, formatInteger, formatSats, formatShortRelativeTime } from '@/lib/utils/format';
import { clusterRate, strandLayout } from '@/lib/utils/pool-strand';
import {
  STRAND_BLOCKS,
  strandGradient,
  strandLegend,
  type StrandColor,
  type StrandFocus,
} from '@/lib/utils/pool-strand-scene';
import { formatTemplateRate } from '@/lib/utils/pool-template';
import { TX_CLASS_GROUPS, TxClass, type TxClassKey } from '@/lib/utils/tx-classes';
import { useTxClasses } from '@/lib/hooks/useTxClasses';
import { transactionInputPath, transactionOutputPath, transactionPath } from '@/lib/utils/routes';
import { loadSectionExpanded, saveSectionExpanded } from '@/lib/utils/template-settings';
import { PanelRows, StepButton, type PanelRow } from './block-viewer';
import { Toggle } from './toggle';
import { TxFilter, type FilterGroup, type FilterMatch } from './tx-filter';
import { PoolStrandView } from './pool-strand-view';

type StrandDisplay = '3d' | '4d';

const displays: Array<{ id: StrandDisplay; label: string }> = [
  { id: '3d', label: '3D' },
  { id: '4d', label: '4D' },
];

const colors: Array<{ id: StrandColor; label: string }> = [
  { id: 'age', label: 'Age' },
  { id: 'rate', label: 'Rate' },
  { id: 'cluster', label: 'Size' },
];

type FilterKey = TxClassKey | 'template';

// The template is not read from the tx, so it takes the bit above its classes.
const IN_TEMPLATE = 2 ** Object.keys(TxClass).length;

const filters: ReadonlyArray<FilterGroup<FilterKey>> = [
  { label: 'Block', classes: [{ id: 'template', label: 'In template' }] },
  ...TX_CLASS_GROUPS,
];

interface PoolStrandProps {
  txs: readonly TemplateTransaction[];
  // In the order of the txs, where the two lists match.
  hashes?: readonly string[];
}

// The pool's clusters in 3D beside the selected tx.
export function PoolStrand({ txs, hashes }: PoolStrandProps) {
  const [expanded, setExpanded] = useState(() => loadSectionExpanded('pool'));
  const regionId = useId();
  const headingId = useId();
  const matched = hashes?.length === txs.length ? hashes : undefined;
  const layout = useMemo(() => strandLayout(txs, Math.floor(Date.now() / 1000), matched), [txs, matched]);
  const pooled = useMemo(() => new Set(matched), [matched]);
  const [picked, setPicked] = useState<string | null>(null);
  const [display, setDisplay] = useState<StrandDisplay>('3d');
  const [color, setColor] = useState<StrandColor>('age');
  const [filter, setFilter] = useState<ReadonlySet<FilterKey>>(() => new Set());
  const [match, setMatch] = useState<FilterMatch>('any');
  const mask = [...filter].reduce((sum, key) => sum | (key === 'template' ? IN_TEMPLATE : TxClass[key]), 0);
  // Only the classes of the tx itself need it read.
  const reading = (mask & ~IN_TEMPLATE) !== 0;
  const classes = useTxClasses(matched, expanded && reading, true);
  const { data: tops } = useLatestBlocks(STRAND_BLOCKS);
  const mined = useBlocksTransactionHashes(
    useMemo(() => (expanded ? (tops ?? []).map((top) => top.hash) : []), [expanded, tops])
  );
  // The latest blocks whose txs are read.
  const blocks = useMemo(
    () =>
      (tops ?? []).flatMap((top, at) => {
        const read = mined.at(at);
        return read ? [{ height: top.height, hashes: read }] : [];
      }),
    [tops, mined]
  );

  // The template of the next block, read again as the node renews it.
  useTemplateNotifications(expanded);
  const top = tops?.at(0);
  const { data: template } = useTemplateTransactionHashes((top?.height ?? 0) + 1, {
    enabled: expanded && top !== undefined,
  });
  const listed = useMemo(() => new Set(template), [template]);
  const filtered = useMemo(() => {
    if (mask === 0 || !matched) return null;
    return matched.filter((hash) => {
      const flags = (classes.flags.get(hash) ?? 0) | (listed.has(hash) ? IN_TEMPLATE : 0);
      return match === 'any' ? (flags & mask) !== 0 : (flags & mask) === mask;
    });
    // The flags are read in place, renewed as more are read.
  }, [mask, match, matched, listed, classes.flags, classes.read]);

  // The selection follows its hash as the pool changes.
  const index = picked && matched ? matched.indexOf(picked) : -1;
  const hash = index >= 0 ? picked : null;
  const { data: tx } = useTransaction(hash ?? '', { enabled: expanded && hash !== null });
  const focus = useMemo<StrandFocus | null>(
    () =>
      index < 0
        ? null
        : { transaction: index, inputs: tx?.inputs.length ?? 0, outputs: tx?.outputs.length ?? 0 },
    [index, tx]
  );
  const cluster = index >= 0 ? layout.clusters.get(txs[index].cluster) : undefined;
  const select = (transaction: number) => {
    setPicked(matched?.at(transaction) ?? null);
  };
  const entry = cluster && hash ? txs[index] : undefined;
  const rows: PanelRow[] = [
    ['Fee rate', entry ? `${formatTemplateRate(entry.fee / entry.virtual)} sat/vB` : '—'],
    ['Cluster rate', cluster && entry ? `${formatTemplateRate(clusterRate(cluster))} sat/vB` : '—'],
    ['Fee', entry ? formatSats(entry.fee) : '—'],
    ['Virtual size', entry ? `${formatInteger(entry.virtual)} vB` : '—'],
    [
      'Cluster',
      cluster && entry
        ? `${formatInteger(cluster.transactions.length)} tx · ${formatInteger(cluster.size)} vB`
        : '—',
    ],
    ['Received', entry ? formatShortRelativeTime(entry.time) : '—'],
  ];

  return (
    <section className="border-accent/30 bg-surface/80 rounded-xl border" aria-labelledby={headingId}>
      <h2 id={headingId}>
        <button
          type="button"
          aria-expanded={expanded}
          aria-controls={regionId}
          onClick={() => {
            saveSectionExpanded('pool', !expanded);
            setExpanded(!expanded);
          }}
          className="text-accent flex w-full items-center justify-between gap-4 rounded-xl px-6 py-4 text-left font-semibold"
        >
          Pool clusters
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
        <TxFilter groups={filters} selected={filter} match={match} onChange={setFilter} onMatch={setMatch} />
        <Toggle label="Color" options={colors} value={color} onChange={setColor} />
          <Toggle label="Display" options={displays} value={display} onChange={setDisplay} />
        </div>
      </header>

      <div className="flex flex-wrap items-start gap-6">
      <div className="min-w-0 flex-[999_1_560px] space-y-3">
        <PoolStrandView layout={layout} hashes={matched} blocks={blocks} focus={focus} template={template} rotate={display === '4d'} color={color} filtered={filtered} onSelect={select} onDeselect={() => setPicked(null)} />
        <Legend color={color} oldest={layout.oldest} marked={(template?.length ?? 0) > 0} />
        {reading && matched && classes.read < matched.length && (
          <Spinner label={`Classifying the pool: ${formatInteger(classes.read)} of ${formatInteger(matched.length)} txs…`} />
        )}
        <p className="text-textMuted text-sm">
          Each cluster is a dodecahedron, a lone tx a bead. Height is the time its oldest tx has
          been in the pool, newest at the top, and the higher the fee rate, the nearer the axis. A
          selected cluster opens into its txs in pool order. Those in the next block's template
          glow green. New txs drop in, mined ones rise into their block. The filter shows only the
          clusters with a tx of any or all of the chosen classes. Each
          tx is read and classified in the browser from its own bytes, without its prevouts, so an
          input's address type is that of its scripts.
        </p>
      </div>

      <aside className="border-accent/30 bg-surface/80 min-w-0 flex-[1_1_300px] space-y-4 rounded-2xl border p-5">
        <div className="space-y-1">
          <div className="flex items-center justify-between gap-2">
            <p className="text-accentSecondary text-xs tracking-wide uppercase">Transaction</p>
            <div className="flex gap-1">
              <StepButton
                label="Previous position"
                Icon={ChevronLeftIcon}
                target={entry && index > 0 ? index - 1 : undefined}
                onSelect={select}
              />
              <StepButton
                label="Next position"
                Icon={ChevronRightIcon}
                target={matched && index + 1 < matched.length ? index + 1 : undefined}
                onSelect={select}
              />
            </div>
          </div>
          {entry && hash ? (
            <>
              <p className="text-accent font-mono text-sm">Position {formatInteger(index + 1)}</p>
              <Link to={transactionPath(hash)} className="text-accent block truncate font-mono text-sm hover:underline">
                {formatHash(hash, 12)}
              </Link>
            </>
          ) : (
            <p className="text-textMuted font-mono text-sm">No position</p>
          )}
        </div>
        <PanelRows rows={rows} />
        <p className="border-accentSecondary/20 text-textMuted border-t pt-3 text-sm">
          {!matched
            ? <Spinner label="Loading the pool…" />
            : cluster && entry
              ? `Transaction ${formatInteger(cluster.transactions.indexOf(index) + 1)} of ${formatInteger(cluster.transactions.length)} in its cluster, in pool order.`
              : 'Click a cluster to open it and see its transaction, inputs and outputs.'}
        </p>

        {entry && hash && tx && (
          <>
            <div className="space-y-1.5">
              <p className="text-accentSecondary text-xs tracking-wide uppercase">
                {formatInteger(tx.inputs.length)} {tx.inputs.length === 1 ? 'input' : 'inputs'}
              </p>
              <ul className="space-y-1 text-xs">
                {tx.inputs.slice(0, 12).map((input) => (
                  <li key={input.index} className="flex items-center justify-between gap-2">
                    {input.prevTxId && pooled.has(input.prevTxId) ? (
                      <button
                        type="button"
                        onClick={() => {
                          setPicked(input.prevTxId ?? null);
                        }}
                        className="text-accent truncate font-mono hover:underline"
                      >
                        {formatHash(input.prevTxId)}:{input.prevOutputIndex} · pool
                      </button>
                    ) : (
                      <Link
                        to={transactionInputPath(hash, input.index)}
                        className="text-textPrimary truncate font-mono hover:underline"
                      >
                        {formatHash(input.prevTxId)}:{input.prevOutputIndex}
                      </Link>
                    )}
                    <span className="text-textMuted shrink-0 tabular-nums">
                      {input.valueSats === undefined ? '' : formatSats(input.valueSats)}
                    </span>
                  </li>
                ))}
              </ul>
              {tx.inputs.length > 12 && (
                <p className="text-textMuted text-xs">+ {formatInteger(tx.inputs.length - 12)} more</p>
              )}
            </div>

            <div className="space-y-1.5">
              <p className="text-accentSecondary text-xs tracking-wide uppercase">
                {formatInteger(tx.outputs.length)} {tx.outputs.length === 1 ? 'output' : 'outputs'}
              </p>
              <ul className="space-y-1 text-xs">
                {tx.outputs.slice(0, 12).map((output) => (
                  <li key={output.index} className="flex items-center justify-between gap-2">
                    <Link
                      to={transactionOutputPath(hash, output.index)}
                      className="text-textPrimary truncate hover:underline"
                    >
                      {output.address ?? output.scriptType ?? `#${String(output.index)}`}
                    </Link>
                    <span className="text-textMuted shrink-0 tabular-nums">
                      {formatSats(output.valueSats)}
                    </span>
                  </li>
                ))}
              </ul>
              {tx.outputs.length > 12 && (
                <p className="text-textMuted text-xs">+ {formatInteger(tx.outputs.length - 12)} more</p>
              )}
            </div>
          </>
        )}
      </aside>
      </div>
          </div>
        )}
      </div>
    </section>
  );
}

function Legend({ color, oldest, marked }: { color: StrandColor; oldest: number; marked: boolean }) {
  const [title, darkest, brightest] = strandLegend(color, oldest);
  return (
    <div className="flex max-w-sm flex-col gap-1">
      <div className="h-2.5 rounded" style={{ background: strandGradient() }} />
      <div className="text-textMuted flex h-4 justify-between text-[11px] tabular-nums">
        <span>{darkest}</span>
        <span>{brightest}</span>
      </div>
      <span className="text-textMuted text-[11px]">
        Color: {title}, amber in a cluster{marked ? ' · Green glow: in block template' : ''}
      </span>
    </div>
  );
}
