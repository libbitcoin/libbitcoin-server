import { ErrorLine } from '@/components/error-notice';
import { Fiat } from '@/components/fiat';
import { Fragment, useCallback, useEffect, useLayoutEffect, useMemo, useRef, useState, type FormEvent, type ReactNode } from 'react';
import { LiveStatus } from '@/components/live-status';
import { ChevronDownIcon, XMarkIcon } from '@heroicons/react/24/outline';
import { Link, useNavigate } from 'react-router-dom';
import { AddressQRCode } from '@/components/qr-code';
import { CopyButton } from '@/components/copy-button';
import { RelativeTime } from '@/components/relative-time';
import { Spinner } from '@/components/spinner';
import { useAccountFeed, type AccountLoad, type BalanceStatus } from '@/app/account-feed';
import { type TransactionSizes } from '@/lib/api/client';
import { formatTimestamp, transactionRate } from '@/lib/utils/format';
import { useServerConfiguration, useTransactionSizes } from '@/lib/hooks/useBlockchainData';
import { formatTemplateRate } from '@/lib/utils/pool-template';
import { usePageTitle } from '@/lib/hooks/usePageTitle';
import { accountPath, addressPath, transactionOutputPath, transactionPath } from '@/lib/utils/routes';
import { PAGE_LABEL, PAGE_SUBTITLE, PAGE_TITLE, TABLE_FRAME, TABLE_HEADER } from '@/lib/utils/styles';
import {
  WALLET_READY,
  accountName,
  isSilentAccount,
  addAccounts,
  splitAccounts,
  coinUnit,
  satoshiUnit,
  formatAmount,
  loadSatoshis,
  saveSatoshis,
  setUnits,
  accountKey,
  loadWalletSatoshis,
  saveWalletSatoshis,
  loadAccounts,
  loadCollapsed,
  moveItem,
  runningTotals,
  spendGroups,
  type SpendGroup,
  saveAccounts,
  saveCollapsed,
  postedAccounts,
  toggleItem,
  isTainted,
  walletBalance,
  walletEntries,
  walletOutcomes,
  walletSummary,
  walletSession,
  outcomeNames,
  type OutcomeName,
  type TxStatus,
  type WalletAccount,
  type WalletConflict,
  type WalletEntry,
  type WalletLedger,
  type WalletTx,
  type WalletOutcome,
} from '@/lib/wallet';

const CARD = 'border-accent/30 bg-surface/80 rounded-2xl border p-5';
const TX_PAGE = 50;
const NORMAL = 'text-sky-300';
const RECEIVED = 'text-emerald-300';
const SPENT = 'text-violet-300';
const CAUTION = 'text-amber-300';
const INPUT =
  'border-accent/30 bg-background text-textPrimary focus:border-accent min-w-0 flex-1 rounded-md border px-3 py-2 font-mono text-sm';
const ACTION =
  'border-accent/40 text-accent hover:bg-accentSecondary/20 rounded-md border px-4 py-2 text-sm disabled:opacity-50';

/** The coin unit of the node, empty until its configuration is known. */
export function useCoinUnit(): string {
  const { data: configuration } = useServerConfiguration();
  return configuration ? coinUnit(configuration.coin, configuration.network) : '';
}

function FeedStatus({ status }: { status: BalanceStatus }) {
  if (status === 'empty') return null;
  if (status === 'live' || status === 'loading') {
    return <LiveStatus state={status === 'live' ? 'live' : 'connecting'} />;
  }
  return (
    <p role="status" className={`${CAUTION} text-sm`}>
      {status === 'stale' ? 'Balance out of date' : status === 'incomplete' ? 'Incomplete balance' : 'Balance unavailable'}
    </p>
  );
}

const SLOW_LOAD_MS = 10_000;

// Milliseconds as minutes and seconds.
function elapsed(milliseconds: number): string {
  const seconds = Math.floor(milliseconds / 1_000);
  const minutes = Math.floor(seconds / 60);
  return minutes > 0 ? `${String(minutes)}m ${String(seconds % 60).padStart(2, '0')}s` : `${String(seconds)}s`;
}

// The current scan, including a rescan while the last balance remains visible.
function AccountPending({ load }: { load?: AccountLoad }) {
  const [now, setNow] = useState(() => Date.now());
  const started = load?.started;
  useEffect(() => {
    if (started === undefined) return;
    const timer = setInterval(() => {
      setNow(Date.now());
    }, 1_000);
    return () => {
      clearInterval(timer);
    };
  }, [started]);

  if (load?.failure !== undefined) {
    return (
      <div className="space-y-3">
        <ErrorLine>{load.failure}</ErrorLine>
        <button type="button" className={ACTION} onClick={load.retry}>
          Retry
        </button>
      </div>
    );
  }

  if (load?.phase === 'unavailable')
    return <p className="text-textMuted text-sm">Accounts load over a live connection to the node, which this page does not have.</p>;

  if (started === undefined && (load?.phase === 'connecting' || load?.phase === 'reconnecting'))
    return (
      <Spinner label={load.phase === 'connecting' ? 'Connecting to the node…' : 'Reconnecting to the node…'} />
    );

  const spent = started === undefined ? 0 : Math.max(now - started, 0);
  return (
    <div className="space-y-3">
      <Spinner label={started === undefined ? 'Scanning…' : `Scanning… ${elapsed(spent)}`} />
      {spent >= SLOW_LOAD_MS && load && (
        <div className="flex flex-wrap items-center gap-3">
          <p className="text-textMuted text-sm">An account with a long history can take minutes to load.</p>
          <button type="button" className={ACTION} onClick={load.cancel}>
            Cancel
          </button>
        </div>
      )}
    </div>
  );
}

/** The descriptors of accounts shown in satoshis, kept for the life of this tab. */
export function useSatoshis() {
  const [satoshis, setSatoshis] = useState(loadSatoshis);
  useEffect(() => {
    saveSatoshis(satoshis);
  }, [satoshis]);
  return [satoshis, setSatoshis] as const;
}

/** Whether a wallet page balance is shown in satoshis, kept for the life of this tab. */
export function useWalletSatoshis() {
  const [inSatoshis, setInSatoshis] = useState(loadWalletSatoshis);
  useEffect(() => {
    saveWalletSatoshis(inSatoshis);
  }, [inSatoshis]);
  return [inSatoshis, setInSatoshis] as const;
}

