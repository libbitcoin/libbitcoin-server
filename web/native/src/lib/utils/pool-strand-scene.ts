import { formatInteger } from './format';
import { AMBER, RATE_CEILING, formatTemplateRate } from './pool-template';
import {
  CLUSTER_LIMIT,
  FLOOR_RATE,
  STRAND_HEIGHT,
  STRAND_RADIUS,
  ageHeight,
  ageLevel,
  clusterLevel,
  rateLevel,
  clusterRate,
  poolRateRadius,
  strandChange,
  type StrandCluster,
  type StrandLayout,
} from './pool-strand';
import { mixColor, type Rgb, type ScenePalette } from './template-scene';

// The pool's clusters drawn in 3D on a 2D canvas, turning on the age axis:
// each a dodecahedron, a lone tx a bead, the selected one opened into its
// strand.

const TURN = 2 * Math.PI;
const ROTATE = TURN / 90_000;
const GROUND = -0.5;
// The nearest the eye comes to the point it zooms to, the farthest from
// what it looks at, and the nearest depth drawn.
const CLOSEST = 0.1;
const FARTHEST = 140;
const NEAR = 0.02;
const ACCENT_LEVEL = 0.7;
const RATES = [0.1, 1, 10, 100];
const AGES = [600, 3_600, 21_600, 86_400, 259_200];
const POLE = STRAND_RADIUS + 1.5;
// Scale down of the canvas the glows are drawn on.
const SHADE = 4;
// Clusters smaller in pixels are flat squares without seam.
const SPECK = 1.6;
// The glow about a cluster in the template: its color and strength, its
// reach for the cluster's radius and beyond in pixels, and the size it is
// drawn once at for a single tx.
const GLOW = [96, 255, 150];
const GLOW_LEVEL = 0.2;
const GLOW_REACH = 1.3;
const GLOW_EDGE = 2.5;
const GLOW_SIZE = 64;
// Milliseconds the selected cluster takes to open.
const OPEN = 350;
// Color steps of the beads and clusters, each a shaded sphere or
// dodecahedron drawn once at this size, side by side on one canvas a gap
// apart, so drawing them shares one image.
const LEVELS = 32;
const SPRITE = 128;
const CELL = SPRITE + 8;
// Slices of the depth in view, drawn farthest first: in each the clusters
// of a color step together.
const SLICES = 16;

// Pool changes in milliseconds: staying beads glide to their new place, new
// ones drop from the sky at the pace they arrived, within the time since the
// last change and at most the replay, mined ones fly into the block above the
// axis, which then rises away, and the rest of those that left sink and fade
// once the block had time to show.
const GLIDE = 1_600;
const DROP = 1_100;
const REPLAY = 60_000;
const SKY = STRAND_HEIGHT + 8;
const GATHER = 700;
const FLY = 1_500;
const RISE = 1_500;
const HOLD = 1_500;
const FADE = 1_200;
const BLOCK = STRAND_HEIGHT + 5;
const CUBE = 1.6;
const FACES = [
  [0, 2, 6, 4],
  [1, 3, 7, 5],
  [0, 1, 5, 4],
  [2, 3, 7, 6],
  [0, 1, 3, 2],
  [4, 5, 7, 6],
];

// The latest blocks whose txs are looked for among those that left the pool.
export const STRAND_BLOCKS = 3;

// What the color of a bead shows.
export type StrandColor = 'age' | 'rate' | 'cluster';

export interface StrandFocus {
  transaction: number;
  inputs: number;
  outputs: number;
}

interface Camera {
  azimuth: number;
  elevation: number;
  distance: number;
  x: number;
  y: number;
  z: number;
}

// A tx that left the pool, drawn until it reached the block or faded.
interface Ghost {
  x: number;
  y: number;
  z: number;
  radius: number;
  // Its color step.
  level: number;
  hash: string;
  mined: boolean;
  start: number;
  delay: number;
}

interface Drag {
  x: number;
  y: number;
  startX: number;
  startY: number;
  pan: boolean;
  moved: boolean;
}

function homeCamera(): Camera {
  return { azimuth: -0.7, elevation: 0.28, distance: 50, x: 0, y: STRAND_HEIGHT * 0.45, z: 0 };
}

// The view as last left, taken up again by the next scene.
let keptCamera: Camera | null = null;

type Vector = [number, number, number];
const dot = (left: Vector, right: Vector) => left[0] * right[0] + left[1] * right[1] + left[2] * right[2];
const cross = (left: Vector, right: Vector): Vector => [
  left[1] * right[2] - left[2] * right[1],
  left[2] * right[0] - left[0] * right[2],
  left[0] * right[1] - left[1] * right[0],
];
const unit = (vector: Vector): Vector => {
  const length = Math.hypot(...vector);
  return [vector[0] / length, vector[1] / length, vector[2] / length];
};

// The dodecahedron within the unit sphere: its faces, each a normal and its
// five corners in turn about it.
const PHI = (1 + Math.sqrt(5)) / 2;
const SIGNS = [-1, 1];
const SOLID_CORNERS = SIGNS.flatMap((a) =>
  SIGNS.flatMap((b): Vector[] => [
    ...SIGNS.map((c): Vector => [a, b, c]),
    [0, a / PHI, b * PHI],
    [a / PHI, b * PHI, 0],
    [a * PHI, 0, b / PHI],
  ])
).map(unit);
const SOLID_FACES = SIGNS.flatMap((a) =>
  SIGNS.flatMap((b): Vector[] => [
    [0, a * PHI, b],
    [b, 0, a * PHI],
    [a * PHI, b, 0],
  ])
).map((axis) => {
  const normal = unit(axis);
  const across = unit(cross(normal, [normal[1], normal[2], normal[0]]));
  const along = cross(normal, across);
  const corners = [...SOLID_CORNERS]
    .sort((left, right) => dot(right, normal) - dot(left, normal))
    .slice(0, 5)
    .sort((left, right) => Math.atan2(dot(left, along), dot(left, across)) - Math.atan2(dot(right, along), dot(right, across)));
  return { normal, corners };
});
// A dodecahedron this much wider than a bead holds the bead's volume.
const SOLID_EDGE = 4 / (Math.sqrt(3) * (1 + Math.sqrt(5)));
const SOLID = Math.cbrt(((4 / 3) * Math.PI) / (((15 + 7 * Math.sqrt(5)) / 4) * SOLID_EDGE ** 3));
// Where the light comes from, right, up and toward the view.
const LIGHT: Vector = [-0.5, 0.6, 0.6];

const ease = (share: number) => 1 - (1 - Math.min(1, Math.max(0, share))) ** 3;
const lerp = (from: number, to: number, share: number) => from + (to - from) * share;

const rgba = (color: readonly number[], alpha: number) =>
  `rgba(${String(color[0])},${String(color[1])},${String(color[2])},${String(alpha)})`;

