import { useEffect, useState } from 'react';
import { type BlockchainClient, useBlockchainClient } from '@/lib/api/client';
import { parseTransaction, transactionClasses } from '@/lib/utils/tx-classes';

// Txs read at once, spread by the client over its sockets: replies are
// taken between frames of the scene, so the depth sets the pace.
const READS = 512;
// Milliseconds between renders while the pool is read.
const PROGRESS_MS = 1000;

// The classes of each tx read, by hash, per client. A tx does not change, so
// it is read once while it stays in the pool.
const caches = new WeakMap<BlockchainClient, Map<string, number>>();

function cacheOf(client: BlockchainClient): Map<string, number> {
  const known = caches.get(client);
  if (known) return known;
  const cache = new Map<string, number>();
  caches.set(client, cache);
  return cache;
}

export interface PoolClasses {
  // The classes of the txs read, by hash.
  flags: ReadonlyMap<string, number>;
  // The txs of the pool read.
  read: number;
}

// Reads and classifies each tx of the pool not yet read, while enabled.
export function usePoolClasses(hashes: readonly string[] | undefined, enabled: boolean): PoolClasses {
  const client = useBlockchainClient();
  const cache = cacheOf(client);
  const [, setProgress] = useState(0);

  useEffect(() => {
    if (!enabled || !hashes) return;
    const missing = hashes.filter((hash) => !cache.has(hash));
    if (missing.length === 0) return;
    const controller = new AbortController();
    const render = () => {
      setProgress((progress) => progress + 1);
    };
    const timer = setInterval(render, PROGRESS_MS);
    let next = 0;
    const reader = async () => {
      while (next < missing.length && !controller.signal.aborted) {
        const hash = missing[next++];
        try {
          const tx = parseTransaction(await client.getTransactionData(hash, controller.signal));
          cache.set(hash, tx ? transactionClasses(tx) : 0);
        } catch {
          // A tx that left the pool or failed to read is read with the next pool.
        }
      }
    };
    void Promise.all(Array.from({ length: READS }, reader)).then(() => {
      clearInterval(timer);
      if (controller.signal.aborted) return;
      const pooled = new Set(hashes);
      for (const hash of cache.keys()) if (!pooled.has(hash)) cache.delete(hash);
      render();
    });
    return () => {
      controller.abort();
      clearInterval(timer);
    };
  }, [client, cache, hashes, enabled]);

  return { flags: cache, read: hashes?.reduce((read, hash) => read + Number(cache.has(hash)), 0) ?? 0 };
}
