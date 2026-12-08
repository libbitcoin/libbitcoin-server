import { useEffect, useMemo, useRef, useState, type FormEvent, type ReactNode } from 'react';
import { LiveStatus } from '@/components/live-status';
import { ChevronDownIcon } from '@heroicons/react/24/outline';
import { Link } from 'react-router-dom';
import { AddressQRCode } from '@/components/qr-code';
import { CopyButton } from '@/components/copy-button';
import { RelativeTime } from '@/components/relative-time';
import { Spinner } from '@/components/spinner';
import { useBlockchainClient } from '@/lib/api/client';
import { formatTimestamp } from '@/lib/utils/format';
import { useServerConfiguration } from '@/lib/hooks/useBlockchainData';
import { usePageTitle } from '@/lib/hooks/usePageTitle';
import { accountPath, addressPath, transactionPath } from '@/lib/utils/routes';
import { notifyBrowser } from '@/lib/utils/notify';
import { PAGE_LABEL, PAGE_SUBTITLE, PAGE_TITLE, TABLE_FRAME, TABLE_HEADER } from '@/lib/utils/styles';
import {
  WALLET_READY,
  accountName,
  addAccounts,
  splitAccounts,
  coinUnit,
  SATOSHI_UNIT,
  formatAmount,
  loadSatoshis,
  saveSatoshis,
  setUnits,
  inSatoshiUnits,
  loadWalletSatoshis,
  saveWalletSatoshis,
  conflictKinds,
  loadAccounts,
  loadCollapsed,
  moveItem,
  runningTotals,
  saveAccounts,
  saveCollapsed,
  mergeAccounts,
  openAccountFeed,
  postedAccounts,
  type AccountFeed,
  toggleItem,
  updateNotice,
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
  type WalletOutcome,
  type WalletPhase,
} from '@/lib/wallet';

const CARD = 'border-accent/30 bg-surface/80 rounded-2xl border p-5';
const TX_PAGE = 50;
const INPUT =
  'border-accent/30 bg-background text-textPrimary focus:border-accent min-w-0 flex-1 rounded-md border px-3 py-2 font-mono text-sm';
const ACTION =
  'border-accent/40 text-accent hover:bg-accentSecondary/20 rounded-md border px-4 py-2 text-sm disabled:opacity-50';

/** The coin unit of the node, empty until its configuration is known. */
export function useCoinUnit(): string {
  const { data: configuration } = useServerConfiguration();
  return configuration ? coinUnit(configuration.coin, configuration.network) : '';
}

/** The accounts of descriptors, scanned by the node and kept current, each update announced. */
export function useAccountFeed(accounts: readonly string[], onRejected?: (descriptor: string) => void) {
  const [phase, setPhase] = useState<WalletPhase>('connecting');
  const [opened, setOpened] = useState<Record<string, WalletAccount>>({});
  const [error, setError] = useState<string>();
  const [feed, setFeed] = useState<AccountFeed>();
  const client = useBlockchainClient();
  const coinUnit = useCoinUnit();
  const unit = useRef(coinUnit);
  const rejected = useRef(onRejected);
  useEffect(() => {
    unit.current = coinUnit;
    rejected.current = onRejected;
  }, [coinUnit, onRejected]);
  useEffect(() => {
    const opening = openAccountFeed(
      client,
      (frame) => {
        if (frame.kind === 'account') {
          setOpened((current) => ({ ...current, [frame.account.descriptor]: frame.account }));
        } else if (frame.kind === 'update') {
          setOpened((current) => mergeAccounts(current, frame.account, frame.removed));
          const notice = updateNotice(frame.account, frame.removed, unit.current);
          if (notice) notifyBrowser(notice.title, notice.body, () => undefined);
        } else if (frame.kind === 'rejected') {
          setError(`Not a valid account: ${accountName(frame.descriptor)}`);
          rejected.current?.(frame.descriptor);
        } else if (frame.kind === 'error') {
          setError(frame.text);
        }
      },
      setPhase
    );
    setFeed(opening);
    return () => {
      opening.close();
    };
  }, [client]);
  useEffect(() => {
    feed?.set(accounts);
  }, [feed, accounts]);

  return { live: phase === 'connected' && accounts.length > 0, phase, opened, error, setError };
}

