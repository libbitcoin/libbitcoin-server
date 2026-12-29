import { type FormEvent, type ReactNode, useMemo, useState } from 'react';
import { Link } from 'react-router-dom';
import { useAccountFeed, type BalanceStatus } from '@/app/account-feed';
import { type Faucet, useBlockchainClient } from '@/lib/api/client';
import { CopyButton } from '@/components/copy-button';
import { ErrorPanel } from '@/components/error-notice';
import { HashText } from '@/components/hash-text';
import { LiveStatus } from '@/components/live-status';
import { AddressQRCode } from '@/components/qr-code';
import { RelativeTime } from '@/components/relative-time';
import { Spinner } from '@/components/spinner';
import { Toggle } from '@/components/toggle';
import {
  FAUCET_TARGET,
  faucetEntries,
  faucetKind,
  faucetTotals,
  formatCountdown,
  type FaucetKind,
  type PaidClaim,
} from '@/lib/faucet';
import { useServerConfiguration } from '@/lib/hooks/useBlockchainData';
import { useFaucetClaim, useNextClaim } from '@/lib/hooks/useFaucetClaim';
import { useNow } from '@/lib/hooks/useNow';
import { usePageTitle } from '@/lib/hooks/usePageTitle';
import { formatHash, formatNumber, formatTimestamp, satsToBtc } from '@/lib/utils/format';
import { accountPath, addressPath, blockByHeightPath, transactionPath } from '@/lib/utils/routes';
import { PAGE_LABEL, PAGE_SUBTITLE, PAGE_TITLE, TABLE_FRAME, TABLE_HEADER } from '@/lib/utils/styles';
import { coinUnit, formatAmount, isTainted, walletBalance, walletEntries, type TxStatus, type WalletAccount, type WalletEntry } from '@/lib/wallet';
import { braced } from '@/routes/wallet';

const CARD = 'border-accent/30 bg-surface/80 rounded-2xl border p-6';
const CARD_LABEL = 'text-accentSecondary text-xs tracking-wide uppercase';
const LINK = 'text-accent hover:text-accentSecondary';
const ACTIVITY_ROWS = 10;

type Listed = 'paid' | 'funding';

const LISTS: ReadonlyArray<{ id: Listed; label: string }> = [
  { id: 'paid', label: 'Payouts' },
  { id: 'funding', label: 'Funding' },
];

const KIND_LABEL: Record<FaucetKind, string> = {
  paid: 'Paid',
  mined: 'Mined',
  deposit: 'Deposit',
};

const KIND_TONE: Record<FaucetKind, string> = {
  paid: 'text-violet-300',
  mined: 'text-sky-300',
  deposit: 'text-emerald-300',
};

const STATUS_LABEL: Record<TxStatus, string> = {
  confirmed: 'Confirmed',
  immature: 'Immature',
  pending: 'Unconfirmed',
  expected: 'Expected',
  conflicting: 'Conflict',
};

// The faucet of the node: claim a payment, and what the faucet holds and paid.
export function FaucetPage() {
  usePageTitle('Faucet');
  const { data: configuration, isLoading, isError, error } = useServerConfiguration();
  const faucet = configuration?.faucet;

  return (
    <div className="space-y-8">
      {isError && <ErrorPanel title="Could not load the configuration" error={error} />}
      {isLoading && (
        <div className="py-10">
          <Spinner label="Loading faucet…" />
        </div>
      )}
      {configuration && !faucet && (
        <>
          <Heading subtitle="This node has no faucet." />
          <div className={`${CARD} text-textMuted text-sm`}>
            A node pays claims once a faucet key is set in its configuration (
            <span className="font-mono">faucet_private_key</span> in <span className="font-mono">[wallet]</span>).
          </div>
        </>
      )}
      {configuration && faucet && (
        <FaucetView
          faucet={faucet}
          unit={coinUnit(configuration.coin, configuration.network)}
          network={`${configuration.coin} ${configuration.network ?? ''}`.trim()}
          worthless={configuration.network !== undefined && configuration.network !== 'mainnet'}
        />
      )}
    </div>
  );
}

function Heading({ subtitle, aside }: { subtitle: ReactNode; aside?: ReactNode }) {
  return (
    <header className="flex flex-wrap items-start justify-between gap-4">
      <div>
        <p className={PAGE_LABEL}>Server</p>
        <h1 tabIndex={-1} className={PAGE_TITLE}>
          Faucet
        </h1>
        <p className={PAGE_SUBTITLE}>{subtitle}</p>
      </div>
      {aside}
    </header>
  );
}

function FeedState({ status }: { status: BalanceStatus }) {
  if (status === 'live' || status === 'loading') return <LiveStatus state={status === 'live' ? 'live' : 'connecting'} />;
  return null;
}

