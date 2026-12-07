import { useEffect, useState } from 'react';
import QRCode from 'react-qr-code';
import { copyTextToClipboard } from '@/lib/clipboard';
import { toWebSocketUrl } from '@/lib/endpoints';
import { formatInteger } from '@/lib/format';
import { ReconnectingWebSocket, type ConnectionPhase } from '@/lib/reconnecting-websocket';
import {
  formatBitcoin,
  subscribeWallet,
  walletBalance,
  walletEntries,
  walletTxs,
  type TxStatus,
  type WalletAccount,
  type WalletEntry,
} from '@/lib/wallet';

const CARD = 'border-accent/30 bg-surface/80 rounded-2xl border p-5';

// The watch-only accounts of the server configuration, scanned by the node
// from their public descriptors and kept current while open.
export function Wallet({ adminUrl, unit }: { adminUrl: string; unit: string }) {
  const [phase, setPhase] = useState<ConnectionPhase>('idle');
  const [configured, setConfigured] = useState<string[]>();
  const [accounts, setAccounts] = useState<Record<string, WalletAccount>>({});
  const [error, setError] = useState<string>();

  useEffect(() => {
    const socket = new ReconnectingWebSocket({ url: toWebSocketUrl(adminUrl) });
    const unsubscribe = socket.subscribeStatus(() => {
      setPhase(socket.getStatus().phase);
    });
    const stop = subscribeWallet(socket, (frame) => {
      if (frame.kind === 'accounts') {
        setConfigured(frame.accounts);
      } else if (frame.kind === 'account') {
        setError(undefined);
        setAccounts((current) => ({ ...current, [frame.account.descriptor]: frame.account }));
      } else if (frame.kind === 'error') {
        setError(frame.text);
      }
    });
    return () => {
      stop();
      unsubscribe();
      setPhase('idle');
    };
  }, [adminUrl]);

  const opened = (configured ?? []).flatMap((descriptor) => accounts[descriptor] ?? []);
  const live = phase === 'connected' && configured !== undefined;

  return (
    <div className="space-y-8">
      <header className="flex flex-wrap items-end justify-between gap-4">
        <div>
          <h1 className="text-accent text-2xl font-semibold">Wallet</h1>
          <p className="text-textMuted text-sm">The watch-only accounts of the server configuration.</p>
        </div>
        <p className="text-textMuted flex items-center gap-2 text-sm">
          <span
            aria-hidden="true"
            className={`inline-block h-2 w-2 rounded-full ${live ? 'bg-emerald-400' : 'bg-amber-400'}`}
          />
          {live ? 'Live' : phase === 'reconnecting' ? 'Reconnecting…' : 'Connecting…'}
        </p>
      </header>

      {error !== undefined && (
        <p role="alert" className={`${CARD} text-sm text-red-300`}>
          {error}
        </p>
      )}

      {configured?.length === 0 && (
        <p className={`${CARD} text-textMuted text-sm`}>
          No accounts are configured. Add <code className="font-mono">account = descriptor</code> lines to the{' '}
          <code className="font-mono">[wallet]</code> section of the server configuration.
        </p>
      )}

      {opened.length > 0 && <WalletView accounts={opened} unit={unit} />}
    </div>
  );
}

function WalletView({ accounts, unit }: { accounts: readonly WalletAccount[]; unit: string }) {
  const height = Math.max(...accounts.map((account) => account.height));
  const entries = walletEntries(walletTxs(accounts), height);
  const balance = walletBalance(entries);
  const receive = accounts[0]?.branches[0]?.address ?? null;

  return (
    <div className="space-y-6">
      <div className="grid gap-6 lg:grid-cols-[minmax(0,1fr)_auto]">
        <section className={CARD} aria-label="Balance">
          <p className="text-textMuted text-sm">Balance</p>
          <p className="text-textPrimary text-3xl font-semibold tabular-nums">
            {formatBitcoin(balance.confirmed + balance.immature)}{' '}
            <span className="text-textMuted text-base font-normal">{unit}</span>
          </p>
          <div className="text-textMuted mt-2 space-y-0.5 text-sm tabular-nums">
            {balance.pending !== 0 && (
              <p>
                {balance.pending > 0 ? '+' : ''}
                {formatBitcoin(balance.pending)} pending
              </p>
            )}
            {balance.immature !== 0 && <p>{formatBitcoin(balance.immature)} unspendable (immature coinbase)</p>}
          </div>
        </section>
        {receive && (
          <div
            className="border-accent/30 bg-surface/60 w-40 place-self-start rounded-xl border p-4 shadow-sm"
            title={receive}
          >
            <QRCode
              value={receive}
              size={128}
              style={{ height: 'auto', maxWidth: '100%', width: '100%' }}
              bgColor="transparent"
              fgColor="var(--theme-accent)"
              level="Q"
            />
          </div>
        )}
      </div>

      <details className={CARD}>
        <summary className="text-textMuted cursor-pointer text-sm">Accounts</summary>
        <dl className="mt-4 space-y-6 text-sm">
          {accounts.map((account) => (
            <div key={account.descriptor} className="space-y-2">
              <dt className="flex items-start gap-2 font-mono text-xs">
                <span className="text-textPrimary min-w-0 break-all">{account.descriptor}</span>
                <CopyButton text={account.descriptor} />
              </dt>
              {account.branches.map((branch, index) => (
                <dd key={index} className="text-textMuted flex items-start gap-2 pl-4 font-mono text-xs">
                  <span className="min-w-0 break-all">{branch.descriptor}</span>
                  <span className="shrink-0">· {formatInteger(branch.used)} used</span>
                </dd>
              ))}
            </div>
          ))}
        </dl>
      </details>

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
  const detail =
    status === 'confirmed'
      ? `${formatInteger(confirmations)} confirmation${confirmations === 1 ? '' : 's'}`
      : status === 'immature'
        ? `${STATUS_TEXT.immature} · ${formatInteger(confirmations)} confirmation${confirmations === 1 ? '' : 's'}`
        : STATUS_TEXT[status];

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
        {formatBitcoin(amount)} <span className="text-textMuted text-xs">{unit}</span>
      </p>
    </li>
  );
}

function CopyButton({ text }: { text: string }) {
  const [copied, setCopied] = useState(false);
  return (
    <button
      type="button"
      aria-label="Copy"
      title={copied ? 'Copied' : 'Copy'}
      onClick={() => {
        void copyTextToClipboard(text).then(setCopied);
      }}
      className="text-textMuted hover:text-accent shrink-0 rounded p-0.5"
    >
      <svg
        width="14"
        height="14"
        viewBox="0 0 24 24"
        fill="none"
        stroke="currentColor"
        strokeWidth="2"
        strokeLinecap="round"
        strokeLinejoin="round"
        aria-hidden="true"
      >
        {copied ? (
          <path d="m5 12 4 4L19 6" />
        ) : (
          <>
            <rect x="8" y="8" width="12" height="12" rx="2" />
            <path d="M16 8V4H4v12h4" />
          </>
        )}
      </svg>
    </button>
  );
}
