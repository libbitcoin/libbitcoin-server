import { type ReactNode, useEffect, useMemo, useState } from 'react';
import { Link, useLocation, useNavigate, useParams } from 'react-router-dom';
import { useQueryClient } from '@tanstack/react-query';
import {
  useAddressOutputs,
  useAddressSummary,
  useAddressTransactions,
  useAddressUtxos,
  useNetwork,
} from '@/lib/hooks/useBlockchainData';
import { usePageTitle } from '@/lib/hooks/usePageTitle';
import { usePaginatedList } from '@/lib/hooks/usePaginatedList';
import { useWindowScrollToBottom } from '@/lib/hooks/useWindowScrollToBottom';
import { formatHash } from '@/lib/utils/format';
import { useBlockchainClient, useTurbo, type AddressActivityItem } from '@/lib/api/client';
import { AddressQueriesDisabledError } from '@/lib/api/errors';
import { openAddressFeed, type AddressPhase } from '@/lib/address-feed';
import { AddressQRCode } from '@/components/qr-code';
import { CopyButton } from '@/components/copy-button';
import { HashText } from '@/components/hash-text';
import { LiveStatus } from '@/components/live-status';
import { SaveBookmarkButton } from '@/components/save-bookmark';
import { Spinner } from '@/components/spinner';
import { scriptHashFromAddress } from '@/lib/api/providers/libbitcoin-mapper';
import { accountPath, addressPath, dashboardPath, transactionOutputPath, transactionPath } from '@/lib/utils/routes';
import { PAGE_ACTIONS, PAGE_ASIDE, PAGE_HEADER, PAGE_IDENTIFIER, PAGE_LABEL, PAGE_TITLE, TABLE_FRAME, TABLE_HEADER } from '@/lib/utils/styles';
import { inferAddressType } from '@/lib/utils/address';
import { formatAmount } from '@/lib/wallet';
import { useCoinUnit } from '@/routes/wallet';
import {
  lookupLibbitcoinAddressAlias,
  rememberLibbitcoinAddressAlias,
} from '@/lib/utils/libbitcoin-address-alias';

const UTXO_PAGE_SIZE = 25;
const BUTTON =
  'border-accent text-accent hover:border-accentSecondary hover:text-accentSecondary rounded-md border px-4 py-2 text-sm font-medium disabled:cursor-not-allowed disabled:opacity-60';

const activityKey = (item: AddressActivityItem) => item.id;

function ledgerStatusLabel(item: AddressActivityItem): string {
  if (item.direction === 'sent') return 'Sent';
  if (item.spent === true) return 'Spent';
  if (item.spent === false) return 'Unspent';
  return '—';
}

// Spend checks of every output, so loaded only on request and not kept current.
const ON_REQUEST = new Set(['summary', 'utxos']);

// The address resources of a script hash, refetched on each change while open.
function useAddressFeed(hash: string | null, address: string, turbo: boolean) {
  const client = useBlockchainClient();
  const queryClient = useQueryClient();
  const [phase, setPhase] = useState<AddressPhase>('connecting');

  useEffect(() => {
    if (!hash || !address) return;
    const changed = () => {
      client.forgetAddress?.(hash);
      void queryClient.invalidateQueries({
        predicate: (query) =>
          query.queryKey[1] === 'address' &&
          query.queryKey[2] === address &&
          !ON_REQUEST.has(String(query.queryKey[3])),
      });
    };
    return openAddressFeed(client, hash, turbo, changed, setPhase);
  }, [client, queryClient, hash, address, turbo]);

  return phase;
}

