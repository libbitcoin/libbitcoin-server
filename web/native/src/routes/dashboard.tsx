import { inferAddressType } from '@/lib/utils/address';
import { ErrorPanel } from '@/components/error-notice';
import { Fiat } from '@/components/fiat';
import { type ReactNode, useState } from 'react';
import { XMarkIcon } from '@heroicons/react/24/outline';
import { SocketStatus } from '@/components/live-status';
import { Link } from 'react-router-dom';
import { type BlockSummary, type Faucet, useServerInfo } from '@/lib/api/client';
import {
  useAddressBalance,
  useBlockStats,
  useBlockchainEventStatus,
  useFees,
  useLatestBlocks,
  useRecentMiners,
  useRecentTransactions,
  useTransactionSizes,
  useServerConfiguration,
} from '@/lib/hooks/useBlockchainData';
import { RelativeTime } from '@/components/relative-time';
import { usePageTitle } from '@/lib/hooks/usePageTitle';
import {
  formatBytes,
  formatNumber,
  formatRate,
  formatSats,
  formatTimestamp,
  formatVirtualSize,
  satsToBtc,
  transactionRate,
} from '@/lib/utils/format';
import { HashText } from '@/components/hash-text';
import { MinerShareCard } from '@/components/miner-share';
import { BlockMinerValue } from '@/components/miner-value';
import { WeakBranchBadge } from '@/components/branch-notice';
import { Spinner } from '@/components/spinner';
import QRCode from 'react-qr-code';
import { CopyButton } from '@/components/copy-button';
import { coinUnit } from '@/lib/wallet';
import { PAGE_LABEL, PAGE_SUBTITLE, PAGE_TITLE, TABLE_FRAME, TABLE_HEADER } from '@/lib/utils/styles';
import {
  addressPath,
  blockByHashPath,
  blockByHeightPath,
  blocksPath,
  configurationPath,
  faucetPath,
  feesPath,
  topPath,
  transactionPath,
  transactionsPath,
} from '@/lib/utils/routes';

const DASHBOARD_BLOCK_SAMPLE_SIZE = 144;
const LATEST_BLOCK_TABLE_LIMIT = 8;
const RECENT_TRANSACTION_LIMIT = 10;
const DONATE_CLOSED_KEY = 'dashboardDonateClosed';

