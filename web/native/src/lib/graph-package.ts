import type { GraphPoint, GraphTransaction } from './api/transaction-graph';

export interface PackageProgress {
  transactions: number;
  outputs: number;
  depth: number;
}
export interface GraphPackage {
  root: string;
  direction: 'ancestors' | 'descendants';
  transactions: GraphTransaction[];
  reasons: string[];
}

/** Bounded, cancellable exploration; every boundary is reported, never treated as completeness. */
export async function exploreGraphPackage(options: {
  root: string;
  direction: 'ancestors' | 'descendants';
  depth: number;
  signal: AbortSignal;
  transaction: (id: string, signal: AbortSignal) => Promise<GraphTransaction>;
  spenders: (id: string, index: number, signal: AbortSignal) => Promise<GraphPoint[]>;
  progress: (value: PackageProgress) => void;
  transactionLimit?: number;
  outputLimit?: number;
}): Promise<GraphPackage> {
  const { root, direction, signal } = options;
  const limit = options.transactionLimit ?? 200;
  const outputLimit = options.outputLimit ?? 2000;
  const queue = [{ id: root, depth: 0 }];
  const queued = new Set([root]);
  const transactions = new Map<string, GraphTransaction>();
  const reasons = new Set<string>();
  let outputs = 0;
  for (let cursor = 0; cursor < queue.length; cursor++) {
    signal.throwIfAborted();
    const current = queue[cursor];
    if (transactions.size >= limit) {
      reasons.add(`Stopped at ${String(limit)} transactions.`);
      break;
    }
    let tx: GraphTransaction;
    try {
      tx = await options.transaction(current.id, signal);
    } catch {
      signal.throwIfAborted();
      reasons.add('Some transactions could not be read.');
      continue;
    }
    signal.throwIfAborted();
    transactions.set(tx.txid, tx);
    options.progress({ transactions: transactions.size, outputs, depth: current.depth });
    // Confirmed ancestors close a pool dependency; their own parents are not needed.
    if (direction === 'ancestors' && tx.status === 'confirmed') continue;
    const next = new Set<string>();
    if (direction === 'ancestors') {
      if (tx.inputs === null) reasons.add('Some inputs are unavailable.');
      for (const input of tx.inputs ?? []) if (!/^0{64}$/u.test(input.hash)) next.add(input.hash);
    } else {
      if (tx.outputs === null) reasons.add('Some outputs are unavailable.');
      for (let start = 0; start < (tx.outputs?.length ?? 0);) {
        signal.throwIfAborted();
        if (outputs >= outputLimit) {
          reasons.add(`Stopped at ${String(outputLimit)} output lookups.`);
          break;
        }
        const count = Math.min(3, (tx.outputs?.length ?? 0) - start, outputLimit - outputs);
        const batch = await Promise.allSettled(
          Array.from({ length: count }, (_, offset) =>
            options.spenders(tx.txid, start + offset, signal)
          )
        );
        outputs += count;
        start += count;
        signal.throwIfAborted();
        for (const result of batch) {
          if (result.status === 'fulfilled') for (const point of result.value) next.add(point.hash);
          else reasons.add('Some outputs could not be checked.');
        }
        options.progress({ transactions: transactions.size, outputs, depth: current.depth });
      }
    }
    const unseen = [...next].filter((id) => !queued.has(id));
    if (unseen.length > 0 && current.depth >= options.depth) {
      reasons.add(`More connections exist beyond depth ${String(options.depth)}.`);
      continue;
    }
    for (const id of unseen) {
      if (queued.size >= limit) {
        reasons.add(`Stopped at ${String(limit)} transactions.`);
        break;
      }
      queued.add(id);
      queue.push({ id, depth: current.depth + 1 });
    }
  }
  return { root, direction, transactions: [...transactions.values()], reasons: [...reasons] };
}
