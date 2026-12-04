import { formatInteger } from './format';
import { RATE_CEILING, formatTemplateRate } from './pool-template';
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
  type StrandLayout,
} from './pool-strand';
import { mixColor, type ScenePalette } from './template-scene';

// The pool's strands drawn in 3D on a 2D canvas, turning on the age axis.

const TURN = 2 * Math.PI;
const ROTATE = TURN / 90_000;
const GROUND = -0.5;
const ACCENT_LEVEL = 0.7;
const RATES = [0.1, 1, 10, 100];
const AGES = [600, 3_600, 21_600, 86_400, 259_200];
const POLE = STRAND_RADIUS + 1.5;
// Scale down of the canvas the shadows are drawn on.
const SHADE = 4;
// Beads smaller in pixels are flat squares without seam or shadow.
const SPECK = 1.6;
// Color steps of the beads, each a shaded sphere drawn once at this size,
// side by side on one canvas a gap apart, so drawing them shares one image.
const LEVELS = 32;
const SPRITE = 128;
const CELL = SPRITE + 8;
// Slices of the depth in view, drawn farthest first: in each the specks,
// a path per color step, then the spheres.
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

// The color steps of the legend, in pixels each.
const LEGEND = 4;

// What the color of a bead shows.
export type StrandColor = 'age' | 'own' | 'cluster';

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

const ease = (share: number) => 1 - (1 - Math.min(1, Math.max(0, share))) ** 3;
const lerp = (from: number, to: number, share: number) => from + (to - from) * share;

const rgba = (color: readonly number[], alpha: number) =>
  `rgba(${String(color[0])},${String(color[1])},${String(color[2])},${String(alpha)})`;

