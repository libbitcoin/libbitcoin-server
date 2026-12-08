import { useEffect, useId, useMemo, useRef, useState } from 'react';
import type { GraphTransaction } from '@/lib/api/transaction-graph';
import { formatHash, formatNumber, formatSats } from '@/lib/utils/format';
import { HEADER_ACTION } from '@/lib/utils/styles';
import {
  GRAPH_CARD_HEIGHT,
  GRAPH_CARD_WIDTH,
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
  onSelect,
  onSelectEdge,
}: {
  root: string;
  nodes: GraphNodeView[];
  edges: GraphEdge[];
  selected: string;
  selectedEdge?: string;
  onSelect: (txid: string) => void;
  onSelectEdge: (edge: GraphEdge) => void;
}) {
  const marker = useId();
  const svg = useRef<SVGSVGElement>(null);
  const drag = useRef<{ pointer: number; x: number; y: number; moved: boolean } | null>(null);
  const [view, setView] = useState(initialView);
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
  const ports = useMemo(() => {
    const outgoing = new Map<string, GraphEdge[]>();
    const incoming = new Map<string, GraphEdge[]>();
    for (const edge of edges) {
      outgoing.set(edge.from, [...(outgoing.get(edge.from) ?? []), edge]);
      incoming.set(edge.to, [...(incoming.get(edge.to) ?? []), edge]);
    }
    const result = new Map<string, { from: number; to: number }>();
    for (const edge of edges) {
      const start = outgoing.get(edge.from) ?? [];
      const end = incoming.get(edge.to) ?? [];
      result.set(edge.id, {
        from: 15 + ((start.indexOf(edge) + 0.5) / start.length) * (GRAPH_CARD_HEIGHT - 30),
        to: 15 + ((end.indexOf(edge) + 0.5) / end.length) * (GRAPH_CARD_HEIGHT - 30),
      });
    }
    return result;
  }, [edges]);
  const zoom = (factor: number) => {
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
    const point = positions.get(selected) ?? { x: 0, y: 0 };
    setView((current) => ({
      ...current,
      x: WIDTH / 2 - (point.x + GRAPH_CARD_WIDTH / 2) * current.zoom,
      y: HEIGHT / 2 - (point.y + GRAPH_CARD_HEIGHT / 2) * current.zoom,
    }));
  };
  const fit = () => {
    const points = [...positions.values()];
    const left = Math.min(...points.map((point) => point.x));
    const top = Math.min(...points.map((point) => point.y));
    const right = Math.max(...points.map((point) => point.x)) + GRAPH_CARD_WIDTH;
    const bottom = Math.max(...points.map((point) => point.y)) + GRAPH_CARD_HEIGHT;
    const scale = Math.min(1.3, (WIDTH - 100) / (right - left), (HEIGHT - 100) / (bottom - top));
    setView({
      zoom: scale,
      x: (WIDTH - (left + right) * scale) / 2,
      y: (HEIGHT - (top + bottom) * scale) / 2,
    });
  };
  return (
    <div className="border-accent/25 bg-background relative min-w-0 overflow-hidden rounded-xl border">
      <div className="border-accent/20 bg-surface/90 flex flex-wrap items-center justify-between gap-2 border-b p-3">
        <span className="text-textMuted text-xs">Inputs → transactions → spenders</span>
        <div className="flex flex-wrap items-center gap-2">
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
          <button type="button" className={HEADER_ACTION} onClick={fit}>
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
          {edges.map((edge) => {
            const from = positions.get(edge.from);
            const to = positions.get(edge.to);
            if (!from || !to) return null;
            const x = from.x + GRAPH_CARD_WIDTH;
            const port = ports.get(edge.id);
            const y = from.y + (port?.from ?? GRAPH_CARD_HEIGHT / 2);
            const end = to.y + (port?.to ?? GRAPH_CARD_HEIGHT / 2);
            const bend = Math.max(60, (to.x - x) / 2);
            const path = `M ${String(x)} ${String(y)} C ${String(x + bend)} ${String(y)}, ${String(to.x - bend)} ${String(end)}, ${String(to.x)} ${String(end)}`;
            return (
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
                <title>{`Output ${String(edge.output)} → input ${String(edge.input)} · ${formatSats(edge.value)}`}</title>
                <path d={path} fill="none" stroke="transparent" strokeWidth="18" />
                <path
                  className="graph-edge-line"
                  d={path}
                  fill="none"
                  markerEnd={`url(#${marker})`}
                />
              </g>
            );
          })}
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
              </g>
            );
          })}
        </g>
      </svg>
      <p className="text-textMuted border-accent/20 border-t px-3 py-2 text-xs">
        Drag to pan · select a transaction or connection · use Fit graph after expanding
      </p>
    </div>
  );
}