export function ageLabel(seconds: number): string {
  if (seconds < 3_600) return `${String(Math.max(1, Math.round(seconds / 60)))} min`;
  if (seconds < 86_400) return `${String(Math.round(seconds / 3_600))} h`;
  return `${String(Math.round(seconds / 86_400))} d`;
}

export class PoolStrandScene {
  private readonly context: CanvasRenderingContext2D;
  // The pool at rest, kept between frames, and the view it was drawn for.
  private readonly pool: CanvasRenderingContext2D;
  private view = '';
  private stale = true;
  private readonly shade: CanvasRenderingContext2D;
  // The dodecahedrons of the color steps, and the view they were drawn for.
  private readonly solids: CanvasRenderingContext2D;
  private carved = '';
  private readonly observer: ResizeObserver;
  private layout: StrandLayout | null = null;
  private hashes: readonly string[] | null = null;
  private fromX = new Float32Array(0);
  private fromY = new Float32Array(0);
  private fromZ = new Float32Array(0);
  private delays = new Float32Array(0);
  private entering = new Uint8Array(0);
  private began = 0;
  private length = 0;
  // The entering txs in the order they start to drop, and how many landed.
  private drops = new Uint32Array(0);
  private landed = 0;
  private changed = 0;
  private readonly spot = new Float32Array(3);
  // The eye, its forward, right and up, the focal length and the screen
  // center, as last drawn.
  private lens: number[] = [];
  private ghosts: Ghost[] = [];
  private mined: { height: number; hashes: Set<string> }[] = [];
  // The block above the axis: the heights it stands for, their txs, and how
  // many of them flew to it from the pool.
  private block: { heights: number[]; total: number; count: number; start: number } | null = null;
  private time = 0;
  private levels = new Uint8Array(0);
  private tints: string[] = [];
  private ambers: string[] = [];
  private readonly sprites = document.createElement('canvas');
  private readonly amberSprites = document.createElement('canvas');
  // The clusters, their color steps, the cluster of each tx, and for each
  // cluster its place on screen.
  private groups: StrandCluster[] = [];
  private tones = new Uint8Array(0);
  private group = new Uint32Array(0);
  private shapeX = new Float32Array(0);
  private shapeY = new Float32Array(0);
  private shapeR = new Float32Array(0);
  private shapeD = new Float32Array(0);
  // The first tx of the open cluster and when it opened.
  private open: string | undefined;
  private opened = 0;
  private screenX = new Float32Array(0);
  private screenY = new Float32Array(0);
  private screenR = new Float32Array(0);
  private depths = new Float32Array(0);
  private order = new Uint32Array(0);
  // The clusters in view by slice and color step, and where each run ends.
  private sorted = new Uint32Array(0);
  private slices = new Uint8Array(0);
  private readonly runs = new Uint32Array(SLICES * LEVELS + 1);
  private camera = keptCamera ? { ...keptCamera } : homeCamera();
  private selected = -1;
  private focus: StrandFocus | null = null;
  // The txs of the next block's template, and the txs and clusters of the
  // pool among them, which glow.
  private readonly glow = document.createElement('canvas');
  private template: ReadonlySet<string> = new Set();
  private listed = new Uint8Array(0);
  private ringed = new Uint8Array(0);
  // Only the clusters with a tx in the template are shown, without glow.
  private only = false;
  private hover = -1;
  private pointer: [number, number] | null = null;
  private drag: Drag | null = null;
  private touches = new Map<number, [number, number]>();
  private frame = 0;
  private rotate = false;
  private color: StrandColor = 'age';
  private last = 0;
  private ratio = 1;
  private palette: ScenePalette = {
    surface: [31, 33, 28],
    accent: [255, 160, 34],
    text: [237, 237, 237],
    muted: [207, 207, 207],
    font: 'sans-serif',
  };

  constructor(
    private readonly canvas: HTMLCanvasElement,
    // The tx clicked, or -1 for a click on free space.
    private readonly onSelect: (transaction: number) => void,
    private readonly animate: boolean
  ) {
    const context = canvas.getContext('2d');
    if (!context) throw new Error('Canvas 2D context unavailable.');
    this.context = context;
    const pool = document.createElement('canvas').getContext('2d');
    const shade = document.createElement('canvas').getContext('2d');
    const solids = document.createElement('canvas').getContext('2d');
    if (!pool || !shade || !solids) throw new Error('Canvas 2D context unavailable.');
    this.pool = pool;
    this.shade = shade;
    this.solids = solids;
    [solids.canvas.width, solids.canvas.height] = [LEVELS * CELL, SPRITE];
    canvas.addEventListener('pointerdown', this.pointerDown);
    canvas.addEventListener('pointermove', this.pointerMove);
    canvas.addEventListener('pointerup', this.pointerUp);
    canvas.addEventListener('pointercancel', this.pointerCancel);
    canvas.addEventListener('pointerleave', this.pointerLeave);
    canvas.addEventListener('contextmenu', this.contextMenu);
    canvas.addEventListener('wheel', this.wheel, { passive: false });
    canvas.addEventListener('keydown', this.keyDown);
    this.dye();
    [this.glow.width, this.glow.height] = [GLOW_SIZE, GLOW_SIZE];
    const glow = this.glow.getContext('2d');
    if (glow) {
      const half = GLOW_SIZE / 2;
      const fade = glow.createRadialGradient(half, half, 0, half, half, half);
      fade.addColorStop(0, rgba(GLOW, GLOW_LEVEL));
      fade.addColorStop(0.6, rgba(GLOW, GLOW_LEVEL));
      fade.addColorStop(1, rgba(GLOW, 0));
      glow.fillStyle = fade;
      glow.fillRect(0, 0, GLOW_SIZE, GLOW_SIZE);
    }
    this.observer = new ResizeObserver(this.resize);
    this.observer.observe(canvas);
    this.resize();
  }

  destroy(): void {
    keptCamera = { ...this.camera };
    cancelAnimationFrame(this.frame);
    this.observer.disconnect();
    this.canvas.removeEventListener('pointerdown', this.pointerDown);
    this.canvas.removeEventListener('pointermove', this.pointerMove);
    this.canvas.removeEventListener('pointerup', this.pointerUp);
    this.canvas.removeEventListener('pointercancel', this.pointerCancel);
    this.canvas.removeEventListener('pointerleave', this.pointerLeave);
    this.canvas.removeEventListener('contextmenu', this.contextMenu);
    this.canvas.removeEventListener('wheel', this.wheel);
    this.canvas.removeEventListener('keydown', this.keyDown);
  }