function ageLabel(seconds: number): string {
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
  private ghosts: Ghost[] = [];
  private mined: { height: number; hashes: Set<string> }[] = [];
  // The block above the axis: the heights it stands for, their txs, and how
  // many of them flew to it from the pool.
  private block: { heights: number[]; total: number; count: number; start: number } | null = null;
  private time = 0;
  private levels = new Uint8Array(0);
  private tints: string[] = [];
  private readonly sprites = document.createElement('canvas');
  private cluster = new Uint32Array(0);
  private screenX = new Float32Array(0);
  private screenY = new Float32Array(0);
  private screenR = new Float32Array(0);
  private depths = new Float32Array(0);
  private order = new Uint32Array(0);
  // The specks in view by slice and color step, and where each such run ends.
  private sorted = new Uint32Array(0);
  private slices = new Uint8Array(0);
  private readonly runs = new Uint32Array(SLICES * LEVELS + 1);
  private camera = homeCamera();
  private selected = -1;
  private focus: StrandFocus | null = null;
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
    private readonly onSelect: (transaction: number) => void,
    private readonly animate: boolean
  ) {
    const context = canvas.getContext('2d');
    if (!context) throw new Error('Canvas 2D context unavailable.');
    this.context = context;
    const pool = document.createElement('canvas').getContext('2d');
    const shade = document.createElement('canvas').getContext('2d');
    if (!pool || !shade) throw new Error('Canvas 2D context unavailable.');
    this.pool = pool;
    this.shade = shade;
    canvas.addEventListener('pointerdown', this.pointerDown);
    canvas.addEventListener('pointermove', this.pointerMove);
    canvas.addEventListener('pointerup', this.pointerUp);
    canvas.addEventListener('pointercancel', this.pointerCancel);
    canvas.addEventListener('pointerleave', this.pointerLeave);
    canvas.addEventListener('contextmenu', this.contextMenu);
    canvas.addEventListener('wheel', this.wheel, { passive: false });
    canvas.addEventListener('keydown', this.keyDown);
    this.dye();
    this.observer = new ResizeObserver(this.resize);
    this.observer.observe(canvas);
    this.resize();
  }

  destroy(): void {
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
    this.cluster = new Uint32Array(count);
    for (const [id, cluster] of layout.clusters)
      for (const index of cluster.transactions) this.cluster[index] = id;
    this.screenX = new Float32Array(count);
    this.screenY = new Float32Array(count);
    this.screenR = new Float32Array(count);
    this.depths = new Float32Array(count);
    this.order = new Uint32Array(count);
    this.sorted = new Uint32Array(count);
    this.slices = new Uint8Array(count);
    this.hover = -1;
    this.hashes = hashes ?? null;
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
  setFocus(focus: StrandFocus | null): void {
    this.selected = focus?.transaction ?? -1;
    this.focus = focus;
    this.request();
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

  // Puts where a bead of the layout shows, the time since the change, in the
  // spot, false while it waits in the sky.
  private place(layout: StrandLayout, index: number, since: number): boolean {
    const spot = this.spot;
    spot[0] = layout.x[index];
    spot[1] = layout.y[index];
    spot[2] = layout.z[index];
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
      else [fromX[index], fromY[index], fromZ[index]] = [layout.x[index], SKY, layout.z[index]];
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
        x: before.x[index],
        y: before.y[index],
        z: before.z[index],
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
    const palette = this.palette;
    const tint = (share: number, shade = 1) =>
      share <= ACCENT_LEVEL
        ? mixColor(palette.accent, palette.surface, 30 + (70 * share) / ACCENT_LEVEL, shade)
        : mixColor(palette.text, palette.accent, (55 * (share - ACCENT_LEVEL)) / (1 - ACCENT_LEVEL), shade);

    this.tints = Array.from({ length: LEVELS }, (_, level) => tint(level / (LEVELS - 1)));
    const sprites = this.sprites;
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

  // The color step of each tx: the newest, the highest own rate or the
  // largest cluster brightest.
  private paint(): void {
    const layout = this.layout;
    if (!layout) return;
    const share = (index: number) => {
      if (this.color === 'own') return rateLevel(layout.own[index]);
      if (this.color === 'cluster')
        return clusterLevel(layout.clusters.get(this.cluster[index])?.transactions.length ?? 1);
      return 1 - ageLevel(layout.age[index], layout.oldest);
    };
    this.levels = Uint8Array.from(layout.age, (_, index) => Math.round(share(index) * (LEVELS - 1)));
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
    const focal = height * 1.15;
    const [cx, cy] = [width / 2, height / 2];
    const point = [0, 0];
    const inside = (x: number, y: number, radius: number) =>
      x + radius > 0 && x - radius < width && y + radius > 0 && y - radius < height;

    // Screen point and scale (pixels per unit) at a scene point, or 0 behind.
    const project = (x: number, y: number, z: number): number => {
      const [vx, vy, vz] = [x - ex, y - ey, z - ez];
      const depth = vx * fx + vy * fy + vz * fz;
      if (depth < 0.2) return 0;
      const scale = focal / depth;
      point[0] = cx + (vx * rx + vz * rz) * scale;
      point[1] = cy - (vx * ux + vy * uy + vz * uz) * scale;
      return scale;
    };

    const count = layout.x.length;
    const { screenX, screenY, screenR, depths, order, drops, delays } = this;
    const since = this.time - this.began;
    const spot = this.spot;
    const moving = this.began > 0 && this.fromX.length === count;
    const chosen = this.selected >= 0 && this.selected < count ? this.cluster[this.selected] : -1;
    const dim = chosen < 0 ? 1 : 0.4;

    // Sets the screen place of the tx shown at the spot, true where in view.
    const show = (index: number): boolean => {
      const scale = project(spot[0], spot[1], spot[2]);
      const radius = scale ? Math.max(0.8, layout.radius[index] * scale) : 0;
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
      if (show(index)) this.stale = true;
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
      // age pole beside the wall with its ticks; rate labels on the far side.
      pool.font = `11px ${palette.font}`;
      pool.textAlign = 'left';
      pool.textBaseline = 'middle';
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
      line(POLE, GROUND, 0, POLE, STRAND_HEIGHT, 0);
      pool.stroke();
      pool.fillStyle = rgba(palette.muted, 0.8);
      for (const rate of RATES)
        if (project(-poolRateRadius(layout, rate), GROUND, 0)) pool.fillText(`${String(rate)} sat/vB`, point[0] + 4, point[1] + 8);
      for (const age of ages)
        if (project(POLE, ageHeight(age, layout.oldest), 0)) {
          pool.fillText(ageLabel(age), point[0] + 8, point[1]);
          pool.fillRect(point[0] - 3, point[1], 6, 1);
        }

      // The beads in view, the spheres from the front of the order and the
      // specks from its back, and the scales of the nearest and farthest;
      // the drops in the air are drawn over the pool.
      let [spheres, specks, near, far] = [0, 0, 0, Infinity];
      for (let index = 0; index < count; index += 1) {
        if (moving && this.entering[index] === 1 && since < delays[index] + DROP) {
          screenR[index] = depths[index] = 0;
          continue;
        }
        this.place(layout, index, since);
        if (!show(index)) continue;
        if (screenR[index] >= SPECK) order[spheres++] = index;
        else order[count - ++specks] = index;
        near = Math.max(near, depths[index]);
        far = Math.min(far, depths[index]);
      }
      const beads = order.subarray(0, spheres).sort((left, right) => depths[left] - depths[right]);

      // The slice of each bead in view, the farthest in the first, and the
      // specks sorted by slice and color step.
      const { runs, sorted, slices, levels } = this;
      const step = near > far ? SLICES / (1 / far - 1 / near) : 0;
      const slice = (index: number) => Math.min(SLICES - 1, Math.floor((1 / far - 1 / depths[index]) * step));
      for (let at = 0; at < spheres; at += 1) slices[beads[at]] = slice(beads[at]);
      runs.fill(0);
      for (let at = count - specks; at < count; at += 1) {
        const index = order[at];
        slices[index] = slice(index);
        runs[slices[index] * LEVELS + levels[index] + 1] += 1;
      }
      for (let run = 1; run < runs.length; run += 1) runs[run] += runs[run - 1];
      for (let at = count - specks; at < count; at += 1) {
        const index = order[at];
        sorted[runs[slices[index] * LEVELS + levels[index]]++] = index;
      }

      // Each bead's shadow straight below on the ground, flattened by the
      // view, drawn coarse on the shade and stretched over the scene, which
      // softens it; where shadows overlap they darken.
      const shade = this.shade;
      const [shadeWidth, shadeHeight] = [Math.ceil(width / SHADE), Math.ceil(height / SHADE)];
      if (shade.canvas.width !== shadeWidth || shade.canvas.height !== shadeHeight)
        [shade.canvas.width, shade.canvas.height] = [shadeWidth, shadeHeight];
      shade.clearRect(0, 0, shadeWidth, shadeHeight);
      shade.fillStyle = rgba([0, 0, 0], 0.45);
      const flat = Math.sin(camera.elevation);
      for (let index = 0; index < count; index += 1) {
        if (screenR[index] < SPECK || !project(layout.x[index], GROUND, layout.z[index])) continue;
        const radius = Math.max(0.5, (screenR[index] * 1.2) / SHADE);
        shade.fillRect(point[0] / SHADE - radius, point[1] / SHADE - radius * flat, 2 * radius, 2 * radius * flat);
      }
      pool.drawImage(shade.canvas, 0, 0, width, height);

      pool.strokeStyle = rgba(palette.accent, chosen < 0 ? 0.28 : 0.12);
      pool.lineWidth = 1;
      pool.beginPath();
      const threads = layout.threads;
      for (let at = 0; at < threads.length; at += 2) {
        const [from, to] = [threads[at], threads[at + 1]];
        if (!screenR[from] || !screenR[to]) continue;
        pool.moveTo(screenX[from], screenY[from]);
        pool.lineTo(screenX[to], screenY[to]);
      }
      pool.stroke();

      // Slice by slice from the farthest: specks too small for a sphere are
      // flat squares, one path per color step; over them each bead a shaded
      // sphere with the seam of the block view's boxes.
      pool.globalAlpha = dim;
      let [speck, sphere] = [0, 0];
      for (let part = 0; part < SLICES; part += 1) {
        for (let tone = 0; tone < LEVELS; tone += 1) {
          const end = runs[part * LEVELS + tone];
          if (speck === end) continue;
          pool.fillStyle = this.tints[tone];
          pool.beginPath();
          for (; speck < end; speck += 1) {
            const index = sorted[speck];
            const radius = screenR[index];
            pool.rect(screenX[index] - radius, screenY[index] - radius, radius * 2, radius * 2);
          }
          pool.fill();
        }
        for (; sphere < spheres && slices[beads[sphere]] <= part; sphere += 1) {
          const index = beads[sphere];
          this.sphere(pool, levels[index], screenX[index], screenY[index], screenR[index]);
        }
      }
      pool.globalAlpha = 1;

      // Over the beads, what the color shows, from its darkest step to its
      // brightest.
      const [title, darkest, brightest] = this.legend(layout);
      pool.fillStyle = rgba(palette.surface, 0.8);
      pool.fillRect(0, 0, 24 + LEVELS * LEGEND, 56);
      pool.fillStyle = rgba(palette.muted, 0.8);
      pool.textAlign = 'left';
      pool.textBaseline = 'top';
      pool.fillText(title, 12, 10);
      pool.fillText(darkest, 12, 36);
      pool.textAlign = 'right';
      pool.fillText(brightest, 12 + LEVELS * LEGEND, 36);
      this.tints.forEach((tint, tone) => {
        pool.fillStyle = tint;
        pool.fillRect(12 + tone * LEGEND, 25, LEGEND, 7);
      });
    }

    context.setTransform(1, 0, 0, 1, 0, 0);
    context.drawImage(pool.canvas, 0, 0);
    context.setTransform(this.ratio, 0, 0, this.ratio, 0, 0);

    // The drops in the air, those that started, over the pool.
    context.globalAlpha = dim;
    for (let at = this.landed; at < drops.length && since > delays[drops[at]]; at += 1) {
      const index = drops[at];
      this.place(layout, index, since);
      if (!show(index)) continue;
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
    if (chosen >= 0) this.drawCluster(chosen, layout);
    this.drawHover(layout, width, height);
  }

  // The legend's title and the meanings of its darkest and brightest steps.
  private legend(layout: StrandLayout): [string, string, string] {
    if (this.color === 'own')
      return ['Own fee rate, log scale', `≤ ${String(FLOOR_RATE)}`, `≥ ${String(RATE_CEILING)} sat/vB`];
    if (this.color === 'cluster') return ['Cluster size, log scale', '1 tx', `${String(CLUSTER_LIMIT)} txs`];
    return ['Time in pool, log scale', ageLabel(layout.oldest), 'new'];
  }

  // The sphere of a color step at a screen point.
  private sphere(context: CanvasRenderingContext2D, level: number, x: number, y: number, radius: number): void {
    context.drawImage(this.sprites, level * CELL, 0, SPRITE, SPRITE, x - radius, y - radius, 2 * radius, 2 * radius);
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

  // The selected cluster over the rest, its tx with its inputs and outputs.
  private drawCluster(id: number, layout: StrandLayout): void {
    const { context, palette, screenX, screenY, screenR } = this;
    const members = layout.clusters.get(id)?.transactions ?? [];
    context.strokeStyle = rgba(palette.accent, 0.9);
    context.lineWidth = 2;
    context.beginPath();
    members.forEach((index, position) => {
      if (position === 0 || !screenR[index] || !screenR[members[position - 1]]) return;
      context.moveTo(screenX[members[position - 1]], screenY[members[position - 1]]);
      context.lineTo(screenX[index], screenY[index]);
    });
    context.stroke();
    for (const index of members)
      if (screenR[index]) this.sphere(context, this.levels[index], screenX[index], screenY[index], Math.max(3, screenR[index]));

    const index = this.selected;
    if (!screenR[index]) return;
    const [x, y, radius] = [screenX[index], screenY[index], Math.max(5, screenR[index] + 2)];
    const focus = this.focus;
    if (focus) {
      const spray = (count: number, from: number, to: number, reach: number, ring: boolean) => {
        context.strokeStyle = rgba(ring ? palette.accent : palette.text, 0.85);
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

  private drawHover(layout: StrandLayout, width: number, height: number): void {
    const index = this.hover;
    if (index < 0 || !this.pointer) return;
    const { context, palette } = this;
    const cluster = layout.clusters.get(this.cluster[index]);
    if (!cluster) return;
    const lines = [
      `${formatTemplateRate(clusterRate(cluster))} sat/vB cluster · ${formatInteger(cluster.transactions.length)} txs`,
      `${formatInteger(cluster.size)} vB · this tx ${ageLabel(layout.age[index])} in pool`,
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
    const picked = this.pick(...this.local(event));
    if (picked >= 0) this.onSelect(picked);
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
    if (before > 0 && after > 0) this.zoom(before / after);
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
    this.zoom(Math.exp(event.deltaY * 0.0012));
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

  private zoom(factor: number): void {
    this.camera.distance = Math.max(4, Math.min(140, this.camera.distance * factor));
    this.request();
  }
}

