import { createContext, type ReactNode, useCallback, useContext, useEffect, useRef, useState } from 'react';
import { useBlockchainClient, useTurbo } from '@/lib/api/client';
import { useServerConfiguration } from '@/lib/hooks/useBlockchainData';
import { notifyBrowser } from '@/lib/utils/notify';
import {
  accountName,
  coinUnit,
  feedAccounts,
  loadAccounts,
  mergeAccounts,
  openAccountFeed,
  updateNotice,
  type AccountFeed,
  type WalletAccount,
  type WalletPhase,
  type WalletSession,
} from '@/lib/wallet';

/** How an account is loading: the feed's phase, when its load began, why it
 * failed, and its retry and cancel. */
export interface AccountLoad {
  phase: WalletPhase;
  stale: boolean;
  started?: number;
  failure?: string;
  retry: () => void;
  cancel: () => void;
}

export type BalanceStatus = 'empty' | 'loading' | 'live' | 'stale' | 'incomplete' | 'unavailable';

/** How long the tab keeps data no page is showing. */
export const RETAIN_MS = 600_000;
const RETAIN_COUNT = 3;

interface AccountFeedState {
  phase: WalletPhase;
  opened: Readonly<Record<string, WalletAccount>>;
  refused: readonly string[];
  loading: Readonly<Record<string, number>>;
  failed: Readonly<Record<string, string>>;
  error?: string;
  setError: (error?: string) => void;
  feed?: AccountFeed;
  hold: (accounts: readonly string[], wallet?: WalletSession) => () => void;
}

const AccountFeedContext = createContext<AccountFeedState | null>(null);

// A record without a key.
function without<Value>(record: Readonly<Record<string, Value>>, key: string): Record<string, Value> {
  return Object.fromEntries(Object.entries(record).filter(([name]) => name !== key));
}

// A record with only the keys listed.
function within<Value>(record: Readonly<Record<string, Value>>, keys: readonly string[]): Readonly<Record<string, Value>> {
  const kept = Object.entries(record).filter(([name]) => keys.includes(name));
  return kept.length === Object.keys(record).length ? record : Object.fromEntries(kept);
}

const sameAccounts = (left: readonly string[], right: readonly string[]) =>
  left.length === right.length && left.every((account) => right.includes(account));

/** The accounts of the tab, each kept current while held by a page and for a
 * time after the last page releases it. */
