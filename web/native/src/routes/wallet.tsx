import { Fragment, useEffect, useLayoutEffect, useMemo, useRef, useState, type FormEvent, type ReactNode } from 'react';
import { LiveStatus } from '@/components/live-status';
import { ChevronDownIcon } from '@heroicons/react/24/outline';
import { Link, useNavigate } from 'react-router-dom';
import { AddressQRCode } from '@/components/qr-code';
import { CopyButton } from '@/components/copy-button';
import { RelativeTime } from '@/components/relative-time';
import { Spinner, SpinnerIcon } from '@/components/spinner';
import { useBlockchainClient, useTurbo, type TransactionSizes } from '@/lib/api/client';
import { formatTimestamp } from '@/lib/utils/format';
import { useServerConfiguration, useTransactionSizes } from '@/lib/hooks/useBlockchainData';
import { formatTemplateRate } from '@/lib/utils/pool-template';
import { usePageTitle } from '@/lib/hooks/usePageTitle';
import { accountPath, addressPath, transactionOutputPath, transactionPath } from '@/lib/utils/routes';
import { notifyBrowser } from '@/lib/utils/notify';
import { PAGE_LABEL, PAGE_SUBTITLE, PAGE_TITLE, TABLE_FRAME, TABLE_HEADER } from '@/lib/utils/styles';
import {
  WALLET_READY,
  accountName,
  addAccounts,
  splitAccounts,
  coinUnit,
  satoshiUnit,
  formatAmount,
  loadSatoshis,
  saveSatoshis,
  setUnits,
  inSatoshiUnits,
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
  mergeAccounts,
  openAccountFeed,
  postedAccounts,
  type AccountFeed,
  toggleItem,
  updateNotice,
  isTainted,
  walletBalance,
  walletEntries,
  walletOutcomes,
  walletSummary,
  walletTxs,
  type OutcomeKind,
  type TxStatus,
  type WalletAccount,
  type WalletConflict,
  type WalletEntry,
  type WalletTx,
  type WalletOutcome,
  type WalletPhase,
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

/** How an account is loading: the feed's phase, when its load began, why it
 * failed, and its retry and cancel. */
export interface AccountLoad {
  phase: WalletPhase;
  started?: number;
  failure?: string;
  retry: () => void;
  cancel: () => void;
}

// A record without a key.
function without<Value>(record: Readonly<Record<string, Value>>, key: string): Record<string, Value> {
  return Object.fromEntries(Object.entries(record).filter(([name]) => name !== key));
}

/** The accounts of descriptors, scanned by the node and kept current, each update announced. */
export function useAccountFeed(accounts: readonly string[], onRejected?: (descriptor: string) => void) {
  const [phase, setPhase] = useState<WalletPhase>('connecting');
  const [opened, setOpened] = useState<Record<string, WalletAccount>>({});
  const [error, setError] = useState<string>();
  const [refused, setRefused] = useState<readonly string[]>([]);
  const [loading, setLoading] = useState<Readonly<Record<string, number>>>({});
  const [failed, setFailed] = useState<Readonly<Record<string, string>>>({});
  const [feed, setFeed] = useState<AccountFeed>();
  const client = useBlockchainClient();
  const coinUnit = useCoinUnit();
  const { turbo } = useTurbo();
  const { data: configuration } = useServerConfiguration();
  const unit = useRef(coinUnit);
  const rejected = useRef(onRejected);
  const parallel = useRef(true);
  useEffect(() => {
    unit.current = coinUnit;
    rejected.current = onRejected;
    parallel.current = turbo && configuration?.turbo !== false;
  }, [coinUnit, onRejected, turbo, configuration]);
  useEffect(() => {
    const opening = openAccountFeed(
      client,
      (frame) => {
        if (frame.kind === 'account') {
          setOpened((current) => ({ ...current, [frame.account.descriptor]: frame.account }));
          setLoading((current) => without(current, frame.account.descriptor));
        } else if (frame.kind === 'loading') {
          setLoading((current) => ({ ...current, [frame.descriptor]: Date.now() }));
          setFailed((current) => without(current, frame.descriptor));
        } else if (frame.kind === 'failed') {
          setLoading((current) => without(current, frame.descriptor));
          setFailed((current) => ({ ...current, [frame.descriptor]: frame.text }));
        } else if (frame.kind === 'update') {
          setOpened((current) => mergeAccounts(current, frame.account, frame.removed));
          const notice = updateNotice(frame.account, frame.removed, unit.current);
          if (notice) notifyBrowser(notice.title, notice.body, () => undefined);
        } else if (frame.kind === 'rejected') {
          setLoading((current) => without(current, frame.descriptor));
          setError(`The node refused ${accountName(frame.descriptor)}: ${frame.text}.`);
          setRefused((current) => [...current, frame.descriptor]);
          rejected.current?.(frame.descriptor);
        } else if (frame.kind === 'error') {
          setError(frame.text);
        }
      },
      setPhase,
      () => parallel.current
    );
    setFeed(opening);
    return () => {
      opening.close();
    };
  }, [client]);
  useEffect(() => {
    feed?.set(accounts);
  }, [feed, accounts]);

  const load = (descriptor: string): AccountLoad => ({
    phase,
    started: loading[descriptor],
    failure: failed[descriptor],
    retry: () => feed?.retry(descriptor),
    cancel: () => feed?.cancel(descriptor),
  });

  const pending =
    phase === 'unavailable'
      ? 0
      : accounts.filter((descriptor) => !(descriptor in opened) && !(descriptor in failed) && !refused.includes(descriptor)).length;

  return { live: phase === 'connected' && accounts.length > 0, phase, opened, refused, pending, load, error, setError };
}

/** Whether the feed is live, or connecting. */
export function FeedStatus({ live, phase }: { live: boolean; phase: WalletPhase }) {
  if (phase === 'unavailable') return null;
  return (
    <LiveStatus state={live ? 'live' : phase === 'reconnecting' ? 'reconnecting' : 'connecting'} />
  );
}

const SLOW_LOAD_MS = 10_000;

// Milliseconds as minutes and seconds.
function elapsed(milliseconds: number): string {
  const seconds = Math.floor(milliseconds / 1_000);
  const minutes = Math.floor(seconds / 60);
  return minutes > 0 ? `${String(minutes)}m ${String(seconds % 60).padStart(2, '0')}s` : `${String(seconds)}s`;
}

// The state of an account not yet loaded: why it failed with a retry, the
// connection awaited, or the time it has been loading with a stop.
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
        <p role="alert" className="text-sm text-red-300">
          {load.failure}
        </p>
        <button type="button" className={ACTION} onClick={load.retry}>
          Retry
        </button>
      </div>
    );
  }

  if (load?.phase === 'unavailable')
    return <p className="text-textMuted text-sm">Accounts load over a live connection to the node, which this page does not have.</p>;

  if (load?.phase === 'connecting' || load?.phase === 'reconnecting')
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
  pending,
  unit,
  inSatoshis,
  onUnit,
  status,
}: {
  label: string;
  accounts: readonly WalletAccount[];
  pending: number;
  unit: string;
  inSatoshis: boolean;
  onUnit: () => void;
  status: ReactNode;
}) {
  const summary = useMemo(() => (accounts.length > 0 ? walletSummary(accounts) : undefined), [accounts]);
  const balance = summary?.balance ?? 0;
  return (
    <header className="flex flex-wrap items-start justify-between gap-4">
      <div>
        <p className={PAGE_LABEL}>{label}</p>
        <h1 tabIndex={-1} className={`${PAGE_TITLE} tabular-nums`}>
          {braced(formatAmount(balance, inSatoshis), summary?.tainted ?? false)}{' '}
          <UnitToggle unit={inSatoshis ? satoshiUnit(unit) : unit} onToggle={onUnit} className="text-base font-normal" />
        </h1>
        <p className={PAGE_SUBTITLE}>
          {pending > 0 ? (
            <Spinner label={`Loading ${pending} of ${accounts.length + pending} account${accounts.length + pending === 1 ? '' : 's'}`} />
          ) : summary?.latest ? (
            <>
              Most recent transaction <RelativeTime timestamp={summary.latest} old /> · {formatTimestamp(summary.latest)}
            </>
          ) : summary ? (
            'No transactions yet'
          ) : (
            '0 accounts'
          )}
        </p>
      </div>
      {status}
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
export function FeedError({ error }: { error?: string }) {
  if (error === undefined) return null;
  return (
    <p role="alert" className={`${CARD} text-sm text-red-300`}>
      {error}
    </p>
  );
}

// A watch-only wallet: the account descriptors kept in the page, each
// scanned by the node and kept current while open.
export function WalletPage() {
  usePageTitle('Wallet');
  const unit = useCoinUnit();
  const [accounts, setAccounts] = useState(loadAccounts);
  const [collapsed, setCollapsed] = useState(loadCollapsed);
  const [satoshis, setSatoshis] = useSatoshis();
  const [walletSatoshis, setWalletSatoshis] = useWalletSatoshis();
  const [input, setInput] = useState('');
  const { live, phase, opened, refused, pending, load, error, setError } = useAccountFeed(accounts, (descriptor) => {
    setAccounts((current) => current.filter((account) => account !== descriptor));
  });
  const loaded = useMemo(() => loadedAccounts(accounts, opened), [accounts, opened]);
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

  function remove(descriptor: string) {
    setAccounts(accounts.filter((account) => account !== descriptor));
  }

  return (
    <div className="space-y-8">
      <WalletHeader
        label="Wallet"
        accounts={loaded}
        pending={pending}
        unit={unit}
        inSatoshis={walletSatoshis}
        onUnit={() => {
          setWalletSatoshis(!walletSatoshis);
          setSatoshis(setUnits(satoshis, accounts, !walletSatoshis));
        }}
        status={accounts.length > 0 && <FeedStatus live={live} phase={phase} />}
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

      <FeedError error={error} />

      {accounts.map((descriptor, index) => (
        <AccountCard
          key={descriptor}
          descriptor={descriptor}
          account={opened[descriptor]}
          refused={refused.includes(descriptor)}
          load={load(descriptor)}
          unit={unit}
          inSatoshis={inSatoshiUnits(satoshis, descriptor)}
          onUnit={() => {
            setSatoshis(setUnits(satoshis, [descriptor], !inSatoshiUnits(satoshis, descriptor)));
          }}
          linked
          collapsed={collapsed.includes(descriptor)}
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
            remove(descriptor);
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
}) {
  const conflicts = useMemo(() => account?.conflicts ?? [], [account]);
  const entries = useMemo(
    () => (account ? walletEntries(walletTxs([account]), account.height, conflicts) : []),
    [account, conflicts]
  );
  const balance = useMemo(() => walletBalance(entries, conflicts), [entries, conflicts]);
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
              <>
                <SpinnerIcon className="mr-1.5 h-3.5 w-3.5" />
                Loading…
              </>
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

      {!collapsed && (
        <div className={`space-y-5 p-6 ${address === undefined ? 'border-accent/20 border-t' : ''}`}>
          <div className="flex flex-wrap justify-end gap-2">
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
            !refused && <AccountPending load={load} />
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
                    <Link to={addressPath(receive)} className="block" title={receive}>
                      <AddressQRCode value={receive} />
                    </Link>
                    <div className="text-textMuted mt-2 flex items-center justify-center gap-1 text-xs">
                      <span>{address === undefined ? 'Next receive address' : 'This address'}</span>
                      <CopyButton value={receive} label="Copy address" />
                    </div>
                  </div>
                )}
              </div>

              {outcomes.length > 1 && (
                <OutcomeList
                  outcomes={outcomes}
                  entries={entries}
                  held={held}
                  inSatoshis={inSatoshis}
                />
              )}


              <div>
                <h3 className="text-accent mb-3 text-lg font-semibold">
                  {entries.length.toLocaleString()} Transaction{entries.length === 1 ? '' : 's'}
                </h3>
                {entries.length === 0 ? (
                  <p className="text-textMuted text-sm">No transactions yet.</p>
                ) : (
                  <TransactionList entries={entries} conflicts={conflicts} unit={shown} inSatoshis={inSatoshis} onUnit={toggleUnit} />
                )}
              </div>
            </>
          )}
        </div>
      )}
    </section>
  );
}