  // The pool's layout and, where known, its hashes, to animate the change
  // from the last pool by hash.
  setLayout(layout: StrandLayout, hashes?: readonly string[]): void {
    const [before, levels, previous] = [this.layout, this.levels, this.hashes];
    const count = layout.x.length;
    this.layout = layout;
    this.groups = [...layout.clusters.values()];
    this.group = new Uint32Array(count);
    this.groups.forEach((cluster, at) => {
      for (const index of cluster.transactions) this.group[index] = at;
    });
    this.screenX = new Float32Array(count);
    this.screenY = new Float32Array(count);
    this.screenR = new Float32Array(count);
    this.depths = new Float32Array(count);
    const clusters = this.groups.length;
    this.shapeX = new Float32Array(clusters);
    this.shapeY = new Float32Array(clusters);
    this.shapeR = new Float32Array(clusters);
    this.shapeD = new Float32Array(clusters);
    this.order = new Uint32Array(clusters);
    this.sorted = new Uint32Array(clusters);
    this.slices = new Uint8Array(clusters);
    this.hover = -1;
    this.hashes = hashes ?? null;
    this.mark();
    this.drops = new Uint32Array(0);
    this.landed = 0;
    this.stale = true;
    this.paint();
    if (this.animate && before && previous && hashes) this.change(layout, before, levels, previous, hashes);
    else this.began = 0;
    this.changed = performance.now();
    this.request();
  }

  // A latest block and its txs, those that left the pool into one fly there.
  setBlock(height: number, hashes: readonly string[]): void {
    const mined = this.mined.filter((block) => block.height !== height);
    mined.push({ height, hashes: new Set(hashes) });
    this.mined = mined.sort((left, right) => right.height - left.height).slice(0, STRAND_BLOCKS);
    this.gather(performance.now());
  }

  setColor(color: StrandColor): void {
    this.color = color;
    this.stale = true;
    this.paint();
    this.request();
  }

  setPalette(palette: ScenePalette): void {
    this.palette = palette;
    this.stale = true;
    this.dye();
    this.request();
  }

  // Turns the view on the pool's axis once in 90 seconds while set, however
  // it is panned.
  setRotate(rotate: boolean): void {
    this.rotate = rotate && this.animate;
    this.last = 0;
    this.request();
  }

  // The selected tx and its inputs and outputs, as far as known.
  // The txs of the next block's template, which glow in the pool.
  setOnly(only: boolean): void {
    this.only = only;
    this.stale = true;
    this.request();
  }

  setTemplate(hashes: readonly string[]): void {
    this.template = new Set(hashes);
    this.mark();
    this.stale = true;
    this.request();
  }

  // Marks the txs of the pool in the template, and the clusters with one.
  private mark(): void {
    const { hashes, template, group } = this;
    this.listed = Uint8Array.from(group, (_, index) => (hashes && template.has(hashes[index]) ? 1 : 0));
    this.ringed = new Uint8Array(this.groups.length);
    this.listed.forEach((listed, index) => {
      if (listed) this.ringed[group[index]] = 1;
    });
  }

  setFocus(focus: StrandFocus | null): void {
    this.selected = focus?.transaction ?? -1;
    this.focus = focus;
    const chosen = this.chosen();
    const open = chosen < 0 ? undefined : this.hashes?.[this.groups[chosen].transactions[0]];
    if (open !== this.open) [this.open, this.opened] = [open, performance.now()];
    this.request();
  }

  // The cluster of the selected tx, or -1.
  private chosen(): number {
    return this.selected >= 0 && this.selected < this.group.length ? this.group[this.selected] : -1;
  }

  // True while a tx of the last change waits in the sky or drops.
  private aloft(index: number, since: number): boolean {
    const moving = this.began > 0 && this.entering.length === this.group.length;
    return moving && this.entering[index] === 1 && since < this.delays[index] + DROP;
  }

  // Pans by a share of the canvas extent, positive toward the right/bottom.
  panBy(dx: number, dy: number): void {
    this.pan(dx * this.canvas.clientWidth, dy * this.canvas.clientHeight);
    this.request();
  }

  resetView(): void {
    this.camera = homeCamera();
    this.request();
  }

  // Puts where a tx of the layout rests in its cluster, the time since the
  // change, in the spot, false while it waits in the sky.
  private place(layout: StrandLayout, index: number, since: number): boolean {
    const spot = this.spot;
    spot[0] = layout.restX[index];
    spot[1] = layout.restY[index];
    spot[2] = layout.restZ[index];
    if (!this.began || this.fromX.length !== layout.x.length) return true;
    const share = this.entering[index] ? (since - this.delays[index]) / DROP : since / GLIDE;
    if (share >= 1) return true;
    if (share <= 0 && this.entering[index]) return false;
    const along = ease(share);
    spot[0] = lerp(this.fromX[index], spot[0], along);
    spot[1] = lerp(this.fromY[index], spot[1], along);
    spot[2] = lerp(this.fromZ[index], spot[2], along);
    return true;
  }

  private change(
    layout: StrandLayout,
    before: StrandLayout,
    levels: Uint8Array,
    previous: readonly string[],
    next: readonly string[]
  ): void {
    const change = strandChange(previous, next);
    const count = layout.x.length;
    const time = performance.now();
    const since = time - this.began;
    const fromX = new Float32Array(count);
    const fromY = new Float32Array(count);
    const fromZ = new Float32Array(count);
    const delays = new Float32Array(count);
    const entering = new Uint8Array(count);

    // Arrivals drop at the pace they came within the time since the last
    // change, the newest last, any pooled before that at once.
    let newest = Infinity;
    change.previous.forEach((from, index) => {
      if (from < 0) newest = Math.min(newest, layout.age[index]);
    });
    const replay = Math.min(time - this.changed, REPLAY);

    // Staying beads move on from where they show, those still in the sky of
    // the last change keep dropping.
    const spot = this.spot;
    const drops: number[] = [];
    let length = GLIDE;
    change.previous.forEach((from, index) => {
      const shown = from >= 0 && this.place(before, from, since);
      const dropping = from >= 0 && this.entering[from] === 1 && since < this.delays[from] + DROP;
      if (shown) [fromX[index], fromY[index], fromZ[index]] = spot;
      else [fromX[index], fromY[index], fromZ[index]] = [layout.restX[index], SKY, layout.restZ[index]];
      if (from >= 0 && !dropping) return;
      entering[index] = 1;
      drops.push(index);
      delays[index] = Math.max(0, from < 0 ? replay - (layout.age[index] - newest) * 1_000 : this.delays[from] - since);
      length = Math.max(length, delays[index] + DROP);
    });
    [this.fromX, this.fromY, this.fromZ, this.delays, this.entering] = [fromX, fromY, fromZ, delays, entering];
    this.drops = Uint32Array.from(drops).sort((left, right) => delays[left] - delays[right]);
    this.length = length;
    this.began = time;
    for (const index of change.left)
      this.ghosts.push({
        x: before.restX[index],
        y: before.restY[index],
        z: before.restZ[index],
        radius: before.radius[index],
        level: levels[index],
        hash: previous[index],
        mined: false,
        start: time,
        delay: (GATHER * Number.parseInt(previous[index].slice(0, 4), 16)) / 0xffff,
      });
    this.gather(time);
  }

