import { ArrowPathIcon, ArrowRightIcon } from '@heroicons/react/24/outline';
import { useQuery } from '@tanstack/react-query';
import { Link } from 'react-router-dom';
import {
  useBlockchainClient,
  type BlockSummary,
  type TransactionInput,
  type TransactionSummary,
} from '@/lib/api/client';
import { errorStatus } from '@/lib/api/errors';
import {
  analyzeAncestors,
  analyzeSpenders,
  confirmationRoot,
  poolPosition,
} from '@/lib/confirmation';
import { graphViewSchema } from '@/lib/graph-workspace';
import {
  useFees,
  useTemplateNotifications,
  useTemplateTransactionHashes,
} from '@/lib/hooks/useBlockchainData';
import { formatInteger, formatRate, formatVirtualSize, transactionRate } from '@/lib/utils/format';
import { feesPath, templatePath, transactionGraphPath } from '@/lib/utils/routes';

const linkStyle = 'text-accent hover:text-accentSecondary inline-flex items-center gap-1';
const labelStyle = 'text-textMuted text-xs tracking-wide uppercase';

interface Props {
  tx: TransactionSummary;
  inputs?: TransactionInput[];
  loadingInputs: boolean;
  updating: boolean;
  tip?: BlockSummary;
  onRetryTip: () => void;
}

function templateFailure(error: unknown) {
  const status = errorStatus(error);
  if (status === 501) return 'Relay disabled';
  if (status === 503) return 'Pool not open';
  if (status === 404) return 'Template unavailable';
  return 'Could not read template';
}

function analysisPath(txid: string, panel: 'package' | 'conflicts', ids: string[]) {
  const view = graphViewSchema.safeParse({ selected: txid, panel, inspector: true });
  return transactionGraphPath(txid, ids, view.data);
}

function PoolPosition({ position }: { position: NonNullable<ReturnType<typeof poolPosition>> }) {
  const { higher, boundary, total } = position;
  const low = (higher * 100) / total;
  const high = ((higher + boundary) * 100) / total;
  const range = boundary
    ? `${String(Math.floor(low))}–${String(Math.ceil(high))}%`
    : `${String(Math.round(low))}%`;
  return (
    <div className="space-y-2">
      <div className="flex flex-wrap justify-between gap-x-3">
        <span>Pool volume above this transaction’s rate</span>
        <strong className="text-accent tabular-nums">{range}</strong>
      </div>
      <div className="bg-textMuted/15 flex h-2 overflow-hidden rounded-full" aria-hidden="true">
        <span className="bg-accent" style={{ width: `${String(low)}%` }} />
        <span className="bg-accent/40" style={{ width: `${String(high - low)}%` }} />
      </div>
      <p className="text-textMuted text-xs">
        {formatVirtualSize(total)} in the pool.{' '}
        {boundary > 0 && 'The shaded range accounts for transactions grouped in the same fee bin.'}
      </p>
    </div>
  );
}