// Each outcome of the pending txs, as a ledger of the txs that confirm in it
// up from the balance.
function OutcomeList({
  outcomes,
  entries,
  held,
  inSatoshis,
}: {
  outcomes: readonly WalletOutcome[];
  entries: readonly WalletEntry[];
  held: number;
  inSatoshis: boolean;
}) {
  const values = [0, ...outcomes.map((outcome) => outcome.value)];
  const low = Math.min(...values);
  const span = Math.max(...values) - low || 1;
  const at = (value: number) => ((value - low) / span) * 100;
  const sorted = [...outcomes].sort((a, b) => b.value - a.value);
  const negative = low < 0;

  return (
    <div>
      <h3 className="text-accent mb-3 text-lg font-semibold">{outcomes.length.toLocaleString()} Outcomes</h3>
      <ul className="border-accent/20 divide-accent/10 @container divide-y rounded-lg border px-4">
        {sorted.map((outcome) => (
          <OutcomeItem
            key={outcome.txs.join()}
            outcome={outcome}
            entries={entries}
            held={held}
            from={at(Math.min(0, outcome.value))}
            to={at(Math.max(0, outcome.value))}
            zero={at(0)}
            negative={outcome.value < 0 || (outcome.value === 0 && negative)}
            inSatoshis={inSatoshis}
          />
        ))}
      </ul>
    </div>
  );
}