export function DashboardPage() {
  usePageTitle();
  const [donateClosed, setDonateClosed] = useState(() => sessionStorage.getItem(DONATE_CLOSED_KEY) === 'true');
  const info = useServerInfo();
  const { data: fees } = useFees();
  const estimate = fees?.estimates?.economical?.['1'];
  const nextBlockRate =
    typeof estimate === 'number'
      ? estimate
      : fees && fees.virtual > 0
        ? fees.fee / fees.virtual
        : undefined;
  const recentTransactions = useRecentTransactions(RECENT_TRANSACTION_LIMIT);
  const eventStatus = useBlockchainEventStatus();
  const websocket = eventStatus.transport === 'websocket';
  const connectionUrl = websocket ? info.endpoint?.replace(/^http/u, 'ws') : info.endpoint;
  const connectionLabel =
    info.connectionState === 'offline'
      ? '[disconnected]'
      : info.connectionState === 'unknown'
        ? '[connecting]'
        : `${connectionUrl ?? info.label}${
            websocket
              ? info.connectionState === 'degraded'
                ? ' [HTTP unavailable]'
                : ''
              : ' [HTTP polling]'
          }`;
  const {
    data: configuration,
    isError: configurationError,
    isFetching: configurationFetching,
    refetch: retryConfiguration,
  } = useServerConfiguration();
  const donateAddress = donateClosed ? undefined : configuration?.donateAddress;
  const faucet = configuration?.faucet;
  const {
    data: blocks,
    isLoading: blocksLoading,
    isError: blocksError,
    error: blocksErrorValue,
  } = useLatestBlocks(DASHBOARD_BLOCK_SAMPLE_SIZE);
  const latestBlock = blocks?.[0];
  const visibleBlocks = blocks?.slice(0, LATEST_BLOCK_TABLE_LIMIT);
  // The miners of the share card, read by height, name those of the strong chain.
  const recentMiners = useRecentMiners(DASHBOARD_BLOCK_SAMPLE_SIZE);
  const knownMiner = (block?: { height: number; weak?: boolean }) => {
    if (!block || block.weak || recentMiners.isError) return undefined;
    if (!recentMiners.data) return 'pending' as const;
    const { top, miners } = recentMiners.data;
    return block.height <= top ? miners.at(top - block.height) : undefined;
  };
  const statsTarget = latestBlock?.hash ?? '';
  const { data: latestStats, isLoading: latestStatsLoading } = useBlockStats(statsTarget, {
    enabled: latestBlock !== undefined,
  });
  const summary = summarizeBlocks(blocks ?? []);
  const sampleSize = blocks?.length ?? 0;
  const showStatsPlaceholder = latestBlock !== undefined && latestStatsLoading;

  return (
    <div className="space-y-8">
      {blocksError ? (
        <ErrorPanel title="Could not load dashboard" error={blocksErrorValue} />
      ) : null}

      <header className="flex flex-wrap items-start justify-between gap-4">
        <div>
          <p className={PAGE_LABEL}>Server</p>
          <h1 tabIndex={-1} className={PAGE_TITLE}>
            Overview
          </h1>
          <p className={PAGE_SUBTITLE}>The chain, pool and services of this node.</p>
        </div>
        <SocketStatus />
      </header>

      <section
        className={`grid gap-4 sm:grid-cols-2 ${donateAddress && faucet ? 'xl:grid-cols-5' : donateAddress || faucet ? 'xl:grid-cols-4' : 'xl:grid-cols-6'}`}
      >
        {donateAddress && (
          <Donate
            address={donateAddress}
            name={configuration?.donateName}
            message={configuration?.donateMessage}
            wide={faucet ? 'xl:col-span-3' : ''}
            onClose={() => {
              sessionStorage.setItem(DONATE_CLOSED_KEY, 'true');
              setDonateClosed(true);
            }}
          />
        )}
        {faucet && configuration && (
          <FaucetTotal faucet={faucet} unit={coinUnit(configuration.coin, configuration.network)} />
        )}
        <OverviewCard
          label="Top Block"
          value={
            latestBlock ? (
              <Link to={topPath()} className="text-accent hover:text-accentSecondary">
                {formatNumber(latestBlock.height, { maximumFractionDigits: 0 })}
              </Link>
            ) : blocksLoading ? (
              <Spinner label="Loading…" />
            ) : (
              '—'
            )
          }
          detail={latestBlock ? <RelativeTime timestamp={latestBlock.timestamp} /> : '—'}
        />
        <OverviewCard
          label="Avg Interval"
          value={formatInterval(summary.averageIntervalSeconds)}
          detail={formatIntervalSampleDetail(summary.intervalCount)}
        />
        <OverviewCard
          label="Avg Block Size"
          value={formatBytes(summary.averageSizeBytes)}
          detail={summary.largestBlock ? `Peak ${formatBytes(summary.largestBlock.size)}` : '—'}
        />
        <OverviewCard
          label="Avg Tx / Block"
          value={formatNumber(summary.averageTxCount, { maximumFractionDigits: 0 })}
          detail={
            typeof latestBlock?.txCount === 'number'
              ? `Top ${formatNumber(latestBlock.txCount, { maximumFractionDigits: 0 })}`
              : '—'
          }
        />
        <OverviewCard
          label="Next Block Fee"
          value={
            nextBlockRate === undefined ? (
              '—'
            ) : (
              <Link to={feesPath()} className="text-accent hover:text-accentSecondary">
                {`${formatNumber(nextBlockRate, { maximumFractionDigits: 2 })} sat/vB`}
              </Link>
            )
          }
          detail={
            fees
              ? `${typeof estimate === 'number' ? 'estimate' : 'pool average'} · ${formatNumber(fees.count, { maximumFractionDigits: 0 })} txs`
              : '—'
          }
        />
        <MinerShareCard
          count={DASHBOARD_BLOCK_SAMPLE_SIZE}
          wide={faucet ? `sm:col-span-2 ${donateAddress ? 'xl:col-span-1' : ''}` : ''}
        />
      </section>

      <section className="grid gap-6 xl:grid-cols-[minmax(0,1.5fr)_minmax(20rem,1fr)]">
        <div className="border-accent/30 bg-surface/80 space-y-5 rounded-2xl border p-6">
          <div className="flex flex-wrap items-start justify-between gap-4">
            <div className="space-y-2">
              <p className="text-accentSecondary text-xs tracking-wide uppercase">Latest Block</p>
              <h2 className="text-accent text-2xl font-semibold">
                {latestBlock ? (
                  <Link to={blockByHeightPath(latestBlock.height)} className="hover:text-accentSecondary">
                    {formatNumber(latestBlock.height, { maximumFractionDigits: 0 })}
                  </Link>
                ) : blocksLoading ? (
                  <Spinner label="Loading…" />
                ) : (
                  '—'
                )}
              </h2>
              <p className="text-textPrimary font-mono text-xs break-all">
                {latestBlock ? (
                  <Link to={blockByHashPath(latestBlock.hash)} className="text-accent hover:text-accentSecondary">
                    <HashText value={latestBlock.hash} />
                  </Link>
                ) : (
                  '—'
                )}
              </p>
              <p className="text-textMuted text-sm">
                {latestBlock ? (
                  <>
                    <RelativeTime timestamp={latestBlock.timestamp} /> · {formatTimestamp(latestBlock.timestamp)}
                  </>
                ) : blocksLoading ? (
                  <Spinner label="Waiting for block data…" />
                ) : (
                  'Block data unavailable'
                )}
              </p>
            </div>
          </div>

          <div className="grid gap-4 sm:grid-cols-2 lg:grid-cols-3">
            <PanelStat
              label="Transactions"
              value={formatNumber(latestBlock?.txCount, { maximumFractionDigits: 0 })}
            />
            <PanelStat label="Size" value={formatBytes(latestBlock?.size)} />
            <PanelStat
              label="Weight"
              value={
                typeof latestStats?.weight === 'number'
                  ? formatNumber(latestStats.weight, { maximumFractionDigits: 0 })
                  : showStatsPlaceholder
                    ? '…'
                    : '—'
              }
            />
            <PanelStat
              label="Fees"
              value={
                typeof latestStats?.feesSats === 'number'
                  ? <>{formatSats(latestStats.feesSats)}<Fiat sats={latestStats.feesSats} /></>
                  : showStatsPlaceholder
                    ? '…'
                    : '—'
              }
            />
            <PanelStat
              label="Subsidy"
              value={
                typeof latestStats?.subsidySats === 'number'
                  ? <>{formatSats(latestStats.subsidySats)}<Fiat sats={latestStats.subsidySats} /></>
                  : showStatsPlaceholder
                    ? '…'
                    : '—'
              }
            />
            <PanelStat label="Miner" value={<BlockMinerValue hash={latestBlock?.hash} known={knownMiner(latestBlock)} />} />
          </div>
        </div>

        <div className="grid gap-6">
          <div className="border-accent/30 bg-surface/80 space-y-5 rounded-2xl border p-6">
            <div className="flex items-start justify-between gap-3">
              <div className="space-y-2">
                <p className="text-accentSecondary text-xs tracking-wide uppercase">Server</p>
                <h2 className="text-accent text-xl font-semibold">
                  <Link to={configurationPath()} className="hover:text-accentSecondary">
                    Server Status
                  </Link>
                </h2>
              </div>
            </div>

            <div className="space-y-3">
              <p className="text-accentSecondary text-xs tracking-wide uppercase">Connection</p>
              <p
                role="status"
                aria-label={`Server connection: ${info.connectionState}`}
                className="text-textPrimary font-mono text-sm break-all"
              >
                {connectionLabel}
              </p>
            </div>

            {configurationError && (
              <div role="status" className="text-textMuted space-y-2 text-sm">
                <p>Server configuration unavailable. Retrying automatically.</p>
                <button
                  type="button"
                  disabled={configurationFetching}
                  onClick={() => {
                    void retryConfiguration();
                  }}
                  className="text-accent hover:text-accentSecondary disabled:opacity-50"
                >
                  {configurationFetching ? <Spinner label="Retrying…" /> : 'Retry configuration'}
                </button>
              </div>
            )}

            {configuration && (
              <>
                <ConfigGroup title="Store configuration">
                  <Flags
                    items={[
                      ['Address index', configuration.address],
                      ['Client filters index', configuration.filter],
                      ['Silent payments index', configuration.silent],
                      ['Turbo', configuration.turbo],
                    ]}
                  />
                </ConfigGroup>
                <ConfigGroup title="Node services">
                  <Flags
                    items={[
                      ['Blocks', configuration.services.blocks],
                      ['Limited', configuration.services.limited],
                      ['Witness', configuration.services.witness],
                      ['Filters', configuration.services.filters],
                      ['Privacy', configuration.services.privacy],
                    ]}
                  />
                </ConfigGroup>
                <ConfigGroup title="Peer protocol">
                  <Flags
                    items={[
                      ['Relay', configuration.protocol.relay],
                      ['Compact', configuration.protocol.compact],
                      ['Address', configuration.protocol.address],
                      ['Witness tx', configuration.protocol.witness_tx],
                      ['Memory pool', configuration.protocol.memory_pool],
                      ['Not found', configuration.protocol.not_found],
                      ['Reject', configuration.protocol.reject],
                      ['Alert', configuration.protocol.alert],
                    ]}
                  />
                </ConfigGroup>
                <ConfigGroup title="Configured forks">
                  <div className="flex flex-wrap gap-1.5">
                    {configuration.forks.map((fork) => (
                      <span
                        key={fork}
                        className="text-textPrimary bg-accentSecondary/15 rounded-full px-2 py-0.5 font-mono text-xs"
                      >
                        {fork}
                      </span>
                    ))}
                  </div>
                </ConfigGroup>
              </>
            )}
          </div>
        </div>
      </section>

      <section>
        <header className="mb-4 flex items-center justify-between gap-4">
          <h2 className="text-accent text-lg font-semibold">Latest Blocks</h2>
          <Link to={blocksPath()} className="text-accent hover:text-accentSecondary text-sm">
            All blocks →
          </Link>
        </header>
        <div className={TABLE_FRAME}>
          <table className="divide-accentSecondary/30 min-w-full divide-y text-sm">
            <thead className={TABLE_HEADER}>
              <tr>
                <th className="px-4 py-3 text-left">Height</th>
                <th className="px-4 py-3 text-left">Hash</th>
                <th className="px-4 py-3 text-left">Age</th>
                <th className="px-4 py-3 text-left">Miner</th>
                <th className="px-4 py-3 text-right">Txs</th>
                <th className="px-4 py-3 text-right">Size</th>
              </tr>
            </thead>
            <tbody>
              {blocksLoading && (
                <tr>
                  <td colSpan={6} className="px-4 py-6 text-center">
                    <Spinner label="Loading latest blocks…" />
                  </td>
                </tr>
              )}
              {!blocksLoading && sampleSize === 0 && (
                <tr>
                  <td colSpan={6} className="text-textMuted px-4 py-6 text-center">
                    No blocks available.
                  </td>
                </tr>
              )}
              {!blocksLoading &&
                visibleBlocks?.map((block) => (
                  <tr key={block.hash} className="hover:bg-accentSecondary/10">
                    <td className="px-4 py-3">
                      <span className="flex items-center gap-2">
                        <Link
                          to={
                            block.weak ? blockByHashPath(block.hash) : blockByHeightPath(block.height)
                          }
                          className="text-accent hover:text-accentSecondary font-medium"
                        >
                          {formatNumber(block.height, { maximumFractionDigits: 0 })}
                        </Link>
                        {block.weak && <WeakBranchBadge />}
                      </span>
                    </td>
                    <td className="text-textPrimary px-4 py-3">
                      <Link to={blockByHashPath(block.hash)} className="text-accent hover:text-accentSecondary">
                        <HashText value={block.hash} className="font-mono" />
                      </Link>
                    </td>
                    <td className="text-textMuted px-4 py-3">
                      <RelativeTime timestamp={block.timestamp} />
                    </td>
                    <td className="text-textPrimary px-4 py-3">
                      <BlockMinerValue hash={block.hash} known={knownMiner(block)} />
                    </td>
                    <td className="text-textPrimary px-4 py-3 text-right">
                      {formatNumber(block.txCount, { maximumFractionDigits: 0 })}
                    </td>
                    <td className="text-textPrimary px-4 py-3 text-right">
                      {formatBytes(block.size)}
                    </td>
                  </tr>
                ))}
            </tbody>
          </table>
        </div>
      </section>

      <section>
        <header className="mb-4 flex items-center justify-between gap-4">
          <h2 className="text-accent text-lg font-semibold">Recent Transactions</h2>
          <Link to={transactionsPath()} className="text-accent hover:text-accentSecondary text-sm">
            All transactions →
          </Link>
        </header>
        <div className={TABLE_FRAME}>
          <table className="divide-accentSecondary/30 min-w-full table-fixed divide-y text-sm">
            <thead className={TABLE_HEADER}>
              <tr>
                <th className="px-4 py-3 text-left">TxID</th>
                <th className="w-28 px-4 py-3 text-left">Received</th>
                <th className="hidden w-28 px-4 py-3 text-right sm:table-cell">Fee</th>
                <th className="hidden w-28 px-4 py-3 text-right sm:table-cell">Size</th>
                <th className="hidden w-28 px-4 py-3 text-right sm:table-cell">Rate</th>
              </tr>
            </thead>
            <tbody>
              {recentTransactions.length === 0 && (
                <tr>
                  <td colSpan={5} className="px-4 py-6 text-center">
                    <Spinner label="Waiting for transactions…" />
                  </td>
                </tr>
              )}
              {recentTransactions.map((tx) => (
                <RecentTransactionRow key={tx.txid} txid={tx.txid} received={tx.received} />
              ))}
            </tbody>
          </table>
        </div>
      </section>
    </div>
  );
}