/** A wallet page header: its label, the balance of its accounts and the time of their latest tx. */
export function WalletHeader({
  label,
  accounts,
  totalAccounts = accounts.length,
  pending,
  unit,
  inSatoshis,
  onUnit,
  status,
}: {
  label: string;
  accounts: readonly WalletAccount[];
  totalAccounts?: number;
  pending: number;
  unit: string;
  inSatoshis: boolean;
  onUnit: () => void;
  status: BalanceStatus;
}) {
  const summary = useMemo(() => (accounts.length > 0 ? walletSummary(accounts) : undefined), [accounts]);
  const balance = summary?.balance ?? 0;
  return (
    <header className="flex flex-wrap items-start justify-between gap-4">
      <div>
        <p className={PAGE_LABEL}>{label}</p>
        <h1 tabIndex={-1} className={`${PAGE_TITLE} tabular-nums`}>
          {!summary && status !== 'empty' ? '—' : braced(formatAmount(balance, inSatoshis), summary?.tainted ?? false)}{' '}
          <UnitToggle unit={inSatoshis ? satoshiUnit(unit) : unit} onToggle={onUnit} className="text-base font-normal" />
          {summary && <Fiat sats={balance} className="text-textMuted block text-sm font-normal" />}
        </h1>
        <p className={PAGE_SUBTITLE}>
          {pending > 0 ? (
            <Spinner label={`Loading ${String(pending)} account${pending === 1 ? '' : 's'}`} />
          ) : status === 'incomplete' ? (
            `${String(accounts.length)} of ${String(totalAccounts)} accounts loaded`
          ) : summary?.latest ? (
            <>
              Most recent transaction <RelativeTime timestamp={summary.latest} old /> · {formatTimestamp(summary.latest)}
            </>
          ) : summary ? (
            'No transactions yet'
          ) : (
            status === 'empty' ? '0 accounts' : 'No accounts loaded'
          )}
        </p>
      </div>
      <FeedStatus status={status} />
    </header>
  );
}

/** The opened accounts that have loaded. */
export function loadedAccounts(
  descriptors: readonly string[],
  opened: Readonly<Record<string, WalletAccount>>
): WalletAccount[] {
  return descriptors.flatMap((descriptor) => opened[descriptor] ?? []);
}

/** The error of a feed or form. */
export function FeedError({ error, onClose }: { error?: string; onClose: () => void }) {
  if (error === undefined) return null;
  return (
    <div className={`${CARD} flex items-start justify-between gap-4`}>
      <ErrorLine>{error}</ErrorLine>
      <button type="button" aria-label="Close" title="Close" className="text-textMuted hover:text-accent shrink-0" onClick={onClose}>
        <XMarkIcon className="h-4 w-4" aria-hidden="true" />
      </button>
    </div>
  );
}

// A watch-only wallet: the account descriptors kept in the page, each
// scanned by the node and kept current while open.
export function WalletPage() {
  usePageTitle('Wallet');
  const unit = useCoinUnit();
  const [accounts, setAccounts] = useState(loadAccounts);
  const [wallet] = useState(() => walletSession(accounts, (descriptor) => {
    setAccounts((current) => current.filter((account) => account !== descriptor));
  }));
  const [collapsed, setCollapsed] = useState(loadCollapsed);
  const [satoshis, setSatoshis] = useSatoshis();
  const [walletSatoshis, setWalletSatoshis] = useWalletSatoshis();
  const [input, setInput] = useState('');
  const { status, opened, refused, pending, load, error, setError } = useAccountFeed(accounts, wallet);
  const loaded = useMemo(() => loadedAccounts(accounts, opened), [accounts, opened]);
  const satoshiKeys = useMemo(() => new Set(satoshis.map((account) => accountKey(account))), [satoshis]);
  const collapsedKeys = useMemo(() => new Set(collapsed), [collapsed]);
  const refusedKeys = useMemo(() => new Set(refused), [refused]);
  useEffect(() => {
    saveAccounts(accounts);
  }, [accounts]);
  useEffect(() => {
    saveCollapsed(collapsed);
  }, [collapsed]);
  useEffect(() => {
    const opener = window.opener as Window | null;
    if (!opener) return;
    const receive = (event: MessageEvent) => {
      if (event.source !== opener) return;
      const added = postedAccounts(event.data);
      if (added) setAccounts((current) => addAccounts(current, added));
    };
    window.addEventListener('message', receive);
    opener.postMessage({ type: WALLET_READY }, '*');
    return () => {
      window.removeEventListener('message', receive);
    };
  }, []);

  function add(event: FormEvent) {
    event.preventDefault();
    const descriptors = splitAccounts(input);
    if (descriptors.length === 0) return;
    const added = addAccounts(accounts, descriptors).slice(accounts.length);
    if (added.length === 0) {
      setError(descriptors.length === 1 ? 'That account is already in the wallet.' : 'Those accounts are already in the wallet.');
      return;
    }

    setError(undefined);
    setAccounts([...added, ...accounts]);
    setInput('');
  }

  return (
    <div className="space-y-8">
      <WalletHeader
        label="Wallet"
        accounts={loaded}
        totalAccounts={accounts.length}
        pending={pending}
        unit={unit}
        inSatoshis={walletSatoshis}
        onUnit={() => {
          setWalletSatoshis(!walletSatoshis);
          setSatoshis(setUnits(satoshis, accounts, !walletSatoshis));
        }}
        status={status}
      />

      <form onSubmit={add} className="flex gap-3">
        <input
          value={input}
          onChange={(event) => {
            setInput(event.target.value);
          }}
          onPaste={(event) => {
            const pasted = event.clipboardData.getData('text');
            if (!/[\r\n]/u.test(pasted)) return;
            event.preventDefault();
            const start = event.currentTarget.selectionStart ?? input.length;
            const end = event.currentTarget.selectionEnd ?? input.length;
            setInput(`${input.slice(0, start)}${splitAccounts(pasted).join(' ')}${input.slice(end)}`);
          }}
          placeholder="Descriptor, address, or script hash"
          aria-label="Descriptor, address, or script hash"
          autoComplete="off"
          autoCorrect="off"
          autoCapitalize="off"
          spellCheck={false}
          className={INPUT}
        />
        <button type="submit" disabled={!input.trim()} className={ACTION}>
          Add
        </button>
      </form>

      <FeedError
        error={error}
        onClose={() => {
          setError(undefined);
        }}
      />

      {accounts.map((descriptor, index) => (
        <AccountCard
          key={descriptor}
          descriptor={descriptor}
          account={opened[descriptor]}
          refused={refusedKeys.has(descriptor)}
          load={load(descriptor)}
          unit={unit}
          inSatoshis={satoshiKeys.has(accountKey(descriptor))}
          onUnit={() => {
            setSatoshis(setUnits(satoshis, [descriptor], !satoshiKeys.has(accountKey(descriptor))));
          }}
          linked
          collapsed={collapsedKeys.has(descriptor)}
          onToggle={() => {
            setCollapsed(toggleItem(collapsed, descriptor));
          }}
          onMoveEarlier={
            index > 0
              ? () => {
                  setAccounts(moveItem(accounts, index, -1));
                }
              : undefined
          }
          onMoveLater={
            index < accounts.length - 1
              ? () => {
                  setAccounts(moveItem(accounts, index, 1));
                }
              : undefined
          }
          onRemove={() => {
            wallet.remove(descriptor);
          }}
        />
      ))}
    </div>
  );
}

