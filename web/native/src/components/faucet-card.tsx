import type { FormEvent } from 'react';
import { Link } from 'react-router-dom';
import type { Faucet } from '@/lib/api/client';
import { CopyButton } from '@/components/copy-button';
import { Spinner } from '@/components/spinner';
import { useFaucetClaim } from '@/lib/hooks/useFaucetClaim';
import { formatNumber, satsToBtc } from '@/lib/utils/format';
import { addressPath, faucetPath, transactionPath } from '@/lib/utils/routes';

/** The faucet of the node: claim its payment to an address. */
export function FaucetCard({ faucet, unit }: { faucet: Faucet; unit: string }) {
  const { address, valid, claim, claiming, balance, edit, submit } = useFaucetClaim(faucet);
  const coins = (sats: number) => `${formatNumber(satsToBtc(sats), { maximumFractionDigits: 8 })} ${unit}`.trim();
  const amount = faucet.amount === undefined ? undefined : coins(faucet.amount);

  const onSubmit = (event: FormEvent) => {
    event.preventDefault();
    submit();
  };

  return (
    <div className="border-accent/30 bg-surface/80 min-w-0 space-y-3 rounded-2xl border p-5 sm:col-span-2">
      <div className="flex items-baseline justify-between gap-3">
        <Link to={faucetPath()} className="text-accentSecondary hover:text-accent text-xs tracking-wide uppercase">
          Faucet
        </Link>
        {amount && <p className="text-textMuted text-sm">{amount} per claim</p>}
      </div>
      <form onSubmit={onSubmit} className="flex gap-3">
        <input
          value={address}
          onChange={(event) => {
            edit(event.target.value);
          }}
          placeholder="Your address"
          aria-label="Address to pay"
          autoComplete="off"
          spellCheck={false}
          className="border-accent/40 bg-surface text-textPrimary placeholder:text-textMuted focus:border-accent focus:ring-accent min-w-0 flex-1 rounded-md border px-3 py-2 font-mono text-sm"
        />
        <button
          type="submit"
          disabled={claiming || !valid}
          className="border-accent/40 text-accent hover:bg-accentSecondary/20 shrink-0 rounded-md border px-4 py-2 text-sm disabled:opacity-50"
        >
          {amount ? `Send ${amount}` : 'Send'}
        </button>
      </form>
      {balance.data && (
        <p className="text-textMuted text-sm">
          <span className="text-textPrimary">{coins(balance.data.spendable)}</span> available
          {balance.data.immature > 0 && <>, {coins(balance.data.immature)} maturing</>}
          {balance.data.unconfirmed > 0 && <>, {coins(balance.data.unconfirmed)} unconfirmed</>}
        </p>
      )}
      <div className="min-h-5 text-sm">
        {claim.state === 'claiming' && (
          <Spinner label="Paying" />
        )}
        {claim.state === 'paid' && (
          <span role="status" className="text-textMuted flex min-w-0 items-center gap-1.5">
            <span className="shrink-0">Paid by</span>
            <Link
              to={transactionPath(claim.txid)}
              title={claim.txid}
              className="text-accent hover:text-accentSecondary truncate font-mono"
            >
              {claim.txid}
            </Link>
          </span>
        )}
        {claim.state === 'refused' && (
          <span role="status" className="text-amber-300">
            {claim.message}
          </span>
        )}
        {claim.state === 'idle' && (
          <span className="text-textMuted flex min-w-0 items-center gap-1.5">
            <span className="shrink-0">Refill at</span>
            <Link
              to={addressPath(faucet.address)}
              title={faucet.address}
              className="text-accent hover:text-accentSecondary truncate font-mono"
            >
              {faucet.address}
            </Link>
            <CopyButton value={faucet.address} label="Copy faucet address" />
          </span>
        )}
      </div>
    </div>
  );
}
