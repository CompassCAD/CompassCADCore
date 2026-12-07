import { Canvas2DBackend, WebGL2Backend, type Color, type Line, type SurfaceBackend } from './backends.js';

interface NativeModule {
  HEAPF32: Float32Array; HEAPF64: Float64Array; HEAPU8: Uint8Array;
  _malloc(size: number): number; _free(p: number): void;
  _web_font_parse(p: number, size: number): number; _web_font_destroy(font: number): void;
  _web_draw_line(p: number, x1: number, y1: number, x2: number, y2: number, r: number, g: number, b: number, a: number, width: number): void;
  _web_draw_text(p: number, font: number, text: number, length: number, x: number, y: number, scale: number, r: number, g: number, b: number, a: number, width: number): void;
  _web_open_document(p: number, data: number, count: number): void;
  _web_line_coordinate(p: number, index: number, component: number): number;
  _web_add_line(p: number, x1: number, y1: number, x2: number, y2: number): number;
  _web_create(): number; _web_destroy(p: number): void; _web_startup(p: number): void;
  _web_tick(p: number, seconds: number): void; _web_new_document(p: number): void;
  _web_close_document(p: number): void; _web_set_tool(p: number, line: number): void;
  _web_pointer_down(p: number, x: number, y: number): void;
  _web_pointer_move(p: number, x: number, y: number): void;
  _web_pointer_up(p: number, x: number, y: number): void; _web_cancel(p: number): void;
  _web_line_count(p: number): number; _web_render(p: number, width: number, height: number): void;
  _web_frame_data(p: number): number; _web_frame_size(p: number): number;
}
declare global { var Module: NativeModule | undefined; }

export type DocumentLine = { x1: number; y1: number; x2: number; y2: number };
export type RendererEvent = 'initialized' | 'tick' | 'beforeRender' | 'afterRender' | 'documentOpened' | 'documentNew' | 'documentClosed' | 'toolChanged' | 'pointerDown' | 'pointerMove' | 'pointerUp' | 'canceled' | 'resized' | 'disposed';
export type EventDetail = { x?: number; y?: number; time?: number; tool?: 'line' | 'select'; width?: number; height?: number };
export type Overlay = { line(line: Line): void; text(font: StrokeFont, text: string, x: number, y: number, scale: number, color: Color, width: number): void };
function withUtf8<T>(native: NativeModule, value: string, callback: (pointer: number, length: number) => T): T {
  const bytes = new TextEncoder().encode(value);
  const pointer = native._malloc(Math.max(1, bytes.length));
  if (!pointer) throw new Error('WebAssembly allocation failed');
  try { native.HEAPU8.set(bytes, pointer); return callback(pointer, bytes.length); }
  finally { native._free(pointer); }
}
export class StrokeFont {
  private handle: number;
  constructor(private readonly native: NativeModule, source: string) {
    this.handle = withUtf8(native, source, (pointer, length) => native._web_font_parse(pointer, length));
    if (!this.handle) throw new Error('Invalid FontoBene font');
  }
  /** @internal */ getHandle(native: NativeModule): number {
    if (!this.handle || native !== this.native) throw new Error('Font is disposed or belongs to another module');
    return this.handle;
  }
  dispose(): void { if (this.handle) { this.native._web_font_destroy(this.handle); this.handle = 0; } }
}

