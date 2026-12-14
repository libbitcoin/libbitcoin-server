import { z } from 'zod';
import type { GraphTransaction } from './api/transaction-graph';
import { GRAPH_NODE_LIMIT, graphNodes, type GraphEdge } from './utils/transaction-graph';

const hash = z.string().regex(/^[0-9a-f]{64}$/u);
export const GRAPH_GROUP_SIZE = 4;
export const GRAPH_MIN_ZOOM = 0.08;
export const GRAPH_MAX_ZOOM = 2.5;
export const graphViewportSchema = z.object({
  x: z.number().min(-1e7).max(1e7),
  y: z.number().min(-1e7).max(1e7),
  zoom: z.number().min(GRAPH_MIN_ZOOM).max(GRAPH_MAX_ZOOM),
  width: z.number().positive().max(20000),
  height: z.number().positive().max(20000),
});
export type GraphViewport = z.infer<typeof graphViewportSchema>;
export const graphViewSchema = z.object({
  selected: hash,
  hidden: z.array(hash).max(GRAPH_NODE_LIMIT).default([]),
  expanded: z
    .record(z.string().max(100), z.number().int().min(0).max(GRAPH_NODE_LIMIT))
    .default({}),
  mode: z.enum(['focus', 'overview']).default('focus'),
  panel: z.enum(['transaction', 'conflicts', 'package', 'activity']).default('transaction'),
  inspector: z.boolean().default(true),
  autoDiscover: z.boolean().default(true),
  live: z.boolean().default(true),
  amounts: z.boolean().default(false),
  viewport: graphViewportSchema.nullable().default(null),
});
export type GraphView = z.infer<typeof graphViewSchema>;
export interface GraphWorkspace {
  ids: string[];
  view: GraphView;
}
export const defaultGraphView = (root: string): GraphView =>
  graphViewSchema.parse({
    selected: root,
    inspector: !(
      globalThis.innerWidth < 900 ||
      (typeof globalThis.matchMedia === 'function' &&
        globalThis.matchMedia('(pointer: coarse) and (max-height: 500px)').matches)
    ),
  });

export function normalizeWorkspace(root: string, value: GraphWorkspace): GraphWorkspace {
  const hidden = [...new Set(value.view.hidden)]
    .filter((id) => id !== root)
    .slice(-GRAPH_NODE_LIMIT);
  const ids = graphNodes(
    root,
    value.ids.filter((id) => !hidden.includes(id))
  );
  const expanded = Object.fromEntries(
    Object.entries(value.view.expanded)
      .filter(([key]) => ids.includes(key.slice(0, 64)))
      .map(([key, count]) => [key, Math.min(GRAPH_NODE_LIMIT, count)])
  );
  return {
    ids,
    view: {
      ...value.view,
      expanded,
      hidden,
      selected: ids.includes(value.view.selected) ? value.view.selected : root,
    },
  };
}

export function graphFragment(ids: readonly string[], view?: GraphView): string {
  const params = new URLSearchParams();
  if (ids.length > 0) params.set('nodes', [...ids].sort().join(','));
  if (view) params.set('view', JSON.stringify(view));
  return params.toString();
}

