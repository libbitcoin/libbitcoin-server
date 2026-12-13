import { ErrorPanel } from '@/components/error-notice';
import { Spinner } from '@/components/spinner';
import { useEffect } from 'react';
import { useNavigate } from 'react-router-dom';
import { useLatestBlocks } from '@/lib/hooks/useBlockchainData';
import { usePageTitle } from '@/lib/hooks/usePageTitle';
import { blockByHashPath } from '@/lib/utils/routes';

export function TopBlockPage() {
  usePageTitle('Latest Block');
  const navigate = useNavigate();
  const { data: latest, isError, error } = useLatestBlocks(1);
  const block = latest?.[0];

  useEffect(() => {
    if (!block?.hash) return;
    void navigate(blockByHashPath(block.hash), { replace: true });
  }, [block?.hash, navigate]);

  if (isError) {
    return (
      <ErrorPanel title="Could not load top block" error={error} />
    );
  }

  return (
    <div className="py-10">
      <Spinner label="Loading the top block…" />
    </div>
  );
}