/**
 * An account: its descriptor linked to its json, its balance linked to its
 * page, the qr code of its receive address linked to that address, and its
 * txs. Ordering and removal are offered where handled.
 */
export function AccountCard({
  descriptor,
  account,
  refused = false,
  load,
  address,
  unit,
  inSatoshis,
  onUnit,
  linked = false,
  collapsed = false,
  onToggle,
  onMoveEarlier,
  onMoveLater,
  onRemove,
  onAdd,
  added = false,
}: {
  descriptor: string;
  account?: WalletAccount;
  refused?: boolean;
  load?: AccountLoad;
  address?: string;
  unit: string;
  inSatoshis: boolean;
  onUnit: () => void;
  linked?: boolean;
  collapsed?: boolean;
  onToggle?: () => void;
  onMoveEarlier?: () => void;
  onMoveLater?: () => void;
  onRemove?: () => void;
  onAdd?: () => void;
  added?: boolean;
}) {
  const conflicts = useMemo(() => account?.conflicts ?? [], [account]);
  const entries = useMemo(
    () => (account ? walletEntries(account.txs, account.height, conflicts) : walletEntries([], 0)),
    [account, conflicts]
  );
  const balance = useMemo(() => walletBalance(entries, conflicts), [entries, conflicts]);
  const [legend, setLegend] = useState(false);
  const [gutter, setGutter] = useState(0);
  const outcomes = useMemo(() => walletOutcomes(entries, conflicts), [entries, conflicts]);
  const receive = account?.branches[0]?.next_address ?? '';
  const shown = inSatoshis ? satoshiUnit(unit) : unit;
  const format = (satoshis: number) => formatAmount(satoshis, inSatoshis);
  const toggleUnit = onUnit;

  const tainted = isTainted(balance);
  const total = account && braced(format(balance.confirmed + balance.immature), tainted);
  const held = balance.confirmed + balance.immature;
  const tone = !account ? 'text-textPrimary' : held < 0 ? SPENT : held > 0 ? 'text-accent' : 'text-textPrimary';
  const title = (
    <>
      <span className={`${tone} min-w-0 font-mono text-xs break-all`} title={descriptor}>
        {accountName(descriptor)}
      </span>
      <span className="flex shrink-0 items-center gap-4">
        {total === undefined ? (
          <span className="text-textMuted text-sm">
            {refused || load?.failure !== undefined || load?.phase === 'unavailable' ? (
              'Unavailable'
            ) : (
              <Spinner label="Loading…" />
            )}
          </span>
        ) : (
          <span className={`${tone} text-sm tabular-nums`}>
            {total}{' '}
            <span
              className="text-textMuted hover:text-accent"
              title="Change unit"
              onClick={(event) => {
                event.stopPropagation();
                toggleUnit();
              }}
            >
              {shown}
            </span>
          </span>
        )}
        {onToggle && (
          <ChevronDownIcon
            aria-hidden="true"
            className={`text-accent h-5 w-5 shrink-0 transition-transform ${collapsed ? '' : 'rotate-180'}`}
          />
        )}
      </span>
    </>
  );

  return (
    <section className="border-accent/30 bg-surface/80 rounded-2xl border" aria-label={descriptor}>
      {address === undefined && (
        <h2>
          {onToggle ? (
            <button
              type="button"
              aria-expanded={!collapsed}
              onClick={onToggle}
              className="flex w-full items-center justify-between gap-4 rounded-2xl px-6 py-4 text-left"
            >
              {title}
            </button>
          ) : (
            <div className="flex items-center justify-between gap-4 px-6 py-4">{title}</div>
          )}
        </h2>
      )}

      {(load?.stale || load?.failure !== undefined) && (
        <div className="border-accent/20 space-y-2 border-t px-6 py-4">
          {load.stale && (
            <p className={`${CAUTION} text-sm`}>Showing the last known balance. Account data may be out of date.</p>
          )}
          {!refused && <AccountPending load={load} />}
        </div>
      )}

      {!collapsed && (
        <div className={`space-y-5 p-6 ${address === undefined ? 'border-accent/20 border-t' : ''}`}>
          <div className="flex flex-wrap justify-end gap-2">
            {onAdd && <CardAction onClick={added ? undefined : onAdd}>{added ? 'In wallet' : 'Add to wallet'}</CardAction>}
            <CardAction
              onClick={
                account &&
                (() => {
                  exportAccount(account);
                })
              }
            >
              Export JSON
            </CardAction>
            {onRemove && (
              <>
                <CardAction onClick={onMoveEarlier}>Up</CardAction>
                <CardAction onClick={onMoveLater}>Down</CardAction>
                <CardAction onClick={onRemove} danger>
                  Delete
                </CardAction>
              </>
            )}
          </div>

          {account === undefined ? (
            !refused && load?.failure === undefined && <AccountPending load={load} />
          ) : (
            <>
              <div className="grid gap-6 sm:grid-cols-[minmax(0,1fr)_auto]">
                <div aria-label="Balance">
                  <p className="text-textMuted text-sm">{tainted ? 'Balance (with caveats)' : 'Balance'}</p>
                  <p className="text-accent text-3xl font-semibold tabular-nums">
                    {linked ? (
                      <Link to={accountPath(descriptor)} className="hover:text-accentSecondary" title="Account page">
                        {braced(format(balance.confirmed + balance.immature), tainted)}
                      </Link>
                    ) : (
                      braced(format(balance.confirmed + balance.immature), tainted)
                    )}{' '}
                    <UnitToggle unit={shown} onToggle={toggleUnit} className="text-base font-normal" />
                  </p>
                  <ul className="text-textMuted mt-3 space-y-0.5 font-mono text-xs">
                    {address !== undefined ? (
                      <li className="flex items-center gap-1">
                        <span className="min-w-0 break-all">{address}</span>
                        <CopyButton value={address} label="Copy address" />
                      </li>
                    ) : (
                      account.branches.map((branch, index) => (
                        <li key={index} className="flex items-center gap-1">
                          <span className="min-w-0 break-all" title={branch.descriptor}>
                            {accountName(branch.descriptor)}
                          </span>
                          <CopyButton value={branch.descriptor} label="Copy descriptor" />
                          <span className="shrink-0 font-sans">
                            · {branch.used.toLocaleString()} address{branch.used === 1 ? '' : 'es'} used
                          </span>
                        </li>
                      ))
                    )}
                  </ul>
                </div>
                {receive && (
                  <div className="w-40 place-self-start">
                    {isSilentAccount(descriptor) ? (
                      <div title={receive}>
                        <AddressQRCode value={receive} />
                      </div>
                    ) : (
                      <Link to={addressPath(receive)} className="block" title={receive}>
                        <AddressQRCode value={receive} />
                      </Link>
                    )}
                    <div className="text-textMuted mt-2 flex items-center justify-center gap-1 text-xs">
                      <span>
                        {isSilentAccount(descriptor)
                          ? 'Silent payment address'
                          : address === undefined
                            ? 'Next receive address'
                            : 'This address'}
                      </span>
                      <CopyButton value={receive} label="Copy address" />
                    </div>
                  </div>
                )}
              </div>

              {outcomes.length > 1 && (
                <Rollup title={`${outcomes.length.toLocaleString()} Outcomes`}>
                  <OutcomeList
                    outcomes={outcomes}
                    pending={entries.pending}
                    held={held}
                    conflicted={conflicts.length > 0}
                    inSatoshis={inSatoshis}
                    indent={entries.length > 0 ? gutter : 0}
                  />
                </Rollup>
              )}


              <Rollup
                title={`${entries.length.toLocaleString()} Transaction${entries.length === 1 ? '' : 's'}`}
                action={
                  entries.length > 0 && (
                    <button
                      type="button"
                      aria-expanded={legend}
                      onClick={() => {
                        setLegend(!legend);
                      }}
                      className="text-accent cursor-pointer text-sm"
                    >
                      {legend ? 'Hide legend' : 'Legend'}
                    </button>
                  )
                }
              >
                {entries.length === 0 ? (
                  <p className="text-textMuted text-sm">No transactions yet.</p>
                ) : (
                  <>
                    {legend && <LedgerLegend />}
                    <TransactionList entries={entries} conflicts={conflicts} unit={shown} inSatoshis={inSatoshis} onUnit={toggleUnit} onGutter={setGutter} />
                  </>
                )}
              </Rollup>
            </>
          )}
        </div>
      )}
    </section>
  );
}