// An address by the node's address resources, kept current while open.
export function AddressPage() {
  const { address: addressParam } = useParams();
  const navigate = useNavigate();
  const location = useLocation();
  const client = useBlockchainClient();
  const { turbo } = useTurbo();
  const unit = useCoinUnit();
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
  const scriptInfo = useMemo(
    () => (networkParams ? scriptHashFromAddress(addressValue, networkParams) : null),
    [networkParams, addressValue]
  );
  const canonicalHash = scriptInfo?.hash ?? null;
  const encoded = inferAddressType(addressValue) ? addressValue : undefined;
  const descriptor = `addr(${encoded ?? canonicalHash ?? paramValue.toLowerCase()})`;
  const phase = useAddressFeed(canonicalHash, addressValue, turbo);

  const [holdingsKey, setHoldingsKey] = useState('');
  const holdings = holdingsKey === addressValue;
  const outputs = useAddressOutputs(addressValue, turbo);
  const summary = useAddressSummary(addressValue, turbo, holdings);
  const utxos = useAddressUtxos(addressValue, turbo, holdings);
  const transactions = useAddressTransactions(addressValue, turbo);
  const disabled = [outputs.error, transactions.error].some(
    (error) => error instanceof AddressQueriesDisabledError
  );
  const [utxoLimit, setUtxoLimit] = useState({ key: '', limit: UTXO_PAGE_SIZE });
  const {
    items: activity,
    isFetchingMore,
    hasMore,
    loadMore,
    loadMoreError,
  } = usePaginatedList<AddressActivityItem>({
    initialItems: transactions.data,
    resetDeps: [client, addressValue, turbo, transactions.data],
    getItemKey: activityKey,
    fetchNextPage: (items) => {
      const cursor = items.at(-1)?.cursor;
      if (!addressValue || cursor === undefined) return Promise.resolve([]);
      return client.getAddressTransactions(addressValue, turbo, cursor);
    },
    canFetchMore: (items) => Boolean(addressValue && items.at(-1)?.cursor),
  });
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

  useWindowScrollToBottom({
    enabled: hasMore && !isFetchingMore && loadMoreError === null,
    onBottomReached: () => {
      void loadMore();
    },
  });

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

  const amount = (value?: number) => (value === undefined ? '—' : `${formatAmount(value, false)} ${unit}`);
  const utxoKey = `${client.metadata.endpoint ?? ''}|${addressValue}`;
  const visibleLimit = utxoLimit.key === utxoKey ? utxoLimit.limit : UTXO_PAGE_SIZE;
  const visibleUtxos = (utxos.data ?? []).slice(0, visibleLimit);
  const utxoTotal = (utxos.data ?? []).reduce((total, utxo) => total + utxo.valueSats, 0);
  const received = outputs.data?.reduce((total, output) => total + output.valueSats, 0);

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
          {!disabled && <LiveStatus state={phase === 'connected' ? 'live' : phase} />}
          <div className={PAGE_ACTIONS}>
            <Link to={accountPath(descriptor)} className={BUTTON}>
              Account
            </Link>
            {outputs.data && (
              <SaveBookmarkButton
                target={{ kind: 'address', address: canonicalHash ?? addressValue, displayAddress: encoded }}
              />
            )}
          </div>
        </div>
      </header>

      {disabled ? (
        <div className="border-accent/30 bg-surface/80 text-textPrimary rounded-xl border px-4 py-3 text-sm">
          <p className="text-accent font-semibold">Address queries are disabled</p>
          <p className="text-textMuted mt-1">This server is configured without an address index.</p>
        </div>
      ) : outputs.isError ? (
        <div role="alert" className="border-accentSecondary/40 bg-accentSecondary/10 text-textPrimary rounded-xl border px-4 py-3 text-sm">
          <p className="text-accent font-semibold">Could not load address</p>
          <p className="text-textMuted mt-1 break-words">
            {outputs.error instanceof Error ? outputs.error.message : 'Unknown error'}
          </p>
        </div>
      ) : null}

      <section className="grid gap-6 lg:grid-cols-[minmax(0,1fr)_auto]">
        {!disabled && (
          <div className="border-accent/30 bg-surface/80 grid gap-4 rounded-xl border p-6 text-sm sm:grid-cols-3">
            <InfoItem label="Received outputs" value={outputs.isLoading ? <Spinner label="Loading…" /> : (outputs.data?.length.toLocaleString() ?? '—')} />
            <InfoItem label="Total received" value={outputs.isLoading ? <Spinner label="Loading…" /> : amount(received)} />
            <InfoItem label="Address type" value={scriptInfo?.type ?? '—'} />
            <InfoItem
              label="Confirmed balance"
              value={
                !holdings ? (
                  <button
                    type="button"
                    onClick={() => {
                      setHoldingsKey(addressValue);
                    }}
                    className="text-accent hover:text-accentSecondary underline"
                  >
                    Load
                  </button>
                ) : summary.isFetching ? (
                  <Spinner label="Checking spends…" />
                ) : summary.isError ? (
                  'Unavailable'
                ) : (
                  amount(summary.data?.balance)
                )
              }
            />
            <InfoItem label="Confirmed unspent" value={holdings && !summary.isFetching ? (summary.data?.utxoCount?.toLocaleString() ?? '—') : '—'} />
          </div>
        )}
        <div className="place-self-start">
          <AddressQRCode value={addressValue} />
        </div>
      </section>

      {!disabled && holdings && (
        <section aria-labelledby="address-utxos-heading">
          <header className="mb-4 flex flex-wrap items-end justify-between gap-3">
            <h2 id="address-utxos-heading" className="text-accent text-lg font-semibold">
              Confirmed Unspent Outputs
            </h2>
            <p className="text-textMuted text-sm tabular-nums" aria-live="polite">
              {utxos.isLoading
                ? 'Loading outputs…'
                : utxos.isError
                  ? 'Outputs unavailable'
                  : `${(utxos.data?.length ?? 0).toLocaleString()} output${utxos.data?.length === 1 ? '' : 's'} · ${amount(utxoTotal)}`}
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
                </tr>
              </thead>
              <tbody>
                {utxos.isLoading && (
                  <tr>
                    <td colSpan={2} className="text-textMuted px-4 py-6 text-center">
                      <Spinner label="Loading unspent outputs…" />
                    </td>
                  </tr>
                )}
                {utxos.isError && (
                  <tr>
                    <td colSpan={2} className="px-4 py-6 text-center">
                      <div role="alert">
                        <p className="text-accentSecondary">Could not load unspent outputs.</p>
                        <p className="text-textMuted mt-1 text-xs break-words">
                          {utxos.error instanceof Error ? utxos.error.message : 'Unknown error'}
                        </p>
                        <button
                          type="button"
                          onClick={() => {
                            void utxos.refetch();
                          }}
                          disabled={utxos.isFetching}
                          className={`mt-3 ${BUTTON}`}
                        >
                          {utxos.isFetching ? 'Retrying…' : 'Retry'}
                        </button>
                      </div>
                    </td>
                  </tr>
                )}
                {!utxos.isLoading && !utxos.isError && visibleUtxos.length === 0 && (
                  <tr>
                    <td colSpan={2} className="text-textMuted px-4 py-6 text-center">
                      No confirmed unspent outputs.
                    </td>
                  </tr>
                )}
                {!utxos.isError &&
                  visibleUtxos.map((utxo) => (
                    <tr key={`${utxo.txid}:${String(utxo.outputIndex)}`} className="hover:bg-accentSecondary/10">
                      <td className="px-4 py-3">
                        <Link
                          to={transactionOutputPath(utxo.txid, utxo.outputIndex)}
                          className="text-accent hover:text-accentSecondary font-mono"
                          title={`${utxo.txid}:${String(utxo.outputIndex)}`}
                        >
                          <HashText value={utxo.txid} truncate={12} />:{utxo.outputIndex}
                        </Link>
                      </td>
                      <td className="text-textPrimary px-4 py-3 text-right whitespace-nowrap tabular-nums">
                        {formatAmount(utxo.valueSats, false)}
                      </td>
                    </tr>
                  ))}
              </tbody>
            </table>
          </div>
          {(utxos.data?.length ?? 0) > visibleUtxos.length && (
            <div className="mt-4 flex justify-center">
              <button
                type="button"
                onClick={() => {
                  setUtxoLimit({ key: utxoKey, limit: visibleLimit + UTXO_PAGE_SIZE });
                }}
                className={BUTTON}
              >
                Load more outputs
              </button>
            </div>
          )}
        </section>
      )}

      {!disabled && (
        <section aria-labelledby="address-ledger-heading">
          <header className="mb-4 flex items-center justify-between gap-4">
            <h2 id="address-ledger-heading" className="text-accent text-lg font-semibold">
              Received Outputs
            </h2>
            <p className="text-textMuted text-sm tabular-nums">{activity.length.toLocaleString()} entries</p>
          </header>
          <div className={TABLE_FRAME}>
            <table className="divide-accentSecondary/30 min-w-full divide-y text-sm">
              <thead className={TABLE_HEADER}>
                <tr>
                  <th scope="col" className="px-4 py-3 text-left">
                    Transaction
                  </th>
                  <th scope="col" className="px-4 py-3 text-right">
                    Value change
                  </th>
                  <th scope="col" className="px-4 py-3 text-left">
                    Status
                  </th>
                </tr>
              </thead>
              <tbody>
                {transactions.isLoading && activity.length === 0 && (
                  <tr>
                    <td colSpan={3} className="text-textMuted px-4 py-6 text-center">
                      <Spinner label="Loading transactions…" />
                    </td>
                  </tr>
                )}
                {transactions.isError && activity.length === 0 && (
                  <tr>
                    <td colSpan={3} className="text-accentSecondary px-4 py-6 text-center">
                      Could not load transactions.
                    </td>
                  </tr>
                )}
                {!transactions.isLoading && !transactions.isError && activity.length === 0 && (
                  <tr>
                    <td colSpan={3} className="text-textMuted px-4 py-6 text-center">
                      No outputs received.
                    </td>
                  </tr>
                )}
                {activity.map((item) => (
                  <tr key={item.id} className="hover:bg-accentSecondary/10">
                    <td className="px-4 py-3">
                      <Link
                        to={item.outputIndex === undefined ? transactionPath(item.txid) : transactionOutputPath(item.txid, item.outputIndex)}
                        className="text-accent hover:text-accentSecondary font-mono"
                      >
                        <HashText value={item.txid} truncate={12} />
                        {item.outputIndex === undefined ? '' : `:${String(item.outputIndex)}`}
                      </Link>
                    </td>
                    <td
                      className={`px-4 py-3 text-right whitespace-nowrap tabular-nums ${
                        item.valueChange >= 0 ? 'text-textPrimary' : 'text-accentSecondary'
                      }`}
                    >
                      {item.valueChange >= 0 ? '+' : ''}
                      {formatAmount(item.valueChange, false)}
                    </td>
                    <td className="text-textMuted px-4 py-3">{ledgerStatusLabel(item)}</td>
                  </tr>
                ))}
              </tbody>
            </table>
          </div>
          {hasMore && (
            <div className="mt-4 flex flex-col items-center gap-3">
              {loadMoreError && (
                <p role="alert" className="text-accentSecondary text-center text-sm break-words">
                  Could not load more transactions. {loadMoreError}
                </p>
              )}
              <button
                type="button"
                onClick={() => {
                  void loadMore();
                }}
                disabled={isFetchingMore}
                className={BUTTON}
              >
                {isFetchingMore ? 'Loading more…' : loadMoreError ? 'Retry loading transactions' : 'Load more transactions'}
              </button>
            </div>
          )}
        </section>
      )}
    </div>
  );
}

function InfoItem({ label, value }: { label: string; value: ReactNode }) {
  return (
    <div className="space-y-1">
      <p className="text-accentSecondary text-xs tracking-wide uppercase">{label}</p>
      <div className="text-textPrimary text-sm tabular-nums">{value}</div>
    </div>
  );
}