/** Whether the feed is live, or connecting. */
export function FeedStatus({ live, phase }: { live: boolean; phase: WalletPhase }) {
  return (
    <LiveStatus state={live ? 'live' : phase === 'reconnecting' ? 'reconnecting' : 'connecting'} />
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
  return (
    <header className="flex flex-wrap items-start justify-between gap-4">
      <div>
        <p className={PAGE_LABEL}>{label}</p>
        <h1 tabIndex={-1} className={`${PAGE_TITLE} tabular-nums`}>
          {summary ? (
            <>
              {formatAmount(summary.balance, inSatoshis)}{' '}
              <UnitToggle unit={inSatoshis ? SATOSHI_UNIT : unit} onToggle={onUnit} className="text-base font-normal" />
            </>
          ) : (
            '—'
          )}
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
            '—'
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
  const { live, phase, opened, error, setError } = useAccountFeed(accounts, (descriptor) => {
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
        pending={accounts.length - loaded.length}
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
          placeholder="wpkh(xpub…/0/*)"
          aria-label="Account descriptor"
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
  const shown = inSatoshis ? SATOSHI_UNIT : unit;
  const format = (satoshis: number) => formatAmount(satoshis, inSatoshis);
  const toggleUnit = onUnit;

  const total = account && format(balance.confirmed + balance.immature);
  const held = balance.confirmed + balance.immature;
  const tone = !account ? 'text-textPrimary' : held < 0 ? 'text-rose-400' : held > 0 ? 'text-accent' : 'text-textPrimary';
  const title = (
    <>
      <span className={`${tone} min-w-0 font-mono text-xs break-all`} title={descriptor}>
        {accountName(descriptor)}
      </span>
      <span className="flex shrink-0 items-center gap-4">
        {total === undefined ? (
          <span className="text-textMuted text-sm">Loading…</span>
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
            <p className="text-textMuted text-sm">Scanning…</p>
          ) : (
            <>
              <div className="grid gap-6 sm:grid-cols-[minmax(0,1fr)_auto]">
                <div aria-label="Balance">
                  <p className="text-textMuted text-sm">Balance</p>
                  <p className="text-accent text-3xl font-semibold tabular-nums">
                    {linked ? (
                      <Link to={accountPath(descriptor)} className="hover:text-accentSecondary" title="Account page">
                        {format(balance.confirmed + balance.immature)}
                      </Link>
                    ) : (
                      format(balance.confirmed + balance.immature)
                    )}{' '}
                    <UnitToggle unit={shown} onToggle={toggleUnit} className="text-base font-normal" />
                  </p>
                  <div className="text-textMuted mt-2 space-y-0.5 text-sm tabular-nums">
                    {(balance.ceiling !== 0 || balance.floor !== 0) && (
                      <p>
                        {signed(balance.expected, inSatoshis)} pending expected
                        {balance.floor !== balance.ceiling &&
                          ` · ${signed(balance.floor, inSatoshis)} to ${signed(balance.ceiling, inSatoshis)} possible`}
                      </p>
                    )}
                    {balance.immature !== 0 && <p>{format(balance.immature)} unspendable (immature coinbase)</p>}
                  </div>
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
                  unit={shown}
                  inSatoshis={inSatoshis}
                  onUnit={toggleUnit}
                />
              )}

              {conflicts.length > 0 && <ConflictList conflicts={conflicts} entries={entries} outcomes={outcomes} inSatoshis={inSatoshis} />}

              <div>
                <h3 className="text-accent mb-3 text-lg font-semibold">
                  {entries.length.toLocaleString()} Transaction{entries.length === 1 ? '' : 's'}
                </h3>
                {entries.length === 0 ? (
                  <p className="text-textMuted text-sm">No transactions yet.</p>
                ) : (
                  <TransactionList entries={entries} unit={shown} inSatoshis={inSatoshis} onUnit={toggleUnit} />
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
  unit,
  inSatoshis,
  onUnit,
}: {
  outcomes: readonly WalletOutcome[];
  entries: readonly WalletEntry[];
  held: number;
  unit: string;
  inSatoshis: boolean;
  onUnit: () => void;
}) {
  return (
    <div>
      <h3 className="text-accent mb-3 text-lg font-semibold">{outcomes.length.toLocaleString()} Outcomes</h3>
      <ul className="space-y-3">
        {outcomes.map((outcome) => (
          <OutcomeItem
            key={outcome.txs.join()}
            outcome={outcome}
            entries={entries}
            held={held}
            unit={unit}
            inSatoshis={inSatoshis}
            onUnit={onUnit}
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
  unit,
  inSatoshis,
  onUnit,
}: {
  outcome: WalletOutcome;
  entries: readonly WalletEntry[];
  held: number;
  unit: string;
  inSatoshis: boolean;
  onUnit: () => void;
}) {
  const [open, setOpen] = useState(false);
  const confirms = new Set(outcome.txs);
  const pending = entries.filter((entry) => entry.tx.height === null);
  const rows = pending.filter((entry) => confirms.has(entry.tx.hash));
  const totals = rows.reduceRight<number[]>((after, entry) => [(after[0] ?? held) + entry.amount, ...after], []);
  const label = outcome.kinds.map((kind) => OUTCOME_TEXT[kind]).join(' · ');
  const format = (satoshis: number) => formatAmount(satoshis, inSatoshis);

  return (
    <li className="border-accent/20 rounded-lg border px-4 py-3">
      <button
        type="button"
        aria-expanded={open}
        onClick={() => {
          setOpen(!open);
        }}
        className="flex w-full items-baseline justify-between gap-4 text-left"
      >
        <span className="text-sm">
          {label}{' '}
          <span className="text-textMuted">
            · {rows.length.toLocaleString()} of {pending.length.toLocaleString()} pending confirm
          </span>
        </span>
        <span className="flex items-baseline gap-2">
          <span className="tabular-nums">{format(held + outcome.value)}</span>
          <ChevronDownIcon aria-hidden="true" className={`text-accent h-4 w-4 shrink-0 transition-transform ${open ? 'rotate-180' : ''}`} />
        </span>
      </button>
      {open && (
        <ul className="divide-accent/10 mt-3 divide-y text-xs">
          {rows.map((entry, index) => (
            <li key={entry.tx.hash} className="flex items-baseline justify-between gap-4 py-1.5">
              <Link to={transactionPath(entry.tx.hash)} className="text-accent hover:text-accentSecondary font-mono" title={entry.tx.hash}>
                {shortHash(entry.tx.hash)}
              </Link>
              <span className="flex gap-4 tabular-nums">
                <span className={entry.amount < 0 ? 'text-rose-400' : undefined}>{signed(entry.amount, inSatoshis)}</span>
                <span className="text-textMuted">{format(totals[index])}</span>
              </span>
            </li>
          ))}
          <li className="text-textMuted flex items-baseline justify-between gap-4 py-1.5">
            <span>Balance</span>
            <span className="tabular-nums">
              {format(held)} <UnitToggle unit={unit} onToggle={onUnit} className="text-xs" />
            </span>
          </li>
        </ul>
      )}
    </li>
  );
}

const OUTCOME_TEXT: Record<OutcomeKind, string> = {
  ceiling: 'Ceiling',
  optimistic: 'Max',
  expected: 'Expected',
  pessimistic: 'Min',
  floor: 'Floor',
};

// Each conflict of pending txs, with the txs and coins that conflict.
function ConflictList({
  conflicts,
  entries,
  outcomes,
  inSatoshis,
}: {
  conflicts: readonly WalletConflict[];
  entries: readonly WalletEntry[];
  outcomes: readonly WalletOutcome[];
  inSatoshis: boolean;
}) {
  return (
    <div>
      <h3 className="mb-3 text-lg font-semibold text-amber-300">
        {conflicts.length.toLocaleString()} Conflict{conflicts.length === 1 ? '' : 's'}
      </h3>
      <ul className="space-y-3">
        {conflicts.map((conflict) => (
          <ConflictItem
            key={conflict.txs.map((tx) => tx.hash).join()}
            conflict={conflict}
            entries={entries}
            outcomes={outcomes}
            inSatoshis={inSatoshis}
          />
        ))}
      </ul>
    </div>
  );
}

const shortHash = (hash: string) => `${hash.slice(0, 8)}…${hash.slice(-8)}`;
const signed = (value: number, inSatoshis: boolean) => `${value > 0 ? '+' : ''}${formatAmount(value, inSatoshis)}`;

function ConflictItem({
  conflict,
  entries,
  outcomes,
  inSatoshis,
}: {
  conflict: WalletConflict;
  entries: readonly WalletEntry[];
  outcomes: readonly WalletOutcome[];
  inSatoshis: boolean;
}) {
  const [open, setOpen] = useState(false);
  const amounts = new Map(entries.map((entry) => [entry.tx.hash, entry.amount]));
  const kinds = conflictKinds(conflict, outcomes);
  const spenders = new Map<string, number>();
  for (const tx of conflict.txs)
    for (const input of tx.inputs) {
      const point = `${input.hash}:${String(input.index)}`;
      spenders.set(point, (spenders.get(point) ?? 0) + 1);
    }
  const contested = [...spenders.values()].filter((count) => count > 1).length;

  return (
    <li className="rounded-lg border border-amber-300/30 px-4 py-3">
      <button
        type="button"
        aria-expanded={open}
        onClick={() => {
          setOpen(!open);
        }}
        className="flex w-full items-baseline justify-between gap-4 text-left"
      >
        <span className="text-textMuted text-sm">
          {conflict.txs.length.toLocaleString()} transactions · {contested.toLocaleString()} coin{contested === 1 ? '' : 's'}{' '}
          spent by more than one{conflict.complete ? '' : ' · more not shown'}
          {conflict.exact ? '' : ' · not every outcome weighed'}
        </span>
        <ChevronDownIcon aria-hidden="true" className={`h-4 w-4 shrink-0 text-amber-300 transition-transform ${open ? 'rotate-180' : ''}`} />
      </button>
      {open && (
        <div className="mt-3 text-xs">
          <ul className="divide-accent/10 divide-y">
            {conflict.txs.map((tx) => (
              <li key={tx.hash} className="py-2">
                <p className="flex items-center gap-2">
                  <Link to={transactionPath(tx.hash)} className="text-accent hover:text-accentSecondary font-mono" title={tx.hash}>
                    {shortHash(tx.hash)}
                  </Link>
                  <TxAmount amount={amounts.get(tx.hash)} inSatoshis={inSatoshis} />
                  <span className="ml-auto">
                    {(kinds.get(tx.hash) ?? []).map((kind) => OUTCOME_TEXT[kind]).join(' · ') || (
                      <span className="text-textMuted">no outcome</span>
                    )}
                  </span>
                </p>
                <ul className="text-textMuted mt-1 space-y-0.5 font-mono">
                  {tx.inputs.map((input) => {
                    const point = `${input.hash}:${String(input.index)}`;
                    const contested = (spenders.get(point) ?? 0) > 1;
                    return (
                      <li key={point} className={contested ? 'text-amber-300' : undefined}>
                        spends {shortHash(input.hash)}:{input.index}
                        {contested && <span className="font-sans"> · also spent by another</span>}
                      </li>
                    );
                  })}
                </ul>
              </li>
            ))}
          </ul>
        </div>
      )}
    </li>
  );
}

// The net amount of a conflict tx to the account, or other if not its tx.
function TxAmount({ amount, inSatoshis }: { amount: number | undefined; inSatoshis: boolean }) {
  if (amount === undefined) return <span className="text-textMuted">other</span>;
  return <span className={`tabular-nums ${amount < 0 ? 'text-rose-400' : ''}`}>{signed(amount, inSatoshis)}</span>;
}

// The txs of an account, most recent first, a page at a time.
function TransactionList({
  entries,
  unit,
  inSatoshis,
  onUnit,
}: {
  entries: readonly WalletEntry[];
  unit: string;
  inSatoshis: boolean;
  onUnit: () => void;
}) {
  const [shown, setShown] = useState(TX_PAGE);
  const totals = useMemo(() => runningTotals(entries), [entries]);
  const remaining = entries.length - shown;
  return (
    <>
      <div className={TABLE_FRAME}>
        <div className={`${TABLE_HEADER} flex justify-between gap-4 px-4 py-3`}>
          <span>Transaction</span>
          <span className="text-right">Amount / Balance</span>
        </div>
        <ul className="divide-accent/10 divide-y px-4">
          {entries.slice(0, shown).map((entry, index) => (
            <TransactionRow key={entry.tx.hash} entry={entry} total={totals[index]} unit={unit} inSatoshis={inSatoshis} onUnit={onUnit} />
          ))}
        </ul>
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
function exportAccount(account: WalletAccount) {
  const data = JSON.stringify(account, null, 2);
  const url = URL.createObjectURL(new Blob([`${data}
`], { type: 'application/json' }));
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

const STATUS_TEXT: Record<TxStatus, string> = {
  confirmed: '',
  immature: 'Immature',
  pending: 'Pending',
  expected: 'Pending · expected over a conflicting payment',
  conflicting: 'Pending · conflicts with another payment',
};

function TransactionRow({
  entry,
  total,
  unit,
  inSatoshis,
  onUnit,
}: {
  entry: WalletEntry;
  total: number | null;
  unit: string;
  inSatoshis: boolean;
  onUnit: () => void;
}) {
  const { tx, amount, confirmations, status } = entry;
  const label = tx.coinbase ? 'Mined' : amount > 0 ? 'Received' : amount < 0 ? 'Sent' : 'Moved';
  const when = tx.time > 0 ? new Date(tx.time * 1000).toLocaleString() : '';
  const count = `${confirmations.toLocaleString()} confirmation${confirmations === 1 ? '' : 's'}`;
  const detail =
    status === 'confirmed' ? count : status === 'immature' ? `${STATUS_TEXT.immature} · ${count}` : STATUS_TEXT[status];
  const tone = amount > 0 ? 'text-accent' : amount < 0 ? 'text-amber-300' : 'text-textMuted';

  return (
    <li className="flex flex-wrap items-baseline justify-between gap-x-4 gap-y-1 py-3" title={tx.hash}>
      <div className="min-w-0">
        <p className={`font-medium ${tone}`}>{label}</p>
        <p className="text-textMuted text-xs">
          {when}
          {when && ' · '}
          <span className={status === 'conflicting' ? 'text-amber-300' : undefined}>{detail}</span>
        </p>
      </div>
      <div className="ml-auto grid grid-cols-[auto_auto] items-baseline gap-x-1 text-right tabular-nums">
        <p className={`${tone} ${status === 'conflicting' ? 'opacity-70' : ''}`}>
          {amount > 0 ? '+' : ''}
          {formatAmount(amount, inSatoshis)}
        </p>
        <UnitToggle unit={unit} onToggle={onUnit} className="text-left text-xs" />
        {total !== null && (
          <p className="text-textMuted text-xs opacity-80">
            {formatAmount(total, inSatoshis)}
          </p>
        )}
      </div>
    </li>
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
