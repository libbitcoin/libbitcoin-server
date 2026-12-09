import { useCallback, useEffect, useId, useMemo, useRef, useState } from 'react';
import type { GraphTransaction } from '@/lib/api/transaction-graph';
import { formatHash, formatNumber, formatSats } from '@/lib/utils/format';
import { HEADER_ACTION } from '@/lib/utils/styles';
import {
  GRAPH_CARD_HEIGHT,
  GRAPH_CARD_WIDTH,
  GRAPH_OUTPUT_SPACING,
  GRAPH_OUTPUT_WIDTH,
  formatGraphFeeRate,
  graphOutputGroups,
  layoutGraph,
  type GraphEdge,
} from '@/lib/utils/transaction-graph';

export interface GraphNodeView {
  txid: string;
  data?: GraphTransaction;
  error: boolean;
}

const WIDTH = 1000;
const HEIGHT = 650;
const MIN_ZOOM = 0.08;
const MAX_ZOOM = 2.5;
const initialView = {
  x: WIDTH / 2 - GRAPH_CARD_WIDTH / 2,
  y: HEIGHT / 2 - GRAPH_CARD_HEIGHT / 2,
  zoom: 1,
};

export function TransactionGraph({
  root,
  nodes,
  edges,
  selected,
  selectedEdge,
  autoFit = false,
  onSelect,
  onSelectEdge,
}: {
  root: string;
  nodes: GraphNodeView[];
  edges: GraphEdge[];
  selected: string;
  selectedEdge?: string;
  autoFit?: boolean;
  onSelect: (txid: string) => void;
  onSelectEdge: (edge: GraphEdge) => void;
}) {
  const marker = useId();
  const svg = useRef<SVGSVGElement>(null);
  const drag = useRef<{ pointer: number; x: number; y: number; moved: boolean } | null>(null);
  const adjustedView = useRef(false);
  const [view, setView] = useState(initialView);
  const [showAmounts, setShowAmounts] = useState(false);
  const [size, setSize] = useState({ width: 1000, height: 650 });
  const { width: WIDTH, height: HEIGHT } = size;
  useEffect(() => {
    if (!svg.current || typeof ResizeObserver === 'undefined') return;
    let previous = { width: 1000, height: 650 };
    const observer = new ResizeObserver(([entry]) => {
      const { width, height } = entry.contentRect;
      if (width <= 0 || height <= 0) return;
      const dx = (width - previous.width) / 2;
      const dy = (height - previous.height) / 2;
      previous = { width, height };
      setSize(previous);
      setView((current) => ({ ...current, x: current.x + dx, y: current.y + dy }));
    });
    observer.observe(svg.current);
    return () => {
      observer.disconnect();
    };
  }, []);
  const positions = useMemo(
    () =>
      layoutGraph(
        nodes.map((node) => node.txid),
        edges,
        root
      ),
    [nodes, edges, root]
  );
  const connections = useMemo(() => {
    const groups = graphOutputGroups(edges);
    const outgoing = new Map<string, typeof groups>();
    const incoming = new Map<string, GraphEdge[]>();
    for (const group of groups)
      outgoing.set(group.from, [...(outgoing.get(group.from) ?? []), group]);
    for (const edge of edges) {
      incoming.set(edge.to, [...(incoming.get(edge.to) ?? []), edge]);
    }
    return groups.flatMap((group) => {
      const point = positions.get(group.from);
      if (!point) return [];
      const siblings = outgoing.get(group.from) ?? [];
      const index = siblings.indexOf(group);
      const source = {
        x: point.x + GRAPH_CARD_WIDTH,
        y: point.y + 15 + ((index + 0.5) / siblings.length) * (GRAPH_CARD_HEIGHT - 30),
      };
      const competing = group.spenders.length > 1;
      const labeled = competing || showAmounts;
      const height = showAmounts ? (competing ? 78 : 64) : 50;
      const x = source.x + 24;
      const y =
        point.y +
        GRAPH_CARD_HEIGHT / 2 +
        (index - (siblings.length - 1) / 2) * GRAPH_OUTPUT_SPACING;
      return [
        {
          ...group,
          source,
          x,
          y,
          height,
          competing,
          labeled,
          branches: group.edges.flatMap((edge) => {
            const to = positions.get(edge.to);
            if (!to) return [];
            const ports = incoming.get(edge.to) ?? [];
            const start = labeled ? { x: x + GRAPH_OUTPUT_WIDTH, y } : source;
            const end =
              to.y + 15 + ((ports.indexOf(edge) + 0.5) / ports.length) * (GRAPH_CARD_HEIGHT - 30);
            const bend = Math.max(30, (to.x - start.x) / 2);
            return [
              {
                edge,
                path: `M ${String(start.x)} ${String(start.y)} C ${String(start.x + bend)} ${String(start.y)}, ${String(to.x - bend)} ${String(end)}, ${String(to.x)} ${String(end)}`,
              },
            ];
          }),
        },
      ];
    });
  }, [edges, positions, showAmounts]);
  const zoom = (factor: number) => {
    adjustedView.current = true;
    setView((current) => {
      const next = Math.min(MAX_ZOOM, Math.max(MIN_ZOOM, current.zoom * factor));
      return {
        zoom: next,
        x: WIDTH / 2 - ((WIDTH / 2 - current.x) * next) / current.zoom,
        y: HEIGHT / 2 - ((HEIGHT / 2 - current.y) * next) / current.zoom,
      };
    });
  };
  const center = () => {
    adjustedView.current = true;
    const point = positions.get(selected) ?? { x: 0, y: 0 };
    setView((current) => ({
      ...current,
      x: WIDTH / 2 - (point.x + GRAPH_CARD_WIDTH / 2) * current.zoom,
      y: HEIGHT / 2 - (point.y + GRAPH_CARD_HEIGHT / 2) * current.zoom,
    }));
  };
  const fit = useCallback(() => {
    const points = [...positions.values()];
    const left = Math.min(...points.map((point) => point.x));
    const top = Math.min(
      ...points.map((point) => point.y),
      ...connections.map((group) => group.y - group.height / 2)
    );
    const right = Math.max(...points.map((point) => point.x)) + GRAPH_CARD_WIDTH;
    const bottom = Math.max(
      ...points.map((point) => point.y + GRAPH_CARD_HEIGHT),
      ...connections.map((group) => group.y + group.height / 2)
    );
    const scale = Math.min(1.3, (WIDTH - 100) / (right - left), (HEIGHT - 100) / (bottom - top));
    setView({
      zoom: scale,
      x: (WIDTH - (left + right) * scale) / 2,
      y: (HEIGHT - (top + bottom) * scale) / 2,
    });
  }, [positions, connections, WIDTH, HEIGHT]);
  useEffect(() => {
    // Follow asynchronous layout changes until the user takes control of the viewport.
    // eslint-disable-next-line react-you-might-not-need-an-effect/no-event-handler
    if (autoFit && !adjustedView.current) fit();
  }, [autoFit, fit]);
  return (
    <div className="border-accent/25 bg-background relative min-w-0 overflow-hidden rounded-xl border">
      <div className="border-accent/20 bg-surface/90 flex flex-wrap items-center justify-between gap-2 border-b p-3">
        <span className="text-textMuted text-xs">Inputs → transactions → spenders</span>
        <div className="flex flex-wrap items-center gap-2">
          <label className="text-textMuted flex cursor-pointer items-center gap-2 text-xs">
            <input
              type="checkbox"
              className="accent-accent"
              checked={showAmounts}
              onChange={(event) => {
                setShowAmounts(event.target.checked);
              }}
            />
            Spent-output amounts
          </label>
          <button
            type="button"
            className={HEADER_ACTION}
            onClick={() => {
              zoom(1 / 1.25);
            }}
            aria-label="Zoom out"
          >
            −
          </button>
          <span className="text-textMuted w-10 text-center text-xs">
            {Math.round(view.zoom * 100)}%
          </span>
          <button
            type="button"
            className={HEADER_ACTION}
            onClick={() => {
              zoom(1.25);
            }}
            aria-label="Zoom in"
          >
            +
          </button>
          <button
            type="button"
            className={HEADER_ACTION}
            onClick={() => {
              adjustedView.current = false;
              fit();
            }}
          >
            Fit graph
          </button>
          <button type="button" className={HEADER_ACTION} onClick={center}>
            Center selected
          </button>
        </div>
      </div>
      <svg
        ref={svg}
        viewBox={`0 0 ${String(WIDTH)} ${String(HEIGHT)}`}
        role="group"
        aria-label="Transaction graph. Drag to pan; use plus and minus to zoom. Arrow keys pan the view."
        tabIndex={0}
        className="transaction-graph block h-[440px] w-full touch-none select-none lg:h-[650px]"
        onPointerDown={(event) => {
          if (event.button !== 0) return;
          drag.current = {
            pointer: event.pointerId,
            x: event.clientX,
            y: event.clientY,
            moved: false,
          };
        }}
        onPointerMove={(event) => {
          const current = drag.current;
          if (!current || current.pointer !== event.pointerId) return;
          const dx = event.clientX - current.x;
          const dy = event.clientY - current.y;
          if (!current.moved && Math.abs(dx) + Math.abs(dy) < 4) return;
          current.moved = true;
          adjustedView.current = true;
          event.currentTarget.setPointerCapture(event.pointerId);
          const rect = event.currentTarget.getBoundingClientRect();
          const scale = Math.min(rect.width / WIDTH, rect.height / HEIGHT);
          if (scale > 0)
            setView((value) => ({ ...value, x: value.x + dx / scale, y: value.y + dy / scale }));
          current.x = event.clientX;
          current.y = event.clientY;
        }}
        onPointerUp={(event) => {
          if (event.currentTarget.hasPointerCapture(event.pointerId))
            event.currentTarget.releasePointerCapture(event.pointerId);
          if (drag.current) drag.current.pointer = -1;
          // Keep the moved flag through the following click so dragging cannot select a card.
        }}
        onPointerCancel={() => {
          drag.current = null;
        }}
        onLostPointerCapture={() => {
          if (drag.current) drag.current.pointer = -1;
        }}
        onClickCapture={(event) => {
          if (drag.current?.moved) {
            event.stopPropagation();
            drag.current = null;
          }
        }}
        onKeyDown={(event) => {
          const delta: Record<string, [number, number]> = {
            ArrowLeft: [60, 0],
            ArrowRight: [-60, 0],
            ArrowUp: [0, 60],
            ArrowDown: [0, -60],
          };
          if (event.key === '+' || event.key === '=') {
            event.preventDefault();
            zoom(1.25);
          } else if (event.key === '-') {
            event.preventDefault();
            zoom(1 / 1.25);
          } else if (Object.hasOwn(delta, event.key)) {
            adjustedView.current = true;
            event.preventDefault();
            const [x, y] = delta[event.key];
            setView((value) => ({ ...value, x: value.x + x, y: value.y + y }));
          }
        }}
      >
        <defs>
          <pattern id={`${marker}-grid`} width="28" height="28" patternUnits="userSpaceOnUse">
            <circle cx="1" cy="1" r="1" fill="var(--chart-grid)" />
          </pattern>
          <marker
            id={marker}
            viewBox="0 0 10 10"
            refX="9"
            refY="5"
            markerWidth="7"
            markerHeight="7"
            orient="auto-start-reverse"
          >
            <path d="M 0 0 L 10 5 L 0 10 z" fill="var(--theme-accent)" />
          </marker>
        </defs>
        <rect width={WIDTH} height={HEIGHT} fill={`url(#${marker}-grid)`} />
        <g transform={`translate(${String(view.x)} ${String(view.y)}) scale(${String(view.zoom)})`}>
          {connections.flatMap((group) =>
            group.branches.map(({ edge, path }) => (
              <g
                key={edge.id}
                role="button"
                tabIndex={0}
                aria-label={`Inspect output ${String(edge.output)} of ${formatHash(edge.from, 4)} to input ${String(edge.input)} of ${formatHash(edge.to, 4)}`}
                className={`graph-edge ${selectedEdge === edge.id ? 'graph-edge-selected' : ''}`}
                onClick={() => {
                  onSelectEdge(edge);
                }}
                onKeyDown={(event) => {
                  if (event.key === 'Enter' || event.key === ' ') {
                    event.preventDefault();
                    onSelectEdge(edge);
                  }
                }}
              >
                <title>{`Output ${String(edge.output)} → input ${String(edge.input)} · Spent output: ${edge.value === undefined ? 'unavailable' : formatSats(edge.value)}${group.competing ? ' · Competing spends' : ''}`}</title>
                <path d={path} fill="none" stroke="transparent" strokeWidth="18" />
                <path
                  className="graph-edge-line"
                  d={path}
                  fill="none"
                  markerEnd={`url(#${marker})`}
                />
              </g>
            ))
          )}
          {connections
            .filter((group) => group.labeled)
            .map((group) => (
              <g
                key={group.id}
                role="button"
                tabIndex={0}
                aria-label={`Inspect ${group.competing ? 'competing spends for' : 'spent'} output ${String(group.output)} of ${group.from}`}
                className={`graph-output graph-edge ${group.competing ? 'graph-competing' : ''} ${group.edges.some((edge) => edge.id === selectedEdge) ? 'graph-edge-selected' : ''}`}
                onClick={() => {
                  onSelectEdge(group.edges[0]);
                }}
                onKeyDown={(event) => {
                  if (event.key === 'Enter' || event.key === ' ') {
                    event.preventDefault();
                    onSelectEdge(group.edges[0]);
                  }
                }}
                onFocus={() => {
                  if (
                    group.x * view.zoom + view.x < 0 ||
                    (group.x + GRAPH_OUTPUT_WIDTH) * view.zoom + view.x > WIDTH ||
                    (group.y - group.height / 2) * view.zoom + view.y < 0 ||
                    (group.y + group.height / 2) * view.zoom + view.y > HEIGHT
                  ) {
                    adjustedView.current = true;
                    setView((current) => ({
                      ...current,
                      x: WIDTH / 2 - (group.x + GRAPH_OUTPUT_WIDTH / 2) * current.zoom,
                      y: HEIGHT / 2 - group.y * current.zoom,
                    }));
                  }
                }}
              >
                <title>{`${group.from}:${String(group.output)} · ${String(group.spenders.length)} spending transactions shown`}</title>
                <path
                  className="graph-edge-line"
                  d={`M ${String(group.source.x)} ${String(group.source.y)} L ${String(group.x)} ${String(group.y)}`}
                  fill="none"
                />
                <g
                  transform={`translate(${String(group.x)} ${String(group.y - group.height / 2)})`}
                >
                  <rect
                    className="graph-output-card"
                    width={GRAPH_OUTPUT_WIDTH}
                    height={group.height}
                    rx="8"
                  />
                  <text className="graph-output-heading" x="12" y="19">
                    {group.competing
                      ? `Competing spends · ${String(group.spenders.length)}`
                      : `Output ${String(group.output)}`}
                  </text>
                  {group.competing && (
                    <text className="graph-label" x="12" y="35">
                      Output {group.output} · same spent output
                    </text>
                  )}
                  {showAmounts && (
                    <>
                      <text className="graph-label" x="12" y={group.competing ? 53 : 39}>
                        Spent output:
                      </text>
                      <text className="graph-output-amount" x="12" y={group.competing ? 69 : 55}>
                        {group.value === undefined ? 'Unavailable' : formatSats(group.value)}
                      </text>
                    </>
                  )}
                </g>
              </g>
            ))}
          {nodes.map((node) => {
            const point = positions.get(node.txid);
            if (!point) return null;
            const status = node.data?.status ?? (node.error ? 'unavailable' : 'loading');
            return (
              <g
                key={node.txid}
                transform={`translate(${String(point.x)} ${String(point.y)})`}
                className={`graph-node graph-${status} ${selected === node.txid ? 'graph-node-selected' : ''}`}
                role="button"
                tabIndex={0}
                aria-pressed={selected === node.txid}
                aria-label={`Select transaction ${node.txid}, ${status}`}
                onClick={() => {
                  onSelect(node.txid);
                }}
                onFocus={() => {
                  const rect = svg.current?.getBoundingClientRect();
                  if (!rect) return;
                  // Keyboard focus should never disappear outside a panned viewport.
                  if (
                    point.x * view.zoom + view.x < 0 ||
                    (point.x + GRAPH_CARD_WIDTH) * view.zoom + view.x > WIDTH ||
                    point.y * view.zoom + view.y < 0 ||
                    (point.y + GRAPH_CARD_HEIGHT) * view.zoom + view.y > HEIGHT
                  ) {
                    adjustedView.current = true;
                    setView((value) => ({
                      ...value,
                      x: WIDTH / 2 - (point.x + GRAPH_CARD_WIDTH / 2) * value.zoom,
                      y: HEIGHT / 2 - (point.y + GRAPH_CARD_HEIGHT / 2) * value.zoom,
                    }));
                  }
                }}
                onKeyDown={(event) => {
                  if (event.key === 'Enter' || event.key === ' ') {
                    event.preventDefault();
                    onSelect(node.txid);
                  }
                }}
              >
                <title>{node.txid}</title>
                <rect
                  className="graph-card"
                  width={GRAPH_CARD_WIDTH}
                  height={GRAPH_CARD_HEIGHT}
                  rx="12"
                />
                <circle className="graph-status-dot" cx="18" cy="21" r="4" />
                <text x="30" y="25" className="graph-label">
                  {status}
                  {node.error && node.data ? ' · stale' : ''}
                </text>
                {node.txid === root && (
                  <text x="203" y="25" textAnchor="end" className="graph-label">
                    ROOT
                  </text>
                )}
                <text x="16" y="51" className="graph-hash">
                  {formatHash(node.txid, 8)}
                </text>
                <text x="16" y="76" className="graph-label">
                  {node.data
                    ? node.data.coinbase
                      ? 'Coinbase'
                      : `${formatNumber(node.data.virtual)} vB`
                    : node.error
                      ? 'Select to retry'
                      : 'Loading transaction…'}
                </text>
                {node.data && (
                  <text x="203" y="76" textAnchor="end" className="graph-label">
                    {node.data.height === undefined
                      ? `${String(node.data.outputs?.length ?? '?')} outputs`
                      : `Block ${formatNumber(node.data.height)}`}
                  </text>
                )}
                {node.data && !node.data.coinbase && (
                  <text x="16" y="101" className="graph-label">
                    Fee rate · {formatGraphFeeRate(node.data)}
                  </text>
                )}
              </g>
            );
          })}
        </g>
      </svg>
      <p className="text-textMuted border-accent/20 border-t px-3 py-2 text-xs">
        Drag to pan · select a transaction or connection · use Fit graph to see all connections
      </p>
    </div>
  );
}
