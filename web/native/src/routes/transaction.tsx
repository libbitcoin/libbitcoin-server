import { ErrorLine, ErrorPanel } from '@/components/error-notice';
import { Fiat } from '@/components/fiat';
import { ChevronDownIcon } from '@heroicons/react/24/outline';
import { RollupCard } from '@/components/rollup-card';
import { ConfirmationAnalyzer } from '@/components/confirmation-analyzer';
import { CopyButton } from '@/components/copy-button';
import { copyTextToClipboard } from '@/lib/utils/clipboard';
import { StatusPill } from '@/components/status-pill';
import { Spinner } from '@/components/spinner';
import { LiveStatus } from '@/components/live-status';
import { useOutputFeed } from '@/lib/hooks/useOutputFeed';
import type { OutputPoint } from '@/lib/output-feed';
import { type ReactNode, useEffect, useMemo, useState } from 'react';
import { Link, useLocation, useNavigate, useParams } from 'react-router-dom';
import {
  useLatestBlocks,
  useNetwork,
  useTransaction,
  useTransactionHeader,
  useTransactionInputScriptHex,
  useTransactionPrunedInputs,
  useTransactionOutputScriptHex,
  useTransactionOutputSpends,
} from '@/lib/hooks/useBlockchainData';
import { errorStatus } from '@/lib/api/errors';
import { transactionWithHeader } from '@/lib/confirmation';
import { RelativeTime } from '@/components/relative-time';
import { usePageTitle } from '@/lib/hooks/usePageTitle';
import { scriptHashFromAddress } from '@/lib/api/providers/libbitcoin-mapper';
import {
  formatBtc,
  formatHash,
  formatNumber,
  formatSats,
  formatTimestamp,
  satsToBtc,
} from '@/lib/utils/format';
import { isNullData } from '@/lib/utils/script';
import { FitHash } from '@/components/fit-hash';
import { MinerValue } from '@/components/miner-value';
import { SaveBookmarkButton } from '@/components/save-bookmark';
import {
  type NetworkParams,
  type TransactionInput,
  type TransactionOutput,
  type TransactionOutputSpend,
} from '@/lib/api/client';
import {
  addressPath,
  dashboardPath,
  transactionPath,
  transactionGraphPath,
  transactionInputPath,
  transactionOutputPath,
  blockByHashPath,
} from '@/lib/utils/routes';
import { rememberLibbitcoinAddressAlias } from '@/lib/utils/libbitcoin-address-alias';
import { HEADER_ACTION, PAGE_ACTIONS, PAGE_ASIDE, PAGE_HEADER, PAGE_IDENTIFIER, PAGE_LABEL, PAGE_SUBTITLE, PAGE_TITLE } from '@/lib/utils/styles';

function canonicalizeAddress(address: string, params: NetworkParams | undefined) {
  if (!params) return address;
  return scriptHashFromAddress(address, params)?.hash ?? address;
}