// A section under a heading that opens and closes it, open at first.
function Rollup({ title, action, children }: { title: string; action?: ReactNode; children: ReactNode }) {
  const [open, setOpen] = useState(true);
  return (
    <div>
      <div className="mb-3 flex items-center justify-between gap-4">
      <h3>
        <button
          type="button"
          aria-expanded={open}
          onClick={() => {
            setOpen(!open);
          }}
          className="text-accent flex items-center gap-2 text-lg font-semibold"
        >
          {title}
          <ChevronDownIcon aria-hidden="true" className={`h-5 w-5 shrink-0 transition-transform ${open ? 'rotate-180' : ''}`} />
        </button>
      </h3>
      {open && action}
      </div>
      {open && children}
    </div>
  );
}

// The outcomes of the pending txs on the range from the least to the most,
// then each as a ledger of the txs that confirm in it up from the balance.
function OutcomeList({
  outcomes,
  pending,
  held,
  conflicted,
  inSatoshis,
  indent,
}: {
  outcomes: readonly WalletOutcome[];
  pending: readonly WalletEntry[];
  held: number;
  conflicted: boolean;
  inSatoshis: boolean;
  indent: number;
}) {
  const named = outcomes.map((outcome) => ({ outcome, names: outcomeNames(outcome, conflicted) }));
  const points = [
    ...named.map(({ outcome, names }) => ({ value: outcome.value, names })),
    ...(outcomes.some((outcome) => outcome.value === 0) ? [] : [{ value: 0, names: ['confirmed' as const] }]),
  ];
  points.sort((a, b) => a.value - b.value);
  const values = points.map((point) => point.value);
  const low = Math.min(...values);
  const span = Math.max(...values) - low || 1;
  const at = (value: number) => ((value - low) / span) * 100;
  const sorted = [...named].sort((a, b) => b.outcome.value - a.outcome.value);
  const placed = useLabelRows(points.map((point) => `${outcomeLabel(point.names)} ${formatAmount(held + point.value, inSatoshis)}`).join());

  return (
    <div className="border-accent/20 @container rounded-lg border px-4">
      <div
        ref={placed.bar}
        className="bg-accent/40 relative mx-1 h-px"
        style={{
          marginTop: `${String(placed.above === 0 ? 20 : LABEL_TOP + placed.above * LABEL_ROW)}px`,
          marginBottom: `${String(LABEL_TOP + Math.max(placed.below, 1) * LABEL_ROW + 8)}px`,
        }}
      >
        {points.map((point, index) => {
          const left = at(point.value);
          const label = placed.labels[index];
          const offset = LABEL_TOP + (label?.row ?? 0) * LABEL_ROW;
          const above = label?.side === 'above';
          return (
            <Fragment key={point.value}>
              <span className="bg-accent absolute -top-1.5 h-3 w-px" style={{ left: `${String(left)}%` }} />
              {label !== undefined && label.row > 0 && (
                <span
                  className="bg-accent/30 absolute w-px"
                  style={{ left: `${String(left)}%`, height: `${String(offset - 8)}px`, ...(above ? { bottom: '6px' } : { top: '6px' }) }}
                />
              )}
              <span
                data-label
                className={`absolute text-xs whitespace-nowrap ${label ? '' : 'invisible'}`}
                style={{
                  left: `${String(label?.x ?? 0)}px`,
                  textAlign: label?.align ?? 'center',
                  ...(above ? { bottom: `${String(offset - 4)}px` } : { top: `${String(offset)}px` }),
                }}
                data-at={left}
              >
                <span className="block">{outcomeLabel(point.names)}</span>
                <span className="text-textMuted block tabular-nums">{formatAmount(held + point.value, inSatoshis)}</span>
              </span>
            </Fragment>
          );
        })}
      </div>
      <ul className={`divide-accent/10 border-accent/10 grid gap-x-4 divide-y border-t @3xl:gap-x-3 ${OUTCOME_COLUMNS}`} style={{ paddingLeft: indent }}>
        {sorted.map(({ outcome, names }) => (
          <OutcomeItem key={outcome.txs.join()} outcome={outcome} label={outcomeLabel(names)} pending={pending} held={held} inSatoshis={inSatoshis} />
        ))}
      </ul>
    </div>
  );
}

const LABEL_TOP = 16;
const LABEL_ROW = 36;
const LABEL_GAP = 12;

interface PlacedLabel {
  x: number;
  row: number;
  side: 'below' | 'above';
  align: 'left' | 'center' | 'right';
}