function FaucetView({
  faucet,
  unit,
  network,
  worthless,
}: {
  faucet: Faucet;
  unit: string;
  network: string;
  worthless: boolean;
}) {
  const client = useBlockchainClient();
  const { address, payee, valid, own, claim, claiming, claims, edit, submit } = useFaucetClaim(faucet);
  const descriptor = `addr(${faucet.address})`;
  const accounts = useMemo(() => [descriptor], [descriptor]);
  const { status, opened } = useAccountFeed(accounts);
  const account = opened[descriptor] as WalletAccount | undefined;
  const ledger = useMemo(
    () => (account ? walletEntries(account.txs, account.height, account.conflicts) : undefined),
    [account]
  );
  const balance = useMemo(
    () => (account && ledger ? walletBalance(ledger, account.conflicts) : undefined),
    [account, ledger]
  );
  // The day's figures move with the clock, read anew each minute.
  const now = Math.floor(useNow(60_000) / 1000);
  const totals = useMemo(() => (ledger ? faucetTotals(ledger, now) : undefined), [ledger, now]);
  const [listed, setListed] = useState<Listed>('paid');
  const entries = useMemo(
    () => (ledger ? faucetEntries(ledger, listed === 'paid', ACTIVITY_ROWS) : []),
    [ledger, listed]
  );

  const coins = (sats: number) => `${formatNumber(satsToBtc(sats), { maximumFractionDigits: 8 })} ${unit}`.trim();
  const aligned = (sats?: number) => (sats === undefined ? '—' : `${formatAmount(sats, false)} ${unit}`);
  const amount = faucet.amount === undefined ? undefined : coins(faucet.amount);
  const next = useNextClaim(faucet, claim.state, status, account?.height, ledger?.length);
  const base = client.metadata.endpoint ?? globalThis.location.origin;
  const url = `${base}${FAUCET_TARGET}`;

  const onSubmit = (event: FormEvent) => {
    event.preventDefault();
    submit();
  };

  return (
    <>
      <Heading
        subtitle={
          amount
            ? `This node pays ${amount} of ${network} to an address that claims it.${worthless ? ' The coins have no value.' : ''}`
            : `This node pays coins of ${network} to an address that claims them.${worthless ? ' The coins have no value.' : ''}`
        }
        aside={<FeedState status={status} />}
      />

      <div className={`${CARD} flex min-w-0 flex-col gap-5`}>
        <div className="space-y-1">
          <p className={CARD_LABEL}>Claim</p>
          <h2 className="text-accent text-2xl font-semibold">{amount ? `Get ${amount}` : 'Get coins'}</h2>
        </div>
        <form onSubmit={onSubmit} className="flex flex-col gap-3 sm:flex-row">
          <input
            value={address}
            onChange={(event) => {
              edit(event.target.value);
            }}
            placeholder="Receiving address"
            aria-label="Address to pay"
            aria-invalid={payee !== '' && !valid}
            autoComplete="off"
            autoFocus
            spellCheck={false}
            className="border-accent/40 bg-surface text-textPrimary placeholder:text-textMuted focus:border-accent focus:ring-accent min-w-0 flex-1 rounded-md border px-4 py-3 font-mono text-sm"
          />
          <button
            type="submit"
            disabled={claiming || !valid}
            className="border-accent text-accent hover:bg-accentSecondary/20 shrink-0 rounded-md border px-6 py-3 text-sm font-medium disabled:opacity-50"
          >
            Get
          </button>
        </form>
        <p className="text-textMuted flex items-center gap-2 text-xs">
          <code className="min-w-0 font-mono break-all">{url}</code>
          <CopyButton value={url} label="Copy claim URL" />
        </p>
        <div className="text-sm empty:hidden" aria-live="polite">
          {claim.state === 'idle' && payee !== '' && !valid && (
            <p className="text-amber-300">{own ? 'This is the address of the faucet.' : 'This is not an address.'}</p>
          )}
          {claim.state === 'claiming' && <Spinner label="Paying" />}
          {claim.state === 'refused' && (
            <p role="status" className="text-amber-300">
              {claim.message}
            </p>
          )}
          {claim.state === 'paid' && (
            <div role="status" className="space-y-1 rounded-xl border border-emerald-300/30 bg-emerald-300/5 px-4 py-3">
              <p className="text-emerald-300">
                Paid{amount ? ` ${amount}` : ''} to <span className="font-mono break-all">{claim.address}</span>
              </p>
              <p className="text-textMuted flex min-w-0 items-center gap-1.5">
                <span className="shrink-0">Transaction</span>
                <Link to={transactionPath(claim.txid)} title={claim.txid} className={`${LINK} truncate font-mono`}>
                  {claim.txid}
                </Link>
                <CopyButton value={claim.txid} label="Copy transaction hash" />
              </p>
              <p className="text-textMuted">It is unconfirmed until a block includes it.</p>
            </div>
          )}
        </div>
        {claims.length > 0 && <OwnClaims claims={claims} />}
      </div>

      <section className="grid gap-6 lg:grid-cols-2">
        <div className={`${CARD} flex flex-col gap-5`}>
          <div className="space-y-1">
            <p className={CARD_LABEL}>Balance</p>
            <p className={`${balance ? 'text-accent' : 'text-textMuted'} text-2xl font-semibold tabular-nums`}>
              {balance ? (
                <>
                  <Link to={accountPath(descriptor)} className="hover:text-accentSecondary" title="Account page">
                    {braced(formatAmount(balance.confirmed + balance.immature, false), isTainted(balance))}
                  </Link>{' '}
                  <span className="text-textMuted text-base font-normal">{unit}</span>
                </>
              ) : status === 'live' || status === 'loading' ? (
                <Spinner label="Loading…" />
              ) : (
                'Unavailable'
              )}
            </p>
          </div>
          <dl className="space-y-2 text-sm">
            <Rule label="Confirmed" value={aligned(balance?.confirmed)} />
            <Rule label="Immature" value={aligned(balance?.immature)} />
            <Rule label="Unconfirmed" value={aligned(balance?.expected)} />
            <Rule label="Total received" value={aligned(totals?.received)} />
          </dl>
        </div>

        <div className={`${CARD} space-y-4`}>
          <div className="space-y-1">
            <p className={CARD_LABEL}>Refill</p>
            <h2 className="text-accent text-lg font-semibold">Return coins you no longer need</h2>
          </div>
          <div className="flex flex-wrap items-start gap-5">
            <div className="w-36 shrink-0">
              <AddressQRCode value={faucet.address} />
            </div>
            <div className="text-textMuted min-w-0 flex-1 space-y-3 text-sm">
              <p className="flex items-center gap-2">
                <Link to={addressPath(faucet.address)} className={`${LINK} font-mono break-all`}>
                  {faucet.address}
                </Link>
                <CopyButton value={faucet.address} label="Copy faucet address" />
              </p>
              <p>
                The faucet pays from this address. A deposit is spendable once a block confirms it, a block reward
                mined to it once mature.
              </p>
              <p>
                <Link to={accountPath(descriptor)} className={LINK}>
                  All transactions of the faucet
                </Link>
              </p>
            </div>
          </div>
        </div>
      </section>

      <section className="grid grid-cols-2 gap-6 lg:grid-cols-4">
        <Tile
          label="Next claim"
          value={<NextClaim at={next} />}
          detail={
            faucet.dailyLimit === undefined
              ? '\u00a0'
              : faucet.dailyLimit === 0
                ? 'No daily limit'
                : `Daily limit ${coins(faucet.dailyLimit)}`
          }
        />
        <Tile
          label="Claims paid"
          value={totals ? formatNumber(totals.payments, { maximumFractionDigits: 0 }) : '—'}
          detail={totals ? `${coins(totals.paid)} with fees` : ' '}
        />
        <Tile
          label="Last 24 hours"
          value={totals ? formatNumber(totals.dayPayments, { maximumFractionDigits: 0 }) : '—'}
          detail={totals ? `${coins(totals.dayPaid)} with fees` : ' '}
        />
        <Tile
          label="Last payout"
          value={totals?.latest ? <RelativeTime timestamp={totals.latest} /> : totals ? 'None yet' : '—'}
          detail={totals?.latest ? formatTimestamp(totals.latest) : ' '}
        />
      </section>

      <Activity entries={entries} listed={listed} onListed={setListed} total={ledger?.length} status={status} unit={unit} descriptor={descriptor} />
    </>
  );
}