export function ConfirmationAnalyzer({
  tx,
  inputs,
  loadingInputs,
  updating,
  tip,
  onRetryTip,
}: Props) {
  const client = useBlockchainClient();
  const endpoint = client.metadata.endpoint ?? globalThis.location.origin;
  const root = confirmationRoot(tx, inputs);
  // Let the transaction refresh first. A new tip may already confirm it.
  const ready = !updating && root.inputs !== null;
  const ancestors = useQuery({
    queryKey: [endpoint, 'confirmation', 'ancestors', tip?.hash, root],
    queryFn: ({ signal }) => analyzeAncestors(endpoint, root, signal),
    enabled: ready,
    retry: false,
    staleTime: 0,
  });
  const spenders = useQuery({
    queryKey: [endpoint, 'confirmation', 'spenders', tip?.hash, root],
    queryFn: ({ signal }) => analyzeSpenders(endpoint, root, signal),
    enabled: ready,
    retry: false,
    staleTime: 0,
    refetchInterval: 30_000,
  });
  const fees = useFees();
  const height = tip ? tip.height + 1 : undefined;
  useTemplateNotifications();
  const template = useTemplateTransactionHashes(height ?? 0, {
    enabled: !!tip && !updating,
    tipHash: tip?.hash,
  });
  const selected =
    tip && !updating && template.isSuccess && !template.isFetching
      ? template.data.includes(tx.txid)
      : undefined;
  const group = ready && ancestors.isSuccess ? ancestors.data : undefined;
  const conflicts = ready && spenders.isSuccess ? spenders.data : undefined;
  const rates = fees.isSuccess ? fees.data.estimates?.economical : undefined;
  const rate = transactionRate(root);
  const position =
    fees.isSuccess && rate !== undefined ? poolPosition(fees.data.histogram, rate) : undefined;
  const next = rates?.['1'] ?? undefined;
  const rows = [
    ['Transaction', rate],
    ['With ancestors', group?.rate],
    ['Next block', next],
    ['3 blocks', rates?.['3'] ?? undefined],
    ['6 blocks', rates?.['6'] ?? undefined],
  ] as const;
  const peak = Math.max(...rows.map(([, value]) => value ?? 0));
  const busy =
    updating ||
    fees.isFetching ||
    template.isFetching ||
    ancestors.isFetching ||
    spenders.isFetching;
  const inputState = loadingInputs || updating ? 'Checking…' : 'Inputs unavailable';
  let ancestorText = ready ? 'Checking…' : inputState;
  if (ancestors.isError) ancestorText = 'Unavailable';
  if (group) {
    const count = formatInteger(group.ids.length);
    ancestorText = group.complete ? count : `${count} found · incomplete`;
  }
  let conflictText = ready ? 'Checking…' : inputState;
  if (spenders.isError) conflictText = 'Unavailable';
  if (conflicts) {
    conflictText = conflicts.complete ? 'None observed' : 'Incomplete';
    if (conflicts.ids.length > 0) conflictText = `${formatInteger(conflicts.ids.length)} observed`;
  }
  let templateText = tip || updating ? 'Checking…' : 'Tip unavailable';
  if (tip && template.isError) templateText = templateFailure(template.error);
  if (selected !== undefined) templateText = selected ? 'Included' : 'Not included';
  const refresh = () => {
    void fees.refetch();
    if (!tip) {
      // Once the tip arrives, its hash and height start the dependent reads.
      onRetryTip();
      return;
    }
    void template.refetch();
    if (ready) {
      void ancestors.refetch();
      void spenders.refetch();
    }
  };

  let headline = 'Confirmation depends on transaction selection by miners.';
  if (tx.confirmable === false) {
    headline = 'The node currently marks this transaction as unconfirmable.';
  } else if (selected) {
    headline = 'This transaction is in the node’s next block template.';
  } else if (group?.rate !== undefined && next !== undefined) {
    const subject = group.ids.length > 0 ? 'The package rate' : 'The transaction rate';
    headline = `${subject} ${group.rate < next ? 'is below' : 'meets'} the next-block estimate.`;
  } else if (selected === false) {
    headline = 'This transaction is outside the node’s next block template.';
  } else if (busy) {
    headline = 'Checking the transaction against the node’s latest data…';
  }

  return (
    <div className="col-span-full min-w-0 space-y-5">
      <div className="flex flex-wrap items-center justify-between gap-3">
        <p className="text-textPrimary font-medium" aria-live="polite">
          {headline}
        </p>
        <button
          type="button"
          className={`${linkStyle} disabled:opacity-60`}
          disabled={busy}
          onClick={refresh}
        >
          <ArrowPathIcon
            aria-hidden="true"
            className={`size-4 ${busy ? 'motion-safe:animate-spin' : ''}`}
          />
          Refresh
        </button>
      </div>
      <div className="grid min-w-0 gap-6 lg:grid-cols-[3fr_2fr]">
        <div className="min-w-0 space-y-5">
          <div className="space-y-3">
            <h3 className={labelStyle}>Fee rates</h3>
            <dl className="grid grid-cols-[auto_minmax(0,1fr)_auto] items-center gap-x-3 gap-y-2 tabular-nums">
              {rows.map(([label, value], index) => (
                <div key={label} className="contents">
                  <dt className={index < 2 ? 'text-textPrimary' : 'text-textMuted'}>{label}</dt>
                  <dd className="col-span-2 grid grid-cols-subgrid items-center text-right">
                    <span
                      className="bg-textMuted/10 h-1.5 overflow-hidden rounded-full"
                      aria-hidden="true"
                    >
                      {value !== undefined && (
                        <span
                          className={`block h-full rounded-full ${index < 2 ? 'bg-accent' : 'bg-[var(--chart-series-1)]'}`}
                          style={{ width: `${String(peak ? (value / peak) * 100 : 0)}%` }}
                        />
                      )}
                    </span>
                    <span>{formatRate(value)}</span>
                  </dd>
                </div>
              ))}
            </dl>
            <p className="text-textMuted text-xs">
              {fees.isPending
                ? 'Loading fee estimates…'
                : next === undefined
                  ? 'Next-block estimate unavailable.'
                  : 'Economical estimates from this node.'}{' '}
              <Link className={linkStyle} to={feesPath()}>
                All estimates <ArrowRightIcon className="size-3" aria-hidden="true" />
              </Link>
            </p>
          </div>
          {position ? (
            <PoolPosition position={position} />
          ) : (
            !fees.isPending && (
              <p className="text-textMuted text-xs">Pool fee distribution unavailable.</p>
            )
          )}
        </div>
        <dl className="border-accent/20 space-y-4 border-t pt-5 lg:border-t-0 lg:border-l lg:pt-0 lg:pl-6">
          <div>
            <dt className={labelStyle}>Next block template</dt>
            <dd className="mt-1 flex flex-wrap items-center justify-between gap-x-3">
              <span>{templateText}</span>
              {height !== undefined && template.isSuccess && (
                <Link className={linkStyle} to={templatePath(height)}>
                  Block {formatInteger(height)}{' '}
                  <ArrowRightIcon className="size-3" aria-hidden="true" />
                </Link>
              )}
            </dd>
          </div>
          <div>
            <dt className={labelStyle}>Unconfirmed ancestors</dt>
            <dd className="mt-1 flex flex-wrap items-center justify-between gap-x-3">
              <span>{ancestorText}</span>
              {group && (
                <Link className={linkStyle} to={analysisPath(tx.txid, 'package', group.ids)}>
                  View dependencies <ArrowRightIcon className="size-3" aria-hidden="true" />
                </Link>
              )}
            </dd>
            {group?.reason && <dd className="text-textMuted mt-1 text-xs">{group.reason}</dd>}
          </div>
          <div>
            <dt className={labelStyle}>Competing spends</dt>
            <dd className="mt-1 flex flex-wrap items-center justify-between gap-x-3">
              <span>{conflictText}</span>
              {conflicts && conflicts.ids.length > 0 && (
                <Link
                  className={linkStyle}
                  to={analysisPath(tx.txid, 'conflicts', [...conflicts.parents, ...conflicts.ids])}
                >
                  Compare spends <ArrowRightIcon className="size-3" aria-hidden="true" />
                </Link>
              )}
            </dd>
            {conflicts && !conflicts.complete && (
              <dd className="text-textMuted mt-1 text-xs">
                Checked {conflicts.read} of {conflicts.total} inputs.
              </dd>
            )}
            {conflicts && conflicts.ids.length > 0 && (
              <dd className="text-textMuted mt-1 text-xs">
                Includes archived alternatives that may no longer be active.
              </dd>
            )}
          </div>
        </dl>
      </div>
      <p className="text-textMuted border-accent/20 border-t pt-3 text-xs">
        The package rate combines this transaction and its unconfirmed ancestors. Estimates and
        local templates do not guarantee inclusion.
      </p>
    </div>
  );
}
