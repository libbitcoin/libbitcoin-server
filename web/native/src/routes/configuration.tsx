import { ErrorPanel } from '@/components/error-notice';
import { Spinner } from '@/components/spinner';
import { useServerConfiguration } from '@/lib/hooks/useBlockchainData';
import { usePageTitle } from '@/lib/hooks/usePageTitle';
import { PAGE_LABEL, PAGE_SUBTITLE, PAGE_TITLE } from '@/lib/utils/styles';

export function ConfigurationPage() {
  usePageTitle('Configuration');
  const { data: configuration, isLoading, isError, error } = useServerConfiguration();

  return (
    <div className="space-y-8">
      <header>
        <p className={PAGE_LABEL}>Server</p>
        <h1 tabIndex={-1} className={PAGE_TITLE}>
          Configuration
        </h1>
        <p className={PAGE_SUBTITLE}>The configuration served by this node.</p>
      </header>

      {isError && (
        <ErrorPanel title="Could not load configuration" error={error} />
      )}
      {isLoading && (
        <div className="py-10">
          <Spinner label="Loading configuration…" />
        </div>
      )}

      {configuration && (
        <pre className="border-accent/30 bg-surface/80 text-textPrimary overflow-x-auto rounded-2xl border p-5 text-sm">
          {JSON.stringify(configuration.source, null, 2)}
        </pre>
      )}
    </div>
  );
}
