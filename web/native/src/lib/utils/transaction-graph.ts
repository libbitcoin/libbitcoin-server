import type { GraphTransaction } from '@/lib/api/transaction-graph';
import { formatRate, transactionRate } from './format';

export const GRAPH_NODE_LIMIT = 240;
export const GRAPH_BATCH_SIZE = 8;
export const GRAPH_EDGE_LIMIT = 400;
export const GRAPH_CARD_WIDTH = 220;
export const GRAPH_CARD_HEIGHT = 120;
export const GRAPH_OUTPUT_SPACING = 88;
export const GRAPH_OUTPUT_WIDTH = 220;
const HASH = /^[0-9a-f]{64}$/iu;

export function graphNodes(root: string, candidates: readonly string[]) {
  const ids = new Set<string>();
  const add = (candidate: string) => {
    const id = candidate.toLowerCase();
    if (HASH.test(id)) ids.add(id);
  };
  add(root);
  for (const candidate of candidates) {
    add(candidate);
    if (ids.size === GRAPH_NODE_LIMIT) break;
  }
  return [...ids];
}

export function readGraphNodes(root: string, fragment: string) {
  const raw = new URLSearchParams(fragment.slice(1)).get('nodes');
  const candidates = raw?.split(',') ?? [];
  const unique = new Set([root]);
  const truncated = candidates.some(
    (id) => !HASH.test(id) || unique.add(id).size > GRAPH_NODE_LIMIT
  );
  return { ids: graphNodes(root, candidates), truncated };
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

function append<K, V>(groups: Map<K, V[]>, key: K, value: V) {
  const group = groups.get(key);
  if (group) group.push(value);
  else groups.set(key, [value]);
}

/** Group by the complete outpoint, never by value or abbreviated transaction ID. */
function edgesByOutput(edges: readonly GraphEdge[]) {
  const groups = new Map<string, GraphEdge[]>();
  for (const edge of edges) append(groups, `${edge.from}:${String(edge.output)}`, edge);
  return groups;
}

export function graphOutputGroups(edges: readonly GraphEdge[]): GraphOutputGroup[] {
  return Array.from(edgesByOutput(edges), ([id, members]) => {
    const { from, output, value, to } = members[0];
    const spenders = members.length === 1 ? [to] : [...new Set(members.map((edge) => edge.to))];
    return { id, from, output, value, edges: members, spenders };
  });
}

/** Vertical offsets of labeled outputs, centered on the source card in discovery order. */
export function graphLabelOffsets(groups: readonly GraphOutputGroup[], amounts: boolean) {
  const siblings = new Map<string, string[]>();
  for (const { from, id, spenders } of groups)
    if (amounts || spenders.length > 1) append(siblings, from, id);
  const offsets = new Map<string, number>();
  for (const ids of siblings.values()) {
    const center = (ids.length - 1) / 2;
    for (const [index, id] of ids.entries()) offsets.set(id, (index - center) * 64);
  }
  return offsets;
}

export function formatGraphFeeRate(tx: GraphTransaction): string {
  if (tx.coinbase) return 'Not applicable';
  const rate = transactionRate(tx);
  return rate === undefined ? 'Unavailable' : formatRate(rate);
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

interface LayoutNode {
  rank: number;
  incoming: number;
  children: Set<LayoutNode>;
}

/** Lay out a bounded DAG in spending order. Shared parents occupy one card. */
export function layoutGraph(
  ids: readonly string[],
  edges: readonly GraphEdge[],
  root: string,
  labels = true,
  stable = false
) {
  const nodes = new Map<string, LayoutNode>();
  for (const id of ids) nodes.set(id, { rank: 0, incoming: 0, children: new Set() });
  for (const edge of edges) {
    const parent = nodes.get(edge.from);
    const child = nodes.get(edge.to);
    if (!parent || !child || parent.children.has(child)) continue;
    parent.children.add(child);
    child.incoming++;
  }
  const ready: LayoutNode[] = [];
  for (const id of ids) {
    const node = nodes.get(id);
    if (node?.incoming === 0) ready.push(node);
  }
  for (const node of ready) {
    for (const child of node.children) {
      child.rank = Math.max(child.rank, node.rank + 1);
      child.incoming--;
      if (child.incoming === 0) ready.push(child);
    }
  }
  const columns = new Map<number, string[]>();
  for (const id of ids) append(columns, nodes.get(id)?.rank ?? 0, id);
  const rootRank = nodes.get(root)?.rank ?? 0;
  const positions = new Map<string, { x: number; y: number }>();
  const outputs = new Map<string, number>();
  for (const group of edgesByOutput(edges).values()) {
    const { from, to } = group[0];
    if (labels || group.some((edge) => edge.to !== to))
      outputs.set(from, (outputs.get(from) ?? 0) + 1);
  }
  for (const [column, members] of columns) {
    const x = (column - rootRank) * 560;
    // Competing spends still need a label while amounts are hidden.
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
        positions.set(id, { x, y });
        if (index > 0 && index % 2 === 1) below = y + heights[index] / 2 + 45;
        else if (index > 0) above = y - heights[index] / 2 - 45;
      }
      continue;
    }
    let y = -(heights.reduce((sum, height) => sum + height, 0) + (members.length - 1) * 45) / 2;
    for (const [index, id] of members.entries()) {
      positions.set(id, { x, y: y + heights[index] / 2 });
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
