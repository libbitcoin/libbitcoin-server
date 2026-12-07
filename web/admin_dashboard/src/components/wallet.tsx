import { useEffect, useState, type ReactNode } from 'react';
import QRCode from 'react-qr-code';
import { copyTextToClipboard } from '@/lib/clipboard';
import { toWebSocketUrl } from '@/lib/endpoints';
import { formatInteger } from '@/lib/format';
import { ReconnectingWebSocket, type ConnectionPhase } from '@/lib/reconnecting-websocket';
import {
  formatBitcoin,
  loadOrder,
  moveItem,
  orderAccounts,
  saveOrder,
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
export function Wallet({ adminUrl, unit, explorer }: { adminUrl: string; unit: string; explorer?: string }) {
  const [phase, setPhase] = useState<ConnectionPhase>('idle');
  const [configured, setConfigured] = useState<string[]>();
  const [accounts, setAccounts] = useState<Record<string, WalletAccount>>({});
  const [error, setError] = useState<string>();
  const [order, setOrder] = useState(loadOrder);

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

  const shown = orderAccounts(configured ?? [], order);
  const arrange = (index: number, offset: -1 | 1) => {
    const next = moveItem(shown, index, offset);
    saveOrder(next);
    setOrder(next);
  };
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

      {shown.map((descriptor, index) => (
        <AccountCard
          key={descriptor}
          descriptor={descriptor}
          account={accounts[descriptor]}
          unit={unit}
          explorer={explorer}
          onMoveEarlier={
            index > 0
              ? () => {
                  arrange(index, -1);
                }
              : undefined
          }
          onMoveLater={
            index < shown.length - 1
              ? () => {
                  arrange(index, 1);
                }
              : undefined
          }
        />
      ))}
    </div>
  );
}

// An account path on the advertised native site.
const accountUrl = (explorer: string, descriptor: string) => `${explorer}/v1/account/${encodeURIComponent(descriptor)}`;

// An account of the configuration: its descriptor linked to its json, its
// balance linked to its page and its qr code to its receive address, all on
// the advertised native site, and its txs.
function AccountCard({
  descriptor,
  account,
  unit,
  explorer,
  onMoveEarlier,
  onMoveLater,
}: {
  descriptor: string;
  account?: WalletAccount;
  unit: string;
  explorer?: string;
  onMoveEarlier?: () => void;
  onMoveLater?: () => void;
}) {
  const entries = account ? walletEntries(walletTxs([account]), account.height) : [];
  const balance = walletBalance(entries);
  const receive = account?.branches[0]?.next_address ?? null;
  const page = explorer ? accountUrl(explorer, descriptor) : undefined;

  return (
    <section className={`${CARD} space-y-5`} aria-label={descriptor}>
      <header className="flex flex-wrap items-start justify-between gap-3">
        <div className="flex min-w-0 flex-1 items-start gap-2 font-mono text-xs">
          <h2 className="text-textPrimary min-w-0 break-all">
            <Linked href={page && `${page}?format=json`} className="hover:text-accent" title="Account json">
              {descriptor}
            </Linked>
          </h2>
          <CopyButton text={descriptor} />
        </div>
        <div className="flex gap-1 text-xs">
          <CardAction label="Move account up" onClick={onMoveEarlier}>
            ↑
          </CardAction>
          <CardAction label="Move account down" onClick={onMoveLater}>
            ↓
          </CardAction>
        </div>
      </header>

      {account === undefined ? (
        <p className="text-textMuted text-sm">Scanning…</p>
      ) : (
        <>
          <div className="grid gap-6 sm:grid-cols-[minmax(0,1fr)_auto]">
            <div aria-label="Balance">
              <p className="text-textMuted text-sm">Balance</p>
              <p className="text-accent text-3xl font-semibold tabular-nums">
                <Linked href={page} className="hover:text-accentSecondary" title="Account page">
                  {formatBitcoin(balance.confirmed + balance.immature)}
                </Linked>{' '}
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
              <ul className="text-textMuted mt-3 space-y-0.5 font-mono text-xs">
                {account.branches.map((branch, index) => (
                  <li key={index} className="break-all">
                    {branch.descriptor} · {formatInteger(branch.used)} used
                  </li>
                ))}
              </ul>
            </div>
            {receive && (
              <Linked
                href={explorer && `${explorer}/v1/address/${encodeURIComponent(receive)}`}
                className="border-accent/30 bg-surface/60 block w-40 place-self-start rounded-xl border p-4 shadow-sm"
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
              </Linked>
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

// A link to the native site where it is advertised, else the content alone.
function Linked({
  href,
  className,
  title,
  children,
}: {
  href?: string;
  className: string;
  title: string;
  children: ReactNode;
}) {
  if (!href) return <span title={title}>{children}</span>;
  return (
    <a href={href} target="_blank" rel="noopener noreferrer" className={className} title={title}>
      {children}
    </a>
  );
}

function CardAction({
  label,
  children,
  onClick,
}: {
  label: string;
  children: ReactNode;
  onClick?: () => void;
}) {
  return (
    <button
      type="button"
      aria-label={label}
      title={label}
      onClick={onClick}
      disabled={onClick === undefined}
      className="text-textMuted hover:text-accent hover:bg-accentSecondary/10 rounded-md px-2 py-1.5 disabled:cursor-not-allowed disabled:opacity-30"
    >
      {children}
    </button>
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
