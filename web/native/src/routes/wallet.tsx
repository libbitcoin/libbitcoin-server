import { useEffect, useState, type FormEvent } from 'react';
import { XMarkIcon } from '@heroicons/react/24/outline';
import { AddressQRCode } from '@/components/qr-code';
import { CopyButton } from '@/components/copy-button';
import { useServerConfiguration } from '@/lib/hooks/useBlockchainData';
import { usePageTitle } from '@/lib/hooks/usePageTitle';
import {
  coinUnit,
  formatCoins,
  loadAccounts,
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

// A watch-only wallet of account descriptors, scanned by the node and kept
// current while open.
export function WalletPage() {
  usePageTitle('Wallet');
  const { data: configuration } = useServerConfiguration();
  const unit = configuration ? coinUnit(configuration.coin, configuration.network) : '';
  const [accounts, setAccounts] = useState(loadAccounts);
  const [input, setInput] = useState('');
  const [phase, setPhase] = useState<WalletPhase>('connecting');
  const [opened, setOpened] = useState<Record<string, WalletAccount>>({});
  const [error, setError] = useState<string>();

  useEffect(() => {
    saveAccounts(accounts);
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

  function add(event: FormEvent) {
    event.preventDefault();
    const descriptor = input.trim();
    if (!descriptor || accounts.includes(descriptor)) return;
    setError(undefined);
    setAccounts([...accounts, descriptor]);
    setInput('');
  }

  function remove(descriptor: string) {
    setAccounts(accounts.filter((account) => account !== descriptor));
  }

  const shown = accounts.flatMap((descriptor) => opened[descriptor] ?? []);
  const live = phase === 'connected' && accounts.length > 0;

  return (
    <div className="space-y-8">
      <header className="flex flex-wrap items-end justify-between gap-4">
        <div>
          <h1 tabIndex={-1} className="text-accent text-2xl font-semibold">
            Wallet
          </h1>
          <p className="text-textMuted text-sm">A watch-only wallet, by the public descriptors of its accounts.</p>
        </div>
        {accounts.length > 0 && (
          <p className="text-textMuted flex items-center gap-2 text-sm">
            <span
              aria-hidden="true"
              className={`inline-block h-2 w-2 rounded-full ${live ? 'bg-emerald-400' : 'bg-amber-400'}`}
            />
            {live ? 'Live' : phase === 'reconnecting' ? 'Reconnecting…' : 'Connecting…'}
          </p>
        )}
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

      {error !== undefined && (
        <p role="alert" className={`${CARD} text-sm text-red-300`}>
          {error}
        </p>
      )}

      {accounts.length > 0 && (
        <ul className={`${CARD} space-y-2`} aria-label="Accounts">
          {accounts.map((descriptor) => (
            <li key={descriptor} className="flex items-start gap-2 font-mono text-xs">
              <span className="text-textPrimary min-w-0 flex-1 break-all">{descriptor}</span>
              <CopyButton value={descriptor} label="Copy descriptor" />
              <button
                type="button"
                aria-label="Remove account"
                title="Remove account"
                className="text-textMuted hover:text-accent shrink-0"
                onClick={() => {
                  remove(descriptor);
                }}
              >
                <XMarkIcon className="h-4 w-4" aria-hidden="true" />
              </button>
            </li>
          ))}
        </ul>
      )}

      {shown.length > 0 && <WalletView accounts={shown} unit={unit} />}
    </div>
  );
}

function WalletView({ accounts, unit }: { accounts: readonly WalletAccount[]; unit: string }) {
  const height = Math.max(...accounts.map((account) => account.height));
  const entries = walletEntries(walletTxs(accounts), height);
  const balance = walletBalance(entries);
  const receive = accounts[0]?.branches[0]?.address ?? '';

  return (
    <div className="space-y-6">
      <div className="grid gap-6 lg:grid-cols-[minmax(0,1fr)_auto]">
        <section className={CARD} aria-label="Balance">
          <p className="text-textMuted text-sm">Balance</p>
          <p className="text-textPrimary text-3xl font-semibold tabular-nums">
            {formatCoins(balance.confirmed + balance.immature)}{' '}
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
        </section>
        {receive && (
          <div className="w-40 place-self-start" title={receive}>
            <AddressQRCode value={receive} />
          </div>
        )}
      </div>

      <section className={CARD} aria-labelledby="wallet-transactions">
        <h2 id="wallet-transactions" className="text-accent mb-3 text-lg font-semibold">
          Transactions
        </h2>
        {entries.length === 0 ? (
          <p className="text-textMuted text-sm">No transactions yet.</p>
        ) : (
          <ul className="divide-accent/10 divide-y">
            {entries.map((entry) => (
              <TransactionRow key={entry.tx.hash} entry={entry} unit={unit} />
            ))}
          </ul>
        )}
      </section>
    </div>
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
