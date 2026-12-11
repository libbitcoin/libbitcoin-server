import { useCallback, useEffect, useMemo, useRef, useState } from 'react';
import { Link, useLocation, useNavigate, useParams } from 'react-router-dom';
import { useQueryClient } from '@tanstack/react-query';
import { z } from 'zod';
import { CopyButton } from '@/components/copy-button';
import { SaveBookmarkButton } from '@/components/save-bookmark';
import { Spinner, SpinnerIcon } from '@/components/spinner';
import { TransactionGraph } from '@/components/transaction-graph';
import { TransactionInspector } from '@/components/graph-inspector';
import { GraphConflicts, GraphPackagePanel } from '@/components/graph-panels';
import { useBlockchainClient } from '@/lib/api/client';
import { fetchGraphSpenders } from '@/lib/api/transaction-graph';
import { usePageTitle } from '@/lib/hooks/usePageTitle';
import { useGraphWorkspace } from '@/lib/hooks/useGraphWorkspace';
import { useGraphData } from '@/lib/hooks/useGraphData';
import { useGraphLive } from '@/lib/hooks/useGraphLive';
import {
  defaultGraphView,
  graphBranches,
  graphViewSchema,
  visibleGraph,
  type GraphCluster,
  type GraphViewport,
} from '@/lib/graph-workspace';
import { downloadGraph, exportGraphSvg, graphSnapshot } from '@/lib/graph-export';
import { formatHash, formatSats } from '@/lib/utils/format';
import {
  graphEdges,
  graphNodes,
  graphOutputGroups,
  GRAPH_NODE_LIMIT,
  type GraphEdge,
} from '@/lib/utils/transaction-graph';
import { GRAPH_GROUP_SIZE } from '@/lib/graph-workspace';
import {
  transactionGraphPath,
  transactionInputPath,
  transactionOutputPath,
  transactionPath,
} from '@/lib/utils/routes';
import { copyTextToClipboard } from '@/lib/utils/clipboard';

export function TransactionGraphPage() {
  const { txid = '' } = useParams();
  const client = useBlockchainClient();
  const root = txid.toLowerCase();
  usePageTitle(`Transaction graph ${formatHash(root, 6)}`);
  if (!/^[0-9a-f]{64}$/u.test(root))
    return <p role="alert">A valid transaction ID is required to open a graph.</p>;
  return (
    <GraphSession
      key={`${client.metadata.endpoint ?? ''}:${root}`}
      root={root}
      endpoint={client.metadata.endpoint ?? globalThis.location.origin}
    />
  );
}

const snapshotViewSchema = z.object({
  kind: z.literal('libbitcoin-transaction-graph-snapshot'),
  version: z.literal(1),
  root: z.string().regex(/^[0-9a-f]{64}$/u),
  workspace: z.object({
    ids: z.array(z.string().regex(/^[0-9a-f]{64}$/u)).max(GRAPH_NODE_LIMIT),
    view: graphViewSchema,
  }),
});

