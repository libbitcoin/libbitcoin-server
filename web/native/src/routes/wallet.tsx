import { useEffect, useState, type FormEvent, type ReactNode } from 'react';
import { Link } from 'react-router-dom';
import { AddressQRCode } from '@/components/qr-code';
import { CopyButton } from '@/components/copy-button';
import { useServerConfiguration } from '@/lib/hooks/useBlockchainData';
import { usePageTitle } from '@/lib/hooks/usePageTitle';
import { accountPath, addressPath } from '@/lib/utils/routes';
import {
  coinUnit,
  formatCoins,
  loadAccounts,
  moveItem,
  sameAccount,
  saveAccounts,
  subscribeAccounts,
  walletBalance,
  walletEntries,
  walletSocketUrl,
  walletTxs,
  type TxStatus,
  type WalletAccount,
  type WalletEntry,
  type WalletPhase,
} from '@/lib/wallet';

const CARD = 'border-accent/30 bg-surface/80 rounded-2xl border p-5';
const INPUT =
  'border-accent/30 bg-background text-textPrimary focus:border-accent min-w-0 flex-1 rounded-md border px-3 py-2 font-mono text-sm';
const ACTION =
  'border-accent/40 text-accent hover:bg-accentSecondary/20 rounded-md border px-4 py-2 text-sm disabled:opacity-50';

function baseUrl(): string {
  const window_ = (globalThis as unknown as { window?: Window }).window;
  return import.meta.env.VITE_LIBBITCOIN_API_URL ?? window_?.location.origin ?? 'http://localhost:8080';
}

/** The coin unit of the node, empty until its configuration is known. */
export function useCoinUnit(): string {
  const { data: configuration } = useServerConfiguration();
  return configuration ? coinUnit(configuration.coin, configuration.network) : '';
}

/** The accounts of descriptors, scanned by the node and kept current. */
export function useAccountFeed(accounts: readonly string[]) {
  const [phase, setPhase] = useState<WalletPhase>('connecting');
  const [opened, setOpened] = useState<Record<string, WalletAccount>>({});
  const [error, setError] = useState<string>();
  useEffect(() => {
    if (accounts.length === 0) return;
    return subscribeAccounts(
      walletSocketUrl(baseUrl()),
      accounts,
      (frame) => {
        if (frame.kind === 'account') {
          setError(undefined);
          setOpened((current) => ({ ...current, [frame.account.descriptor]: frame.account }));
        } else if (frame.kind === 'error') {
          setError(frame.text);
        }
      },
      setPhase
    );
  }, [accounts]);

  return { live: phase === 'connected' && accounts.length > 0, phase, opened, error, setError };
}