export function TransactionPage() {
  const { txid, index } = useParams();
  const identifier = txid?.toLowerCase() ?? '';
  const location = useLocation();
  const navigate = useNavigate();
  const { network, params: networkParams } = useNetwork();
  const { data: latestBlocks, isFetching: loadingTip, refetch: refetchTip } = useLatestBlocks(1);
  const {
    data: headerTx,
    isFetching: updatingHeader,
    isLoading: headerLoading,
    isError: headerIsError,
    error: headerError,
  } = useTransactionHeader(identifier);
  const {
    data: detailTx,
    isFetching: updatingDetails,
    isLoading: detailLoading,
    isError: detailIsError,
    error: detailError,
  } = useTransaction(identifier);
  const tx = useMemo(() => transactionWithHeader(detailTx, headerTx), [detailTx, headerTx]);
  const nominalOnly = tx?.size === undefined && tx?.nominal !== undefined;
  const size = tx?.size ?? tx?.nominal;
  const pruned = detailIsError && errorStatus(detailError) === 404;
  const {
    data: prunedInputs,
    isLoading: prunedInputsLoading,
    isError: prunedInputsIsError,
  } = useTransactionPrunedInputs(identifier, { enabled: pruned });
  const inputs = detailTx?.inputs ?? prunedInputs;
  const outputIndices = useMemo(
    () => tx?.outputs.map((output) => output.index) ?? [],
    [tx?.outputs]
  );
  const spendsQuery = useTransactionOutputSpends(identifier, outputIndices);
  const spendsByIndex = new Map(spendsQuery.data?.map((spend) => [spend.outputIndex, spend]));
  const targetMatch =
    index !== undefined && /^\d+$/u.test(index) ? /^\/v1\/(input|output)\//u.exec(location.pathname) : null;
  const targetKind = targetMatch?.[1];
  const targetIndex = targetMatch ? Number(index) : undefined;
  const feed = useOutputFeed(identifier, targetKind === 'output' ? targetIndex : undefined);
  const targetAvailable = Boolean(
    tx &&
    targetKind &&
    (targetKind === 'input' ? tx.inputs : tx.outputs).some((item) => item.index === targetIndex)
  );
  const hasError = headerIsError || (detailIsError && !pruned);
  const error = (headerIsError ? headerError : detailError) ?? null;
  const [expandedInputs, setExpandedInputs] = useState<Record<string, boolean | undefined>>({});
  const [expandedOutputs, setExpandedOutputs] = useState<Record<string, boolean | undefined>>({});
  usePageTitle(identifier ? `Tx ${formatHash(identifier, 8)}` : 'Transaction');

  useEffect(() => {
    if (!targetAvailable || !targetKind || targetIndex === undefined) return;
    // eslint-disable-next-line unicorn/prefer-query-selector -- Row ids are not CSS selectors.
    const target = document.getElementById(`${targetKind}-${String(targetIndex)}`);
    target?.scrollIntoView({ block: 'nearest' });
    target?.focus({ preventScroll: true });
  }, [identifier, targetKind, targetIndex, location.key, targetAvailable]);

  useEffect(() => {
    setExpandedInputs({});
    setExpandedOutputs({});
  }, [identifier]);

  useEffect(() => {
    if (!tx || !network || !networkParams) return;
    const addresses = new Set<string>();
    for (const input of tx.inputs) {
      if (input.address) addresses.add(input.address);
    }
    for (const output of tx.outputs) {
      if (output.address) addresses.add(output.address);
    }
    for (const address of addresses) {
      const scriptInfo = scriptHashFromAddress(address, networkParams);
      if (!scriptInfo) continue;
      rememberLibbitcoinAddressAlias(network, scriptInfo.hash, address);
    }
  }, [network, networkParams, tx]);

  useEffect(() => {
    if (!txid) return;
    const normalized = txid.toLowerCase();
    if (normalized !== txid) {
      void navigate(`${location.pathname.replace(txid, normalized)}${location.search}`, {
        replace: true,
      });
    }
  }, [location.pathname, location.search, navigate, txid]);

  if (!txid) {
    return (
      <div className="text-textPrimary py-10">
        <p className="text-textMuted">Transaction ID missing.</p>
        <Link to={dashboardPath()} className="text-accent hover:text-accentSecondary">
          Go back
        </Link>
      </div>
    );
  }

  const totalOutputBtc = formatBtc(satsToBtc(tx?.totalOutput));
  const totalInputBtc = formatBtc(satsToBtc(detailTx?.totalInput ?? headerTx?.totalInput));
  const feeRate =
    typeof tx?.feeRate === 'number'
      ? `${formatNumber(tx.feeRate, { maximumFractionDigits: 2 })} sat/vB`
      : '—';
  const queried = !tx
    ? undefined
    : tx.status === 'confirmed'
      ? 'confirmed'
      : tx.confirmable
        ? 'confirmable'
        : tx.coinbase
          ? 'unconfirmed'
          : 'unconfirmable';
  const status = feed.output
    ? feed.output.height === null
      ? 'confirmable'
      : 'confirmed'
    : feed.removed
      ? 'unconfirmable'
      : queried;
  const receivedTime = tx?.receivedTime;
  const receivedLine = receivedTime ? (
    <>
      <RelativeTime timestamp={receivedTime} /> · {formatTimestamp(receivedTime)}
    </>
  ) : (
    '—'
  );
  const tip = latestBlocks?.find((block) => !block.weak);
  const latestHeight = tip?.height;
  const blockHeight = feed.removed ? null : feed.output ? feed.output.height : tx?.blockHeight;
  const blockHash = blockHeight === tx?.blockHeight ? tx?.blockHash : undefined;
  const confirmations =
    typeof latestHeight === 'number' && typeof blockHeight === 'number'
      ? Math.max(0, latestHeight - blockHeight + 1)
      : feed.output || feed.removed
        ? 0
        : tx?.confirmations;

  return (
    <div className="space-y-8">
      {hasError ? (
        <ErrorPanel title="Could not load transaction" error={error} />
      ) : null}
      <header className={PAGE_HEADER}>
        <div className="min-w-0">
          <p className={PAGE_LABEL}>Transaction</p>
          <h1 tabIndex={-1} className={PAGE_TITLE}>
            {identifier.length > 8 ? `${identifier.slice(0, 8)}…` : identifier || '—'}
          </h1>
          <div className={PAGE_IDENTIFIER}>
            <p className="font-mono break-all">{identifier || '—'}</p>
            {identifier && <CopyButton value={identifier} label="Copy txid" />}
          </div>
          <p className={PAGE_SUBTITLE}>{receivedLine}</p>
          <div className="mt-2">
            <StatusPill status={status} />
          </div>
        </div>
        <div className={PAGE_ASIDE}>
          {targetKind === 'output' && (
            <LiveStatus state={feed.live ? 'live' : feed.phase === 'reconnecting' ? 'reconnecting' : 'connecting'} />
          )}
          <div className={PAGE_ACTIONS}>
            {tx && (
              <Link className={HEADER_ACTION} to={transactionGraphPath(identifier)}>
                Explore graph
              </Link>
            )}
            {tx && <SaveBookmarkButton target={{ kind: 'transaction', txid: identifier }} />}
          </div>
        </div>
      </header>

      <RollupCard title="Transaction details">
        <InfoItem label="Confirmations" value={confirmations ?? '—'} />
        <InfoItem
          label="Block height"
          value={
            blockHash && typeof blockHeight === 'number' ? (
              <Link
                to={blockByHashPath(blockHash)}
                className="text-accent hover:text-accentSecondary"
              >
                {formatNumber(blockHeight, { maximumFractionDigits: 0 })}
              </Link>
            ) : typeof blockHeight === 'number' ? (
              formatNumber(blockHeight, { maximumFractionDigits: 0 })
            ) : (
              '—'
            )
          }
        />
        <InfoItem
          label="Block hash"
          value={
            blockHash ? (
              <span className="flex items-center gap-2">
                <span data-fit className="min-w-0 flex-1 overflow-hidden whitespace-nowrap">
                  <Link
                    to={blockByHashPath(blockHash)}
                    className="text-accent hover:text-accentSecondary"
                  >
                    <FitHash value={blockHash} />
                  </Link>
                </span>
                <CopyButton value={blockHash} label="Copy block hash" />
              </span>
            ) : (
              '—'
            )
          }
        />
        <InfoItem label="Total output" value={<>{totalOutputBtc}<Fiat sats={tx?.totalOutput} /></>} />
        <InfoItem label="Total input" value={<>{totalInputBtc}<Fiat sats={detailTx?.totalInput ?? headerTx?.totalInput} /></>} />
        <InfoItem label="Fee" value={<>{formatSats(tx?.feeSats)}<Fiat sats={tx?.feeSats} /></>} />
        <InfoItem label="Fee rate" value={feeRate} />
        <InfoItem
          label={nominalOnly ? 'Nominal size' : 'Size'}
          value={size !== undefined ? `${formatNumber(size)} bytes` : '—'}
        />
        <InfoItem
          label="Weight"
          value={nominalOnly ? 'Pruned' : formatNumber(tx?.weight, { maximumFractionDigits: 0 })}
        />
        <InfoItem label="Version" value={tx?.version ?? '—'} />
        <InfoItem label="Locktime" value={tx?.locktime ?? '—'} />
        {tx?.inputs[0]?.isCoinbase && (
          <InfoItem label="Miner" value={<MinerValue coinbase={tx} />} />
        )}
      </RollupCard>

      {!targetKind && tx?.status === 'unconfirmed' &&
        !tx.coinbase && !tx.inputs[0]?.isCoinbase && (
          <RollupCard title="Confirmation analyzer">
            <ConfirmationAnalyzer
              tx={tx}
              inputs={inputs}
              loadingInputs={detailLoading || prunedInputsLoading}
              updating={loadingTip || updatingHeader || updatingDetails}
              tip={tip}
              onRetryTip={() => void refetchTip()}
            />
          </RollupCard>
        )}

      {tx && targetKind && !targetAvailable && (
        <ErrorLine>
          {targetKind === 'input' ? 'Input' : 'Output'} {targetIndex} does not exist in this
          transaction.
        </ErrorLine>
      )}

      <section className="grid gap-6 lg:grid-cols-2">
        <div className="border-accent/30 min-w-0 rounded-xl border">
          <header className="border-accentSecondary/30 border-b px-4 py-3">
            <h2 className="text-accent text-sm font-semibold tracking-wide uppercase">Inputs</h2>
          </header>
          <div className="divide-accentSecondary/30 divide-y">
            {!detailTx && detailLoading && (
              <p className="px-4 py-4">
                <Spinner label="Loading inputs…" />
              </p>
            )}
            {pruned && prunedInputsLoading && (
              <p className="px-4 py-4">
                <Spinner label="Loading inputs…" />
              </p>
            )}
            {pruned && prunedInputsIsError && (
              <p className="text-textMuted px-4 py-4 text-sm">Inputs are pruned at this height.</p>
            )}
            {detailTx && detailTx.inputs.length === 0 && (
              <p className="text-textMuted px-4 py-4 text-sm">No inputs (coinbase transaction)</p>
            )}
            {inputs?.map((input) => {
              const key = inputKey(input);
              return (
                <TransactionInputRow
                  key={key}
                  txid={identifier}
                  input={input}
                  isHighlighted={targetKind === 'input' && targetIndex === input.index}
                  isExpanded={Boolean(expandedInputs[key])}
                  onToggle={() => {
                    setExpandedInputs((prev) => ({
                      ...prev,
                      [key]: !prev[key],
                    }));
                  }}
                />
              );
            })}
          </div>
        </div>

        <div className="border-accent/30 min-w-0 rounded-xl border">
          <header className="border-accentSecondary/30 flex flex-wrap items-center justify-between gap-2 border-b px-4 py-3">
            <h2 className="text-accent text-sm font-semibold tracking-wide uppercase">Outputs</h2>
            {outputIndices.length > 0 && (
              <button
                type="button"
                onClick={() => {
                  void spendsQuery.refetch();
                }}
                disabled={spendsQuery.isFetching}
                className="text-accent hover:text-accentSecondary text-xs disabled:cursor-wait disabled:opacity-60"
              >
                {spendsQuery.isFetching ? (
                  <Spinner label="Checking spend status…" className="" />
                ) : (
                  'Refresh spend status'
                )}
              </button>
            )}
          </header>
          <div className="divide-accentSecondary/30 divide-y">
            {!tx && (headerLoading || detailLoading) && (
              <p className="px-4 py-4">
                <Spinner label="Loading outputs…" />
              </p>
            )}
            {tx?.outputs.map((output) => {
              const key = outputKey(output);
              return (
                <TransactionOutputRow
                  key={key}
                  txid={identifier}
                  output={output}
                  isHighlighted={targetKind === 'output' && targetIndex === output.index}
                  spend={spendsQuery.isError ? undefined : spendsByIndex.get(output.index)}
                  spendLoading={spendsQuery.isPending}
                  spenders={targetKind === 'output' && targetIndex === output.index ? feed.output?.spenders : undefined}
                  isExpanded={Boolean(expandedOutputs[key])}
                  onToggle={() => {
                    setExpandedOutputs((prev) => ({
                      ...prev,
                      [key]: !prev[key],
                    }));
                  }}
                />
              );
            })}
          </div>
        </div>
      </section>
    </div>
  );
}

