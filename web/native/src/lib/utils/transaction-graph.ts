import type { GraphTransaction } from '@/lib/api/transaction-graph';
import { formatRate } from './format';

export const GRAPH_NODE_LIMIT = 240;
export const GRAPH_BATCH_SIZE = 8;
export const GRAPH_EDGE_LIMIT = 400;
export const GRAPH_CARD_WIDTH = 220;
export const GRAPH_CARD_HEIGHT = 120;
export const GRAPH_OUTPUT_SPACING = 88;
export const GRAPH_OUTPUT_WIDTH = 220;
const HASH = /^[0-9a-f]{64}$/iu;

export function graphNodes(root: string, candidates: readonly string[]) {
  return [
    ...new Set([root, ...candidates].map((id) => id.toLowerCase()).filter((id) => HASH.test(id))),
  ].slice(0, GRAPH_NODE_LIMIT);
}

export function readGraphNodes(root: string, fragment: string) {
  const raw = new URLSearchParams(fragment.slice(1)).get('nodes');
  const candidates = raw?.split(',') ?? [];
  return {
    ids: graphNodes(root, candidates),
    truncated:
      new Set([root, ...candidates]).size > GRAPH_NODE_LIMIT ||
      candidates.some((id) => !HASH.test(id)),
  };
}

export interface GraphEdge {
  id: string;
  from: string;
  to: string;
  output: number;
  input: number;
  value?: number;
}

export interface GraphOutputGroup {
  id: string;
  from: string;
  output: number;
  value?: number;
  edges: GraphEdge[];
  spenders: string[];
}

/** Group by the complete outpoint, never by value or abbreviated transaction ID. */
export function graphOutputGroups(edges: readonly GraphEdge[]): GraphOutputGroup[] {
  const groups = new Map<string, GraphOutputGroup>();
  for (const edge of edges) {
    const id = `${edge.from}:${String(edge.output)}`;
    let group = groups.get(id);
    if (!group) {
      group = {
        id,
        from: edge.from,
        output: edge.output,
        value: edge.value,
        edges: [],
        spenders: [],
      };
      groups.set(id, group);
    }
    group.edges.push(edge);
    if (!group.spenders.includes(edge.to)) group.spenders.push(edge.to);
  }
  return [...groups.values()];
}

export function formatGraphFeeRate(tx: GraphTransaction): string {
  if (tx.coinbase) return 'Not applicable';
  if (
    tx.fee === undefined ||
    !Number.isFinite(tx.fee) ||
    tx.fee < 0 ||
    !Number.isFinite(tx.virtual) ||
    tx.virtual <= 0
  )
    return 'Unavailable';
  return formatRate(tx.fee / tx.virtual);
}

export function graphEdges(
  ids: readonly string[],
  transactions: ReadonlyMap<string, GraphTransaction>
) {
  const included = new Set(ids);
  const edges: GraphEdge[] = [];
  let total = 0;
  for (const txid of ids) {
    const tx = transactions.get(txid);
    if (!tx?.inputs || tx.coinbase) continue;
    for (const [input, point] of tx.inputs.entries()) {
      if (!included.has(point.hash) || point.hash === txid) continue;
      total++;
      if (edges.length >= GRAPH_EDGE_LIMIT) continue;
      edges.push({
        id: `${txid}:${String(input)}`,
        from: point.hash,
        to: txid,
        output: point.index,
        input,
        value: transactions.get(point.hash)?.outputs?.[point.index],
      });
    }
  }
  return { edges, total };
}

/** Lay out a bounded DAG in spending order. Shared parents occupy one card. */
export function layoutGraph(
  ids: readonly string[],
  edges: readonly GraphEdge[],
  root: string,
  labels = true,
  stable = false
) {
  const rank = new Map(ids.map((id) => [id, 0]));
  const children = new Map(ids.map((id) => [id, new Set<string>()]));
  const incoming = new Map(ids.map((id) => [id, 0]));
  for (const edge of edges) {
    const next = children.get(edge.from);
    if (!next || !incoming.has(edge.to) || next.has(edge.to)) continue;
    next.add(edge.to);
    incoming.set(edge.to, (incoming.get(edge.to) ?? 0) + 1);
  }
  const ready = ids.filter((id) => incoming.get(id) === 0);
  for (let index = 0; index < ready.length; index++) {
    const id = ready[index];
    for (const child of children.get(id) ?? []) {
      rank.set(child, Math.max(rank.get(child) ?? 0, (rank.get(id) ?? 0) + 1));
      incoming.set(child, (incoming.get(child) ?? 1) - 1);
      if (incoming.get(child) === 0) ready.push(child);
    }
  }
  const columns = new Map<number, string[]>();
  for (const id of ids) {
    const column = rank.get(id) ?? 0;
    columns.set(column, [...(columns.get(column) ?? []), id]);
  }
  const rootRank = rank.get(root) ?? 0;
  const positions = new Map<string, { x: number; y: number }>();
  const outputs = new Map<string, number>();
  for (const group of graphOutputGroups(edges).filter(
    (group) => labels || group.spenders.length > 1
  ))
    outputs.set(group.from, (outputs.get(group.from) ?? 0) + 1);
  for (const [column, members] of columns) {
    // Reserve room for each output's label, even while amounts are hidden.
    const heights = members.map((id) =>
      Math.max(GRAPH_CARD_HEIGHT, (outputs.get(id) ?? 0) * GRAPH_OUTPUT_SPACING)
    );
    if (stable) {
      // Grow outward from the first card instead of recentering every existing card.
      let above = -heights[0] / 2 - 45;
      let below = heights[0] / 2 + 45;
      for (const [index, id] of members.entries()) {
        const y =
          index === 0
            ? 0
            : index % 2 === 1
              ? below + heights[index] / 2
              : above - heights[index] / 2;
        positions.set(id, { x: (column - rootRank) * 560, y });
        if (index > 0 && index % 2 === 1) below = y + heights[index] / 2 + 45;
        else if (index > 0) above = y - heights[index] / 2 - 45;
      }
      continue;
    }
    let y = -(heights.reduce((sum, height) => sum + height, 0) + (members.length - 1) * 45) / 2;
    for (const [index, id] of members.entries()) {
      positions.set(id, {
        x: (column - rootRank) * 560,
        y: y + heights[index] / 2,
      });
      y += heights[index] + 45;
    }
  }
  return positions;
}

/** Limit concurrent transaction reads, including restored graphs and periodic refreshes. */
export function graphRequestQueue(limit = 3) {
  let active = 0;
  const waiting: Array<() => void> = [];
  return async <T>(task: () => Promise<T>, signal: AbortSignal): Promise<T> => {
    signal.throwIfAborted();
    if (active >= limit) {
      await new Promise<void>((resolve, reject) => {
        const start = () => {
          signal.removeEventListener('abort', abort);
          resolve();
        };
        const abort = () => {
          const index = waiting.indexOf(start);
          if (index !== -1) waiting.splice(index, 1);
          reject(new DOMException('Request cancelled', 'AbortError'));
        };
        waiting.push(start);
        signal.addEventListener('abort', abort, { once: true });
      });
    } else active++;
    try {
      signal.throwIfAborted();
      return await task();
    } finally {
      const next = waiting.shift();
      if (next) next();
      else active--;
    }
  };
}
