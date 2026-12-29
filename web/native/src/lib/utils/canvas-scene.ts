export type Rgb = readonly [number, number, number];

export interface ScenePalette {
  surface: Rgb;
  accent: Rgb;
  text: Rgb;
  muted: Rgb;
  font: string;
}

export function parseHexColor(value: string, fallback: Rgb): Rgb {
  const hex = /^#([\da-f]{3}|[\da-f]{6})$/i.exec(value.trim())?.[1];
  if (!hex) return fallback;
  const full = hex.length === 3 ? hex.replaceAll(/./g, '$&$&') : hex;
  const channel = (offset: number) => Number.parseInt(full.slice(offset, offset + 2), 16);
  return [channel(0), channel(2), channel(4)];
}

// The canvas counterpart of color-mix: share percent of the tint over the base.
export function mixColor(tint: Rgb, base: Rgb, share: number, shade = 1): string {
  const part = (index: number) =>
    String(Math.round(((tint[index] * share) / 100 + (base[index] * (100 - share)) / 100) * shade));
  return `rgb(${part(0)},${part(1)},${part(2)})`;
}

export const rgba = (color: readonly number[], alpha: number) =>
  `rgba(${String(color[0])},${String(color[1])},${String(color[2])},${String(alpha)})`;

export interface Camera {
  azimuth: number;
  elevation: number;
  distance: number;
  x: number;
  y: number;
  z: number;
}

interface Drag {
  x: number;
  y: number;
  startX: number;
  startY: number;
  pan: boolean;
  moved: boolean;
}

// Shared camera, frame scheduling and input for the template and pool canvases.
// Each scene supplies its own hit testing, rendering and zoom constraints.
export abstract class CanvasScene {
  protected readonly context: CanvasRenderingContext2D;
  private readonly observer: ResizeObserver;
  protected hover = -1;
  protected pointer: [number, number] | null = null;
  protected drag: Drag | null = null;
  private touches = new Map<number, [number, number]>();
  private frame = 0;
  protected ratio = 1;
  protected palette: ScenePalette = {
    surface: [31, 33, 28],
    accent: [255, 160, 34],
    text: [237, 237, 237],
    muted: [207, 207, 207],
    font: 'sans-serif',
  };

  protected constructor(
    protected readonly canvas: HTMLCanvasElement,
    protected camera: Camera,
    private readonly minElevation: number,
    private readonly maxElevation: number
  ) {
    const context = canvas.getContext('2d');
    if (!context) throw new Error('Canvas 2D context unavailable.');
    this.context = context;
    this.observer = new ResizeObserver(this.resize);
  }

  protected abstract step(time: number): boolean;
  protected abstract pick(x: number, y: number): number;
  protected abstract select(index: number): void;
  protected abstract zoom(factor: number, x?: number, y?: number): void;
  protected onGrab?(): void;

  protected start(): void {
    const { canvas } = this;
    canvas.addEventListener('pointerdown', this.pointerDown);
    canvas.addEventListener('pointermove', this.pointerMove);
    canvas.addEventListener('pointerup', this.pointerUp);
    canvas.addEventListener('pointercancel', this.pointerCancel);
    canvas.addEventListener('pointerleave', this.pointerLeave);
    canvas.addEventListener('contextmenu', this.contextMenu);
    canvas.addEventListener('wheel', this.wheel, { passive: false });
    canvas.addEventListener('keydown', this.keyDown);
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

  protected request(): void {
    if (this.frame) return;
    this.frame = requestAnimationFrame((time) => {
      this.frame = 0;
      if (this.step(time)) this.request();
    });
  }

  private readonly resize = (): void => {
    this.ratio = Math.min(2, globalThis.devicePixelRatio || 1);
    this.canvas.width = Math.max(1, Math.round(this.canvas.clientWidth * this.ratio));
    this.canvas.height = Math.max(1, Math.round(this.canvas.clientHeight * this.ratio));
    this.request();
  };

  protected tooltip(pointer: [number, number], width: number, height: number, lines: [string, string]): void {
    const { context, palette } = this;
    context.font = `12px ${palette.font}`;
    context.textAlign = 'left';
    const boxWidth = Math.max(context.measureText(lines[0]).width, context.measureText(lines[1]).width) + 20;
    const x = Math.min(pointer[0] + 14, width - boxWidth - 6);
    const y = Math.min(pointer[1] + 14, height - 50);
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

  private local(event: MouseEvent): [number, number] {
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
    this.onGrab?.();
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
      this.camera.elevation = Math.max(this.minElevation, Math.min(this.maxElevation, this.camera.elevation + dy * 0.005));
    }
    this.request();
  };

  private readonly pointerUp = (event: PointerEvent): void => {
    if (this.release(event)) return;
    const drag = this.drag;
    this.drag = null;
    if (!drag || drag.moved) return;
    this.select(this.pick(...this.local(event)));
  };

  private readonly pointerCancel = (event: PointerEvent): void => {
    if (!this.release(event)) this.drag = null;
  };

  // Ends a pointer, true if others remain, the drag then following one of them.
  private release(event: PointerEvent): boolean {
    this.touches.delete(event.pointerId);
    const rest = this.touches.values().next().value;
    if (!rest) return false;
    const [x, y] = rest;
    this.drag = { x, y, startX: x, startY: y, pan: false, moved: true };
    return true;
  }

  // Two pointers pan by their midpoint, zoom by their spread and turn by
  // their angle, each following the fingers.
  private gesture(id: number, last: [number, number], next: [number, number]): void {
    const pointers = this.touches.entries();
    const first = pointers.next().value;
    const other = first?.[0] === id ? pointers.next().value?.[1] : first?.[1];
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
    this.zoom(Math.exp(event.deltaY * 0.0012), ...this.local(event));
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
        camera.elevation = Math.min(this.maxElevation, camera.elevation + 0.06);
        break;
      }
      case 'ArrowDown': {
        camera.elevation = Math.max(this.minElevation, camera.elevation - 0.06);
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
  protected pan(dx: number, dy: number): void {
    const camera = this.camera;
    const scale = camera.distance * 0.0016;
    const [sin, cos] = [Math.sin(camera.azimuth), Math.cos(camera.azimuth)];
    camera.x += (-dx * cos - dy * sin) * scale;
    camera.z += (dx * sin - dy * cos) * scale;
  }
}