function OutcomeItem({
  outcome,
  entries,
  held,
  from,
  to,
  zero,
  negative,
  inSatoshis,
}: {
  outcome: WalletOutcome;
  entries: readonly WalletEntry[];
  held: number;
  from: number;
  to: number;
  zero: number;
  negative: boolean;
  inSatoshis: boolean;
}) {
  const [open, setOpen] = useState(false);
  const confirms = new Set(outcome.txs);
  const pending = entries.filter((entry) => entry.tx.height === null);
  const rows = pending.filter((entry) => confirms.has(entry.tx.hash));
  const totals = rows.reduceRight<number[]>((after, entry) => [(after[0] ?? held) + entry.amount, ...after], []);
  const label = outcome.kinds.map((kind) => OUTCOME_TEXT[kind]).join(' · ');
  const format = (satoshis: number) => formatAmount(satoshis, inSatoshis);

  return (
    <li className="py-2">
      <button
        type="button"
        aria-expanded={rows.length > 0 ? open : undefined}
        disabled={rows.length === 0}
        onClick={() => {
          setOpen(!open);
        }}
        className="grid w-full grid-cols-[minmax(0,1fr)_auto_1rem] items-center gap-4 text-left @xl:grid-cols-[9rem_minmax(0,1fr)_11rem_1rem]"
        title={`${rows.length.toLocaleString()} of ${pending.length.toLocaleString()} unconfirmed`}
      >
        <span className="truncate text-sm">{label}</span>
        <span className="relative hidden h-4 @xl:block">
          <span className="bg-textMuted/40 absolute inset-y-0 w-px" style={{ left: `${String(zero)}%` }} />
          <span
            className={`absolute inset-y-0.5 rounded-sm ${negative ? 'bg-violet-300' : 'bg-emerald-300'}`}
            style={{ left: `${String(from)}%`, width: `max(${String(to - from)}%, 2px)` }}
          />
        </span>
        <span className="text-right tabular-nums">{format(held + outcome.value)}</span>
        {rows.length > 0 ? (
          <ChevronDownIcon aria-hidden="true" className={`text-accent h-4 w-4 shrink-0 transition-transform ${open ? 'rotate-180' : ''}`} />
        ) : (
          <span />
        )}
      </button>
      {open && rows.length > 0 && (
        <ul className="divide-accent/10 mt-2 mb-1 divide-y text-xs">
          {rows.map((entry, index) => (
            <li key={entry.tx.hash} className="grid grid-cols-[minmax(0,1fr)_auto_1rem] items-baseline gap-4 py-1.5 @xl:grid-cols-[9rem_minmax(0,1fr)_11rem_1rem]">
              <Link
                to={transactionPath(entry.tx.hash)}
                className={`text-accent hover:text-accentSecondary min-w-0 truncate font-mono @xl:col-start-2 ${negative ? 'text-right' : ''}`}
              >
                {entry.tx.hash}
              </Link>
              <span className="flex justify-end gap-3 tabular-nums">
                <span className={entry.amount < 0 ? SPENT : undefined}>{signed(entry.amount, inSatoshis)}</span>
                <span className="text-textMuted">{format(totals[index])}</span>
              </span>
            </li>
          ))}
        </ul>
      )}
    </li>
  );
}