function InfoItem({ label, value }: { label: string; value: ReactNode }) {
  return (
    <div className="min-w-0 space-y-1">
      <p className="text-accentSecondary text-xs tracking-wide uppercase">{label}</p>
      <div className="text-textPrimary text-sm">{value}</div>
    </div>
  );
}

function TransactionInputRow({
  txid,
  input,
  isHighlighted,
  isExpanded,
  onToggle,
}: {
  txid: string;
  input: TransactionInput;
  isHighlighted: boolean;
  isExpanded: boolean;
  onToggle: () => void;
}) {
  const key = inputKey(input);
  const { params: networkParams } = useNetwork();
  const icons = (
    <span className="ml-auto flex items-center gap-2 text-xs">
      <SaveBookmarkButton target={{ kind: 'input', txid, index: input.index }} compact />
      <button
        type="button"
        onClick={onToggle}
        aria-expanded={isExpanded}
        aria-label={isExpanded ? 'Less' : 'More'}
        title={isExpanded ? 'Less' : 'More'}
        className="text-textMuted hover:text-accent shrink-0"
      >
        <ChevronDownIcon
          aria-hidden="true"
          className={`text-accent h-4 w-4 transition-transform ${isExpanded ? 'rotate-180' : ''}`}
        />
      </button>
    </span>
  );

  return (
    <div
      id={`input-${String(input.index)}`}
      role="group"
      aria-label={`Input ${String(input.index)}`}
      tabIndex={-1}
      className={`scroll-mt-24 px-4 py-3 text-sm ${isHighlighted ? 'bg-accent/10 ring-accent ring-2 ring-inset' : ''}`}
    >
      <div className="flex items-start gap-2">
        <PointIndex txid={txid} index={input.index} kind="input" />
        <p data-fit className="text-textMuted min-w-0 flex-1 overflow-hidden text-xs whitespace-nowrap">
          {input.address ? (
            <Link
              to={addressPath(canonicalizeAddress(input.address, networkParams))}
              className="text-accent hover:text-accentSecondary"
              state={{ displayAddress: input.address }}
              title="Spent output payment address"
            >
              <FitHash value={input.address} className="font-mono" />
            </Link>
          ) : input.isCoinbase ? (
            'Coinbase'
          ) : (
            'Unknown address'
          )}
        </p>
        {typeof input.valueSats === 'number' && (
          <p className="text-textPrimary shrink-0 font-medium">{formatSats(input.valueSats)}</p>
        )}
        {input.isCoinbase && icons}
      </div>
      {!input.isCoinbase && (
        <div className="text-textMuted mt-1 flex flex-wrap items-center gap-3 text-xs">
          <span data-fit className="min-w-0 flex-1 overflow-hidden whitespace-nowrap">
            {input.prevTxId && (
              <Link
                to={
                  typeof input.prevOutputIndex === 'number'
                    ? transactionOutputPath(input.prevTxId, input.prevOutputIndex)
                    : transactionPath(input.prevTxId)
                }
                className="text-accent hover:text-accentSecondary font-mono"
                title="Spends output"
              >
                <FitHash value={input.prevTxId} />
                {typeof input.prevOutputIndex === 'number' ? `:${String(input.prevOutputIndex)}` : ''}
              </Link>
            )}
          </span>
          {icons}
        </div>
      )}
      <>
        {isExpanded && (
          <div className="mt-3 space-y-3 text-xs">
            {input.scriptType && <DetailRow label="Script type" value={input.scriptType} />}
            {input.pruned && (
              <p className="text-textMuted">Script and witness are pruned at this height.</p>
            )}
            {input.script && (
              <ScriptDetail kind="input" txid={txid} index={input.index} script={input.script} />
            )}
            {input.witness && input.witness.length > 0 && (
              <div className="space-y-1">
                <p className="text-accentSecondary text-[10px] tracking-wide uppercase">
                  Witness stack ({input.witness.length})
                </p>
                <div className="space-y-1">
                  {input.witness.map((item, idx) => (
                    <code
                      key={`${key}-witness-${String(idx)}`}
                      className="text-textMuted bg-inset block rounded px-2 py-1 font-mono text-[11px] break-all"
                    >
                      {item || '(empty byte string)'}
                    </code>
                  ))}
                </div>
              </div>
            )}
            {typeof input.sequence === 'number' && (
              <DetailRow
                label="Sequence"
                value={`0x${input.sequence.toString(16).toUpperCase()}`}
              />
            )}
          </div>
        )}
      </>
    </div>
  );
}