// Labels of a bar, each aligned on its tick toward the middle of the bar, in
// the first lane where it overlaps no other label: below, above, then further
// rows of each. Labels are in tick order.
function useLabelRows(key: string) {
  const bar = useRef<HTMLDivElement>(null);
  const [placed, setPlaced] = useState<{ labels: PlacedLabel[]; below: number; above: number }>({ labels: [], below: 1, above: 0 });
  useLayoutEffect(() => {
    const element = bar.current;
    if (!element) return;
    const place = () => {
      const width = element.offsetWidth;
      const ends: number[] = [];
      const labels = [...element.querySelectorAll<HTMLElement>('[data-label]')].map((label) => {
        const size = label.offsetWidth;
        const at = Number(label.dataset.at);
        const tick = (at / 100) * width;
        const align = at < 50 ? 'left' : at > 50 ? 'right' : 'center';
        const start = align === 'left' ? tick : align === 'right' ? tick - size : tick - size / 2;
        const x = Math.min(Math.max(start, 0), Math.max(width - size, 0));
        let lane = ends.findIndex((end) => end + LABEL_GAP <= x);
        if (lane < 0) lane = ends.push(0) - 1;
        ends[lane] = x + size;
        return { x, row: Math.floor(lane / 2), side: lane % 2 === 0 ? 'below' : 'above', align } as const;
      });
      setPlaced({ labels, below: Math.ceil(ends.length / 2), above: Math.floor(ends.length / 2) });
    };
    place();
    const observer = new ResizeObserver(place);
    observer.observe(element);
    return () => {
      observer.disconnect();
    };
  }, [key]);
  return { bar, ...placed };
}

const OUTCOME_COLUMNS =
  'grid-cols-[minmax(0,1fr)_auto_1rem] @xl:grid-cols-[max-content_minmax(0,1fr)_auto_11rem_1rem] @3xl:grid-cols-[max-content_minmax(0,1fr)_8.5rem_8rem_2rem]';
const SUBGRID = 'col-span-full grid grid-cols-subgrid';

function OutcomeItem({
  outcome,
  label,
  pending,
  held,
  inSatoshis,
}: {
  outcome: WalletOutcome;
  label: string;
  pending: readonly WalletEntry[];
  held: number;
  inSatoshis: boolean;
}) {
  const [open, setOpen] = useState(false);
  const confirms = new Set(outcome.txs);
  const rows = pending.filter((entry) => confirms.has(entry.tx.hash));
  const format = (satoshis: number) => formatAmount(satoshis, inSatoshis);

  return (
    <li className={`py-2 ${SUBGRID}`}>
      <button
        type="button"
        aria-expanded={rows.length > 0 ? open : undefined}
        disabled={rows.length === 0}
        onClick={() => {
          setOpen(!open);
        }}
        className={`items-center text-left ${SUBGRID}`}
        title={`${rows.length.toLocaleString()} of ${pending.length.toLocaleString()} unconfirmed`}
      >
        <span className="truncate text-sm">{label}</span>
        <span className={`hidden text-right text-sm tabular-nums @xl:col-start-3 @xl:block ${changeTone(outcome.value)}`}>
          {signed(outcome.value, inSatoshis)}
        </span>
        <span className="text-right text-sm tabular-nums">{format(held + outcome.value)}</span>
        {rows.length > 0 ? (
          <ChevronDownIcon aria-hidden="true" className={`text-accent h-4 w-4 shrink-0 justify-self-end transition-transform ${open ? 'rotate-180' : ''}`} />
        ) : (
          <span />
        )}
      </button>
      {open && rows.length > 0 && (
        <ul className={`divide-accent/10 mt-2 mb-1 divide-y text-sm ${SUBGRID}`}>
          {rows.map((entry) => (
            <li key={entry.tx.hash} className={`items-baseline py-1.5 ${SUBGRID}`}>
              <Link to={transactionPath(entry.tx.hash)} className="text-accent hover:text-accentSecondary min-w-0 truncate font-mono @xl:col-start-2">
                {entry.tx.hash}
              </Link>
              <span className={`text-right tabular-nums ${changeTone(entry.amount)}`}>{signed(entry.amount, inSatoshis)}</span>
            </li>
          ))}
        </ul>
      )}
    </li>
  );
}

const changeTone = (value: number) => (value < 0 ? SPENT : value > 0 ? RECEIVED : 'text-textMuted');

const signed = (value: number, inSatoshis: boolean) => `${value > 0 ? '+' : ''}${formatAmount(value, inSatoshis)}`;

const OUTCOME_TEXT: Record<OutcomeName, string> = {
  confirmed: 'Confirmed',
  ceiling: 'Ceiling',
  optimistic: 'Max',
  expected: 'Expected',
  pessimistic: 'Min',
  floor: 'Floor',
};

const outcomeLabel = (names: readonly OutcomeName[]) => names.map((name) => OUTCOME_TEXT[name]).join(' · ');

// The txs of an account, most recent first, a page at a time.
function TransactionList({
  entries,
  conflicts,
  unit,
  inSatoshis,
  onUnit,
  onGutter,
}: {
  entries: WalletLedger;
  conflicts: readonly WalletConflict[];
  unit: string;
  inSatoshis: boolean;
  onUnit: () => void;
  onGutter: (gutter: number) => void;
}) {
  const [shown, setShown] = useState(TX_PAGE);
  const totals = useMemo(() => runningTotals(entries), [entries]);
  const [oldest, setOldest] = useState(false);
  const rowOf = useCallback((index: number) => (oldest ? entries.length - 1 - index : index), [entries, oldest]);
  const ordered = useMemo(
    () => Array.from({ length: Math.min(shown, entries.length) }, (_, index) => entries.entry(rowOf(index))),
    [entries, rowOf, shown]
  );
  const status = useCallback((index: number) => entries.status(rowOf(index)), [entries, rowOf]);
  const groups = useMemo(
    () => spendGroups(entries, conflicts, shown, oldest).map((group) => ({ ...group, lane: 0 })),
    [entries, conflicts, shown, oldest]
  );
  const lanes = groups.reduce((most, group) => Math.max(most, group.lane + 1), 0);
  const stub = groups.some((group) => group.contested && group.outside.length > 0) ? STUB_WIDTH : 0;
  const gutter = Math.max(SORT_WIDTH, LANE_WIDTH * lanes + LANE_WIDTH + stub);
  const indent = { paddingLeft: gutter + 16 };
  useEffect(() => {
    onGutter(gutter);
  }, [gutter, onGutter]);
  const listRef = useRef<HTMLUListElement>(null);
  const rowRefs = useRef<(HTMLLIElement | null)[]>([]);
  const [layout, setLayout] = useState<{ centers: number[]; height: number }>({ centers: [], height: 0 });
  useLayoutEffect(() => {
    const list = listRef.current;
    if (!list) return;
    const measure = () => {
      const centers = rowRefs.current.map((row) => {
        const anchor = row?.querySelector<HTMLElement>('[data-anchor]');
        return anchor ? anchor.offsetTop + anchor.offsetHeight / 2 : 0;
      });
      setLayout({ centers, height: list.offsetHeight });
    };
    measure();
    const observer = new ResizeObserver(measure);
    observer.observe(list);
    return () => {
      observer.disconnect();
    };
  }, [ordered, shown, gutter]);
  const navigate = useNavigate();
  const remaining = entries.length - shown;
  return (
    <>
      <div className={TABLE_FRAME}>
        <div className="@container min-w-[16rem]">
        <div className={`${TABLE_HEADER} ${LEDGER_COLUMNS} ${LEDGER_PADDING} relative py-3`} style={indent}>
          <button
            type="button"
            onClick={() => {
              setOldest(!oldest);
            }}
            className="hover:text-accent absolute inset-y-0 left-0 flex items-center justify-center"
            style={{ width: gutter + 16 }}
            title={oldest ? 'Oldest first' : 'Newest first'}
          >
            <ChevronDownIcon aria-hidden="true" strokeWidth={2.5} className={`h-3.5 w-3.5 transition-transform ${oldest ? 'rotate-180' : ''}`} />
          </button>
          <span>Transaction</span>
          <span className={NARROW}>Date / Time</span>
          <span className={`${WIDE} text-right`}>Fee rate</span>
          <span className="text-right">
            Amount <UnitToggle unit={unit} onToggle={onUnit} className="normal-case" />
          </span>
          <span className={`${MEDIUM} text-right`}>Balance</span>
          <span />
        </div>
        <ul ref={listRef} className={`divide-accent/10 ${LEDGER_PADDING} relative divide-y`} style={indent}>
          {lanes > 0 && (
            <SpendLines
              groups={groups}
              status={status}
              layout={layout}
              gutter={gutter}
              shown={shown}
              rowAt={(target) => rowRefs.current.findIndex((row) => row?.contains(target))}
              onPath={navigate}
            />
          )}
          {ordered.map((entry, index) => (
            <TransactionRow
              key={entry.tx.hash}
              entry={entry}
              total={Number.isNaN(totals[rowOf(index)]) ? null : totals[rowOf(index)]}
              inSatoshis={inSatoshis}
              rowRef={(row) => {
                rowRefs.current[index] = row;
              }}
            />
          ))}
        </ul>
        </div>
      </div>
      {remaining > 0 && (
        <button
          type="button"
          onClick={() => {
            setShown(shown + TX_PAGE);
          }}
          className="text-accent hover:text-accentSecondary mt-3 text-sm"
        >
          Show {Math.min(remaining, TX_PAGE).toLocaleString()} more of {remaining.toLocaleString()}
        </button>
      )}
    </>
  );
}