  // Sends the ghosts in the latest blocks to the block above the axis, which
  // shows anew with each further height.
  private gather(time: number): void {
    const block = this.block ?? { heights: [], total: 0, count: 0, start: time };
    const count = block.count;
    for (const ghost of this.ghosts) {
      if (ghost.mined) continue;
      const mined = this.mined.find((candidate) => candidate.hashes.has(ghost.hash));
      if (!mined) continue;
      [ghost.mined, ghost.start] = [true, time];
      block.count += 1;
      if (block.heights.includes(mined.height)) continue;
      block.heights.push(mined.height);
      block.total += mined.hashes.size;
      block.start = time;
    }
    if (block.count === count) return;
    this.block = block;
    this.request();
  }

  // True while the last pool change still moves.
  private changing(time: number): boolean {
    if (this.ghosts.length > 0)
      this.ghosts = this.ghosts.filter((ghost) =>
        ghost.mined ? time < ghost.start + ghost.delay + FLY : time < ghost.start + HOLD + FADE
      );
    if (this.block && time > this.block.start + GATHER + FLY + RISE) this.block = null;
    if (this.began && time > this.began + this.length) [this.began, this.stale] = [0, true];
    return this.began > 0 || this.ghosts.length > 0 || this.block !== null;
  }

  // The palette's color steps: each a flat tint for the specks and a sphere
  // lit from the upper left, rimmed by the seam.
  private dye(): void {
    this.carved = '';
    this.tints = Array.from({ length: LEVELS }, (_, level) => this.tint(level / (LEVELS - 1)));
    this.ambers = Array.from({ length: LEVELS }, (_, level) => this.tint(level / (LEVELS - 1), 1, AMBER));
    this.spheres(this.sprites, this.palette.accent);
    this.spheres(this.amberSprites, AMBER);
  }

  // The spheres of the color steps of a hue, side by side.
  private spheres(sprites: HTMLCanvasElement, accent: Rgb): void {
    const palette = this.palette;
    const tint = (share: number, shade = 1) => this.tint(share, shade, accent);
    [sprites.width, sprites.height] = [LEVELS * CELL, SPRITE];
    const context = sprites.getContext('2d');
    if (!context) return;
    const half = SPRITE / 2;
    for (let level = 0; level < LEVELS; level += 1) {
      const share = level / (LEVELS - 1);
      const left = level * CELL;
      const light = context.createRadialGradient(left + half * 0.65, half * 0.6, half * 0.05, left + half, half, half);
      light.addColorStop(0, tint(share, 1.35));
      light.addColorStop(0.45, tint(share));
      light.addColorStop(1, tint(share, 0.5));
      context.fillStyle = light;
      context.beginPath();
      context.arc(left + half, half, half - 1, 0, TURN);
      context.fill();
      context.strokeStyle = rgba(palette.surface, 0.55);
      context.lineWidth = 2;
      context.stroke();
    }
  }

  // The color of a share of the steps, darkest to brightest, shaded.
  private tint(share: number, shade = 1, accent: Rgb = this.palette.accent): string {
    const palette = this.palette;
    return share <= ACCENT_LEVEL
      ? mixColor(accent, palette.surface, 30 + (70 * share) / ACCENT_LEVEL, shade)
      : mixColor(palette.text, accent, (55 * (share - ACCENT_LEVEL)) / (1 - ACCENT_LEVEL), shade);
  }

  // The dodecahedron of each color step as the view sees it, its right, up
  // and forward given, lit from the upper left like the spheres and edged
  // by the seam.
  private carve(right: Vector, up: Vector, forward: Vector): void {
    const view = [...right, ...up].join(' ');
    if (view === this.carved) return;
    this.carved = view;
    const { solids, palette } = this;
    const half = SPRITE / 2;
    const light = unit([0, 1, 2].map((at) => LIGHT[0] * right[at] + LIGHT[1] * up[at] - LIGHT[2] * forward[at]) as Vector);
    const faces = SOLID_FACES.filter((face) => dot(face.normal, forward) < 0);
    solids.clearRect(0, 0, LEVELS * CELL, SPRITE);
    solids.strokeStyle = rgba(palette.surface, 0.55);
    solids.lineWidth = 2;
    solids.lineJoin = 'round';
    for (let level = 0; level < LEVELS; level += 1) {
      const center = level * CELL + half;
      for (const face of faces) {
        solids.beginPath();
        for (const corner of face.corners)
          solids.lineTo(center + (half - 1) * dot(corner, right), half - (half - 1) * dot(corner, up));
        solids.closePath();
        solids.fillStyle = this.tint(level / (LEVELS - 1), 0.5 + 0.85 * Math.max(0, dot(face.normal, light)), AMBER);
        solids.fill();
        solids.stroke();
      }
    }
  }

  // The color step of each cluster and of each of its txs: the newest by its
  // oldest tx, the highest rate or the largest brightest.
  private paint(): void {
    const layout = this.layout;
    if (!layout) return;
    const step = (cluster: StrandCluster) => {
      if (this.color === 'rate') return Math.round(rateLevel(clusterRate(cluster)) * (LEVELS - 1));
      if (this.color === 'cluster') return Math.round(clusterLevel(cluster.transactions.length) * (LEVELS - 1));
      return Math.round((1 - ageLevel(cluster.age, layout.oldest)) * (LEVELS - 1));
    };
    const { groups, group } = this;
    this.levels = Uint8Array.from(group, (at) => step(groups[at]));
    this.tones = Uint8Array.from(groups, step);
  }

  private request(): void {
    if (this.frame) return;
    this.frame = requestAnimationFrame((time) => {
      this.frame = 0;
      if (this.step(time)) this.request();
    });
  }

  private step(time: number): boolean {
    this.time = time;
    let moving = this.changing(time);
    if (this.rotate) {
      if (this.last && !this.drag) {
        const angle = -Math.min(100, time - this.last) * ROTATE;
        const [cos, sin] = [Math.cos(angle), Math.sin(angle)];
        const camera = this.camera;
        camera.azimuth = (camera.azimuth + angle) % TURN;
        [camera.x, camera.z] = [camera.x * cos + camera.z * sin, camera.z * cos - camera.x * sin];
      }

      this.last = time;
      moving = true;
    }

    this.draw();
    return moving;
  }

  private readonly resize = (): void => {
    this.ratio = Math.min(2, globalThis.devicePixelRatio || 1);
    this.canvas.width = Math.max(1, Math.round(this.canvas.clientWidth * this.ratio));
    this.canvas.height = Math.max(1, Math.round(this.canvas.clientHeight * this.ratio));
    this.request();
  };