/** Whether the feed is live, or connecting. */
export function FeedStatus({ live, phase }: { live: boolean; phase: WalletPhase }) {
  return (
    <p className="text-textMuted flex items-center gap-2 text-sm">
      <span
        aria-hidden="true"
        className={`inline-block h-2 w-2 rounded-full ${live ? 'bg-emerald-400' : 'bg-amber-400'}`}
      />
      {live ? 'Live' : phase === 'reconnecting' ? 'Reconnecting…' : 'Connecting…'}
    </p>
  );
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
  const [input, setInput] = useState('');
  const { live, phase, opened, error, setError } = useAccountFeed(accounts);
  useEffect(() => {
    saveAccounts(accounts);
  }, [accounts]);

  function add(event: FormEvent) {
    event.preventDefault();
    const descriptor = input.trim();
    if (!descriptor) return;
    if (accounts.some((account) => sameAccount(account, descriptor))) {
      setError('That account is already in the wallet.');
      return;
    }

    setError(undefined);
    setAccounts([descriptor, ...accounts]);
    setInput('');
  }

  function remove(descriptor: string) {
    setAccounts(accounts.filter((account) => account !== descriptor));
  }

  return (
    <div className="space-y-8">
      <header className="flex flex-wrap items-end justify-between gap-4">
        <div>
          <h1 tabIndex={-1} className="text-accent text-2xl font-semibold">
            Wallet
          </h1>
          <p className="text-textMuted text-sm">A watch-only wallet, by the public descriptors of its accounts.</p>
        </div>
        {accounts.length > 0 && <FeedStatus live={live} phase={phase} />}
      </header>

      <form onSubmit={add} className="flex gap-3">
        <input
          value={input}
          onChange={(event) => {
            setInput(event.target.value);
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
          linked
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
  unit,
  linked = false,
  onMoveEarlier,
  onMoveLater,
  onRemove,
}: {
  descriptor: string;
  account?: WalletAccount;
  unit: string;
  linked?: boolean;
  onMoveEarlier?: () => void;
  onMoveLater?: () => void;
  onRemove?: () => void;
}) {
  const entries = account ? walletEntries(walletTxs([account]), account.height) : [];
  const balance = walletBalance(entries);
  const receive = account?.branches[0]?.next_address ?? '';

  return (
    <section className={`${CARD} space-y-5`} aria-label={descriptor}>
      <header className="flex flex-wrap items-start justify-between gap-3">
        <div className="flex min-w-0 flex-1 items-start gap-2 font-mono text-xs">
          <h2 className="text-textPrimary min-w-0 break-all">
            <a href={`${accountPath(descriptor)}?format=json`} className="hover:text-accent" title="Account json">
              {descriptor}
            </a>
          </h2>
          <CopyButton value={descriptor} label="Copy descriptor" />
        </div>
        {onRemove && (
          <div className="flex gap-1 text-xs">
            <CardAction label="Move account up" onClick={onMoveEarlier}>
              ↑
            </CardAction>
            <CardAction label="Move account down" onClick={onMoveLater}>
              ↓
            </CardAction>
            <CardAction label="Delete account" onClick={onRemove} danger>
              Delete
            </CardAction>
          </div>
        )}
      </header>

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
                    {formatCoins(balance.confirmed + balance.immature)}
                  </Link>
                ) : (
                  formatCoins(balance.confirmed + balance.immature)
                )}{' '}
                <span className="text-textMuted text-base font-normal">{unit}</span>
              </p>
              <div className="text-textMuted mt-2 space-y-0.5 text-sm tabular-nums">
                {balance.pending !== 0 && (
                  <p>
                    {balance.pending > 0 ? '+' : ''}
                    {formatCoins(balance.pending)} pending
                  </p>
                )}
                {balance.immature !== 0 && <p>{formatCoins(balance.immature)} unspendable (immature coinbase)</p>}
              </div>
            </div>
            {receive && (
              <Link to={addressPath(receive)} className="block w-40 place-self-start" title={receive}>
                <AddressQRCode value={receive} />
              </Link>
            )}
          </div>

          <div>
            <h3 className="text-accent mb-3 text-lg font-semibold">Transactions</h3>
            {entries.length === 0 ? (
              <p className="text-textMuted text-sm">No transactions yet.</p>
            ) : (
              <ul className="divide-accent/10 divide-y">
                {entries.map((entry) => (
                  <TransactionRow key={entry.tx.hash} entry={entry} unit={unit} />
                ))}
              </ul>
            )}
          </div>
        </>
      )}
    </section>
  );
}

const STATUS_TEXT: Record<TxStatus, string> = {
  confirmed: '',
  immature: 'Immature',
  pending: 'Pending',
  conflicting: 'Pending · conflicts with another payment',
};

function TransactionRow({ entry, unit }: { entry: WalletEntry; unit: string }) {
  const { tx, amount, confirmations, status } = entry;
  const label = tx.coinbase ? 'Mined' : amount > 0 ? 'Received' : amount < 0 ? 'Sent' : 'Moved';
  const when = tx.time > 0 ? new Date(tx.time * 1000).toLocaleString() : '';
  const count = `${confirmations.toLocaleString()} confirmation${confirmations === 1 ? '' : 's'}`;
  const detail =
    status === 'confirmed' ? count : status === 'immature' ? `${STATUS_TEXT.immature} · ${count}` : STATUS_TEXT[status];

  return (
    <li className="flex flex-wrap items-baseline justify-between gap-x-4 gap-y-1 py-3" title={tx.hash}>
      <div className="min-w-0">
        <p className="text-textPrimary font-medium">{label}</p>
        <p className="text-textMuted text-xs">
          {when}
          {when && ' · '}
          <span className={status === 'conflicting' ? 'text-amber-300' : undefined}>{detail}</span>
        </p>
      </div>
      <p
        className={`tabular-nums ${
          amount > 0 ? 'text-emerald-300' : amount < 0 ? 'text-textPrimary' : 'text-textMuted'
        } ${status === 'conflicting' ? 'opacity-70' : ''}`}
      >
        {amount > 0 ? '+' : ''}
        {formatCoins(amount)} <span className="text-textMuted text-xs">{unit}</span>
      </p>
    </li>
  );
}

function CardAction({
  label,
  children,
  onClick,
  danger = false,
}: {
  label: string;
  children: ReactNode;
  onClick?: () => void;
  danger?: boolean;
}) {
  return (
    <button
      type="button"
      aria-label={label}
      title={label}
      onClick={onClick}
      disabled={onClick === undefined}
      className={`rounded-md px-2 py-1.5 disabled:cursor-not-allowed disabled:opacity-30 ${
        danger
          ? 'text-textMuted hover:bg-red-500/10 hover:text-red-300'
          : 'text-textMuted hover:text-accent hover:bg-accentSecondary/10'
      }`}
    >
      {children}
    </button>
  );
}
