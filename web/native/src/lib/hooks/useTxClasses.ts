import { useEffect, useState } from 'react';
import { type BlockchainClient, useBlockchainClient } from '@/lib/api/client';
import { parseTransaction, transactionClasses } from '@/lib/utils/tx-classes';

// Txs read at once, spread by the client over its sockets: replies are
// taken between frames of the scene, so the depth sets the pace.
const READS = 512;
// Milliseconds between renders while txs are read.
const PROGRESS_MS = 1000;

// The classes of each tx read, by hash, per client, shared by the pool and
// the block views. A tx does not change, so it is read once while kept.
const caches = new WeakMap<BlockchainClient, Map<string, number>>();

function cacheOf(client: BlockchainClient): Map<string, number> {
  const known = caches.get(client);
  if (known) return known;
  const cache = new Map<string, number>();
  caches.set(client, cache);
  return cache;
}

export interface TxClasses {
  // The classes of the txs read, by hash.
  flags: ReadonlyMap<string, number>;
  // The txs of the hashes read.
  read: number;
}

// Reads and classifies each tx of the hashes not yet read, while enabled.
// Where pruned, as for the pool, a completed read drops the txs not of the
// hashes.
export function useTxClasses(hashes: readonly string[] | undefined, enabled: boolean, prune = false): TxClasses {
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
          // A tx that left the pool or failed to read is read with the next hashes.
        }
      }
    };
    void Promise.all(Array.from({ length: READS }, reader)).then(() => {
      clearInterval(timer);
      if (controller.signal.aborted) return;
      if (prune) {
        const kept = new Set(hashes);
        for (const hash of cache.keys()) if (!kept.has(hash)) cache.delete(hash);
      }
      render();
    });
    return () => {
      controller.abort();
      clearInterval(timer);
    };
  }, [client, cache, hashes, enabled, prune]);

  return { flags: cache, read: hashes?.reduce((read, hash) => read + Number(cache.has(hash)), 0) ?? 0 };
}