  private draw(): void {
    const { context, pool, camera, palette } = this;
    const width = this.canvas.width / this.ratio;
    const height = this.canvas.height / this.ratio;
    const layout = this.layout;
    if (!layout) {
      context.setTransform(this.ratio, 0, 0, this.ratio, 0, 0);
      context.fillStyle = rgba(palette.surface, 1);
      context.fillRect(0, 0, width, height);
      return;
    }

    const level = Math.cos(camera.elevation);
    const ex = camera.x + camera.distance * level * Math.sin(camera.azimuth);
    const ey = camera.y + camera.distance * Math.sin(camera.elevation);
    const ez = camera.z + camera.distance * level * Math.cos(camera.azimuth);
    let [fx, fy, fz] = [camera.x - ex, camera.y - ey, camera.z - ez];
    const length = Math.hypot(fx, fy, fz);
    [fx, fy, fz] = [fx / length, fy / length, fz / length];
    const across = Math.hypot(fz, fx);
    const [rx, rz] = [-fz / across, fx / across];
    const [ux, uy, uz] = [-rz * fy, rz * fx - rx * fz, rx * fy];
    this.carve([rx, 0, rz], [ux, uy, uz], [fx, fy, fz]);
    const focal = height * 1.15;
    const [cx, cy] = [width / 2, height / 2];
    this.lens = [ex, ey, ez, fx, fy, fz, rx, rz, ux, uy, uz, focal, cx, cy];
    const point = [0, 0];
    const inside = (x: number, y: number, radius: number) =>
      x + radius > 0 && x - radius < width && y + radius > 0 && y - radius < height;

    // Screen point and scale (pixels per unit) at a scene point, or 0 behind.
    const project = (x: number, y: number, z: number): number => {
      const [vx, vy, vz] = [x - ex, y - ey, z - ez];
      const depth = vx * fx + vy * fy + vz * fz;
      if (depth < NEAR) return 0;
      const scale = focal / depth;
      point[0] = cx + (vx * rx + vz * rz) * scale;
      point[1] = cy - (vx * ux + vy * uy + vz * uz) * scale;
      return scale;
    };

    const count = layout.x.length;
    const { screenX, screenY, screenR, depths, order, drops, delays } = this;
    const { shapeX, shapeY, shapeR, shapeD } = this;
    const since = this.time - this.began;
    const spot = this.spot;
    const moving = this.began > 0 && this.fromX.length === count;
    const chosen = this.chosen();
    const dim = chosen < 0 ? 1 : 0.4;
    const { groups, group } = this;

    // Sets the screen place of the tx shown at the spot with a radius in
    // scene units, true where in view.
    const show = (index: number, size: number): boolean => {
      const scale = project(spot[0], spot[1], spot[2]);
      const radius = scale ? Math.max(0.8, size * scale) : 0;
      screenX[index] = point[0];
      screenY[index] = point[1];
      screenR[index] = radius;
      depths[index] = scale;
      return radius > 0 && inside(point[0], point[1], radius);
    };

    // A drop landed in view joins the pool at rest.
    while (this.landed < drops.length && since >= delays[drops[this.landed]] + DROP) {
      const index = drops[this.landed++];
      this.place(layout, index, since);
      if (show(index, groups[group[index]].radius)) this.stale = true;
    }

    // The pool at rest is drawn once and kept until the view, the pool or
    // the selection changes; while it glides it is drawn with each frame.
    const view = [camera.azimuth, camera.elevation, camera.distance, camera.x, camera.y, camera.z, width, height, this.ratio, chosen].join(' ');
    if (this.stale || view !== this.view || (moving && since < GLIDE)) {
      [this.stale, this.view] = [false, view];
      if (pool.canvas.width !== this.canvas.width || pool.canvas.height !== this.canvas.height)
        [pool.canvas.width, pool.canvas.height] = [this.canvas.width, this.canvas.height];
      pool.setTransform(this.ratio, 0, 0, this.ratio, 0, 0);
      pool.fillStyle = rgba(palette.surface, 1);
      pool.fillRect(0, 0, width, height);
      const line = (x0: number, y0: number, z0: number, x1: number, y1: number, z1: number) => {
        if (!project(x0, y0, z0)) return;
        const [sx, sy] = point;
        if (!project(x1, y1, z1)) return;
        pool.moveTo(sx, sy);
        pool.lineTo(point[0], point[1]);
      };

      // Rings on the ground at round rates, on the wall at round ages, and an
      // age pole at the right of the view, its ticks and the rate labels
      // drawn over the clusters.
      pool.font = `11px ${palette.font}`;
      pool.strokeStyle = rgba(palette.muted, 0.12);
      pool.lineWidth = 1;
      pool.beginPath();
      const ring = (radius: number, y: number) => {
        for (let step = 0; step < 72; step += 1) {
          const [a0, a1] = [(step * TURN) / 72, ((step + 1) * TURN) / 72];
          line(radius * Math.cos(a0), y, radius * Math.sin(a0), radius * Math.cos(a1), y, radius * Math.sin(a1));
        }
      };
      const ages = AGES.filter((age) => age < layout.oldest * 0.8);
      ages.push(layout.oldest);
      for (const rate of RATES) ring(Math.max(0.3, poolRateRadius(layout, rate)), GROUND);
      for (const age of ages) ring(STRAND_RADIUS, ageHeight(age, layout.oldest));
      line(POLE * rx, GROUND, POLE * rz, POLE * rx, STRAND_HEIGHT, POLE * rz);
      pool.stroke();

      // Each cluster where its first tx to show is, its txs all there for
      // the pointer; those in view, and the scales of the nearest and
      // farthest. The drops in the air are drawn over the pool, the selected
      // cluster opened over it.
      let [seen, near, far] = [0, 0, Infinity];
      groups.forEach((cluster, at) => {
        if (this.only && !this.ringed[at]) {
          for (const index of cluster.transactions) screenR[index] = depths[index] = 0;
          return;
        }
        const size = cluster.transactions.length > 1 ? cluster.radius * SOLID : cluster.radius;
        let first = true;
        for (const index of cluster.transactions) {
          if (this.aloft(index, since)) {
            screenR[index] = depths[index] = 0;
            continue;
          }
          this.place(layout, index, since);
          const visible = show(index, size);
          if (!first || !screenR[index]) continue;
          first = false;
          [shapeX[at], shapeY[at], shapeR[at], shapeD[at]] = [screenX[index], screenY[index], screenR[index], depths[index]];
          if (!visible || at === chosen) continue;
          order[seen++] = at;
          near = Math.max(near, shapeD[at]);
          far = Math.min(far, shapeD[at]);
        }
      });

      // The clusters in view sorted by slice, the farthest in the first,
      // and color step.
      const { runs, sorted, slices, tones } = this;
      const step = near > far ? SLICES / (1 / far - 1 / near) : 0;
      runs.fill(0);
      for (let item = 0; item < seen; item += 1) {
        const at = order[item];
        slices[at] = Math.min(SLICES - 1, Math.floor((1 / far - 1 / shapeD[at]) * step));
        runs[slices[at] * LEVELS + tones[at] + 1] += 1;
      }
      for (let run = 1; run < runs.length; run += 1) runs[run] += runs[run - 1];
      for (let item = 0; item < seen; item += 1) sorted[runs[slices[order[item]] * LEVELS + tones[order[item]]]++] = order[item];

      const shade = this.shade;
      const [shadeWidth, shadeHeight] = [Math.ceil(width / SHADE), Math.ceil(height / SHADE)];
      if (shade.canvas.width !== shadeWidth || shade.canvas.height !== shadeHeight)
        [shade.canvas.width, shade.canvas.height] = [shadeWidth, shadeHeight];

      // Under the clusters, a glow about each with a tx in the next block's
      // template, drawn coarse on the shade and laid over
      // the scene at one strength, so glows that overlap do not add up.
      const { ringed } = this;
      shade.clearRect(0, 0, shadeWidth, shadeHeight);
      shade.fillStyle = rgba(GLOW, 1);
      shade.beginPath();
      for (let item = 0; item < seen; item += 1) {
        const at = order[item];
        if (this.only || !ringed[at]) continue;
        const reach = (shapeR[at] * GLOW_REACH + GLOW_EDGE) / SHADE;
        shade.moveTo(shapeX[at] / SHADE + reach, shapeY[at] / SHADE);
        shade.arc(shapeX[at] / SHADE, shapeY[at] / SHADE, reach, 0, TURN);
      }
      shade.fill();
      pool.globalAlpha = dim * GLOW_LEVEL;
      pool.drawImage(shade.canvas, 0, 0, width, height);

      // Slice by slice from the farthest, the clusters of a color step
      // together: those too small for a shape flat squares, a lone tx a
      // shaded sphere, the others dodecahedrons.
      pool.globalAlpha = dim;
      let item = 0;
      runs.forEach((end, run) => {
        if (item === end) return;
        const tone = run % LEVELS;
        pool.fillStyle = this.tints[tone];
        pool.beginPath();
        for (; item < end; item += 1) {
          const at = sorted[item];
          const [x, y, radius] = [shapeX[at], shapeY[at], shapeR[at]];
          if (radius < SPECK && groups[at].transactions.length > 1) {
            pool.fillStyle = this.ambers[tone];
            pool.fillRect(x - radius, y - radius, radius * 2, radius * 2);
            pool.fillStyle = this.tints[tone];
          } else if (radius < SPECK) pool.rect(x - radius, y - radius, radius * 2, radius * 2);
          else if (groups[at].transactions.length > 1) this.solid(pool, tone, x, y, radius);
          else this.sphere(pool, tone, x, y, radius);
        }
        pool.fill();
      });
      pool.globalAlpha = 1;

      pool.fillStyle = rgba(palette.muted, 0.8);
      pool.textAlign = 'left';
      pool.textBaseline = 'middle';
      for (const rate of RATES) {
        const radius = poolRateRadius(layout, rate);
        if (project(-radius * rx, GROUND, -radius * rz)) pool.fillText(`${String(rate)} sat/vB`, point[0] + 4, point[1] + 8);
      }
      for (const age of ages)
        if (project(POLE * rx, ageHeight(age, layout.oldest), POLE * rz)) {
          pool.fillText(ageLabel(age), point[0] + 8, point[1]);
          pool.fillRect(point[0] - 3, point[1], 6, 1);
        }
    }

    context.setTransform(1, 0, 0, 1, 0, 0);
    context.drawImage(pool.canvas, 0, 0);
    context.setTransform(this.ratio, 0, 0, this.ratio, 0, 0);

    // The drops in the air, those that started, over the pool.
    context.globalAlpha = dim;
    for (let at = this.landed; at < drops.length && since > delays[drops[at]]; at += 1) {
      const index = drops[at];
      if (this.only && !this.ringed[group[index]]) continue;
      this.place(layout, index, since);
      if (!show(index, layout.radius[index])) continue;
      const radius = screenR[index];
      if (radius >= SPECK) {
        this.sphere(context, this.levels[index], screenX[index], screenY[index], radius);
        continue;
      }
      context.fillStyle = this.tints[this.levels[index]];
      context.fillRect(screenX[index] - radius, screenY[index] - radius, radius * 2, radius * 2);
    }
    context.globalAlpha = 1;

    this.drawGhosts(project, point);
    if (chosen >= 0) this.drawCluster(chosen, layout, since, project, point);
    this.drawHover(layout, chosen, width, height);
  }