// Download an account as a json file.
// The account as a json file, written by tx so that no one string holds it.
function exportAccount(account: WalletAccount) {
  const { descriptor, height, branches, txs, conflicts } = account;
  const parts = [`${JSON.stringify({ descriptor, height, branches }).slice(0, -1)},"txs":[`];
  for (let index = 0; index < txs.length; index++)
    parts.push(index === 0 ? JSON.stringify(txs.tx(index)) : `,${JSON.stringify(txs.tx(index))}`);
  parts.push(`],"conflicts":${JSON.stringify(conflicts)}}
`);
  const url = URL.createObjectURL(new Blob(parts, { type: 'application/json' }));
  const link = document.createElement('a');
  link.href = url;
  link.download = 'libbitcoin-account.json';
  document.body.append(link);
  try {
    link.click();
  } finally {
    link.remove();
    setTimeout(() => {
      URL.revokeObjectURL(url);
    }, 0);
  }
}

const LANE_WIDTH = 10;
const CORNER = 4;
const FORK = 5;
const STUB_WIDTH = 16;
const SORT_WIDTH = 12;
const HIT_WIDTH = 8;
const LINE = 'text-gray-600';

// Lines in the gutter from each spend to the coin it spends, a coin below the
// shown rows reached at the bottom edge. A selected group hides the others
// until a click outside its rows. Conflicting spends of a coin meet at
// a diamond, hollow if the coin is not the account's, with a dashed stub if a
// conflicting tx is not listed.
function SpendLines({
  groups,
  status,
  layout,
  gutter,
  shown,
  rowAt,
  onPath,
}: {
  groups: readonly SpendGroup[];
  status: (row: number) => TxStatus;
  layout: { centers: number[]; height: number };
  gutter: number;
  shown: number;
  rowAt: (target: Node) => number;
  onPath: (path: string) => void;
}) {
  const [hovered, setHovered] = useState<string | null>(null);
  const [selected, setSelected] = useState<string | null>(null);
  const focused = selected ?? hovered;
  useEffect(() => {
    if (selected === null) return;
    const group = groups.find((item) => groupKey(item) === selected);
    const rows = new Set(group ? [...group.spends, ...(group.coin === null ? [] : [group.coin])] : []);
    const clear = (event: MouseEvent) => {
      if (event.target instanceof Node && rows.has(rowAt(event.target))) return;
      setSelected(null);
    };
    document.addEventListener('click', clear);
    return () => {
      document.removeEventListener('click', clear);
    };
  }, [selected, groups, rowAt]);
  const end = gutter + 12;
  const y = (index: number) => (index < shown ? layout.centers[index] ?? 0 : layout.height);
  const at = (value: number) => String(value);
  return (
    <svg aria-hidden="true" className="pointer-events-none absolute top-0 left-0" width={end} height={layout.height}>
      {groups.map((group) => {
        const key = groupKey(group);
        const hidden = focused !== null && focused !== key;
        const x = gutter - LANE_WIDTH * (group.lane + 1);
        const visible = group.spends.filter((spend) => spend < shown);
        const joined = group.coin !== null && group.coin < shown;
        const anchor = visible.find((spend) => status(spend) === 'expected') ?? Math.min(...visible);
        const meet = group.coin === null ? y(anchor) : y(group.coin);
        const branch = (spend: number) => {
          const from = y(spend);
          if (group.coin === null && spend === anchor) return `M ${at(end)} ${at(from)} H ${at(x + FORK)}`;
          const down = meet >= from ? 1 : -1;
          const target = group.coin === null ? meet - down * FORK : meet;
          return [
            `M ${at(end)} ${at(from)}`,
            `H ${at(x + CORNER)}`,
            `Q ${at(x)} ${at(from)} ${at(x)} ${at(from + down * CORNER)}`,
            joined
              ? `V ${at(target - down * CORNER)} Q ${at(x)} ${at(target)} ${at(x + CORNER)} ${at(target)} H ${at(end)}`
              : `V ${at(target)}`,
          ].join(' ');
        };
        const hover = {
          onMouseEnter: () => {
            setHovered(key);
          },
          onMouseLeave: () => {
            setHovered(null);
          },
          style: { pointerEvents: 'stroke' as const, cursor: 'pointer' },
        };
        const diamond = `M ${at(x)} ${at(meet - FORK)} L ${at(x + FORK)} ${at(meet)} L ${at(x)} ${at(meet + FORK)} L ${at(x - FORK)} ${at(meet)} Z`;
        const stub = `M ${at(x - FORK)} ${at(meet)} H 2`;
        const drawn = group.spends
          .filter((spend) => spend < shown || joined)
          .sort((a, b) => Number(status(b) === 'conflicting') - Number(status(a) === 'conflicting'));
        const fade = { opacity: hidden ? 0 : 1, transition: 'opacity 120ms' };
        return {
          key,
          lines: (
            <g key={key} style={fade}>
              {drawn.map((spend) => (
                <path key={spend} d={branch(spend)} className={LINE} fill="none" stroke="currentColor" strokeWidth={1.5} />
              ))}
            </g>
          ),
          marks: (
            <g key={key} style={fade}>
              {joined && !group.contested && <circle cx={end} cy={meet} r={2.5} className={LINE} fill="currentColor" />}
              {group.contested && (group.coin === null ? visible.length > 0 : joined) && (
                <g className={CAUTION}>
                  {group.outside.length > 0 && (
                    <>
                      <path d={stub} fill="none" stroke="currentColor" strokeWidth={1.5} strokeDasharray="3 3" className={LINE} />
                      <path d={`M 6 ${at(meet - 3)} L 2 ${at(meet)} L 6 ${at(meet + 3)}`} fill="none" stroke="currentColor" strokeWidth={1.5} className={LINE} />
                      <path
                        d={stub}
                        fill="none"
                        stroke="transparent"
                        strokeWidth={HIT_WIDTH}
                        {...hover}
                        onClick={(event) => {
                          event.nativeEvent.stopPropagation();
                          setSelected(key);
                          onPath(transactionPath(group.outside[0]));
                        }}
                      />
                    </>
                  )}
                  <path d={diamond} fill={group.coin === null ? 'var(--theme-background)' : 'currentColor'} stroke="currentColor" strokeWidth={1.5} />
                </g>
              )}
              {drawn.map((spend) => (
                <path
                  key={`hit:${String(spend)}`}
                  d={branch(spend)}
                  fill="none"
                  stroke="transparent"
                  strokeWidth={HIT_WIDTH}
                  {...hover}
                  onClick={(event) => {
                    event.nativeEvent.stopPropagation();
                    setSelected(key);
                  }}
                />
              ))}
            </g>
          ),
        };
      })
        .sort((a, b) => Number(a.key === focused) - Number(b.key === focused))
        .reduce<[ReactNode[], ReactNode[]]>(
          ([lines, marks], part) => [[...lines, part.lines], [...marks, part.marks]],
          [[], []]
        )}
    </svg>
  );
}