function summarizeBlocks(blocks: BlockSummary[]) {
  if (blocks.length === 0) {
    return {
      averageIntervalSeconds: undefined,
      averageSizeBytes: undefined,
      averageTxCount: undefined,
      largestBlock: undefined,
      intervalCount: 0,
    };
  }

  const intervals: number[] = [];
  const sizes: number[] = [];
  const txCounts: number[] = [];
  let largestBlock: BlockSummary | undefined;

  for (const [index, block] of blocks.entries()) {
    if (typeof block.size === 'number') {
      sizes.push(block.size);
      if (!largestBlock || block.size > (largestBlock.size ?? -1)) {
        largestBlock = block;
      }
    }
    if (typeof block.txCount === 'number') {
      txCounts.push(block.txCount);
    }
    if (index > 0 && blocks[index - 1].timestamp > block.timestamp) {
      const previous = blocks[index - 1];
      intervals.push(previous.timestamp - block.timestamp);
    }
  }

  return {
    averageIntervalSeconds: averageOf(intervals),
    averageSizeBytes: averageOf(sizes),
    averageTxCount: averageOf(txCounts),
    largestBlock,
    intervalCount: intervals.length,
  };
}

function averageOf(values: number[]) {
  if (values.length === 0) return;
  return values.reduce((sum, value) => sum + value, 0) / values.length;
}