  // The glow about a cluster of a radius at a screen point.
  private halo(context: CanvasRenderingContext2D, x: number, y: number, radius: number): void {
    const reach = radius * GLOW_REACH + GLOW_EDGE;
    context.drawImage(this.glow, x - reach, y - reach, 2 * reach, 2 * reach);
  }

  // The dodecahedron of a color step at a screen point.
  private solid(context: CanvasRenderingContext2D, level: number, x: number, y: number, radius: number): void {
    context.drawImage(this.solids.canvas, level * CELL, 0, SPRITE, SPRITE, x - radius, y - radius, 2 * radius, 2 * radius);
  }

  // The sphere of a color step at a screen point, in amber for a cluster.
  private sphere(context: CanvasRenderingContext2D, level: number, x: number, y: number, radius: number, amber = false): void {
    const sprites = amber ? this.amberSprites : this.sprites;
    context.drawImage(sprites, level * CELL, 0, SPRITE, SPRITE, x - radius, y - radius, 2 * radius, 2 * radius);
  }

  // The txs that left: into the block above the axis, or sinking as they fade.
  private drawGhosts(project: (x: number, y: number, z: number) => number, point: number[]): void {
    const { context, palette, time } = this;
    for (const ghost of this.ghosts) {
      let [x, y, z, radius, alpha] = [ghost.x, ghost.y, ghost.z, ghost.radius, 1];
      if (ghost.mined) {
        const along = ease((time - ghost.start - ghost.delay) / FLY);
        [x, y, z] = [lerp(x, 0, along), lerp(y, BLOCK, along), lerp(z, 0, along)];
        radius *= 1 - 0.6 * along;
      } else {
        const share = Math.max(0, (time - ghost.start - HOLD) / FADE);
        [y, alpha] = [y - 2 * share, 1 - share];
      }
      const scale = project(x, y, z);
      if (!scale || alpha <= 0) continue;
      context.globalAlpha = alpha;
      this.sphere(context, ghost.level, point[0], point[1], Math.max(0.8, radius * scale));
    }
    context.globalAlpha = 1;

    const block = this.block;
    if (!block) return;
    const since = time - block.start;
    const grown = Math.cbrt(Math.max(0.05, Math.min(1, since / (GATHER + FLY))));
    const rise = ease((since - GATHER - FLY) / RISE);
    const [half, center, spin] = [CUBE * grown, BLOCK + 6 * rise, since * 0.0008];
    const [cos, sin] = [Math.cos(spin), Math.sin(spin)];
    const corners: [number, number, number][] = [];
    for (let corner = 0; corner < 8; corner += 1) {
      const [dx, dy, dz] = [corner & 1, (corner >> 1) & 1, (corner >> 2) & 1].map((bit) => (bit ? half : -half));
      const scale = project(dx * cos - dz * sin, center + dy, dx * sin + dz * cos);
      if (!scale) return;
      corners.push([point[0], point[1], scale]);
    }
    const faces = FACES.map((face, side) => ({
      face,
      side,
      near: face.reduce((sum, corner) => sum + corners[corner][2], 0),
    })).sort((left, right) => left.near - right.near);
    context.globalAlpha = 1 - rise;
    context.strokeStyle = rgba(palette.text, 0.7);
    context.lineWidth = 1;
    for (const { face, side } of faces) {
      context.fillStyle = mixColor(palette.accent, palette.surface, side === 3 ? 95 : 55 + 8 * side);
      context.beginPath();
      face.forEach((corner, at) => {
        const [x, y] = corners[corner];
        if (at === 0) context.moveTo(x, y);
        else context.lineTo(x, y);
      });
      context.closePath();
      context.fill();
      context.stroke();
    }
    if (project(0, center + half + 1.2, 0)) {
      context.font = `12px ${palette.font}`;
      context.textAlign = 'center';
      context.textBaseline = 'bottom';
      context.fillStyle = rgba(palette.text, 1);
      const [low, high] = [Math.min(...block.heights), Math.max(...block.heights)];
      const name = low < high ? `Blocks ${formatInteger(low)}–${formatInteger(high)}` : `Block ${formatInteger(high)}`;
      const share = `${formatInteger(block.count)} of ${formatInteger(block.total)} txs from the pool`;
      context.fillText(`${name} · ${share}`, point[0], point[1]);
    }
    context.globalAlpha = 1;
  }