function TransactionOutputRow({
  txid,
  output,
  isHighlighted,
  spend,
  spendLoading,
  spenders,
  isExpanded,
  onToggle,
}: {
  txid: string;
  output: TransactionOutput;
  isHighlighted: boolean;
  spend?: TransactionOutputSpend;
  spendLoading: boolean;
  spenders?: readonly OutputPoint[];
  isExpanded: boolean;
  onToggle: () => void;
}) {
  const { params: networkParams } = useNetwork();
  const unspendable = isNullData(output.script?.mnemonic);
  const confirmedSpender = spenders?.find((spender) => spender.height !== null);
  const pendingSpenders = spenders
    ? spenders.filter((spender) => spender.height === null)
    : spend?.status === 'pending'
      ? spend.spenders.map((point) => ({ hash: point.txid, index: point.inputIndex, height: null }))
      : [];

  return (
    <div
      id={`output-${String(output.index)}`}
      role="group"
      aria-label={`Output ${String(output.index)}`}
      tabIndex={-1}
      className={`scroll-mt-24 px-4 py-3 text-sm ${isHighlighted ? 'bg-accent/10 ring-accent ring-2 ring-inset' : ''}`}
    >
      <div className="flex items-start gap-2">
        <PointIndex txid={txid} index={output.index} kind="output" />
        <p data-fit className="text-textMuted min-w-0 flex-1 overflow-hidden text-xs whitespace-nowrap">
          {output.address ? (
            <Link
              to={addressPath(canonicalizeAddress(output.address, networkParams))}
              className="text-accent hover:text-accentSecondary"
              state={{ displayAddress: output.address }}
              title="Output payment address"
            >
              <FitHash value={output.address} className="font-mono" />
            </Link>
          ) : (
            'Unknown address'
          )}
        </p>
        <p className="text-textPrimary shrink-0 font-medium">{formatSats(output.valueSats)}</p>
      </div>
      <div className="text-textMuted mt-1 flex flex-wrap items-center gap-3 text-xs">
        <span data-fit aria-live="polite" className="min-w-0 flex-1 overflow-hidden whitespace-nowrap">
          {confirmedSpender ? (
            <Link
              to={transactionInputPath(confirmedSpender.hash, confirmedSpender.index)}
              className="text-accent hover:text-accentSecondary font-mono"
              title="Spent by input"
            >
              <FitHash value={confirmedSpender.hash} />:{confirmedSpender.index}
            </Link>
          ) : pendingSpenders.length > 0 ? (
            <span className="text-amber-300">Spend pending</span>
          ) : spenders && !unspendable ? (
            <span className="text-emerald-300">Unspent</span>
          ) : spendLoading ? (
            <Spinner label="Checking spend status…" className="" />
          ) : spend?.status === 'spent' ? (
            <Link
              to={transactionInputPath(spend.txid, spend.inputIndex)}
              className="text-accent hover:text-accentSecondary font-mono"
              title="Spent by input"
            >
              <FitHash value={spend.txid} />:{spend.inputIndex}
            </Link>
          ) : unspendable ? (
            <span className="text-amber-300">Unspendable</span>
          ) : spend?.status === 'unspent' ? (
            <span className="text-emerald-300">Unspent</span>
          ) : (
            'Spend status unavailable'
          )}
        </span>
        <span className="ml-auto flex items-center gap-2">
          <SaveBookmarkButton target={{ kind: 'output', txid, index: output.index }} compact />
          <button
            type="button"
            onClick={onToggle}
            aria-expanded={isExpanded}
            aria-label={isExpanded ? 'Less' : 'More'}
            title={isExpanded ? 'Less' : 'More'}
            className="text-textMuted hover:text-accent shrink-0"
          >
            <ChevronDownIcon
              aria-hidden="true"
              className={`text-accent h-4 w-4 transition-transform ${isExpanded ? 'rotate-180' : ''}`}
            />
          </button>
        </span>
      </div>
      <>
        {isExpanded && (
          <div className="mt-3 space-y-3 text-xs">
            {pendingSpenders.length > 0 && <PendingSpends spenders={pendingSpenders} />}
            {output.scriptType && <DetailRow label="Script type" value={output.scriptType} />}
            {output.script && (
              <ScriptDetail kind="output" txid={txid} index={output.index} script={output.script} />
            )}
          </div>
        )}
      </>
    </div>
  );
}