// A key to the row labels and the gutter marks of the transaction list.
function LedgerLegend() {
  const mark = (children: ReactNode) => (
    <svg aria-hidden="true" width={44} height={16} className="shrink-0">
      {children}
    </svg>
  );
  const diamond = 'M 20 3 L 25 8 L 20 13 L 15 8 Z';
  const line = <path d="M 20 8 H 42" className={LINE} stroke="currentColor" strokeWidth={1.5} fill="none" />;
  const items: [ReactNode, ReactNode][] = [
    [
      mark(line),
      'A spend, joined to the coin it spends.',
    ],
    [
      mark(
        <>
          {line}
          <circle cx={40} cy={8} r={2.5} className={LINE} fill="currentColor" />
        </>
      ),
      'A spent coin, joined to its spender.',
    ],
    [
      mark(
        <>
          {line}
          <path d={diamond} className={CAUTION} fill="currentColor" stroke="currentColor" strokeWidth={1.5} />
        </>
      ),
      'An account coin with conflicting spends.',
    ],
    [
      mark(
        <>
          {line}
          <path d={diamond} className={CAUTION} fill="var(--theme-background)" stroke="currentColor" strokeWidth={1.5} />
        </>
      ),
      'An external coin with conflicting spends, at its expected spend.',
    ],
    [
      mark(
        <>
          {line}
          <path d="M 15 8 H 2" className={LINE} stroke="currentColor" strokeWidth={1.5} strokeDasharray="3 3" fill="none" />
          <path d="M 6 5 L 2 8 L 6 11" className={LINE} stroke="currentColor" strokeWidth={1.5} fill="none" />
          <path d={diamond} className={CAUTION} fill="currentColor" stroke="currentColor" strokeWidth={1.5} />
        </>
      ),
      'A conflicting spend outside this account, click to open it.',
    ],
  ];
  return (
    <div className="border-accent/20 text-textMuted mb-3 grid gap-x-8 gap-y-2 rounded-md border px-4 py-3 text-sm @lg:grid-cols-2">
      <div className="space-y-2">
        <p>
          <span className={NORMAL}>Mined</span>, <span className={RECEIVED}>Received</span>,{' '}
          <span className={SPENT}>Sent</span> and <span className="text-textPrimary">Moved</span> (or{' '}
          <span className={CAUTION}>unconfirmed</span>)
        </p>
        <p>A blank balance marks a conflicting tx not expected to confirm.</p>
        <p>Click a line to hide all others, and click elsewhere to restore them.</p>
      </div>
      <ul className="space-y-1.5">
        {items.map(([icon, text], index) => (
          <li key={index} className="flex items-center gap-2">
            {icon}
            <span>{text}</span>
          </li>
        ))}
      </ul>
    </div>
  );
}

const groupKey = (group: SpendGroup) => `${String(group.coin)}:${group.spends.join()}`;

// A balance in muted brackets if tainted by unconfirmed or immature value.
export function braced(amount: string, tainted: boolean): ReactNode {
  if (!tainted) return amount;
  return (
    <>
      <span className="text-textMuted">[</span>
      {amount}
      <span className="text-textMuted">]</span>
    </>
  );
}

const LEDGER_COLUMNS =
  'grid grid-cols-[minmax(4.5rem,1fr)_6rem_1rem] @md:grid-cols-[6rem_minmax(4.5rem,1fr)_7rem_1.25rem] @3xl:grid-cols-[6rem_minmax(7rem,1fr)_8.5rem_8rem_2rem] @4xl:grid-cols-[6rem_minmax(7rem,1fr)_5.5rem_8.5rem_8rem_2rem] items-center gap-x-2 @3xl:gap-x-3';
const NARROW = 'hidden @md:block';
const MEDIUM = 'hidden @3xl:block';
const WIDE = 'hidden @4xl:block';
const LEDGER_PADDING = 'pr-3 @md:pr-4';

const STATUS_TEXT: Record<TxStatus, string> = {
  confirmed: 'Confirmed',
  immature: 'Immature',
  pending: 'Unconfirmed',
  expected: 'Expected',
  conflicting: 'Conflict',
};

// A send of one coin links that coin, a receipt of one output that output,
// any other tx the tx.
function entryPath({ tx, amount }: WalletEntry): string {
  const [input] = tx.inputs;
  const [output] = tx.outputs;
  if (amount < 0 && tx.inputs.length === 1) return transactionOutputPath(input.hash, input.index);
  if (amount >= 0 && tx.inputs.length === 0 && tx.outputs.length === 1) return transactionOutputPath(tx.hash, output.index);
  return transactionPath(tx.hash);
}

