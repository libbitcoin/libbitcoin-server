import type { PoolFees, TransactionInput, TransactionSummary } from './api/client';
import {
  fetchGraphAncestor,
  fetchGraphSpenders,
  type GraphPoint,
  type GraphTransaction,
} from './api/transaction-graph';
import { exploreGraphPackage } from './graph-package';
import { packageSummary } from './graph-workspace';
import { graphRequestQueue } from './utils/transaction-graph';

// Keep automatic reads smaller than a user-initiated traversal in the graph.
const MAX_ANCESTORS = 24;
const MAX_INPUTS = 24;

// A header can refresh before a full transaction has finished loading its
// inputs. Use the latest chain state in either direction, including a reorg.
export function transactionWithHeader(
  full: TransactionSummary | undefined,
  header: TransactionSummary | undefined
): TransactionSummary | undefined {
  if (!full) return header;
  if (!header || (header.tipRevision ?? 0) <= (full.tipRevision ?? 0)) return full;
  const { tipRevision, status, confirmable, confirmations, blockHeight, blockHash, receivedTime, sigops } = header;
  return { ...full, tipRevision, status, confirmable, confirmations, blockHeight, blockHash, receivedTime, sigops };
}

export function confirmationRoot(
  tx: TransactionSummary,
  inputs?: TransactionInput[]
): GraphTransaction {
  const points: GraphPoint[] = [];
  for (const { prevTxId, prevOutputIndex } of inputs ?? []) {
    if (!prevTxId || prevOutputIndex === undefined || /^0{64}$/u.test(prevTxId)) continue;
    points.push({ hash: prevTxId.toLowerCase(), index: prevOutputIndex });
  }
  return {
    txid: tx.txid,
    status: tx.confirmable === false ? 'unconfirmable' : 'unconfirmed',
    coinbase: false,
    fee: tx.feeSats ?? undefined,
    virtual: tx.virtual,
    inputs: points.length > 0 && points.length === inputs?.length ? points : null,
    outputs: null,
  };
}

export async function analyzeAncestors(
  endpoint: string,
  root: GraphTransaction,
  signal: AbortSignal
) {
  const result = await exploreGraphPackage({
    root: root.txid,
    direction: 'ancestors',
    signal,
    depth: 6,
    transactionLimit: MAX_ANCESTORS + 1,
    transaction: (id, abort) =>
      id === root.txid ? Promise.resolve(root) : fetchGraphAncestor(endpoint, id, abort),
    spenders: (id, index, abort) => fetchGraphSpenders(endpoint, id, index, abort),
    progress: () => {},
  });
  const summary = packageSummary(result.transactions, result.reasons.length === 0);
  return {
    ids: result.transactions
      .filter((tx) => tx.txid !== root.txid && tx.status !== 'confirmed')
      .map((tx) => tx.txid),
    complete: result.reasons.length === 0,
    rate: summary.rate,
    reason: result.reasons[0] ?? summary.reasons[0],
  };
}

// A single alternative may spend several of the same outputs. Count it once
// and include the shared parents when opening the comparison in the graph.
export async function analyzeSpenders(
  endpoint: string,
  root: GraphTransaction,
  signal: AbortSignal
) {
  const points = root.inputs ?? [];
  const queue = graphRequestQueue(2);
  const checked = points.slice(0, MAX_INPUTS);
  const results = await Promise.allSettled(
    checked.map(({ hash, index }) =>
      queue(() => fetchGraphSpenders(endpoint, hash, index, signal), signal)
    )
  );
  signal.throwIfAborted();
  const competitors = new Set<string>();
  const parents = new Set<string>();
  let read = 0;
  for (const [index, result] of results.entries()) {
    if (result.status === 'rejected') continue;
    read++;
    for (const { hash } of result.value) {
      if (hash === root.txid) continue;
      competitors.add(hash);
      parents.add(checked[index].hash);
    }
  }
  return {
    ids: [...competitors],
    parents: [...parents],
    read,
    total: points.length,
    complete: read > 0 && read === points.length,
  };
}

// Each descending histogram bin reports its lowest rate. Only the first
// bin at or below the transaction rate can straddle it.
export function poolPosition(histogram: PoolFees['histogram'], rate: number) {
  let higher = 0;
  let boundary = 0;
  let total = 0;
  let previous = Infinity;
  for (const [floor, size] of histogram) {
    if (
      !Number.isFinite(floor) ||
      floor < 0 ||
      floor > previous ||
      !Number.isSafeInteger(size) ||
      size < 0
    )
      return;
    if (floor > rate) higher += size;
    else if (previous > rate) boundary = size;
    total += size;
    previous = floor;
  }
  if (total === 0 || !Number.isSafeInteger(total)) return;
  return { higher, boundary, total };
}