// The pooled inputs that spend an output.
function PendingSpends({ spenders }: { spenders: readonly OutputPoint[] }) {
  return (
    <div className="space-y-1">
      <p className="text-accentSecondary text-[10px] tracking-wide uppercase">Pending spends</p>
      <div className="bg-inset space-y-1 rounded px-2 py-1 font-mono text-[11px]">
        {spenders.map((spender) => (
          <Link
            key={`${spender.hash}:${String(spender.index)}`}
            to={transactionInputPath(spender.hash, spender.index)}
            className="text-accent hover:text-accentSecondary block break-all"
            title="Spent by input"
          >
            {spender.hash}:{spender.index}
          </Link>
        ))}
      </div>
    </div>
  );
}

function inputKey(input: { prevTxId?: string; index: number }) {
  return `${input.prevTxId ?? 'coinbase'}-${String(input.index)}`;
}

function outputKey(output: { index: number }) {
  return `output-${String(output.index)}`;
}

// The index of an input or output, which copies its point when clicked.
function PointIndex({ txid, index, kind }: { txid: string; index: number; kind: 'input' | 'output' }) {
  const [copied, setCopied] = useState(false);

  useEffect(() => {
    if (!copied) return;
    const timer = setTimeout(() => {
      setCopied(false);
    }, 1500);
    return () => {
      clearTimeout(timer);
    };
  }, [copied]);

  const label = copied ? 'Copied' : `Copy ${kind} point`;
  return (
    <button
      type="button"
      onClick={() => {
        void copyTextToClipboard(`${txid}:${String(index)}`).then(setCopied);
      }}
      aria-label={label}
      title={label}
      className="text-textMuted bg-accent/10 hover:text-accent shrink-0 rounded px-1.5 font-mono text-xs tabular-nums"
    >
      {copied ? '✓' : `#${String(index)}`}
    </button>
  );
}

