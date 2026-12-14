import { useCallback, useEffect, useId, useLayoutEffect, useMemo, useRef, useState } from 'react';
import { SvgSpinnerIcon } from '@/components/spinner';
import type { GraphTransaction } from '@/lib/api/transaction-graph';
import {
  GRAPH_MAX_ZOOM,
  GRAPH_MIN_ZOOM,
  connectedGraph,
  type GraphCluster,
  type GraphViewport,
} from '@/lib/graph-workspace';
import { formatHash, formatNumber, formatSats, formatVirtualSize } from '@/lib/utils/format';
import {
  GRAPH_CARD_HEIGHT as H,
  GRAPH_CARD_WIDTH as W,
  formatGraphFeeRate,
  graphOutputGroups,
  layoutGraph,
  type GraphEdge,
} from '@/lib/utils/transaction-graph';

export interface GraphNodeView {
  txid: string;
  data?: GraphTransaction;
  error: boolean;
  failure?: string;
}
const clampZoom = (value: number) => Math.min(GRAPH_MAX_ZOOM, Math.max(GRAPH_MIN_ZOOM, value));
const initialCamera = { x: 100, y: 200, zoom: 1, width: 1000, height: 650 };

export function TransactionGraph({
  root,
  nodes,
  edges,
  selected,
  selectedEdge,
  clusters,
  viewport,
  amounts,
  onView,
  onSelect,
  onSelectEdge,
  onExpand,
  onAmounts,
}: {
  root: string;
  nodes: GraphNodeView[];
  edges: GraphEdge[];
  selected: string;
  selectedEdge?: string;
  clusters: GraphCluster[];
  viewport: GraphViewport | null;
  amounts: boolean;
  onView: (view: GraphViewport) => void;
  onSelect: (id: string) => void;
  onSelectEdge: (edge: GraphEdge) => void;
  onExpand: (cluster: GraphCluster) => void;
  onAmounts: (value: boolean) => void;
}) {
  const marker = useId();
  const svg = useRef<SVGSVGElement>(null);
  const [camera, setCamera] = useState(viewport ?? initialCamera);
  const current = useRef(camera);
  const update = useRef(onView);
  const reported = useRef(viewport);
  const focused = useRef(selected);
  useLayoutEffect(() => {
    update.current = onView;
  }, [onView]);
  const adjusted = useRef(Boolean(viewport));
  const frame = useRef<number | undefined>(undefined);
  const persist = useRef<ReturnType<typeof setTimeout> | undefined>(undefined);
  const pointers = useRef(new Map<number, { x: number; y: number }>());
  const dragged = useRef(false);
  const clusterId = (cluster: GraphCluster) => `group:${cluster.key}`;
  const positions = useMemo(() => {
    const ids = [
      ...nodes.map((node) => node.txid),
      ...clusters.map((cluster) => clusterId(cluster)),
    ];
    const virtual: GraphEdge[] = clusters.map((cluster, index) => ({
      id: clusterId(cluster),
      from: cluster.kind === 'parents' ? clusterId(cluster) : selected,
      to: cluster.kind === 'parents' ? selected : clusterId(cluster),
      output: -1 - index,
      input: -1,
    }));
    const result = layoutGraph(ids, [...edges, ...virtual], selected, amounts, true);
    const selectedPoint = result.get(selected);
    if (selectedPoint) {
      for (const cluster of clusters.filter(
        (item) => item.kind === 'competitors' || item.kind === 'other'
      )) {
        const column = [...result.entries()].filter(
          ([id, point]) => !id.startsWith('group:') && point.x === selectedPoint.x
        );
        const bottom = Math.max(...column.map(([, point]) => point.y + H), selectedPoint.y + H);
        result.set(clusterId(cluster), {
          x: selectedPoint.x,
          y: bottom + 45 + (cluster.kind === 'other' ? H + 45 : 0),
        });
      }
    }
    const origin = result.get(selected)?.y ?? 0;
    for (const point of result.values()) point.y -= origin;
    return result;
  }, [nodes, edges, clusters, selected, amounts]);
  const groups = useMemo(() => graphOutputGroups(edges), [edges]);
  const related = useMemo(() => {
    const result = connectedGraph(selected, edges);
    for (const group of groups)
      if (group.spenders.includes(selected)) {
        for (const id of group.spenders) result.add(id);
      }
    return result;
  }, [selected, edges, groups]);
  const bounds = useMemo(() => {
    const values = [...positions.values()];
    const labels = groups
      .filter((group) => amounts || group.spenders.length > 1)
      .flatMap((group) => {
        const point = positions.get(group.from);
        if (!point) return [];
        const siblings = groups.filter(
          (item) => item.from === group.from && (amounts || item.spenders.length > 1)
        );
        const y = point.y + H / 2 + (siblings.indexOf(group) - (siblings.length - 1) / 2) * 64;
        return [
          { x: point.x + W + 28, y: y - 25 },
          { x: point.x + W + 233, y: y + 25 },
        ];
      });
    return {
      left: Math.min(0, ...values.map((point) => point.x)) - 35,
      top: Math.min(0, ...values.map((point) => point.y), ...labels.map((point) => point.y)) - 45,
      right:
        Math.max(W, ...values.map((point) => point.x + W), ...labels.map((point) => point.x)) + 35,
      bottom:
        Math.max(H, ...values.map((point) => point.y + H), ...labels.map((point) => point.y)) + 45,
    };
  }, [positions, groups, amounts]);
  const commit = useCallback((value: GraphViewport, user = true) => {
    if (user) adjusted.current = true;
    current.current = { ...value, zoom: clampZoom(value.zoom) };
    if (frame.current !== undefined) cancelAnimationFrame(frame.current);
    frame.current = requestAnimationFrame(() => {
      frame.current = undefined;
      setCamera(current.current);
    });
    if (persist.current !== undefined) clearTimeout(persist.current);
    persist.current = setTimeout(() => {
      reported.current = current.current;
      update.current(current.current);
    }, 250);
  }, []);
  const center = useCallback(
    (id = selected, zoom = current.current.zoom) => {
      const point = positions.get(id) ?? { x: 0, y: 0 };
      const value = current.current;
      commit({
        ...value,
        zoom,
        x: value.width / 2 - (point.x + W / 2) * zoom,
        y: value.height / 2 - (point.y + H / 2) * zoom,
      });
    },
    [positions, selected, commit]
  );
  const fit = useCallback(
    (initial = false) => {
      const value = current.current;
      // Automatic fitting keeps the selection readable; a deliberate Fit may use the full zoom range.
      const zoom = Math.max(
        initial ? 0.55 : GRAPH_MIN_ZOOM,
        Math.min(
          1.1,
          (value.width - 60) / (bounds.right - bounds.left),
          (value.height - 60) / (bounds.bottom - bounds.top)
        )
      );
      const point = positions.get(selected) ?? { x: 0, y: 0 };
      commit(
        {
          ...value,
          zoom,
          x: (value.width - (bounds.left + bounds.right) * zoom) / 2,
          y:
            initial && (bounds.bottom - bounds.top) * zoom > value.height - 60
              ? value.height / 2 - (point.y + H / 2) * zoom
              : (value.height - (bounds.top + bounds.bottom) * zoom) / 2,
        },
        !initial
      );
    },
    [bounds, positions, selected, commit]
  );
  const zoomAt = useCallback(
    (factor: number, x = current.current.width / 2, y = current.current.height / 2) => {
      const value = current.current;
      const zoom = clampZoom(value.zoom * factor);
      commit({
        ...value,
        zoom,
        x: x - ((x - value.x) * zoom) / value.zoom,
        y: y - ((y - value.y) * zoom) / value.zoom,
      });
    },
    [commit]
  );
  useEffect(() => {
    // Restore navigation/history changes without feeding pointer updates back into the camera.
    const focusChanged = focused.current !== selected;
    focused.current = selected;
    if (viewport === reported.current && !(viewport === null && focusChanged)) return;
    reported.current = viewport;
    if (viewport === null) {
      adjusted.current = false;
      fit(true);
    } else {
      const { width, height } = current.current;
      commit({
        ...viewport,
        width,
        height,
        x: viewport.x + (width - viewport.width) / 2,
        y: viewport.y + (height - viewport.height) / 2,
      });
    }
  }, [viewport, selected, fit, commit]);
  useEffect(() => {
    if (!adjusted.current) fit(true);
  }, [fit]);
  useEffect(() => {
    const element = svg.current;
    if (!element || typeof ResizeObserver === 'undefined') return;
    const observer = new ResizeObserver(([entry]) => {
      const { width, height } = entry.contentRect;
      if (width <= 0 || height <= 0) return;
      const value = current.current;
      if (width === value.width && height === value.height) return;
      commit(
        {
          ...value,
          width,
          height,
          x: value.x + (width - value.width) / 2,
          y: value.y + (height - value.height) / 2,
        },
        false
      );
    });
    observer.observe(element);
    return () => {
      observer.disconnect();
    };
  }, [commit]);
  useEffect(() => {
    const element = svg.current;
    if (!element) return;
    const wheel = (event: WheelEvent) => {
      event.preventDefault();
      const rect = element.getBoundingClientRect();
      const delta =
        event.deltaY *
        (event.deltaMode === 1 ? 16 : event.deltaMode === 2 ? current.current.height : 1);
      zoomAt(
        Math.exp(-Math.max(-150, Math.min(150, delta)) * 0.0015),
        event.clientX - rect.left,
        event.clientY - rect.top
      );
    };
    element.addEventListener('wheel', wheel, { passive: false });
    return () => {
      element.removeEventListener('wheel', wheel);
    };
  }, [zoomAt]);
  useEffect(
    () => () => {
      if (frame.current !== undefined) cancelAnimationFrame(frame.current);
      if (persist.current !== undefined) clearTimeout(persist.current);
    },
    []
  );
  const focus = (id: string) => {
    const point = positions.get(id);
    if (
      point &&
      (point.x * camera.zoom + camera.x < 0 ||
        (point.x + W) * camera.zoom + camera.x > camera.width ||
        point.y * camera.zoom + camera.y < 0 ||
        (point.y + H) * camera.zoom + camera.y > camera.height)
    )
      center(id);
  };
  const compact = camera.zoom < 0.8;
  const micro = camera.zoom < 0.4;
  const font = compact ? Math.min(35, 12 / camera.zoom) : 13;
  const miniWidth = bounds.right - bounds.left;
  const miniHeight = bounds.bottom - bounds.top;
  return (
    <div className="graph-stage">
      <div className="graph-canvas-tools" id="graph-canvas-tools">
        <label>
          <input
            type="checkbox"
            checked={amounts}
            onChange={(event) => {
              onAmounts(event.target.checked);
            }}
          />{' '}
          Spent-output amounts
        </label>
        <div className="graph-tool-group">
          <button
            type="button"
            className="graph-tool"
            aria-label="Zoom out"
            disabled={camera.zoom <= GRAPH_MIN_ZOOM}
            onClick={() => {
              zoomAt(1 / 1.25);
            }}
          >
            −
          </button>
          <span className="graph-zoom">{Math.round(camera.zoom * 100)}%</span>
          <button
            type="button"
            className="graph-tool"
            aria-label="Zoom in"
            disabled={camera.zoom >= GRAPH_MAX_ZOOM}
            onClick={() => {
              zoomAt(1.25);
            }}
          >
            +
          </button>
          <button
            type="button"
            className="graph-tool"
            onClick={() => {
              fit();
            }}
          >
            Fit graph
          </button>
          <button
            type="button"
            className="graph-tool graph-center-tool"
            onClick={() => {
              center(selected, Math.max(0.8, camera.zoom));
            }}
          >
            Center selected
          </button>
        </div>
      </div>
      <div className="graph-canvas-wrap">
        <svg
          ref={svg}
          data-graph-canvas="true"
          viewBox={`0 0 ${String(camera.width)} ${String(camera.height)}`}
          className="graph-workspace-canvas"
          role="group"
          tabIndex={0}
          aria-label="Transaction graph. Drag to pan, scroll or pinch to zoom. Use arrow keys to pan, plus and minus to zoom, and Home to fit."
          onPointerDown={(event) => {
            if (event.button !== 0) return;
            if (pointers.current.size === 0) dragged.current = false;
            pointers.current.set(event.pointerId, { x: event.clientX, y: event.clientY });
          }}
          onPointerMove={(event) => {
            const previous = pointers.current.get(event.pointerId);
            if (!previous) return;
            const next = { x: event.clientX, y: event.clientY };
            const other = [...pointers.current].find(([id]) => id !== event.pointerId)?.[1];
            if (other) {
              const distance = Math.hypot(previous.x - other.x, previous.y - other.y);
              const rect = event.currentTarget.getBoundingClientRect();
              if (distance > 0) {
                const value = current.current;
                const zoom = clampZoom(
                  (value.zoom * Math.hypot(next.x - other.x, next.y - other.y)) / distance
                );
                const oldX = (previous.x + other.x) / 2 - rect.left;
                const oldY = (previous.y + other.y) / 2 - rect.top;
                commit({
                  ...value,
                  zoom,
                  x: (next.x + other.x) / 2 - rect.left - ((oldX - value.x) * zoom) / value.zoom,
                  y: (next.y + other.y) / 2 - rect.top - ((oldY - value.y) * zoom) / value.zoom,
                });
              }
              dragged.current = true;
            } else {
              const dx = next.x - previous.x;
              const dy = next.y - previous.y;
              if (!dragged.current && Math.abs(dx) + Math.abs(dy) < 4) return;
              dragged.current = true;
              commit({ ...current.current, x: current.current.x + dx, y: current.current.y + dy });
            }
            event.currentTarget.setPointerCapture(event.pointerId);
            pointers.current.set(event.pointerId, next);
          }}
          onPointerUp={(event) => {
            pointers.current.delete(event.pointerId);
            if (event.currentTarget.hasPointerCapture(event.pointerId))
              event.currentTarget.releasePointerCapture(event.pointerId);
          }}
          onPointerCancel={(event) => {
            pointers.current.delete(event.pointerId);
          }}
          onLostPointerCapture={(event) => {
            // Touch capture transfers from the tapped SVG child to the canvas.
            // Its bubbling lost-capture event must not end the active gesture.
            if (!event.currentTarget.hasPointerCapture(event.pointerId))
              pointers.current.delete(event.pointerId);
          }}
          onClickCapture={(event) => {
            if (dragged.current) {
              event.stopPropagation();
              dragged.current = false;
            }
          }}
          onKeyDown={(event) => {
            const moves: Record<string, [number, number]> = {
              ArrowLeft: [60, 0],
              ArrowRight: [-60, 0],
              ArrowUp: [0, 60],
              ArrowDown: [0, -60],
            };
            if (event.key === '+' || event.key === '=') {
              event.preventDefault();
              zoomAt(1.25);
            } else if (event.key === '-') {
              event.preventDefault();
              zoomAt(1 / 1.25);
            } else if (event.key === 'Home') {
              event.preventDefault();
              fit();
            } else if (Object.hasOwn(moves, event.key)) {
              event.preventDefault();
              const [x, y] = moves[event.key];
              commit({ ...current.current, x: current.current.x + x, y: current.current.y + y });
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
          <rect width={camera.width} height={camera.height} fill={`url(#${marker}-grid)`} />
          <g
            transform={`translate(${String(camera.x)} ${String(camera.y)}) scale(${String(camera.zoom)})`}
          >
            {groups.map((group) => {
              const source = positions.get(group.from);
              if (!source) return null;
              const siblings = groups.filter(
                (item) => item.from === group.from && (amounts || item.spenders.length > 1)
              );
              const slot = siblings.indexOf(group);
              const y = source.y + H / 2 + (slot < 0 ? 0 : (slot - (siblings.length - 1) / 2) * 64);
              const competing = group.spenders.length > 1;
              const labeled = !micro && (amounts || competing);
              const labelX = source.x + W + 28;
              return (
                <g key={group.id}>
                  {group.edges.map((edge) => {
                    const target = positions.get(edge.to);
                    if (!target) return null;
                    const fromX = labeled ? labelX + 205 : source.x + W;
                    const toY = target.y + H / 2;
                    const path = `M ${String(fromX)} ${String(labeled ? y : source.y + H / 2)} C ${String(fromX + 70)} ${String(y)}, ${String(target.x - 70)} ${String(toY)}, ${String(target.x)} ${String(toY)}`;
                    return (
                      <g
                        key={edge.id}
                        role="button"
                        tabIndex={0}
                        className={`graph-edge ${selectedEdge === edge.id ? 'graph-edge-selected' : ''} ${related.has(edge.from) && related.has(edge.to) ? '' : 'graph-muted'}`}
                        aria-label={`Inspect output ${String(edge.output)} of ${formatHash(edge.from, 4)} to input ${String(edge.input)} of ${formatHash(edge.to, 4)}`}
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
                        <title>{`Output ${String(edge.output)} → input ${String(edge.input)} · Spent output: ${edge.value === undefined ? 'unavailable' : formatSats(edge.value)}`}</title>
                        <path
                          d={path}
                          fill="none"
                          stroke="transparent"
                          strokeWidth={Math.max(18, 12 / camera.zoom)}
                        />
                        <path
                          className="graph-edge-line"
                          d={path}
                          fill="none"
                          markerEnd={`url(#${marker})`}
                        />
                      </g>
                    );
                  })}
                  {labeled && (
                    <g
                      role="button"
                      tabIndex={0}
                      className={`graph-output graph-edge ${competing ? 'graph-competing' : ''}`}
                      aria-label={`Inspect ${competing ? 'competing spends for' : 'spent'} output ${String(group.output)} of ${group.from}`}
                      onClick={() => {
                        onSelectEdge(group.edges[0]);
                      }}
                      onKeyDown={(event) => {
                        if (event.key === 'Enter' || event.key === ' ') {
                          event.preventDefault();
                          onSelectEdge(group.edges[0]);
                        }
                      }}
                    >
                      <path
                        className="graph-edge-line"
                        d={`M ${String(source.x + W)} ${String(source.y + H / 2)} L ${String(labelX)} ${String(y)}`}
                        fill="none"
                      />
                      <rect
                        className="graph-output-card"
                        x={labelX}
                        y={y - 25}
                        width="205"
                        height="50"
                        rx="8"
                      />
                      <text
                        className="graph-output-heading"
                        style={{ fontSize: compact ? 10 / camera.zoom : 12 }}
                        x={labelX + 10}
                        y={y - 5}
                      >
                        {competing
                          ? `${compact ? 'Competing' : 'Competing spends'} · ${String(group.spenders.length)}`
                          : `Output ${String(group.output)}`}
                      </text>
                      <text
                        className="graph-label"
                        style={{ fontSize: compact ? 9 / camera.zoom : 11 }}
                        x={labelX + 10}
                        y={y + 15}
                      >
                        {amounts
                          ? group.value === undefined
                            ? 'Unavailable'
                            : formatSats(group.value)
                          : `Output ${String(group.output)}`}
                      </text>
                    </g>
                  )}
                </g>
              );
            })}
            {clusters.map((cluster) => {
              const point = positions.get(clusterId(cluster));
              const anchor = positions.get(selected);
              if (!point || !anchor) return null;
              const parents = cluster.kind === 'parents';
              return (
                <g key={cluster.key}>
                  {(cluster.kind === 'parents' || cluster.kind === 'spenders') && (
                    <path
                      d={`M ${String(parents ? point.x + W : anchor.x + W)} ${String(parents ? point.y + H / 2 : anchor.y + H / 2)} L ${String(parents ? anchor.x : point.x)} ${String(parents ? anchor.y + H / 2 : point.y + H / 2)}`}
                      className="graph-cluster-link"
                    />
                  )}
                  <g
                    role="button"
                    tabIndex={0}
                    className="graph-node graph-cluster"
                    transform={`translate(${String(point.x)} ${String(point.y)})`}
                    aria-label={`Show more ${cluster.label.toLowerCase()}, ${String(cluster.ids.length - cluster.shown)} collapsed`}
                    onClick={() => {
                      adjusted.current = true;
                      onExpand(cluster);
                    }}
                    onFocus={() => {
                      focus(clusterId(cluster));
                    }}
                    onKeyDown={(event) => {
                      if (event.key === 'Enter' || event.key === ' ') {
                        event.preventDefault();
                        adjusted.current = true;
                        onExpand(cluster);
                      }
                    }}
                  >
                    <rect className="graph-card" width={W} height={H} rx="12" />
                    <text className="graph-label" x="16" y="29">
                      {cluster.label}
                    </text>
                    <text className="graph-cluster-count" x="16" y="66">
                      +{formatNumber(cluster.ids.length - cluster.shown)}
                    </text>
                    <text className="graph-label" x="16" y="100">
                      Expand next group →
                    </text>
                  </g>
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
                  role="button"
                  tabIndex={0}
                  className={`graph-node graph-${status} ${selected === node.txid ? 'graph-node-selected' : ''} ${related.has(node.txid) ? '' : 'graph-muted'}`}
                  aria-pressed={selected === node.txid}
                  aria-label={`Select transaction ${node.txid}, ${status}`}
                  onClick={() => {
                    onSelect(node.txid);
                  }}
                  onFocus={() => {
                    focus(node.txid);
                  }}
                  onKeyDown={(event) => {
                    if (event.key === 'Enter' || event.key === ' ') {
                      event.preventDefault();
                      onSelect(node.txid);
                    }
                  }}
                >
                  <title>{`${node.txid} · ${status}${node.error && node.data ? ' · stale' : ''}${node.failure ? ` · ${node.failure}` : ''}`}</title>
                  <rect className="graph-card" width={W} height={H} rx="12" />
                  <circle className="graph-status-dot" cx="18" cy="23" r={compact ? 6 : 4} />
                  {!micro && (
                    <text
                      x="30"
                      y="27"
                      className="graph-label"
                      style={{ fontSize: compact ? 10 / camera.zoom : 11 }}
                    >
                      {status}
                      {node.error && node.data ? ' · stale' : ''}
                    </text>
                  )}
                  {!compact && node.txid === root && (
                    <text x="204" y="27" textAnchor="end" className="graph-label">
                      ROOT
                    </text>
                  )}
                  {!micro && (
                    <text
                      x="16"
                      y={compact ? 64 : 53}
                      className="graph-hash"
                      style={{ fontSize: font }}
                    >
                      {formatHash(node.txid, compact ? 4 : 8)}
                    </text>
                  )}
                  {compact && !micro && node.data && (
                    <text
                      x="16"
                      y="103"
                      className="graph-label"
                      style={{ fontSize: 10 / camera.zoom }}
                    >
                      {node.data.coinbase ? 'Coinbase' : formatGraphFeeRate(node.data)}
                    </text>
                  )}
                  {!compact && (
                    <>
                      {!node.data && !node.error && <SvgSpinnerIcon x={21} y={74} />}
                      <text x={!node.data && !node.error ? 32 : 16} y="78" className="graph-label">
                        {node.data
                          ? node.data.coinbase
                            ? 'Coinbase'
                            : formatVirtualSize(node.data.virtual)
                          : node.error
                            ? (node.failure ?? 'Failed')
                            : 'Loading…'}
                      </text>
                      <text x="204" y="78" textAnchor="end" className="graph-label">
                        {node.data?.height === undefined
                          ? ''
                          : `Block ${formatNumber(node.data.height)}`}
                      </text>
                      {!node.data && node.error && (
                        <text x="16" y="102" className="graph-label">
                          Select to retry
                        </text>
                      )}
                      {node.data && !node.data.coinbase && (
                        <text x="16" y="102" className="graph-label">
                          Fee rate · {formatGraphFeeRate(node.data)}
                        </text>
                      )}
                    </>
                  )}
                </g>
              );
            })}
          </g>
        </svg>
        <button
          type="button"
          className="graph-minimap"
          aria-label="Graph overview: click to center the viewport"
          onClick={(event) => {
            const rect = event.currentTarget.getBoundingClientRect();
            if (!event.detail) {
              center();
              return;
            }
            const scale = Math.min(rect.width / miniWidth, rect.height / miniHeight);
            const x =
              bounds.left +
              (event.clientX - rect.left - (rect.width - miniWidth * scale) / 2) / scale;
            const y =
              bounds.top +
              (event.clientY - rect.top - (rect.height - miniHeight * scale) / 2) / scale;
            commit({
              ...current.current,
              x: camera.width / 2 - x * camera.zoom,
              y: camera.height / 2 - y * camera.zoom,
            });
          }}
        >
          <svg
            viewBox={`${String(bounds.left)} ${String(bounds.top)} ${String(miniWidth)} ${String(miniHeight)}`}
            aria-hidden="true"
          >
            {[...positions].map(([id, point]) => (
              <rect
                key={id}
                x={point.x}
                y={point.y}
                width={W}
                height={H}
                fill={id === selected ? 'var(--theme-accent)' : 'var(--theme-text-muted)'}
                opacity={id === selected ? 1 : 0.5}
              />
            ))}
            <rect
              x={-camera.x / camera.zoom}
              y={-camera.y / camera.zoom}
              width={camera.width / camera.zoom}
              height={camera.height / camera.zoom}
              fill="none"
              stroke="var(--theme-accent)"
              strokeWidth={3 / camera.zoom}
            />
          </svg>
        </button>
      </div>
      <div className="graph-legend">
        <span>
          <i className="graph-legend-confirmed" />
          Confirmed
        </span>
        <span>
          <i className="graph-legend-pending" />
          Unconfirmed
        </span>
        <span>
          <i className="graph-legend-conflict" />
          Unconfirmable
        </span>
        <span className="graph-gesture-hint">Drag to pan · scroll or pinch to zoom</span>
        <span className="graph-mobile-only graph-mobile-gesture-hint">
          Drag to pan · pinch to zoom
        </span>
      </div>
    </div>
  );
}
