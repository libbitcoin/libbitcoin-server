import { useMemo } from 'react';
import { Link, useParams } from 'react-router-dom';
import { usePageTitle } from '@/lib/hooks/usePageTitle';
import { walletPath } from '@/lib/utils/routes';
import { linkedDescriptor } from '@/lib/wallet';
import { AccountCard, FeedError, FeedStatus, useAccountFeed, useCoinUnit } from '@/routes/wallet';

// An account of a descriptor, scanned by the node and kept current while open.
export function AccountPage() {
  usePageTitle('Account');
  const unit = useCoinUnit();
  const { '*': path = '' } = useParams();
  const descriptor = linkedDescriptor(path);
  const accounts = useMemo(() => [descriptor], [descriptor]);
  const { live, phase, opened, error } = useAccountFeed(accounts);

  return (
    <div className="space-y-8">
      <header className="flex flex-wrap items-end justify-between gap-4">
        <div>
          <h1 tabIndex={-1} className="text-accent text-2xl font-semibold">
            Account
          </h1>
          <p className="text-textMuted text-sm">
            A watch-only account, by its public descriptor. ·{' '}
            <Link to={walletPath()} className="text-accent hover:text-accentSecondary">
              Wallet
            </Link>
          </p>
        </div>
        <FeedStatus live={live} phase={phase} />
      </header>
      <FeedError error={error} />
      <AccountCard descriptor={descriptor} account={opened[descriptor]} unit={unit} />
    </div>
  );
}