function TransactionRow({
  entry,
  total,
  inSatoshis,
  rowRef,
}: {
  entry: WalletEntry;
  total: number | null;
  inSatoshis: boolean;
  rowRef: (row: HTMLLIElement | null) => void;
}) {
  const { tx, amount, confirmations, status } = entry;
  const label = tx.coinbase ? 'Mined' : amount > 0 ? 'Received' : amount < 0 ? 'Sent' : 'Moved';
  const when = tx.time > 0 ? new Date(tx.time * 1000).toLocaleString(undefined, { dateStyle: 'short', timeStyle: 'short' }) : '';
  const [open, setOpen] = useState(false);
  const sizes = useTransactionSizes(tx.hash, tx.height === null || open);
  const feeRate = tx.height === null && sizes.data ? transactionRate(sizes.data) : undefined;
  const rate = feeRate === undefined ? '' : `${formatTemplateRate(feeRate)} sat/vB`;
  const tone = tx.height === null ? CAUTION : tx.coinbase ? NORMAL : amount > 0 ? RECEIVED : amount < 0 ? SPENT : 'text-textPrimary';
  const depth = tx.height === null ? 0 : confirmations;
  const path = entryPath(entry);

  return (
    <li
      ref={rowRef}
      className={`${LEDGER_COLUMNS} py-3`}
      title={tx.hash}
      onClick={(event) => {
        if (!(event.target as Element).closest('a, button, dl')) setOpen(!open);
      }}
    >
      <div className="min-w-0">
        <Link to={path} data-anchor className={`font-medium ${tone}`}>
          {label}
        </Link>
        <p className="text-textMuted text-xs whitespace-nowrap tabular-nums @md:hidden">{when}</p>
      </div>
      <p className={`${NARROW} text-textMuted min-w-0 text-sm tabular-nums @3xl:truncate`}>{when}</p>
      <p className={`${WIDE} text-textMuted text-right text-sm tabular-nums`}>{rate}</p>
      <Link to={path} className={`text-right text-sm tabular-nums @md:text-base ${tone} ${status === 'conflicting' ? 'opacity-70' : ''}`}>
        {amount > 0 ? '+' : ''}
        {formatAmount(amount, inSatoshis)}
      </Link>
      <p className={`${MEDIUM} text-textMuted text-right text-sm tabular-nums`}>{total !== null && formatAmount(total, inSatoshis)}</p>
      <button
        type="button"
        aria-expanded={open}
        onClick={() => {
          setOpen(!open);
        }}
        className="flex justify-end"
        title={open ? 'Hide details' : 'Show details'}
      >
        <ChevronDownIcon aria-hidden="true" className={`text-accent h-4 w-4 transition-transform ${open ? 'rotate-180' : ''}`} />
      </button>
      {open && <LedgerBreakdown tx={tx} status={status} confirmations={depth} sizes={sizes.data} inSatoshis={inSatoshis} />}
    </li>
  );
}

// What a tx spent and paid: this account's coins and outputs, others' inputs
// and outputs by difference from the tx totals, and the fee.
function LedgerBreakdown({
  tx,
  status,
  confirmations,
  sizes,
  inSatoshis,
}: {
  tx: WalletTx;
  status: TxStatus;
  confirmations: number;
  sizes: TransactionSizes | undefined;
  inSatoshis: boolean;
}) {
  const format = (satoshis: number) => formatAmount(satoshis, inSatoshis);
  const spent = tx.inputs.reduce((sum, input) => sum + input.value, 0);
  const kept = tx.outputs.reduce((sum, output) => sum + output.value, 0);
  const others = !tx.coinbase && sizes?.value !== undefined ? sizes.value - spent : 0;
  const paid = sizes?.spend !== undefined ? sizes.spend - kept : 0;
  const fee = !tx.coinbase ? sizes?.fee : undefined;
  const coins = (label: string, items: { hash: string; index: number; value: number }[]) => (
    <>
      <dt className="text-textMuted">{label}</dt>
      <dd className="text-right tabular-nums">{format(items.reduce((sum, item) => sum + item.value, 0))}</dd>
      {items.map((item) => (
        <Fragment key={`${item.hash}:${String(item.index)}`}>
          <dd className="min-w-0 truncate pl-4 font-mono text-xs">
            <Link to={transactionOutputPath(item.hash, item.index)} className="text-accent hover:text-accentSecondary">
              {`${item.hash}:${String(item.index)}`}
            </Link>
          </dd>
          <dd className="text-textMuted text-right text-xs tabular-nums">{format(item.value)}</dd>
        </Fragment>
      ))}
    </>
  );
  const line = (label: string, value: number) => (
    <>
      <dt className="text-textMuted">{label}</dt>
      <dd className="text-right tabular-nums">{format(value)}</dd>
    </>
  );

  return (
    <dl className="bg-accent/5 col-span-full mt-2 @md:col-start-2 @md:col-end-[-1] mb-1 grid max-w-3xl min-w-0 grid-cols-[minmax(0,1fr)_auto] gap-x-6 gap-y-1 justify-self-start rounded-lg px-4 py-3 text-sm">
      <dt className="text-textMuted">Status</dt>
      <dd className="text-right">{STATUS_TEXT[status]}</dd>
      <dt className="text-textMuted">Confirmations</dt>
      <dd className="text-right tabular-nums">{confirmations.toLocaleString()}</dd>
      {spent > 0 && coins('Coins spent', tx.inputs)}
      {others > 0 && line('Inputs of others', others)}
      {kept > 0 && coins(spent > 0 ? 'Change' : 'Received', tx.outputs.map((output) => ({ hash: tx.hash, ...output })))}
      {paid > 0 && line('Paid to others', paid)}
      {fee !== undefined && fee > 0 && line('Fee', fee)}
    </dl>
  );
}

function UnitToggle({ unit, onToggle, className }: { unit: string; onToggle: () => void; className: string }) {
  return (
    <button type="button" onClick={onToggle} className={`text-textMuted hover:text-accent ${className}`} title="Change unit">
      {unit}
    </button>
  );
}

function CardAction({
  children,
  onClick,
  danger = false,
}: {
  children: ReactNode;
  onClick?: () => void;
  danger?: boolean;
}) {
  return (
    <button
      type="button"
      onClick={onClick}
      disabled={onClick === undefined}
      className={`rounded-md border px-3 py-2 text-xs disabled:cursor-not-allowed disabled:opacity-30 ${
        danger
          ? 'border-accent/40 text-textMuted hover:border-red-400 hover:text-red-300'
          : 'border-accent/40 text-accent hover:border-accent hover:text-accentSecondary'
      }`}
    >
      {children}
    </button>
  );
}