function GraphSession({ root, endpoint }: { root: string; endpoint: string }) {
  const client = useBlockchainClient();
  const queryClient = useQueryClient();
  const navigate = useNavigate();
  const location = useLocation();
  const workspace = useGraphWorkspace(root, endpoint);
  const { state, change, view } = workspace;
  const selected = state.view.selected;
  const model = useGraphData(endpoint, state);
  const container = useRef<HTMLDivElement>(null);
  const fileInput = useRef<HTMLInputElement>(null);
  const inspectorToggle = useRef<HTMLButtonElement>(null);
  const [isFullscreen, setIsFullscreen] = useState(false);
  const [notice, setNotice] = useState('');
  const [search, setSearch] = useState('');
  const [edge, setEdge] = useState<GraphEdge>();
  const [detailsOpen, setDetailsOpen] = useState(false);
  const [mobileToolsOpen, setMobileToolsOpen] = useState(false);
  useEffect(() => {
    const element = container.current;
    if (!element) return;
    const measure = () => {
      element.style.setProperty(
        '--graph-top',
        `${String(element.getBoundingClientRect().top + window.scrollY)}px`
      );
    };
    measure();
    const changed = () => {
      setIsFullscreen(document.fullscreenElement === element);
    };
    window.addEventListener('resize', measure);
    document.addEventListener('fullscreenchange', changed);
    return () => {
      window.removeEventListener('resize', measure);
      document.removeEventListener('fullscreenchange', changed);
    };
  }, []);
  const allEdges = graphEdges(state.ids, model.data);
  const inputPoints = new Set(
    model.selected?.inputs?.map((point) => `${point.hash}:${String(point.index)}`)
  );
  const parents = [
    ...new Set([
      ...model.parents,
      ...allEdges.edges.filter((item) => item.to === selected).map((item) => item.from),
    ]),
  ];
  const spenders = [
    ...new Set([
      ...model.spenders,
      ...allEdges.edges.filter((item) => item.from === selected).map((item) => item.to),
    ]),
  ];
  const competitors = [
    ...new Set([
      ...model.competitors,
      ...allEdges.edges
        .filter(
          (item) => item.to !== selected && inputPoints.has(`${item.from}:${String(item.output)}`)
        )
        .map((item) => item.to),
    ]),
  ];
  const branches = graphBranches(selected, parents, spenders, competitors, state.ids);
  const visible = visibleGraph(branches, state.view, state.ids);
  const visibleKey = visible.ids.join(',');
  useEffect(() => {
    if (!state.view.autoDiscover) return;
    change(
      (current) => ({
        ...current,
        ids: graphNodes(root, [...current.ids, ...visibleKey.split(',')]),
      }),
      false
    );
  }, [visibleKey, state.view.autoDiscover, root, change]);
  const displayedNodes = visible.ids.map(
    (txid) =>
      model.nodes.find((node) => node.txid === txid) ?? {
        txid,
        data: undefined,
        error: state.ids.length >= GRAPH_NODE_LIMIT,
      }
  );
  const displayedEdges = graphEdges(visible.ids, model.data);
  const watched = useMemo(() => {
    const inputs = model.selected?.coinbase ? [] : (model.selected?.inputs ?? []);
    // Split the watch budget between selected inputs and outputs.
    return [
      ...inputs.slice(0, 12),
      ...(model.selected?.outputs ?? [])
        .slice(0, Math.max(12, 24 - inputs.length))
        .map((_, index) => ({ hash: selected, index })),
    ];
  }, [selected, model.selected]);
  const live = useGraphLive(client, watched, state.view.live, model.refresh);
  const busy = model.queries.some((query) => query.isFetching) || model.discovery.isFetching;
  const errors = model.queries.filter((query) => query.isError).length;
  const checked = model.lookups.filter((item) => item.kind === 'output').length;
  const failed = model.lookups.filter((item) => item.failed).length;
  const complete = Boolean(
    model.selected &&
    model.selected.inputs !== null &&
    model.selected.outputs !== null &&
    model.lookups.length === model.points.length &&
    !failed &&
    !model.discovery.isError
  );
  const known = [...new Set([selected, ...parents, ...spenders, ...competitors, ...state.ids])];
  const conflictCount = model.lookups.filter(
    (item) => new Set(item.spenders?.map((point) => point.hash)).size > 1
  ).length;
  const conflicts = [
    ...new Map([
      ...graphOutputGroups(allEdges.edges)
        .filter((group) => group.from === selected || inputPoints.has(group.id))
        .map(
          (group) =>
            [
              group.id,
              {
                point: { hash: group.from, index: group.output },
                kind: group.from === selected ? ('output' as const) : ('input' as const),
                spenders: group.edges.map((item) => ({ hash: item.to, index: item.input })),
                failed: false,
              },
            ] as const
        ),
      ...model.lookups.map(
        (item) => [`${item.point.hash}:${String(item.point.index)}`, item] as const
      ),
    ]).values(),
  ];
  const select = (id: string) => {
    if (!state.ids.includes(id) && state.ids.length >= GRAPH_NODE_LIMIT) {
      setNotice(
        'This workspace has reached its loaded-transaction limit. Remove an explored transaction or use Start here.'
      );
      return;
    }
    change((current) => ({
      ids: graphNodes(root, [...current.ids, id]),
      view: {
        ...current.view,
        selected: id,
        hidden: current.view.hidden.filter((value) => value !== id),
        viewport: null,
        inspector: true,
      },
    }));
    setEdge(undefined);
    setSearch('');
    if (mobileToolsOpen) {
      if (container.current) container.current.scrollTop = 0;
      setMobileToolsOpen(false);
    }
  };
  const add = (ids: string[]) => {
    change((current) => ({
      ...current,
      ids: graphNodes(root, [...current.ids, ...ids]),
      view: { ...current.view, hidden: current.view.hidden.filter((id) => !ids.includes(id)) },
    }));
    if (new Set([...state.ids, ...ids]).size > GRAPH_NODE_LIMIT)
      setNotice(
        `Only ${String(GRAPH_NODE_LIMIT)} transaction details can be loaded in one workspace. Additional connections remain discoverable.`
      );
  };
  const closeInspector = () => {
    view({ inspector: false });
    inspectorToggle.current?.focus();
  };
  const reveal = (ids: string[]) => {
    change((current) => {
      const expanded = { ...current.view.expanded };
      for (const branch of branches) {
        const last = branch.ids.reduce(
          (found, id, index) => (ids.includes(id) ? index : found),
          -1
        );
        if (last >= 0)
          expanded[branch.key] = Math.max(expanded[branch.key] ?? GRAPH_GROUP_SIZE, last + 1);
      }
      return {
        ids: graphNodes(root, [...current.ids, ...ids]),
        view: {
          ...current.view,
          hidden: current.view.hidden.filter((id) => !ids.includes(id)),
          expanded,
        },
      };
    });
  };
  const expand = (cluster: GraphCluster) => {
    const count = Math.min(GRAPH_NODE_LIMIT, cluster.ids.length, cluster.shown + GRAPH_GROUP_SIZE);
    if (
      state.ids.length >= GRAPH_NODE_LIMIT &&
      cluster.ids.slice(cluster.shown, count).some((id) => !state.ids.includes(id))
    ) {
      setNotice(
        'The workspace has reached its 240-transaction detail limit. Remove explored transactions, or select a connection and use Start here to explore a separate graph.'
      );
      return;
    }
    change((current) => ({
      ids: graphNodes(root, [...current.ids, ...cluster.ids.slice(0, count)]),
      view: { ...current.view, expanded: { ...current.view.expanded, [cluster.key]: count } },
    }));
  };
  const setCamera = useCallback(
    (viewport: GraphViewport) => {
      view({ viewport }, false);
    },
    [view]
  );
  const copyLink = async () => {
    const url = new URL(
      transactionGraphPath(root, state.ids, state.view),
      globalThis.location.origin
    );
    url.search = location.search;
    try {
      if (!(await copyTextToClipboard(url.href))) throw new Error('Clipboard unavailable');
      setNotice('Link copied. It restores this view using the destination node’s current data.');
    } catch {
      setNotice('The link could not be copied. You can copy it from the address bar.');
    }
  };
  const fullscreen = async () => {
    try {
      await (document.fullscreenElement
        ? document.exitFullscreen()
        : container.current?.requestFullscreen());
    } catch {
      setNotice('Fullscreen is unavailable in this browser.');
    }
  };
  const importView = async (file: File) => {
    if (file.size > 2_000_000) {
      setNotice('The view file exceeds the 2 MB limit.');
      return;
    }
    try {
      const parsed = snapshotViewSchema.parse(JSON.parse(await file.text()) as unknown);
      if (parsed.root === root) change(() => parsed.workspace);
      else
        void navigate(
          transactionGraphPath(parsed.root, parsed.workspace.ids, parsed.workspace.view)
        );
      setNotice(
        'View restored. Transaction data is read from this node; the exported historical values are not treated as live data.'
      );
    } catch {
      setNotice('This is not a supported transaction graph view.');
    }
  };
  const inspectEdge = (next: GraphEdge) => {
    if (next.from !== selected && next.to !== selected) select(next.to);
    setEdge(next);
    view({ inspector: true, panel: 'transaction' });
  };
  const filtered = search.trim()
    ? known.filter((id) => id.includes(search.trim().toLowerCase())).slice(0, 8)
    : [];
  return (
    <div
      ref={container}
      className="graph-workspace"
      data-mobile-tools={mobileToolsOpen}
      onKeyDown={(event) => {
        if ((event.target as HTMLElement).closest('input, textarea, select, [contenteditable]'))
          return;
        if ((event.ctrlKey || event.metaKey) && event.key.toLowerCase() === 'z') {
          event.preventDefault();
          if (event.shiftKey) workspace.redo();
          else workspace.undo();
        }
        if ((event.ctrlKey || event.metaKey) && event.key.toLowerCase() === 'y') {
          event.preventDefault();
          workspace.redo();
        }
        if (event.key === 'Escape') {
          const menu = event.currentTarget.querySelector<HTMLDetailsElement>('details[open]');
          if (menu) {
            menu.open = false;
            menu.querySelector('summary')?.focus();
          } else closeInspector();
        }
      }}
    >
      <header className="graph-workspace-header">
        <Link
          className="graph-tool graph-mobile-only graph-mobile-back"
          to={transactionPath(root)}
          aria-label="Back to transaction"
        >
          ←
        </Link>
        <div>
          <p className="graph-eyebrow">Transaction connections</p>
          <h1>Transaction graph</h1>
          <Link className="graph-root-link" to={transactionPath(root)} title={root}>
            {formatHash(root, 10)}
          </Link>
        </div>
        <button
          type="button"
          className="graph-tool graph-mobile-only"
          aria-label="Graph tools"
          aria-expanded={mobileToolsOpen}
          aria-controls="graph-actions graph-toolbar graph-status graph-canvas-tools"
          onClick={() => {
            if (mobileToolsOpen) {
              if (container.current) container.current.scrollTop = 0;
              const menu = container.current?.querySelector<HTMLDetailsElement>('details[open]');
              if (menu) menu.open = false;
            }
            setMobileToolsOpen(!mobileToolsOpen);
          }}
        >
          {mobileToolsOpen ? 'Done' : 'Tools'}
        </button>
        <div className="graph-header-actions" id="graph-actions">
          <Link className="graph-tool" to={transactionPath(root)}>
            Transaction details
          </Link>
          <SaveBookmarkButton
            target={{ kind: 'graph', txid: root, nodes: state.ids, view: state.view }}
            compact
          />
          <button
            type="button"
            className="graph-tool"
            onClick={() => {
              void copyLink();
            }}
          >
            Share view
          </button>
          <details
            className="graph-menu"
            onClick={(event) => {
              if ((event.target as Element).closest('button')) event.currentTarget.open = false;
            }}
          >
            <summary className="graph-tool">Export</summary>
            <div>
              <button
                type="button"
                onClick={() => {
                  const element =
                    container.current?.querySelector<SVGSVGElement>('[data-graph-canvas]');
                  if (element) {
                    downloadGraph(
                      exportGraphSvg(element),
                      'image/svg+xml',
                      `graph-${root.slice(0, 12)}.svg`
                    );
                    setNotice('Exported the currently visible graph as SVG.');
                  }
                }}
              >
                Visible graph · SVG
              </button>
              <button
                type="button"
                onClick={() => {
                  downloadGraph(
                    graphSnapshot(
                      root,
                      state,
                      [...model.data.values()],
                      {
                        checked: model.lookups.length,
                        total: model.points.length,
                        failed,
                      },
                      model.nodes.filter((node) => node.error).map((node) => node.txid)
                    ),
                    'application/json',
                    `graph-${root.slice(0, 12)}.json`
                  );
                  setNotice('Exported a timestamped snapshot and restorable view.');
                }}
              >
                Snapshot and view · JSON
              </button>
              <button
                type="button"
                onClick={() => {
                  fileInput.current?.click();
                }}
              >
                Open view from JSON
              </button>
            </div>
          </details>
          <input
            ref={fileInput}
            type="file"
            accept="application/json,.json"
            hidden
            aria-label="Import graph view"
            onChange={(event) => {
              const file = event.target.files?.[0];
              if (file) void importView(file);
              event.target.value = '';
            }}
          />
          {document.fullscreenEnabled && (
            <button
              type="button"
              className="graph-tool graph-fullscreen"
              onClick={() => {
                void fullscreen();
              }}
            >
              {isFullscreen ? 'Exit fullscreen' : 'Fullscreen'}
            </button>
          )}
        </div>
      </header>
      <div className="graph-workspace-toolbar" id="graph-toolbar">
        <div className="graph-tool-group" role="group" aria-label="Graph view">
          <button
            type="button"
            className="graph-tool"
            aria-pressed={state.view.mode === 'focus'}
            onClick={() => {
              view({ mode: 'focus', viewport: null });
            }}
          >
            Focus
          </button>
          <button
            type="button"
            className="graph-tool"
            aria-pressed={state.view.mode === 'overview'}
            onClick={() => {
              view({ mode: 'overview', viewport: null });
            }}
          >
            Overview
          </button>
        </div>
        <div className="graph-search">
          <input
            type="search"
            value={search}
            onChange={(event) => {
              setSearch(event.target.value);
            }}
            placeholder="Find a transaction…"
            aria-label="Find a transaction in this graph"
          />
          {search && (
            <div className="graph-search-results">
              {filtered.map((id) => (
                <button
                  type="button"
                  key={id}
                  onClick={() => {
                    select(id);
                  }}
                >
                  {formatHash(id, 12)}
                </button>
              ))}
              {filtered.length === 0 && <span>No matching discovered transactions.</span>}
            </div>
          )}
        </div>
        <div className="graph-tool-group graph-history">
          <button
            type="button"
            className="graph-tool"
            disabled={!workspace.canUndo}
            onClick={workspace.undo}
            title="Undo (Ctrl+Z)"
          >
            Undo
          </button>
          <button
            type="button"
            className="graph-tool"
            disabled={!workspace.canRedo}
            onClick={workspace.redo}
            title="Redo (Ctrl+Shift+Z)"
          >
            Redo
          </button>
          <button
            type="button"
            className="graph-tool"
            onClick={() => {
              view({ expanded: {}, viewport: null });
            }}
          >
            Collapse
          </button>
          <button
            type="button"
            className="graph-tool graph-inspector-toggle"
            ref={inspectorToggle}
            aria-controls="graph-inspector"
            aria-expanded={state.view.inspector}
            onClick={() => {
              if (!state.view.inspector) {
                if (container.current) container.current.scrollTop = 0;
                setMobileToolsOpen(false);
              }
              view({ inspector: !state.view.inspector });
            }}
          >
            {state.view.inspector ? 'Hide inspector' : 'Inspector'}
          </button>
        </div>
      </div>
      <div className="graph-workspace-status" id="graph-status">
        <span>
          {visible.ids.length} shown · {known.length} known · {state.ids.length} loaded
        </span>
        <button
          type="button"
          className="graph-status-button"
          aria-expanded={detailsOpen}
          aria-busy={busy}
          onClick={() => {
            setDetailsOpen(!detailsOpen);
          }}
        >
          {busy && <SpinnerIcon className="mr-2 h-3.5 w-3.5" />}
          {busy
            ? 'Updating…'
            : complete
              ? 'Connections checked'
              : state.view.autoDiscover
                ? 'Discovery incomplete'
                : 'Discovery paused'}{' '}
          <span aria-hidden="true">⌄</span>
        </button>
        <label>
          <input
            type="checkbox"
            checked={state.view.autoDiscover}
            onChange={(event) => {
              view({ autoDiscover: event.target.checked });
              if (!event.target.checked)
                void queryClient.cancelQueries({
                  queryKey: [endpoint, 'transaction-graph-discovery', selected],
                });
            }}
          />
          Automatically discover direct connections
        </label>
        <label className="graph-live">
          <input
            type="checkbox"
            checked={state.view.live}
            onChange={(event) => {
              view({ live: event.target.checked });
            }}
          />
          {!state.view.live
            ? 'Updates paused'
            : live.connected
              ? `Live · ${String(live.connected)} watched`
              : 'Polling · 30s'}
        </label>
        <button type="button" className="graph-tool" disabled={busy} onClick={model.refresh}>
          Refresh
        </button>
      </div>
      {detailsOpen && (
        <div className="graph-discovery-detail" role="status">
          <span>
            {checked} / {model.selected?.outputs?.length ?? 0} outputs checked ·{' '}
            {model.lookups.filter((item) => item.kind === 'input').length} input outpoints checked
            for competitors · {new Set([...parents, ...spenders, ...competitors]).size} direct
            transactions found.
          </span>
          {failed > 0 && <span>{failed} lookups failed. Retained results may be stale.</span>}
          {model.selected?.inputs === null && <span>Inputs unavailable.</span>}
          {model.selected?.outputs === null && <span>Outputs unavailable.</span>}
          {state.view.hidden.length > 0 && (
            <button
              type="button"
              className="graph-tool"
              onClick={() => {
                view({ hidden: [] });
              }}
            >
              Restore {state.view.hidden.length} hidden transactions
            </button>
          )}
          <button
            type="button"
            className="graph-tool"
            disabled={busy}
            onClick={() => {
              view({ autoDiscover: true });
              model.refresh();
            }}
          >
            {state.view.autoDiscover ? 'Retry discovery' : 'Resume discovery'}
          </button>
          <button
            type="button"
            className="graph-tool"
            onClick={() => {
              change(() => ({ ids: [root], view: defaultGraphView(root) }));
              setEdge(undefined);
            }}
          >
            Reset graph
          </button>
          <span>
            Discovery checks every selected output. Collapsed branches are counted, not discarded.
            Live output watches are limited to 24; archive queries continue to include other known
            competitors.
          </span>
        </div>
      )}
      {(notice ||
        workspace.storageError ||
        errors > 0 ||
        displayedEdges.total > displayedEdges.edges.length) && (
        <div className="graph-notice" role="status">
          <span>
            {notice ||
              (workspace.storageError
                ? 'This view could not be saved on this device. Share or export it before leaving.'
                : errors
                  ? `${String(errors)} transaction reads failed. Retained data is marked stale; select a transaction to retry.`
                  : `${String(displayedEdges.edges.length)} of ${String(displayedEdges.total)} connections are drawn. Narrow the selection to inspect the remaining connections.`)}
          </span>
          {notice && (
            <button
              type="button"
              aria-label="Dismiss message"
              onClick={() => {
                setNotice('');
              }}
            >
              ×
            </button>
          )}
        </div>
      )}
      <div className={`graph-workspace-body ${state.view.inspector ? 'graph-inspector-open' : ''}`}>
        <TransactionGraph
          root={root}
          nodes={displayedNodes}
          edges={displayedEdges.edges}
          selected={selected}
          selectedEdge={edge?.id}
          clusters={visible.clusters}
          viewport={state.view.viewport}
          amounts={state.view.amounts}
          onView={setCamera}
          onSelect={select}
          onSelectEdge={inspectEdge}
          onExpand={expand}
          onAmounts={(amounts) => {
            view({ amounts });
          }}
        />
        {state.view.inspector && (
          <aside
            id="graph-inspector"
            className="graph-inspector"
            aria-label="Transaction inspector"
          >
            <div className="graph-inspector-heading">
              <h2>
                {state.view.panel === 'transaction'
                  ? 'Selected transaction'
                  : state.view.panel === 'conflicts'
                    ? 'Competing spends'
                    : state.view.panel === 'package'
                      ? 'Dependencies'
                      : 'Observed activity'}
              </h2>
              <button
                type="button"
                className="graph-tool"
                aria-label="Close inspector"
                onClick={closeInspector}
              >
                ×
              </button>
            </div>
            <div className="graph-panel-tabs" role="group" aria-label="Inspector view">
              {(['transaction', 'conflicts', 'package', 'activity'] as const).map((panel) => (
                <button
                  type="button"
                  key={panel}
                  aria-pressed={state.view.panel === panel}
                  onClick={() => {
                    view({ panel });
                  }}
                >
                  {panel === 'transaction'
                    ? 'Details'
                    : panel === 'conflicts'
                      ? `Conflicts${conflictCount ? ` (${String(conflictCount)})` : ''}`
                      : panel === 'package'
                        ? 'Package'
                        : 'Activity'}
                </button>
              ))}
            </div>
            <div className="graph-inspector-content">
              <div className="graph-selected-id">
                <Link to={transactionPath(selected)}>{formatHash(selected, 12)}</Link>
                <CopyButton value={selected} label="Copy selected transaction ID" />
              </div>
              {state.view.panel === 'transaction' && (
                <>
                  {edge && (
                    <div className="graph-connection-detail">
                      <strong>Spending connection</strong>
                      <Link to={transactionOutputPath(edge.from, edge.output)}>
                        Output {edge.output} · {formatHash(edge.from, 6)}
                      </Link>
                      <p>
                        Spent output:{' '}
                        {edge.value === undefined ? 'unavailable' : formatSats(edge.value)}
                      </p>
                      <Link to={transactionInputPath(edge.to, edge.input)}>
                        Input {edge.input} · {formatHash(edge.to, 6)}
                      </Link>
                      <button
                        type="button"
                        className="graph-tool"
                        onClick={() => {
                          view({ panel: 'conflicts' });
                        }}
                      >
                        Compare competing spends
                      </button>
                    </div>
                  )}
                  {model.selectedQuery.isPending && <Spinner label="Loading transaction…" />}
                  {model.selectedQuery.isError && (
                    <div className="graph-notice" role="alert">
                      <span>
                        {model.selected
                          ? 'The last update failed; retained transaction data is stale.'
                          : 'Transaction unavailable. The node may not have its data.'}
                      </span>
                      <button
                        type="button"
                        className="graph-tool"
                        onClick={() => {
                          void model.selectedQuery.refetch();
                        }}
                      >
                        Retry transaction
                      </button>
                    </div>
                  )}
                  {model.selected && (
                    <TransactionInspector
                      key={selected}
                      tx={model.selected}
                      endpoint={endpoint}
                      ids={state.ids}
                      add={reveal}
                      select={select}
                      queue={model.queue}
                      live={state.view.live}
                      refresh={() => {
                        void model.selectedQuery.refetch();
                      }}
                    />
                  )}
                </>
              )}
              {state.view.panel === 'conflicts' && (
                <GraphConflicts
                  key={selected}
                  lookups={conflicts}
                  transactions={model.data}
                  stale={new Set(model.nodes.filter((node) => node.error).map((node) => node.txid))}
                  selected={selected}
                  complete={complete}
                  onSelect={select}
                  onLoad={add}
                />
              )}
              {state.view.panel === 'package' && (
                <GraphPackagePanel
                  key={selected}
                  selected={selected}
                  transaction={model.load}
                  spenders={(id, index, signal) =>
                    model.queue(() => fetchGraphSpenders(endpoint, id, index, signal), signal)
                  }
                  onAdd={add}
                  onSelect={select}
                />
              )}
              {state.view.panel === 'activity' && (
                <div className="graph-panel-stack">
                  <p className="graph-help">
                    Changes observed while this graph is open. This is not a historical node log.
                    Background or disconnected periods can contain gaps.
                  </p>
                  <button
                    type="button"
                    className="graph-tool"
                    disabled={!live.activity.length}
                    onClick={live.clearActivity}
                  >
                    Clear activity
                  </button>
                  {live.activity.length === 0 && (
                    <p className="graph-empty">No changes observed yet.</p>
                  )}
                  <ol className="graph-activity">
                    {live.activity.map((item) => (
                      <li key={item.id}>
                        <time dateTime={new Date(item.time).toISOString()}>
                          {new Date(item.time).toLocaleTimeString()}
                        </time>
                        <strong>{item.title}</strong>
                        <p>{item.body}</p>
                      </li>
                    ))}
                  </ol>
                </div>
              )}
              <div className="graph-inspector-actions">
                <Link className="graph-tool" to={transactionGraphPath(selected)}>
                  Start here
                </Link>
                {selected !== root && (
                  <button
                    type="button"
                    className="graph-tool"
                    onClick={() => {
                      change((current) => ({
                        ids: current.ids.filter((id) => id !== selected),
                        view: {
                          ...current.view,
                          hidden: [...new Set([...current.view.hidden, selected])],
                          selected: root,
                          viewport: null,
                        },
                      }));
                      setEdge(undefined);
                    }}
                  >
                    Remove from graph
                  </button>
                )}
              </div>
            </div>
          </aside>
        )}
      </div>
      <p className="graph-semantics">
        Connections identify spent outputs, not ownership or particular input funds flowing to
        destination outputs. Missing connections do not establish that an output is unspent.
      </p>
    </div>
  );
}