  // The selected cluster opened into its strand over the rest: its txs in
  // pool order from where they rest to their places, threaded each to the
  // next, the selected with its inputs and outputs.
  private drawCluster(
    at: number,
    layout: StrandLayout,
    since: number,
    project: (x: number, y: number, z: number) => number,
    point: number[]
  ): void {
    const { context, palette, screenX, screenY, screenR, depths, spot } = this;
    const along = this.animate ? ease((this.time - this.opened) / OPEN) : 1;
    const members = this.groups[at].transactions.filter((index) => !this.aloft(index, since));
    const amber = this.groups[at].transactions.length > 1;
    const hue = amber ? AMBER : palette.accent;
    for (const index of members) {
      this.place(layout, index, since);
      const scale = project(
        lerp(spot[0], layout.x[index], along),
        lerp(spot[1], layout.y[index], along),
        lerp(spot[2], layout.z[index], along)
      );
      [screenX[index], screenY[index], depths[index]] = [point[0], point[1], scale];
      screenR[index] = scale ? Math.max(3, layout.radius[index] * scale) : 0;
    }
    context.strokeStyle = rgba(hue, 0.9);
    context.lineWidth = 2;
    context.beginPath();
    members.forEach((index, position) => {
      if (position === 0 || !screenR[index] || !screenR[members[position - 1]]) return;
      context.moveTo(screenX[members[position - 1]], screenY[members[position - 1]]);
      context.lineTo(screenX[index], screenY[index]);
    });
    context.stroke();
    for (const index of members)
      if (!this.only && this.listed[index] && screenR[index]) this.halo(context, screenX[index], screenY[index], screenR[index]);
    for (const index of [...members].sort((left, right) => depths[left] - depths[right]))
      if (screenR[index]) this.sphere(context, this.levels[index], screenX[index], screenY[index], screenR[index], amber);
    if (along < 1) this.request();

    const index = this.selected;
    if (!screenR[index]) return;
    const [x, y, radius] = [screenX[index], screenY[index], Math.max(5, screenR[index] + 2)];
    const focus = this.focus;
    if (focus) {
      const spray = (count: number, from: number, to: number, reach: number, ring: boolean) => {
        context.strokeStyle = rgba(ring ? hue : palette.text, 0.85);
        context.lineWidth = 1.2;
        for (let at = 0; at < count; at += 1) {
          const angle = count > 1 ? from + ((to - from) * at) / (count - 1) : (from + to) / 2;
          const [dx, dy] = [Math.cos(angle), Math.sin(angle)];
          context.beginPath();
          context.moveTo(x + dx * radius, y + dy * radius);
          context.lineTo(x + dx * reach, y + dy * reach);
          context.stroke();
          if (ring) {
            context.beginPath();
            context.arc(x + dx * (reach + 3), y + dy * (reach + 3), 3, 0, TURN);
            context.stroke();
          }
        }
      };
      spray(Math.min(focus.inputs, 32), Math.PI * 0.6, Math.PI * 1.4, radius + 26, false);
      spray(Math.min(focus.outputs, 32), -Math.PI * 0.4, Math.PI * 0.4, radius + 26, true);
    }
    context.strokeStyle = rgba(palette.text, 1);
    context.lineWidth = 2;
    context.beginPath();
    context.arc(x, y, radius, 0, TURN);
    context.stroke();
  }

  // The cluster under the pointer, in the open one its tx.
  private drawHover(layout: StrandLayout, chosen: number, width: number, height: number): void {
    const index = this.hover;
    if (index < 0 || !this.pointer) return;
    const { context, palette } = this;
    const cluster = this.groups[this.group[index]];
    const age =
      this.group[index] === chosen ? `this tx ${ageLabel(layout.age[index])}` : `oldest tx ${ageLabel(cluster.age)}`;
    const listed = this.group[index] === chosen ? this.listed[index] : this.ringed[this.group[index]];
    const lines = [
      `${formatTemplateRate(clusterRate(cluster))} sat/vB cluster · ${formatInteger(cluster.transactions.length)} txs`,
      `${formatInteger(cluster.size)} vB · ${age} in pool${listed ? ' · next block' : ''}`,
    ];
    context.font = `12px ${palette.font}`;
    context.textAlign = 'left';
    context.textBaseline = 'top';
    const boxWidth = Math.max(...lines.map((text) => context.measureText(text).width)) + 20;
    const x = Math.min(this.pointer[0] + 14, width - boxWidth - 6);
    const y = Math.min(this.pointer[1] + 14, height - 50);
    context.fillStyle = rgba(palette.surface, 0.95);
    context.strokeStyle = rgba(palette.accent, 0.6);
    context.lineWidth = 1;
    context.beginPath();
    context.rect(x, y, boxWidth, 42);
    context.fill();
    context.stroke();
    context.fillStyle = rgba(palette.text, 1);
    context.fillText(lines[0], x + 10, y + 7);
    context.fillStyle = rgba(palette.muted, 1);
    context.fillText(lines[1], x + 10, y + 23);
  }

  // Nearest bead in front under the point, or -1.
  private pick(x: number, y: number): number {
    let best = -1;
    let nearest = Infinity;
    for (let index = 0; index < this.screenR.length; index += 1) {
      const radius = this.screenR[index];
      if (!radius) continue;
      const distance = Math.hypot(this.screenX[index] - x, this.screenY[index] - y);
      if (distance > Math.max(4, radius)) continue;
      const score = distance - this.depths[index];
      if (score < nearest) [best, nearest] = [index, score];
    }
    return best;
  }

  private local(event: PointerEvent): [number, number] {
    const bounds = this.canvas.getBoundingClientRect();
    return [event.clientX - bounds.left, event.clientY - bounds.top];
  }