function formatInterval(seconds?: number) {
  if (seconds === undefined) return '—';
  if (seconds < 60) {
    return `${formatNumber(seconds, { maximumFractionDigits: 0 })} sec`;
  }
  if (seconds < 3_600) {
    return `${formatNumber(seconds / 60, { maximumFractionDigits: 1 })} min`;
  }
  return `${formatNumber(seconds / 3_600, { maximumFractionDigits: 2 })} hr`;
}

function formatIntervalSampleDetail(intervalCount: number) {
  if (intervalCount === 0) return '—';
  return `Last ${formatNumber(intervalCount, { maximumFractionDigits: 0 })} ${
    intervalCount === 1 ? 'interval' : 'intervals'
  }`;
}

function OverviewCard({
  label,
  value,
  detail,
}: {
  label: string;
  value: ReactNode;
  detail: ReactNode;
}) {
  return (
    <div className="border-accent/30 bg-surface/80 space-y-2 rounded-2xl border p-5">
      <p className="text-accentSecondary text-xs tracking-wide uppercase">{label}</p>
      <div className="text-textPrimary text-2xl font-semibold">{value}</div>
      <p className="text-textMuted text-sm">{detail}</p>
    </div>
  );
}

function PanelStat({ label, value }: { label: string; value: ReactNode }) {
  return (
    <div className="border-accentSecondary/20 bg-accent/5 rounded-xl border p-3">
      <p className="text-accentSecondary text-xs tracking-wide uppercase">{label}</p>
      <p className="text-textPrimary mt-2 text-sm">{value}</p>
    </div>
  );
}

