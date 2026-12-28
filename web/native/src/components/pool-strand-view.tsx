import { useEffect, useRef } from 'react';
import type { StrandLayout } from '@/lib/utils/pool-strand';
import { PoolStrandScene, type StrandColor, type StrandFocus } from '@/lib/utils/pool-strand-scene';
import { useTheme } from '@/lib/theme';
import { ViewFrame } from '@/components/view-frame';
import { readPalette } from '@/components/template-scene-view';

const NONE: readonly string[] = [];

interface PoolStrandViewProps {
  layout: StrandLayout;
  // In the order of the layout's txs, where known.
  hashes?: readonly string[];
  // The latest blocks' heights and txs.
  blocks: readonly { height: number; hashes: readonly string[] }[];
  focus: StrandFocus | null;
  // The hashes of the txs of the next block's template, where known.
  template?: readonly string[];
  rotate: boolean;
  color: StrandColor;
  // Only the clusters with one of these txs are shown, all where null.
  filtered: readonly string[] | null;
  onSelect: (transaction: number) => void;
  onDeselect: () => void;
}

export function PoolStrandView({ layout, hashes, blocks, focus, template = NONE, rotate, color, filtered, onSelect, onDeselect }: PoolStrandViewProps) {
  const canvas = useRef<HTMLCanvasElement>(null);
  const scene = useRef<PoolStrandScene | null>(null);
  const select = useRef(onSelect);
  const deselect = useRef(onDeselect);
  const theme = useTheme();

  useEffect(() => {
    select.current = onSelect;
    deselect.current = onDeselect;
  }, [onSelect, onDeselect]);

  useEffect(() => {
    if (!canvas.current) return;
    const animate = !globalThis.matchMedia('(prefers-reduced-motion: reduce)').matches;
    const created = new PoolStrandScene(
      canvas.current,
      (transaction) => {
        if (transaction < 0) deselect.current();
        else select.current(transaction);
      },
      animate
    );
    scene.current = created;
    return () => {
      created.destroy();
      scene.current = null;
    };
  }, []);

  useEffect(() => {
    scene.current?.setLayout(layout, hashes);
  }, [layout, hashes]);

  useEffect(() => {
    for (const block of blocks) scene.current?.setBlock(block.height, block.hashes);
  }, [blocks]);

  useEffect(() => {
    scene.current?.setPalette(readPalette());
  }, [theme]);

  useEffect(() => {
    scene.current?.setRotate(rotate);
  }, [rotate]);

  useEffect(() => {
    scene.current?.setColor(color);
  }, [color]);

  useEffect(() => {
    scene.current?.setFiltered(filtered);
  }, [filtered]);

  useEffect(() => {
    scene.current?.setFocus(focus);
  }, [focus]);

  useEffect(() => {
    scene.current?.setTemplate(template);
  }, [template]);

  return (
    <ViewFrame
      onPan={(dx, dy) => {
        scene.current?.panBy(-dx, -dy);
      }}
      onReset={() => {
        scene.current?.resetView();
        onDeselect();
      }}
      hint="Drag to orbit · shift- or right-drag to pan · scroll to zoom · click a cluster"
      touchHint="Drag to orbit · two fingers to pan, pinch to zoom, twist to turn · tap a cluster"
    >
      <canvas
        ref={canvas}
        tabIndex={0}
        aria-label="The pool in 3D: each cluster a dodecahedron and a lone transaction a bead, height the time its oldest has been in the pool with the newest at the top, distance from the axis falling as its fee rate rises. Drag to orbit, scroll to zoom, click a cluster to open it and select a transaction."
        className="bg-surface focus-visible:outline-textPrimary block h-[min(680px,72vh)] min-h-80 w-full cursor-grab touch-none rounded-xl focus-visible:outline-2 focus-visible:outline-offset-2 active:cursor-grabbing"
      />
    </ViewFrame>
  );
}