  private readonly pointerDown = (event: PointerEvent): void => {
    this.canvas.setPointerCapture(event.pointerId);
    const [x, y] = this.local(event);
    this.touches.set(event.pointerId, [x, y]);
    if (this.touches.size > 1) {
      if (this.drag) this.drag.moved = true;
      return;
    }
    this.drag = { x, y, startX: x, startY: y, pan: event.shiftKey || event.button === 2, moved: false };
    this.hover = -1;
  };

  private readonly pointerMove = (event: PointerEvent): void => {
    const [x, y] = this.local(event);
    const last = this.touches.get(event.pointerId);
    if (last && this.touches.size > 1) {
      this.gesture(event.pointerId, last, [x, y]);
      return;
    }
    if (last) this.touches.set(event.pointerId, [x, y]);
    const drag = this.drag;
    if (!drag) {
      this.pointer = [x, y];
      const hover = this.pick(x, y);
      if (hover !== this.hover) {
        this.hover = hover;
        this.request();
      }
      return;
    }

    const [dx, dy] = [x - drag.x, y - drag.y];
    [drag.x, drag.y] = [x, y];
    if (Math.abs(x - drag.startX) + Math.abs(y - drag.startY) > 4) drag.moved = true;
    if (drag.pan) this.pan(dx, dy);
    else {
      this.camera.azimuth -= dx * 0.006;
      this.camera.elevation = Math.max(0.05, Math.min(1.5, this.camera.elevation + dy * 0.005));
    }
    this.request();
  };

  private readonly pointerUp = (event: PointerEvent): void => {
    if (this.release(event)) return;
    const drag = this.drag;
    this.drag = null;
    if (!drag || drag.moved) return;
    this.onSelect(this.pick(...this.local(event)));
  };

  private readonly pointerCancel = (event: PointerEvent): void => {
    if (!this.release(event)) this.drag = null;
  };

  // Ends a pointer, true if others remain, the drag then following one of them.
  private release(event: PointerEvent): boolean {
    this.touches.delete(event.pointerId);
    const [rest] = this.touches.values();
    if (!rest) return false;
    const [x, y] = rest;
    this.drag = { x, y, startX: x, startY: y, pan: false, moved: true };
    return true;
  }

  // Two pointers pan by their midpoint, zoom by their spread and turn by
  // their angle, each following the fingers.
  private gesture(id: number, last: [number, number], next: [number, number]): void {
    const other = [...this.touches].find(([key]) => key !== id)?.[1];
    this.touches.set(id, next);
    if (!other) return;
    const [ox, oy] = other;
    const before = Math.hypot(last[0] - ox, last[1] - oy);
    const after = Math.hypot(next[0] - ox, next[1] - oy);
    const angle = Math.atan2(next[1] - oy, next[0] - ox) - Math.atan2(last[1] - oy, last[0] - ox);
    this.pan((next[0] - last[0]) / 2, (next[1] - last[1]) / 2);
    this.camera.azimuth += Math.atan2(Math.sin(angle), Math.cos(angle));
    if (before > 0 && after > 0) this.zoom(before / after, (next[0] + ox) / 2, (next[1] + oy) / 2);
    this.request();
  }

  private readonly pointerLeave = (): void => {
    this.pointer = null;
    if (this.hover < 0) return;
    this.hover = -1;
    this.request();
  };

  private readonly contextMenu = (event: MouseEvent): void => {
    event.preventDefault();
  };

  private readonly wheel = (event: WheelEvent): void => {
    event.preventDefault();
    const bounds = this.canvas.getBoundingClientRect();
    this.zoom(Math.exp(event.deltaY * 0.0012), event.clientX - bounds.left, event.clientY - bounds.top);
  };

  private readonly keyDown = (event: KeyboardEvent): void => {
    const camera = this.camera;
    switch (event.key) {
      case 'ArrowLeft': {
        camera.azimuth += 0.08;
        break;
      }
      case 'ArrowRight': {
        camera.azimuth -= 0.08;
        break;
      }
      case 'ArrowUp': {
        camera.elevation = Math.min(1.5, camera.elevation + 0.06);
        break;
      }
      case 'ArrowDown': {
        camera.elevation = Math.max(0.05, camera.elevation - 0.06);
        break;
      }
      case '+':
      case '=': {
        this.zoom(0.9);
        break;
      }
      case '-': {
        this.zoom(1.1);
        break;
      }
      default: {
        return;
      }
    }
    event.preventDefault();
    this.request();
  };

  // Moves the scene with the pointer by pixels across the canvas.
  private pan(dx: number, dy: number): void {
    const camera = this.camera;
    const scale = camera.distance * 0.0016;
    const [sin, cos] = [Math.sin(camera.azimuth), Math.cos(camera.azimuth)];
    camera.x += (-dx * cos - dy * sin) * scale;
    camera.z += (dx * sin - dy * cos) * scale;
  }

  // Moves the eye toward or away from the scene point under a canvas point,
  // the bead there if any, keeping it in place, and without one toward what
  // it looks at.
  private zoom(factor: number, x?: number, y?: number): void {
    const camera = this.camera;
    const lens = this.lens;
    const at = x !== undefined && y !== undefined ? this.pick(x, y) : -1;
    const reach = at >= 0 && lens.length > 0 ? lens[11] / this.depths[at] : camera.distance;
    const share =
      factor < 1 ? Math.min(1, Math.max(CLOSEST / reach, factor)) : Math.min(FARTHEST / camera.distance, factor);
    const distance = camera.distance * share;
    if (x !== undefined && y !== undefined && lens.length > 0) {
      const [ex, ey, ez, fx, fy, fz, rx, rz, ux, uy, uz, focal, cx, cy] = lens;
      const [across, up] = [(x - cx) / focal, (cy - y) / focal];
      const point = [
        ex + (fx + across * rx + up * ux) * reach,
        ey + (fy + up * uy) * reach,
        ez + (fz + across * rz + up * uz) * reach,
      ];
      camera.x = point[0] + (camera.x - point[0]) * share;
      camera.y = point[1] + (camera.y - point[1]) * share;
      camera.z = point[2] + (camera.z - point[2]) * share;
    }
    camera.distance = distance;
    this.request();
  }
}

// What a color shows, and the meanings of its darkest and brightest steps.
export function strandLegend(color: StrandColor, oldest: number): [string, string, string] {
  if (color === 'rate') return ['cluster fee rate, sat/vB (log)', `≤ ${String(FLOOR_RATE)}`, `≥ ${String(RATE_CEILING)}`];
  if (color === 'cluster') return ['cluster size, txs (log)', '1', String(CLUSTER_LIMIT)];
  return ['time in pool (log)', ageLabel(oldest), 'new'];
}

// The color steps of a lone tx, darkest to brightest, as a CSS gradient.
export function strandGradient(): string {
  const accent = 'var(--theme-accent)';
  const low = `color-mix(in srgb, ${accent} 30%, var(--theme-surface))`;
  const high = `color-mix(in srgb, var(--theme-text-primary) 55%, ${accent})`;
  return `linear-gradient(to right, ${low}, ${accent} ${String(ACCENT_LEVEL * 100)}%, ${high})`;
}