function Tile({ label, value, detail }: { label: string; value: ReactNode; detail: ReactNode }) {
  return (
    <div className={`${CARD} space-y-2`}>
      <p className={CARD_LABEL}>{label}</p>
      <div className="text-textPrimary text-2xl font-semibold tabular-nums">{value}</div>
      <p className="text-textMuted text-sm">{detail}</p>
    </div>
  );
}

function Rule({ label, value }: { label: string; value: ReactNode }) {
  return (
    <div className="flex items-baseline justify-between gap-4">
      <dt className="text-textMuted">{label}</dt>
      <dd className="text-textPrimary text-right tabular-nums">{value}</dd>
    </div>
  );
}

// When this client may claim again, by the limits of the faucet.
function NextClaim({ at }: { at?: number }) {
  const now = useNow(1_000);
  if (at === undefined) return '—';
  return at > now ? `in ${formatCountdown(at - now)}` : 'Now';
}

function OwnClaims({ claims }: { claims: readonly PaidClaim[] }) {
  return (
    <div className="space-y-2">
      <p className={CARD_LABEL}>Paid to this browser</p>
      <ul className="divide-accentSecondary/20 divide-y text-sm">
        {claims.map((claim) => (
          <li key={claim.txid} className="flex flex-wrap items-baseline justify-between gap-x-4 gap-y-1 py-2">
            <Link to={transactionPath(claim.txid)} title={claim.txid} className={`${LINK} shrink-0 font-mono`}>
              {formatHash(claim.txid, 10)}
            </Link>
            <Link to={addressPath(claim.address)} title={claim.address} className="text-textMuted hover:text-accent min-w-0 flex-1 truncate font-mono">
              {claim.address}
            </Link>
            <span className="text-textMuted whitespace-nowrap">
              <RelativeTime timestamp={Math.floor(claim.time / 1000)} />
            </span>
          </li>
        ))}
      </ul>
    </div>
  );
}