const signed = (value: number, inSatoshis: boolean) => `${value > 0 ? '+' : ''}${formatAmount(value, inSatoshis)}`;

const OUTCOME_TEXT: Record<OutcomeKind, string> = {
  ceiling: 'Ceiling',
  optimistic: 'Max',
  expected: 'Expected',
  pessimistic: 'Min',
  floor: 'Floor',
};

// The txs of an account, most recent first, a page at a time.
function TransactionList({
  entries,
  conflicts,
  unit,
  inSatoshis,
  onUnit,
}: {
  entries: readonly WalletEntry[];
  conflicts: readonly WalletConflict[];
  unit: string;
  inSatoshis: boolean;
  onUnit: () => void;
}) {
  const [shown, setShown] = useState(TX_PAGE);
  const totals = useMemo(() => {
    const running = runningTotals(entries);
    return new Map(entries.map((entry, index) => [entry, running[index]]));
  }, [entries]);
  const [oldest, setOldest] = useState(false);
  const ordered = useMemo(() => (oldest ? [...entries].reverse() : entries), [entries, oldest]);
  const frameRef = useRef<HTMLDivElement>(null);
  const [compact, setCompact] = useState(false);
  useLayoutEffect(() => {
    const frame = frameRef.current;
    if (!frame) return;
    const measure = () => {
      setCompact(frame.offsetWidth < COMPACT_WIDTH);
    };
    measure();
    const observer = new ResizeObserver(measure);
    observer.observe(frame);
    return () => {
      observer.disconnect();
    };
  }, []);
  const groups = useMemo(
    () =>
      spendGroups(ordered, conflicts, shown).map((group) => (compact ? { ...group, lane: 0 } : group)),
    [ordered, conflicts, shown, compact]
  );
  const lanes = groups.reduce((most, group) => Math.max(most, group.lane + 1), 0);
  const stub = groups.some((group) => group.contested && group.outside.length > 0) ? STUB_WIDTH : 0;
  const gutter = Math.max(SORT_WIDTH, LANE_WIDTH * lanes + LANE_WIDTH + stub);
  const indent = { paddingLeft: gutter + 16 };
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
  const revealed = useRef<number | null>(null);
  const reveal = (row: number) => {
    if (row < shown) {
      rowRefs.current[row]?.scrollIntoView({ block: 'center', behavior: 'smooth' });
      return;
    }
    revealed.current = row;
    setShown(Math.ceil((row + 1) / TX_PAGE) * TX_PAGE);
  };
  useEffect(() => {
    const row = revealed.current;
    if (row === null || row >= shown) return;
    revealed.current = null;
    rowRefs.current[row]?.scrollIntoView({ block: 'center', behavior: 'smooth' });
  }, [shown, layout]);
  const remaining = entries.length - shown;
  return (
    <>
      <div className={TABLE_FRAME}>
        <div ref={frameRef} className="@container min-w-[16rem]">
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
          {lanes > 0 && <SpendLines groups={groups} rows={ordered} layout={layout} gutter={gutter} shown={shown} onRow={reveal} onPath={navigate} />}
          {ordered.slice(0, shown).map((entry, index) => (
            <TransactionRow
              key={entry.tx.hash}
              entry={entry}
              total={totals.get(entry) ?? null}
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
  txs.forEach((tx, index) => {
    parts.push(index === 0 ? JSON.stringify(tx) : `,${JSON.stringify(tx)}`);
  });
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
// shown rows reached at the bottom edge. Conflicting spends of a coin meet at
// a diamond, hollow if the coin is not listed, with a dashed stub if a
// conflicting tx is not listed.
function SpendLines({
  groups,
  rows,
  layout,
  gutter,
  shown,
  onRow,
  onPath,
}: {
  groups: readonly SpendGroup[];
  rows: readonly WalletEntry[];
  layout: { centers: number[]; height: number };
  gutter: number;
  shown: number;
  onRow: (row: number) => void;
  onPath: (path: string) => void;
}) {
  const [hovered, setHovered] = useState<string | null>(null);
  const [selected, setSelected] = useState<string | null>(null);
  const focused = selected ?? hovered;
  useEffect(() => {
    if (selected === null) return;
    const clear = () => {
      setSelected(null);
    };
    document.addEventListener('click', clear);
    return () => {
      document.removeEventListener('click', clear);
    };
  }, [selected]);
  const end = gutter + 12;
  const y = (index: number) => (index < shown ? layout.centers[index] ?? 0 : layout.height);
  const at = (value: number) => String(value);
  const pointPath = (point: string) => {
    const split = point.lastIndexOf(':');
    return transactionOutputPath(point.slice(0, split), Number(point.slice(split + 1)));
  };
  return (
    <svg aria-hidden="true" className="pointer-events-none absolute top-0 left-0" width={end} height={layout.height}>
      {groups.map((group) => {
        const key = `${String(group.lane)}:${String(group.coin)}:${group.spends.join()}`;
        const hidden = focused !== null && focused !== key;
        const x = gutter - LANE_WIDTH * (group.lane + 1);
        const visible = group.spends.filter((spend) => spend < shown);
        const joined = group.coin !== null && group.coin < shown;
        const anchor = visible.find((spend) => rows[spend].status === 'expected') ?? Math.min(...visible);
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
        const jump = (spend: number, clicked: number) => {
          if (group.coin === null) {
            if (group.point !== null) onPath(pointPath(group.point));
            return;
          }
          const far = Math.abs(y(spend) - clicked) >= Math.abs(y(group.coin) - clicked) ? spend : group.coin;
          onRow(far);
        };
        const hover = {
          onMouseEnter: () => {
            setHovered(key);
          },
          onMouseLeave: () => {
            setHovered(null);
          },
          style: { pointerEvents: hidden ? ('none' as const) : ('stroke' as const), cursor: 'pointer' },
        };
        const diamond = `M ${at(x)} ${at(meet - FORK)} L ${at(x + FORK)} ${at(meet)} L ${at(x)} ${at(meet + FORK)} L ${at(x - FORK)} ${at(meet)} Z`;
        const stub = `M ${at(x - FORK)} ${at(meet)} H 2`;
        const drawn = group.spends
          .filter((spend) => spend < shown || joined)
          .sort((a, b) => Number(rows[b].status === 'conflicting') - Number(rows[a].status === 'conflicting'));
        return (
          <g key={key} style={{ opacity: hidden ? 0 : 1, transition: 'opacity 120ms' }}>
            {drawn.map((spend) => (
              <path
                key={spend}
                d={branch(spend)}
                className={LINE}
                fill="none"
                stroke="currentColor"
                strokeWidth={1.5}
                opacity={0.8}
              />
            ))}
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
                <path d={diamond} fill={group.coin === null ? 'none' : 'currentColor'} stroke="currentColor" strokeWidth={1.5} />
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
                  const top = event.currentTarget.ownerSVGElement?.getBoundingClientRect().top ?? 0;
                  jump(spend, event.clientY - top);
                }}
              />
            ))}
          </g>
        );
      })}
    </svg>
  );
}