/** Load ccore-wasm.js before constructing the renderer. Its WASM is embedded and initialized synchronously. */
export class GraphicsRenderer {
  private readonly native: NativeModule;
  private readonly instance: number;
  backend?: SurfaceBackend;
  private started = false;
  private disposed = false;
  private rendering = false;
  private previousTime?: number;
  private listeners = new Map<RendererEvent, Set<(detail: EventDetail) => void>>();
  private overlays = new Set<(overlay: Overlay) => void>();
  on(event: RendererEvent, callback: (detail: EventDetail) => void): () => void {
    this.assertLive(); let set = this.listeners.get(event); if (!set) this.listeners.set(event, set = new Set());
    set.add(callback); return () => set!.delete(callback);
  }
  addOverlay(callback: (overlay: Overlay) => void): () => void { this.assertLive(); this.overlays.add(callback); return () => this.overlays.delete(callback); }
  private emit(event: RendererEvent, detail: EventDetail = {}): void { for (const fn of this.listeners.get(event) ?? []) fn(detail); }
  createFont(source: string): StrokeFont { this.assertLive(); return new StrokeFont(this.native, source); }
  constructor(public width: number, public height: number) {
    if (!Number.isInteger(width) || !Number.isInteger(height) || width <= 0 || height <= 0) throw new Error('Renderer dimensions must be positive integers');
    if (!globalThis.Module || typeof globalThis.Module._web_create !== 'function') throw new Error('Load ccore-wasm.js before creating GraphicsRenderer');
    this.native = globalThis.Module;
    this.instance = this.native._web_create();
    if (!this.instance) throw new Error('Unable to create engine');
  }
  initialize(): void { this.assertLive(); if (!this.backend) throw new Error('Hook a surface before initialization'); if (!this.started) { this.native._web_startup(this.instance); this.started = true; this.emit('initialized'); } this.render(); }
  render(): void {
    this.assertLive();
    if (!this.backend) throw new Error('Hook a surface before rendering');
    if (this.rendering) return;
    this.rendering = true;
    try {
      this.drawFrame();
    } finally {
      this.rendering = false;
    }
  }
  private drawFrame(): void {
    this.emit('beforeRender');
    if (this.disposed) return;
    this.native._web_render(this.instance, this.width, this.height);

    let active = true;
    const checkOverlay = () => {
      this.assertLive();
      if (!active) throw new Error('Overlay commands are valid only during drawing');
    };
    const overlay: Overlay = {
      line: line => {
        checkOverlay();
        this.native._web_draw_line(this.instance, line.x1, line.y1, line.x2, line.y2,
          ...line.color, line.width);
      },
      text: (font, text, x, y, scale, color, width) => {
        checkOverlay();
        withUtf8(this.native, text, (pointer, length) =>
          this.native._web_draw_text(this.instance, font.getHandle(this.native), pointer, length,
            x, y, scale, ...color, width));
      }
    };
    try {
      for (const draw of this.overlays) draw(overlay);
    } finally {
      active = false;
    }
    if (this.disposed) return;
    const offset = this.native._web_frame_data(this.instance) / 4;
    const data = this.native.HEAPF32.subarray(offset, offset + this.native._web_frame_size(this.instance));
    const background: Color = [data[0], data[1], data[2], data[3]];
    const lines: Line[] = [];
    for (let i = 4; i + 8 < data.length; i += 9) lines.push({ x1: data[i], y1: data[i + 1], x2: data[i + 2], y2: data[i + 3], color: [data[i + 4], data[i + 5], data[i + 6], data[i + 7]], width: data[i + 8] });
    this.backend?.render(this.width, this.height, background, lines);
    this.emit('afterRender');
  }
  tick(time: number): void { this.assertLive(); const delta = this.previousTime === undefined ? 0 : Math.max(0, (time - this.previousTime) / 1000); this.previousTime = time; this.native._web_tick(this.instance, delta); this.emit('tick', {time}); this.render(); }
  resize(width: number, height: number): void { this.assertLive(); if (!Number.isInteger(width) || !Number.isInteger(height) || width <= 0 || height <= 0) throw new Error('Renderer dimensions must be positive integers'); this.width = width; this.height = height; this.emit('resized', {width, height}); this.render(); }
  newDocument(): void { this.assertLive(); this.native._web_new_document(this.instance); this.emit('documentNew'); this.render(); }
  openDocument(lines: DocumentLine[]): void {
    this.assertLive();
    const data = lines.flatMap(line => [line.x1, line.y1, line.x2, line.y2]);
    if (!data.every(Number.isFinite)) throw new Error('Document coordinates must be finite');
    const pointer = this.native._malloc(Math.max(8, data.length * 8));
    if (!pointer) throw new Error('WebAssembly allocation failed');
    try { this.native.HEAPF64.set(data, pointer / 8); this.native._web_open_document(this.instance, pointer, lines.length); }
    finally { this.native._free(pointer); }
    this.emit('documentOpened'); this.render();
  }
  addLine(line: DocumentLine): boolean { this.assertLive(); const ok = !!this.native._web_add_line(this.instance, line.x1, line.y1, line.x2, line.y2); if (ok) this.render(); return ok; }
  getLines(): DocumentLine[] { this.assertLive(); return Array.from({length: this.lineCount}, (_, i) => ({x1: this.native._web_line_coordinate(this.instance, i, 0), y1: this.native._web_line_coordinate(this.instance, i, 1), x2: this.native._web_line_coordinate(this.instance, i, 2), y2: this.native._web_line_coordinate(this.instance, i, 3)})); }
  closeDocument(): void { this.assertLive(); this.native._web_close_document(this.instance); this.emit('documentClosed'); this.render(); }
  setTool(tool: 'line' | 'select'): void { this.assertLive(); this.native._web_set_tool(this.instance, tool === 'line' ? 1 : 0); this.emit('toolChanged', {tool}); this.render(); }
  pointerDown(x: number, y: number): void { this.assertLive(); this.native._web_pointer_down(this.instance, x, y); this.emit('pointerDown', {x, y}); this.render(); }
  pointerMove(x: number, y: number): void { this.assertLive(); this.native._web_pointer_move(this.instance, x, y); this.emit('pointerMove', {x, y}); this.render(); }
  pointerUp(x: number, y: number): void { this.assertLive(); this.native._web_pointer_up(this.instance, x, y); this.emit('pointerUp', {x, y}); this.render(); }
  cancel(): void { this.assertLive(); this.native._web_cancel(this.instance); this.emit('canceled'); this.render(); }
  get lineCount(): number { this.assertLive(); return this.native._web_line_count(this.instance); }
  dispose(): void { if (!this.disposed) { this.backend?.dispose(); this.native._web_destroy(this.instance); this.disposed = true; this.emit('disposed'); this.listeners.clear(); this.overlays.clear(); } }
  /** @internal */ assertLive(): void { if (this.disposed) throw new Error('Renderer is disposed'); }
}

export function HookRendererToSurface(renderer: GraphicsRenderer, context: WebGL2RenderingContext | CanvasRenderingContext2D | null, kind: 'gl2' | '2d'): void {
  renderer.assertLive();
  if (!context) throw new Error(`Unable to acquire ${kind} context`);
  const next = kind === 'gl2' ? new WebGL2Backend(context as WebGL2RenderingContext) : new Canvas2DBackend(context as CanvasRenderingContext2D);
  const previous = renderer.backend;
  renderer.backend = next;
  previous?.dispose();
}
export function InitializeInstance(renderer: GraphicsRenderer): void { renderer.initialize(); }
