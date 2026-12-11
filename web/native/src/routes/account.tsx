import { useMemo, useState } from 'react';
import { Link, useNavigate, useParams } from 'react-router-dom';
import { useAccountFeed } from '@/app/account-feed';
import { HashText } from '@/components/hash-text';
import { usePageTitle } from '@/lib/hooks/usePageTitle';
import { blockByHeightPath, transactionOutputPath, walletPath } from '@/lib/utils/routes';
import { TABLE_FRAME, TABLE_HEADER } from '@/lib/utils/styles';
import {
  formatAmount,
  inSatoshiUnits,
  linkedDescriptor,
  loadAccounts,
  sameAccount,
  satoshiUnit,
  saveAccounts,
  setUnits,
  walletUnspent,
  type WalletAccount,
} from '@/lib/wallet';
import {
  AccountCard,
  FeedError,
  FeedStatus,
  WalletHeader,
  loadedAccounts,
  useCoinUnit,
  useSatoshis,
  useWalletSatoshis,
} from '@/routes/wallet';

const UNSPENT_PAGE = 50;

// An account of a descriptor, scanned by the node and kept current while open.
export function AccountPage() {
  usePageTitle('Account');
  const unit = useCoinUnit();
  const { '*': path = '' } = useParams();
  const descriptor = linkedDescriptor(path);
  const accounts = useMemo(() => [descriptor], [descriptor]);
  const { live, phase, opened, refused, pending, load, error, setError } = useAccountFeed(accounts);
  const account = opened[descriptor] as WalletAccount | undefined;
  const loaded = useMemo(() => loadedAccounts(accounts, opened), [accounts, opened]);
  const [satoshis, setSatoshis] = useSatoshis();
  const [pageSatoshis, setPageSatoshis] = useWalletSatoshis();
  const inSatoshis = inSatoshiUnits(satoshis, descriptor);
  const toggleUnit = () => {
    setSatoshis(setUnits(satoshis, [descriptor], !inSatoshiUnits(satoshis, descriptor)));
  };
  const navigate = useNavigate();
  const inWallet = useMemo(() => loadAccounts().some((item) => sameAccount(item, descriptor)), [descriptor]);
  const addToWallet = () => {
    saveAccounts([descriptor, ...loadAccounts()]);
    navigate(walletPath());
  };

  return (
    <div className="space-y-8">
      <WalletHeader
        label="Account"
        accounts={loaded}
        pending={pending}
        unit={unit}
        inSatoshis={pageSatoshis}
        onUnit={() => {
          setPageSatoshis(!pageSatoshis);
          setSatoshis(setUnits(satoshis, accounts, !pageSatoshis));
        }}
        status={<FeedStatus live={live} phase={phase} />}
      />
      <FeedError
        error={error}
        onClose={() => {
          setError(undefined);
        }}
      />
      <AccountCard descriptor={descriptor} account={opened[descriptor]} refused={refused.includes(descriptor)} load={load(descriptor)} unit={unit} inSatoshis={inSatoshis} onUnit={toggleUnit} onAdd={addToWallet} added={inWallet} />
      {account && <UnspentList account={account} unit={inSatoshis ? satoshiUnit(unit) : unit} inSatoshis={inSatoshis} />}
    </div>
  );
}

// The outputs of an account that no confirmed tx spends.
function UnspentList({ account, unit, inSatoshis }: { account: WalletAccount; unit: string; inSatoshis: boolean }) {
  const unspent = useMemo(() => walletUnspent(account), [account]);
  const total = unspent.total;
  const [shown, setShown] = useState(UNSPENT_PAGE);
  const outputs = useMemo(() => Array.from({ length: Math.min(shown, unspent.length) }, (_, index) => unspent.at(index)), [unspent, shown]);
  const remaining = unspent.length - outputs.length;
  return (
    <section aria-labelledby="account-utxos-heading">
      <header className="mb-4 flex flex-wrap items-end justify-between gap-3">
        <h2 id="account-utxos-heading" className="text-accent text-lg font-semibold">
          Unspent Outputs
        </h2>
        <p className="text-textMuted text-sm tabular-nums">
          {unspent.length.toLocaleString()} output{unspent.length === 1 ? '' : 's'} · {formatAmount(total, inSatoshis)} {unit}
        </p>
      </header>
      <div className={TABLE_FRAME}>
        <table className="divide-accentSecondary/30 min-w-full divide-y text-sm">
          <thead className={TABLE_HEADER}>
            <tr>
              <th scope="col" className="px-4 py-3 text-left">
                Outpoint
              </th>
              <th scope="col" className="px-4 py-3 text-right">
                Value
              </th>
              <th scope="col" className="px-4 py-3 text-left">
                Status
              </th>
              <th scope="col" className="px-4 py-3 text-left">
                Block
              </th>
            </tr>
          </thead>
          <tbody>
            {unspent.length === 0 && (
              <tr>
                <td colSpan={4} className="text-textMuted px-4 py-6 text-center">
                  No unspent outputs.
                </td>
              </tr>
            )}
            {outputs.map((output) => (
              <tr key={`${output.hash}:${String(output.index)}`} className="hover:bg-accentSecondary/10">
                <td className="px-4 py-3">
                  <Link
                    to={transactionOutputPath(output.hash, output.index)}
                    className="text-accent hover:text-accentSecondary font-mono"
                    title={`${output.hash}:${String(output.index)}`}
                  >
                    <HashText value={output.hash} truncate={12} />:{output.index}
                  </Link>
                </td>
                <td className="text-textPrimary px-4 py-3 text-right whitespace-nowrap tabular-nums">
                  {formatAmount(output.value, inSatoshis)}
                </td>
                <td className={`px-4 py-3 ${output.height === null || output.spending ? 'text-accentSecondary' : 'text-textPrimary'}`}>
                  {output.height === null ? 'Unconfirmed' : 'Confirmed'}
                  {output.spending && ' · spending'}
                </td>
                <td className="text-textMuted px-4 py-3 whitespace-nowrap">
                  {output.height === null ? (
                    '—'
                  ) : (
                    <Link to={blockByHeightPath(output.height)} className="text-accent hover:text-accentSecondary">
                      {output.height.toLocaleString()}
                    </Link>
                  )}
                </td>
              </tr>
            ))}
          </tbody>
        </table>
      </div>
      {remaining > 0 && (
        <button
          type="button"
          onClick={() => {
            setShown(shown + UNSPENT_PAGE);
          }}
          className="text-accent hover:text-accentSecondary mt-3 text-sm"
        >
          Show {Math.min(remaining, UNSPENT_PAGE).toLocaleString()} more of {remaining.toLocaleString()}
        </button>
      )}
    </section>
  );
}