// The latest txs of the faucet address: those paying claims, or the deposits and block rewards funding it.
function Activity({
  entries,
  listed,
  onListed,
  total,
  status,
  unit,
  descriptor,
}: {
  entries: readonly WalletEntry[];
  listed: Listed;
  onListed: (listed: Listed) => void;
  total?: number;
  status: BalanceStatus;
  unit: string;
  descriptor: string;
}) {
  const loading = total === undefined && (status === 'loading' || status === 'live');
  return (
    <section aria-labelledby="faucet-activity-heading">
      <header className="mb-4 flex flex-wrap items-end justify-between gap-3">
        <div className="flex flex-wrap items-center gap-4">
          <h2 id="faucet-activity-heading" className="text-accent text-lg font-semibold">
            Recent Activity
          </h2>
          <div className="text-sm">
            <Toggle label="Transactions listed" options={LISTS} value={listed} onChange={onListed} />
          </div>
        </div>
        {total !== undefined && total > entries.length && (
          <Link to={accountPath(descriptor)} className={`${LINK} text-sm tabular-nums`}>
            All {formatNumber(total, { maximumFractionDigits: 0 })} transactions
          </Link>
        )}
      </header>
      <div className={TABLE_FRAME}>
        <table className="divide-accentSecondary/30 min-w-full divide-y text-sm">
          <thead className={TABLE_HEADER}>
            <tr>
              <th scope="col" className="px-4 py-3 text-left">
                Kind
              </th>
              <th scope="col" className="px-4 py-3 text-left">
                Transaction
              </th>
              <th scope="col" className="px-4 py-3 text-left">
                When
              </th>
              <th scope="col" className="px-4 py-3 text-right">
                Amount ({unit})
              </th>
              <th scope="col" className="px-4 py-3 text-left">
                Status
              </th>
            </tr>
          </thead>
          <tbody>
            {loading && (
              <tr>
                <td colSpan={5} className="text-textMuted px-4 py-6 text-center">
                  <Spinner label="Loading transactions…" />
                </td>
              </tr>
            )}
            {total === undefined && !loading && (
              <tr>
                <td colSpan={5} className="text-textMuted px-4 py-6 text-center">
                  The transactions of the faucet are not available.
                </td>
              </tr>
            )}
            {total !== undefined && entries.length === 0 && (
              <tr>
                <td colSpan={5} className="text-textMuted px-4 py-6 text-center">
                  {listed === 'paid' ? 'No claims paid yet.' : 'No deposits or block rewards yet.'}
                </td>
              </tr>
            )}
            {entries.map((entry) => {
              const { tx, amount, status: state } = entry;
              const kind = faucetKind(entry);
              return (
                <tr key={tx.hash} className="hover:bg-accentSecondary/10">
                  <td className={`px-4 py-3 font-medium ${tx.height === null ? 'text-amber-300' : KIND_TONE[kind]}`}>
                    {KIND_LABEL[kind]}
                  </td>
                  <td className="px-4 py-3">
                    <Link to={transactionPath(tx.hash)} title={tx.hash} className={`${LINK} font-mono`}>
                      <HashText value={tx.hash} truncate={12} />
                    </Link>
                  </td>
                  <td className="text-textMuted px-4 py-3 whitespace-nowrap">
                    {tx.time > 0 ? <RelativeTime timestamp={tx.time} /> : '—'}
                  </td>
                  <td className="text-textPrimary px-4 py-3 text-right whitespace-nowrap tabular-nums">
                    {amount > 0 ? '+' : ''}
                    {formatAmount(amount, false)}
                  </td>
                  <td className="text-textMuted px-4 py-3 whitespace-nowrap">
                    {tx.height === null ? (
                      STATUS_LABEL[state]
                    ) : (
                      <>
                        {STATUS_LABEL[state]} ·{' '}
                        <Link to={blockByHeightPath(tx.height)} className={LINK}>
                          {tx.height.toLocaleString()}
                        </Link>
                      </>
                    )}
                  </td>
                </tr>
              );
            })}
          </tbody>
        </table>
      </div>
    </section>
  );
}