export function readGraphView(fragment: string): GraphView | undefined {
  if (fragment.length > 120000) return undefined;
  try {
    const raw = new URLSearchParams(fragment.replace(/^#/u, '')).get('view');
    const result = graphViewSchema.safeParse(raw ? (JSON.parse(raw) as unknown) : undefined);
    return result.success ? result.data : undefined;
  } catch {
    return undefined;
  }
}

const STORAGE_KEY = 'transactionGraphWorkspaces';
const savedSchema = z
  .array(
    z.object({
      key: z.string().max(4096),
      ids: z.array(hash).max(GRAPH_NODE_LIMIT),
      view: graphViewSchema,
    })
  )
  .max(20);

function storedViews() {
  try {
    const raw = localStorage.getItem(STORAGE_KEY);
    if (!raw || raw.length > 2_000_000) return [];
    const parsed = savedSchema.safeParse(JSON.parse(raw) as unknown);
    return parsed.success ? parsed.data : [];
  } catch {
    return [];
  }
}
export function loadGraphWorkspace(endpoint: string, root: string): GraphWorkspace | undefined {
  const found = storedViews().find((item) => item.key === JSON.stringify([endpoint, root]));
  return found ? normalizeWorkspace(root, found) : undefined;
}
export function saveGraphWorkspace(endpoint: string, root: string, state: GraphWorkspace): boolean {
  try {
    const key = JSON.stringify([endpoint, root]);
    const next = [
      { key, ...normalizeWorkspace(root, state) },
      ...storedViews().filter((item) => item.key !== key),
    ].slice(0, 20);
    localStorage.setItem(STORAGE_KEY, JSON.stringify(next));
    return true;
  } catch {
    return false;
  }
}

export interface GraphHistory {
  present: GraphWorkspace;
  past: GraphWorkspace[];
  future: GraphWorkspace[];
}
export type GraphHistoryAction =
  { type: 'edit' | 'sync'; next: GraphWorkspace } | { type: 'undo' } | { type: 'redo' };
export function graphHistory(state: GraphHistory, action: GraphHistoryAction): GraphHistory {
  if (action.type === 'undo') {
    const previous = state.past.at(-1);
    return previous
      ? {
          present: previous,
          past: state.past.slice(0, -1),
          future: [state.present, ...state.future].slice(0, 30),
        }
      : state;
  }
  if (action.type === 'redo') {
    const next = state.future.at(0);
    return next
      ? {
          present: next,
          past: [...state.past, state.present].slice(-30),
          future: state.future.slice(1),
        }
      : state;
  }
  if (JSON.stringify(action.next) === JSON.stringify(state.present)) return state;
  return action.type === 'sync'
    ? { ...state, present: action.next }
    : { present: action.next, past: [...state.past, state.present].slice(-30), future: [] };
}

export interface GraphBranch {
  kind: 'parents' | 'spenders' | 'competitors' | 'other';
  ids: string[];
  label: string;
  key: string;
}
export interface GraphCluster extends GraphBranch {
  shown: number;
}
export function graphBranches(
  selected: string,
  parents: readonly string[],
  spenders: readonly string[],
  competitors: readonly string[],
  all: readonly string[]
): GraphBranch[] {
  const taken = new Set([selected]);
  return (
    [
      ['parents', parents, 'Parents'],
      ['spenders', spenders, 'Spenders'],
      ['competitors', competitors, 'Competitors'],
      ['other', all, 'Other explored transactions'],
    ] as const
  ).map(([kind, candidates, label]) => {
    const ids = [...new Set(candidates)].filter((id) => !taken.has(id));
    for (const id of ids) taken.add(id);
    return { kind, ids, label, key: `${selected}:${kind}` };
  });
}
export function visibleGraph(
  branches: GraphBranch[],
  view: GraphView,
  loaded: readonly string[] = []
) {
  const ids = [view.selected];
  const clusters: GraphCluster[] = [];
  for (const branch of branches) {
    const available = branch.ids.filter((id) => !view.hidden.includes(id));
    if (!view.autoDiscover)
      available.sort((a, b) => Number(loaded.includes(b)) - Number(loaded.includes(a)));
    const limit =
      view.expanded[branch.key] ??
      (branch.kind === 'other' && view.mode === 'focus' ? 0 : GRAPH_GROUP_SIZE);
    const shown = available
      .slice(0, limit)
      .filter((id) => view.autoDiscover || loaded.includes(id));
    ids.push(...shown);
    if (available.length > shown.length)
      clusters.push({ ...branch, ids: available, shown: shown.length });
  }
  return { ids: [...new Set(ids)], clusters };
}

/** Highlight dependencies only: this does not associate particular input funds with outputs. */
export function connectedGraph(selected: string, edges: readonly GraphEdge[]) {
  const ancestors = new Set([selected]);
  const descendants = new Set([selected]);
  for (let changed = true; changed;) {
    changed = false;
    for (const edge of edges) {
      if (ancestors.has(edge.to) && !ancestors.has(edge.from)) {
        ancestors.add(edge.from);
        changed = true;
      }
      if (descendants.has(edge.from) && !descendants.has(edge.to)) {
        descendants.add(edge.to);
        changed = true;
      }
    }
  }
  return new Set([...ancestors, ...descendants]);
}

export function packageSummary(transactions: readonly GraphTransaction[], complete: boolean) {
  const byId = new Map(transactions.map((tx) => [tx.txid, tx]));
  const pending = [...byId.values()].filter((tx) => tx.status !== 'confirmed');
  const reasons = new Set<string>();
  if (!complete) reasons.add('Exploration is incomplete.');
  const spent = new Map<string, string>();
  let fee = 0;
  let virtual = 0;
  for (const tx of pending) {
    if (tx.status === 'unconfirmable')
      reasons.add('The selection contains unconfirmable transactions.');
    if (tx.coinbase) reasons.add('An unconfirmed coinbase is not a transaction-pool package.');
    if (
      tx.fee === undefined ||
      !Number.isSafeInteger(tx.fee) ||
      tx.fee < 0 ||
      tx.virtual === undefined ||
      !Number.isSafeInteger(tx.virtual) ||
      tx.virtual <= 0
    )
      reasons.add('Fee or virtual-size data is unavailable.');
    fee += tx.fee ?? 0;
    virtual += tx.virtual ?? 0;
    if (tx.inputs === null) reasons.add('Some input data is unavailable.');
    for (const input of tx.inputs ?? []) {
      if (/^0{64}$/u.test(input.hash)) continue;
      if (!byId.has(input.hash)) reasons.add('Some ancestors are outside the explored set.');
      const key = `${input.hash}:${String(input.index)}`;
      const previous = spent.get(key);
      if (previous && previous !== tx.txid)
        reasons.add('Competing spends cannot form one package.');
      spent.set(key, tx.txid);
    }
  }
  if (!Number.isSafeInteger(fee) || !Number.isSafeInteger(virtual))
    reasons.add('The totals exceed safe numeric precision.');
  return {
    count: pending.length,
    fee,
    virtual,
    reasons: [...reasons],
    rate: reasons.size === 0 && virtual > 0 ? fee / virtual : undefined,
  };
}