// The node's donation name linked to its address, the address copyable, its
// message and its code.
// What the faucet of the node holds and pays for a claim.
function FaucetTotal({ faucet, unit }: { faucet: Faucet; unit: string }) {
  const { data: balance, isLoading } = useAddressBalance(faucet.address);
  const coins = (sats: number) => formatNumber(satsToBtc(sats), { maximumFractionDigits: 8 });
  return (
    <OverviewCard
      label="Faucet"
      value={
        <>
          <Link to={faucetPath()} className="text-accent hover:text-accentSecondary">
            {balance === undefined ? (isLoading ? '…' : '—') : coins(balance)}
          </Link>{' '}
          {balance !== undefined && <span className="text-textMuted text-base font-normal">{unit}</span>}
        </>
      }
      detail={faucet.amount === undefined ? '—' : `${coins(faucet.amount)} ${unit} per claim`}
    />
  );
}

function Donate({
  address,
  name,
  message,
  wide,
  onClose,
}: {
  address: string;
  name?: string;
  message?: string;
  wide: string;
  onClose: () => void;
}) {
  return (
    <div className={`border-accent/30 bg-surface/80 relative flex items-center gap-4 rounded-2xl border p-5 sm:col-span-2 ${wide}`}>
      <button
        type="button"
        aria-label="Close"
        title="Close"
        className="text-textMuted hover:text-accent absolute top-2 right-2"
        onClick={onClose}
      >
        <XMarkIcon className="h-4 w-4" aria-hidden="true" />
      </button>
      <div className={`min-w-0 space-y-2 ${message ? 'max-w-[50%] shrink-0' : 'flex-1'}`}>
        <p className="text-accentSecondary text-xs tracking-wide uppercase">Donate</p>
        {inferAddressType(address) ? (
          <Link
            to={addressPath(address)}
            title={address}
            className="text-accent hover:text-accentSecondary block truncate text-2xl font-semibold"
          >
            {name ?? address}
          </Link>
        ) : (
          <p title={address} className="text-accent block truncate text-2xl font-semibold">
            {name ?? address}
          </p>
        )}
        <div className="flex min-w-0 items-center gap-1.5">
          <span className="text-textMuted truncate font-mono text-sm" title={address}>
            {address}
          </span>
          <CopyButton value={address} label="Copy donation address" />
        </div>
      </div>
      {message && (
        <p className="text-textMuted min-w-0 flex-1 self-start text-left text-sm leading-relaxed">{message}</p>
      )}
      <Link to={addressPath(address)} title={address} className="mr-3 w-20 shrink-0">
        <QRCode
          value={address}
          size={80}
          style={{ height: 'auto', maxWidth: '100%', width: '100%' }}
          bgColor="transparent"
          fgColor="var(--theme-accent)"
          level="Q"
        />
      </Link>
    </div>
  );
}

