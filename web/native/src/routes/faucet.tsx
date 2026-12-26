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
  cooldownEnd,
  dailyRemaining,
  FAUCET_BALANCE_TARGET,
  faucetEntries,
  faucetKind,
  faucetTarget,
  faucetTotals,
  formatCountdown,
  fundedClaims,
  type FaucetKind,
  type PaidClaim,
} from '@/lib/faucet';
import { useServerConfiguration } from '@/lib/hooks/useBlockchainData';
import { useFaucetClaim } from '@/lib/hooks/useFaucetClaim';
import { useNow } from '@/lib/hooks/useNow';
import { usePageTitle } from '@/lib/hooks/usePageTitle';
import { formatHash, formatNumber, formatTimestamp, satsToBtc } from '@/lib/utils/format';
import { accountPath, addressPath, blockByHeightPath, transactionPath } from '@/lib/utils/routes';
import { PAGE_LABEL, PAGE_SUBTITLE, PAGE_TITLE, TABLE_FRAME, TABLE_HEADER } from '@/lib/utils/styles';
import { coinUnit, formatAmount, walletEntries, type TxStatus, type WalletAccount, type WalletEntry } from '@/lib/wallet';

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
  const { address, payee, valid, own, claim, claiming, claims, balance, edit, submit } = useFaucetClaim(faucet);
  const descriptor = `addr(${faucet.address})`;
  const accounts = useMemo(() => [descriptor], [descriptor]);
  const { status, opened } = useAccountFeed(accounts);
  const account = opened[descriptor] as WalletAccount | undefined;
  const ledger = useMemo(
    () => (account ? walletEntries(account.txs, account.height, account.conflicts) : undefined),
    [account]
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
  const amount = faucet.amount === undefined ? undefined : coins(faucet.amount);
  const funded = balance.data ? fundedClaims(balance.data.spendable, faucet.amount) : undefined;
  const cooldown = faucet.cooldownMinutes;
  const empty = funded === 0;
  const left = dailyRemaining(faucet.dailyLimit, balance.data?.dailyPaid);
  const exhausted = left !== undefined && faucet.amount !== undefined && left < faucet.amount;
  const coming = (balance.data?.immature ?? 0) + (balance.data?.unconfirmed ?? 0);
  const base = client.metadata.endpoint ?? globalThis.location.origin;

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

      <section className="grid items-start gap-6 lg:grid-cols-[minmax(0,1.6fr)_minmax(18rem,1fr)]">
        <div className={`${CARD} space-y-5`}>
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
              placeholder="Your address"
              aria-label="Address to pay"
              aria-invalid={payee !== '' && !valid}
              autoComplete="off"
              autoFocus
              spellCheck={false}
              className="border-accent/40 bg-surface text-textPrimary placeholder:text-textMuted focus:border-accent focus:ring-accent min-w-0 flex-1 rounded-md border px-4 py-3 font-mono text-sm"
            />
            <button
              type="submit"
              disabled={claiming || !valid || empty || exhausted}
              className="border-accent text-accent hover:bg-accentSecondary/20 shrink-0 rounded-md border px-6 py-3 text-sm font-medium disabled:opacity-50"
            >
              {amount ? `Send ${amount}` : 'Send'}
            </button>
          </form>
          <div className="min-h-6 text-sm" aria-live="polite">
            {claim.state === 'idle' && empty && (
              <p className="text-amber-300">
                The faucet is empty.{' '}
                {coming > 0
                  ? `${coins(coming)} become spendable as blocks confirm.`
                  : 'Refill it at the address below.'}
              </p>
            )}
            {claim.state === 'idle' && !empty && exhausted && (
              <p className="text-amber-300">The faucet has paid its limit for today.</p>
            )}
            {claim.state === 'idle' && !empty && !exhausted && payee !== '' && !valid && (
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
          <dl className="border-accent/20 text-textMuted grid gap-x-8 gap-y-2 border-t pt-4 text-sm sm:grid-cols-2">
            <Rule label="Per claim" value={amount ?? '—'} />
            <Rule
              label="Between claims"
              value={cooldown ? `${formatNumber(cooldown, { maximumFractionDigits: 0 })} min per address and client` : 'No wait'}
            />
            <Rule label="Next claim" value={<NextClaim claims={claims} cooldownMinutes={cooldown} />} />
            <Rule
              label="Daily limit"
              value={faucet.dailyLimit === undefined ? '—' : faucet.dailyLimit === 0 ? 'None' : coins(faucet.dailyLimit)}
            />
          </dl>
          {claims.length > 0 && <OwnClaims claims={claims} />}
        </div>

        <div className={`${CARD} flex flex-col gap-5`}>
          <div className="space-y-1">
            <p className={CARD_LABEL}>Available</p>
            <p className="text-textPrimary text-2xl font-semibold tabular-nums">
              {balance.data ? coins(balance.data.spendable) : balance.isError ? 'Unavailable' : <Spinner label="Loading…" />}
            </p>
            <p className="text-textMuted text-sm">
              {funded === undefined
                ? ' '
                : funded === 0
                  ? 'Not enough for a claim.'
                  : `Enough for ${formatNumber(funded, { maximumFractionDigits: 0 })} claim${funded === 1 ? '' : 's'}.`}
            </p>
          </div>
          <dl className="space-y-2 text-sm">
            {left !== undefined && <Rule label="Left today" value={coins(left)} />}
            <Rule label="Maturing block rewards" value={balance.data ? coins(balance.data.immature) : '—'} />
            <Rule label="Unconfirmed deposits" value={balance.data ? coins(balance.data.unconfirmed) : '—'} />
            <Rule
              label="Top block"
              value={
                account ? (
                  <Link to={blockByHeightPath(account.height)} className={LINK}>
                    {formatNumber(account.height, { maximumFractionDigits: 0 })}
                  </Link>
                ) : (
                  '—'
                )
              }
            />
          </dl>
        </div>
      </section>

      <section className="grid grid-cols-2 gap-4 xl:grid-cols-4">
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
        <Tile
          label="Received"
          value={totals ? coins(totals.received) : '—'}
          detail="Deposits and block rewards"
        />
      </section>

      <section className="grid gap-6 lg:grid-cols-2">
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

        <div className={`${CARD} space-y-4`}>
          <div className="space-y-1">
            <p className={CARD_LABEL}>Interface</p>
            <h2 className="text-accent text-lg font-semibold">Claim without this page</h2>
          </div>
          <Command label="Claim to an address" command={`curl -X POST ${base}${faucetTarget('<address>').replace('%3Caddress%3E', '<address>')}`} />
          <Command label="Read the balance" command={`curl ${base}${FAUCET_BALANCE_TARGET}`} />
          <p className="text-textMuted text-sm">
            A claim answers with the hash of the paying transaction, or with the reason it was refused.
          </p>
        </div>
      </section>

      <Activity entries={entries} listed={listed} onListed={setListed} total={ledger?.length} status={status} unit={unit} descriptor={descriptor} />
    </>
  );
}

function Tile({ label, value, detail }: { label: string; value: ReactNode; detail: ReactNode }) {
  return (
    <div className="border-accent/30 bg-surface/80 space-y-2 rounded-2xl border p-5">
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

// When this browser may claim again, by the claims it was paid.
function NextClaim({ claims, cooldownMinutes }: { claims: readonly PaidClaim[]; cooldownMinutes?: number }) {
  const now = useNow(1_000);
  const end = cooldownEnd(claims, cooldownMinutes);
  return end !== undefined && end > now ? `in ${formatCountdown(end - now)}` : 'Now';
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

function Command({ label, command }: { label: string; command: string }) {
  return (
    <div className="space-y-1">
      <p className="text-textMuted text-sm">{label}</p>
      <div className="border-accentSecondary/20 bg-accent/5 flex items-center gap-3 rounded-md border px-3 py-2">
        <code className="text-textPrimary min-w-0 flex-1 font-mono text-xs break-all">{command}</code>
        <CopyButton value={command} label="Copy command" />
      </div>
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