// A script as its mnemonic, or as its hex, fetched when first shown.
function ScriptDetail({
  kind,
  txid,
  index,
  script,
}: {
  kind: 'input' | 'output';
  txid: string;
  index: number;
  script: { mnemonic?: string; hex?: string };
}) {
  const [hex, setHex] = useState(false);
  const fetch = hex && script.hex === undefined;
  const input = useTransactionInputScriptHex(txid, index, { enabled: fetch && kind === 'input' });
  const output = useTransactionOutputScriptHex(txid, index, { enabled: fetch && kind === 'output' });
  const query = kind === 'input' ? input : output;
  const value = !hex
    ? (script.mnemonic ?? '')
    : script.hex ?? (query.isError ? 'Script unavailable' : query.data);

  return (
    <div className="space-y-1">
      <p className="text-accentSecondary text-[10px] tracking-wide uppercase">
        Script ·{' '}
        <button
          type="button"
          onClick={() => {
            setHex(!hex);
          }}
          className="text-accent hover:text-accentSecondary uppercase"
          title={hex ? 'Show the script mnemonic' : 'Show the script hex'}
        >
          {hex ? 'hex' : 'mnemonic'}
        </button>
      </p>
      <code className="text-textMuted bg-inset block rounded px-2 py-1 font-mono text-[11px] break-all">
        {value === undefined ? <Spinner label="Loading…" className="" /> : value || '(empty)'}
      </code>
    </div>
  );
}

function DetailRow({ label, value }: { label: string; value: string }) {
  return (
    <div className="space-y-1">
      <p className="text-accentSecondary text-[10px] tracking-wide uppercase">{label}</p>
      <code className="text-textMuted bg-inset block rounded px-2 py-1 font-mono text-[11px] break-all">
        {value}
      </code>
    </div>
  );
}