function ConfigGroup({ title, children }: { title: string; children: ReactNode }) {
  return (
    <section className="space-y-2">
      <h3 className="text-accentSecondary text-xs tracking-wide uppercase">{title}</h3>
      {children}
    </section>
  );
}

function Flags({ items }: { items: ReadonlyArray<readonly [string, boolean | undefined]> }) {
  const reported = items.filter(([, enabled]) => enabled !== undefined);
  return (
    <div className="flex flex-wrap gap-1.5">
      {reported.map(([label, enabled]) => (
        <span
          key={label}
          title={`${label}: ${enabled ? 'On' : 'Off'}`}
          className={`rounded-full border px-2 py-0.5 text-xs ${enabled ? 'border-emerald-500/50 bg-emerald-500/15 text-emerald-300' : 'text-textMuted border-slate-500/40'}`}
        >
          {label}
        </span>
      ))}
    </div>
  );
}

function RecentTransactionRow({
  txid,
  received,
}: {
  txid: string;
  received: number;
}) {
  const { data: sizes } = useTransactionSizes(txid);
  const fee = sizes?.fee;
  return (
    <tr className="hover:bg-accentSecondary/10">
      <td className="truncate px-4 py-3">
        <Link to={transactionPath(txid)} className="text-accent hover:text-accentSecondary font-mono">
          {txid}
        </Link>
      </td>
      <td className="text-textMuted px-4 py-3 whitespace-nowrap">
        <RelativeTime timestamp={received} short present="just now" />
      </td>
      <td className="text-textPrimary hidden px-4 py-3 text-right tabular-nums sm:table-cell">
        {fee === undefined ? '…' : `${formatNumber(fee, { maximumFractionDigits: 0 })} sat`}
      </td>
      <td className="text-textPrimary hidden px-4 py-3 text-right tabular-nums sm:table-cell">
        {sizes ? formatVirtualSize(sizes.virtual) : '…'}
      </td>
      <td className="text-textPrimary hidden px-4 py-3 text-right tabular-nums sm:table-cell">
        {sizes ? formatRate(transactionRate(sizes)) : '…'}
      </td>
    </tr>
  );
}