// A balance in brackets if tainted by unconfirmed or immature value.
function braced(amount: string, tainted: boolean): string {
  return tainted ? `[${amount}]` : amount;
}

const LEDGER_COLUMNS =
  'grid grid-cols-[minmax(4.5rem,1fr)_6rem_1rem] @md:grid-cols-[6rem_minmax(4.5rem,1fr)_7rem_1.25rem] @3xl:grid-cols-[6rem_minmax(7rem,1fr)_8.5rem_8rem_2rem] @4xl:grid-cols-[6rem_minmax(7rem,1fr)_5.5rem_8.5rem_8rem_2rem] items-center gap-x-2 @3xl:gap-x-3';
const NARROW = 'hidden @md:block';
const MEDIUM = 'hidden @3xl:block';
const WIDE = 'hidden @4xl:block';
const LEDGER_PADDING = 'pr-3 @md:pr-4';
const COMPACT_WIDTH = 576;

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
  const fee = sizes.data?.fee;
  const rate = tx.height === null && fee !== undefined && sizes.data ? `${formatTemplateRate(fee / sizes.data.virtual)} sat/vB` : '';
  const tone = tx.height === null ? CAUTION : tx.coinbase ? NORMAL : amount > 0 ? RECEIVED : amount < 0 ? SPENT : 'text-textMuted';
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
