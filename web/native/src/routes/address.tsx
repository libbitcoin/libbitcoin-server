import { useEffect, useMemo } from 'react';
import { Link, useLocation, useNavigate, useParams } from 'react-router-dom';
import { useNetwork } from '@/lib/hooks/useBlockchainData';
import { usePageTitle } from '@/lib/hooks/usePageTitle';
import { formatHash } from '@/lib/utils/format';
import { CopyButton } from '@/components/copy-button';
import { HashText } from '@/components/hash-text';
import { SaveBookmarkButton } from '@/components/save-bookmark';
import { scriptHashFromAddress } from '@/lib/api/providers/libbitcoin-mapper';
import { addressPath, blockByHeightPath, dashboardPath, transactionOutputPath } from '@/lib/utils/routes';
import { PAGE_ACTIONS, PAGE_ASIDE, PAGE_HEADER, PAGE_IDENTIFIER, PAGE_LABEL, PAGE_TITLE, TABLE_FRAME, TABLE_HEADER } from '@/lib/utils/styles';
import { inferAddressType } from '@/lib/utils/address';
import { formatAmount, inSatoshiUnits, satoshiUnit, setUnits, walletUnspent, type WalletAccount } from '@/lib/wallet';
import { useAccountFeed } from '@/app/account-feed';
import { AccountCard, FeedError, FeedStatus, useCoinUnit, useSatoshis } from '@/routes/wallet';
import {
  lookupLibbitcoinAddressAlias,
  rememberLibbitcoinAddressAlias,
} from '@/lib/utils/libbitcoin-address-alias';

// An address as the account of its addr descriptor, kept current while open.
export function AddressPage() {
  const { address: addressParam } = useParams();
  const navigate = useNavigate();
  const location = useLocation();
  const { network, params: networkParams } = useNetwork();
  const paramValue = (addressParam ?? '').trim();
  const stateDisplayAddress = (() => {
    const state = location.state as { displayAddress?: unknown } | null;
    const value = typeof state?.displayAddress === 'string' ? state.displayAddress.trim() : '';
    return value && inferAddressType(value) ? value : null;
  })();
  const addressValue = useMemo(() => {
    if (!paramValue) return '';
    const lookupHash = /^[0-9a-fA-F]{64}$/u.test(paramValue) ? paramValue.toLowerCase() : null;
    const remembered = lookupHash && network ? lookupLibbitcoinAddressAlias(network, lookupHash) : null;
    return stateDisplayAddress ?? remembered ?? paramValue;
  }, [network, paramValue, stateDisplayAddress]);
  const canonicalHash = useMemo(
    () => (networkParams ? (scriptHashFromAddress(addressValue, networkParams)?.hash ?? null) : null),
    [networkParams, addressValue]
  );
  const encoded = inferAddressType(addressValue) ? addressValue : undefined;
  const descriptor = paramValue ? `addr(${encoded ?? canonicalHash ?? paramValue.toLowerCase()})` : '';
  const accounts = useMemo(() => (descriptor ? [descriptor] : []), [descriptor]);
  const { live, phase, opened, refused, load, error } = useAccountFeed(accounts);
  const account = opened[descriptor] as WalletAccount | undefined;
  const unit = useCoinUnit();
  const [satoshis, setSatoshis] = useSatoshis();
  const inSatoshis = inSatoshiUnits(satoshis, descriptor);
  const toggleUnit = () => {
    setSatoshis(setUnits(satoshis, [descriptor], !inSatoshis));
  };
  usePageTitle(
    addressValue
      ? `Address ${/^[0-9a-f]{64}$/iu.test(addressValue) ? formatHash(addressValue, 8) : addressValue}`
      : 'Address'
  );

  useEffect(() => {
    if (!paramValue || !network || !canonicalHash) return;
    rememberLibbitcoinAddressAlias(network, canonicalHash, addressValue);
    const normalized = /^[0-9a-fA-F]{64}$/u.test(paramValue) ? paramValue.toLowerCase() : null;
    if (normalized !== canonicalHash) {
      void navigate(addressPath(canonicalHash), {
        replace: true,
        state: encoded ? { displayAddress: encoded } : undefined,
      });
    }
  }, [canonicalHash, navigate, network, paramValue, addressValue, encoded]);

  if (!paramValue) {
    return (
      <div className="text-textPrimary py-10">
        <p className="text-textMuted">Address missing.</p>
        <Link to={dashboardPath()} className="text-accent hover:text-accentSecondary">
          Go back
        </Link>
      </div>
    );
  }

  return (
    <div className="space-y-8">
      <header className={PAGE_HEADER}>
        <div className="min-w-0">
          <p className={PAGE_LABEL}>Address</p>
          <h1 tabIndex={-1} className={PAGE_TITLE}>
            {addressValue.length > 8 ? `${addressValue.slice(0, 8)}…` : addressValue}
          </h1>
          <div className={PAGE_IDENTIFIER}>
            <p className="font-mono break-all">{addressValue}</p>
            <CopyButton value={addressValue} label="Copy address" />
          </div>
        </div>
        <div className={PAGE_ASIDE}>
          <FeedStatus live={live} phase={phase} />
          <div className={PAGE_ACTIONS}>
            {account && (
              <SaveBookmarkButton
                target={{ kind: 'address', address: canonicalHash ?? addressValue, displayAddress: encoded }}
              />
            )}
          </div>
        </div>
      </header>
      <FeedError error={error} />
      <AccountCard
        descriptor={descriptor}
        account={account}
        refused={refused.includes(descriptor)}
        load={load(descriptor)}
        address={addressValue}
        unit={unit}
        inSatoshis={inSatoshis}
        onUnit={toggleUnit}
      />
      {account && <UnspentList account={account} unit={inSatoshis ? satoshiUnit(unit) : unit} inSatoshis={inSatoshis} />}
    </div>
  );
}

// The outputs of an address that no confirmed tx spends.
function UnspentList({ account, unit, inSatoshis }: { account: WalletAccount; unit: string; inSatoshis: boolean }) {
  const unspent = useMemo(() => walletUnspent(account), [account]);
  const total = unspent.reduce((sum, output) => sum + output.value, 0);
  return (
    <section aria-labelledby="address-utxos-heading">
      <header className="mb-4 flex flex-wrap items-end justify-between gap-3">
        <h2 id="address-utxos-heading" className="text-accent text-lg font-semibold">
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
            {unspent.map((output) => (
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
    </section>
  );
}
