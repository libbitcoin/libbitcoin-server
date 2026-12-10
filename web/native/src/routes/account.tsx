import { useMemo } from 'react';
import { useParams } from 'react-router-dom';
import { useAccountFeed } from '@/app/account-feed';
import { usePageTitle } from '@/lib/hooks/usePageTitle';
import { inSatoshiUnits, linkedDescriptor, setUnits } from '@/lib/wallet';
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

// An account of a descriptor, scanned by the node and kept current while open.
export function AccountPage() {
  usePageTitle('Account');
  const unit = useCoinUnit();
  const { '*': path = '' } = useParams();
  const descriptor = linkedDescriptor(path);
  const accounts = useMemo(() => [descriptor], [descriptor]);
  const { live, phase, opened, refused, pending, load, error } = useAccountFeed(accounts);
  const loaded = useMemo(() => loadedAccounts(accounts, opened), [accounts, opened]);
  const [satoshis, setSatoshis] = useSatoshis();
  const [pageSatoshis, setPageSatoshis] = useWalletSatoshis();
  const inSatoshis = inSatoshiUnits(satoshis, descriptor);
  const toggleUnit = () => {
    setSatoshis(setUnits(satoshis, [descriptor], !inSatoshiUnits(satoshis, descriptor)));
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
      <FeedError error={error} />
      <AccountCard descriptor={descriptor} account={opened[descriptor]} refused={refused.includes(descriptor)} load={load(descriptor)} unit={unit} inSatoshis={inSatoshis} onUnit={toggleUnit} />
    </div>
  );
}