export function AccountFeedProvider({ children }: { children: ReactNode }) {
  const [phase, setPhase] = useState<WalletPhase>('connecting');
  const [opened, setOpened] = useState<Readonly<Record<string, WalletAccount>>>({});
  const [error, setError] = useState<string>();
  const [refused, setRefused] = useState<readonly string[]>([]);
  const [loading, setLoading] = useState<Readonly<Record<string, number>>>({});
  const [failed, setFailed] = useState<Readonly<Record<string, string>>>({});
  const [feed, setFeed] = useState<AccountFeed>();
  const [wanted, setWanted] = useState<readonly string[]>([]);
  const client = useBlockchainClient();
  const { turbo } = useTurbo();
  const { data: configuration } = useServerConfiguration();
  const unit = useRef('');
  const parallel = useRef(true);
  const wallets = useRef(new Set<WalletSession>());
  const held = useRef(new Map<string, number>());
  const released = useRef(new Map<string, number>());
  const loaded = useRef<Readonly<Record<string, WalletAccount>>>({});
  useEffect(() => {
    loaded.current = opened;
  }, [opened]);
  useEffect(() => {
    unit.current = configuration ? coinUnit(configuration.coin, configuration.network) : '';
    parallel.current = turbo && configuration?.turbo !== false;
  }, [turbo, configuration]);

  const refresh = useCallback(() => {
    const next = feedAccounts(held.current, released.current, Date.now(), RETAIN_COUNT, RETAIN_MS);
    for (const descriptor of [...released.current.keys()]) if (!next.includes(descriptor)) released.current.delete(descriptor);
    setWanted((current) => (sameAccounts(current, next) ? current : next));
  }, []);

  const hold = useCallback(
    (accounts: readonly string[], wallet?: WalletSession) => {
      for (const account of accounts) {
        held.current.set(account, (held.current.get(account) ?? 0) + 1);
        released.current.delete(account);
      }
      if (wallet) wallets.current.add(wallet);
      refresh();
      return () => {
        const now = Date.now();
        for (const account of accounts) {
          const count = (held.current.get(account) ?? 1) - 1;
          if (count > 0) held.current.set(account, count);
          else {
            held.current.delete(account);
            if (account in loaded.current) released.current.set(account, now);
          }
        }
        if (wallet) wallets.current.delete(wallet);
        refresh();
      };
    },
    [refresh]
  );

  useEffect(() => {
    const opening = openAccountFeed(
      client,
      (frame) => {
        if (frame.kind === 'account') {
          setOpened((current) => ({ ...current, [frame.account.descriptor]: frame.account }));
          setLoading((current) => without(current, frame.account.descriptor));
        } else if (frame.kind === 'loading') {
          setLoading((current) => ({ ...current, [frame.descriptor]: Date.now() }));
          setFailed((current) => without(current, frame.descriptor));
        } else if (frame.kind === 'failed') {
          setLoading((current) => without(current, frame.descriptor));
          setFailed((current) => ({ ...current, [frame.descriptor]: frame.text }));
        } else if (frame.kind === 'update') {
          setOpened((current) => mergeAccounts(current, frame.account, frame.removed));
          const notice = updateNotice(frame.account, frame.removed, unit.current);
          if (notice) notifyBrowser(notice.title, notice.body, () => undefined);
        } else if (frame.kind === 'rejected') {
          setLoading((current) => without(current, frame.descriptor));
          setError(`The node refused ${accountName(frame.descriptor)}: ${frame.text}.`);
          setRefused((current) => [...current, frame.descriptor]);
          for (const wallet of wallets.current) wallet.remove(frame.descriptor);
        } else if (frame.kind === 'error') {
          setError(frame.text);
        }
      },
      setPhase,
      () => parallel.current,
      // A saved account can be opened on its own page before entering Wallet.
      (descriptor) => wallets.current.size === 0
        ? loadAccounts().includes(descriptor)
        : [...wallets.current].some((wallet) => wallet.isRestored(descriptor))
    );
    setFeed(opening);
    return () => {
      opening.close();
    };
  }, [client]);

  useEffect(() => {
    feed?.set(wanted);
    setOpened((current) => within(current, wanted));
    setLoading((current) => within(current, wanted));
    setFailed((current) => within(current, wanted));
    setRefused((current) => (current.every((account) => wanted.includes(account)) ? current : current.filter((account) => wanted.includes(account))));
  }, [feed, wanted]);

  useEffect(() => {
    if (released.current.size === 0) return;
    const first = Math.min(...released.current.values());
    const timer = setTimeout(refresh, Math.max(first + RETAIN_MS - Date.now(), 0));
    return () => {
      clearTimeout(timer);
    };
  }, [wanted, refresh]);

  return (
    <AccountFeedContext.Provider value={{ phase, opened, refused, loading, failed, error, setError, feed, hold }}>
      {children}
    </AccountFeedContext.Provider>
  );
}

/** The accounts of descriptors, scanned by the node and kept current, each update announced. */
export function useAccountFeed(accounts: readonly string[], wallet?: WalletSession) {
  const state = useContext(AccountFeedContext);
  if (!state) throw new Error('AccountFeedProvider missing in component tree');
  const { opened, refused, error, setError, hold } = state;
  useEffect(() => hold(accounts, wallet), [hold, accounts, wallet]);

  return { ...accountFeedView(accounts, state), opened, refused, error, setError };
}

/** Account availability and balance status for the descriptors on this page. */
export function accountFeedView(
  accounts: readonly string[],
  { phase, opened, refused, loading, failed, feed }: Pick<AccountFeedState, 'phase' | 'opened' | 'refused' | 'loading' | 'failed' | 'feed'>
) {
  // A successful scan on another socket says nothing about this account.
  const refusals = new Set(refused);
  const unavailable = (descriptor: string) =>
    phase === 'unavailable' || descriptor in failed || refusals.has(descriptor);
  const stale = (descriptor: string) =>
    descriptor in opened && (descriptor in loading || unavailable(descriptor));
  const load = (descriptor: string): AccountLoad => ({
    phase,
    stale: stale(descriptor),
    started: loading[descriptor],
    failure: failed[descriptor],
    retry: () => feed?.retry(descriptor),
    cancel: () => feed?.cancel(descriptor),
  });

  let missing = 0;
  let pending = 0;
  let hasStale = false;
  for (const descriptor of accounts) {
    if (descriptor in opened) {
      hasStale ||= stale(descriptor);
    } else {
      missing += 1;
      if (!unavailable(descriptor)) pending += 1;
    }
  }

  let status: BalanceStatus = 'live';
  if (accounts.length === 0) status = 'empty';
  else if (missing === accounts.length) status = pending > 0 ? 'loading' : 'unavailable';
  else if (missing > 0) status = 'incomplete';
  else if (hasStale) status = 'stale';

  return { status, pending, load };
}
