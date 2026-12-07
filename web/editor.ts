import { Canvas2DBackend, WebGL2Backend, type Color, type Line, type SurfaceBackend } from './backends.js';
import './index.js';

export type EditorTool = 'select' | 'point' | 'line' | 'rectangle' | 'circle' | 'arc' | 'polyline' | 'pan' | 'dimension' | 'text' | 'polygon';
export type ShapeKind = 'point' | 'line' | 'rectangle' | 'circle' | 'arc' | 'polyline' | 'polygon' | 'dimension' | 'text';
export type EditorKey = 'escape' | 'delete' | 'undo' | 'redo' | 'enter';
export type Point = { x: number; y: number };
export type Shape = { kind: ShapeKind; points: Point[]; layer: number };
export type Layer = { visible: boolean; locked: boolean };
const tools: EditorTool[] = ['select', 'point', 'line', 'rectangle', 'circle', 'arc', 'polyline', 'pan', 'dimension', 'text', 'polygon'];
const kinds: ShapeKind[] = ['point', 'line', 'rectangle', 'circle', 'arc', 'polyline', 'polygon', 'dimension', 'text'];
const keys: EditorKey[] = ['escape', 'delete', 'undo', 'redo', 'enter'];
interface EditorModule {
  HEAPU8: Uint8Array; HEAPF32: Float32Array; HEAPF64: Float64Array;
  _malloc(size: number): number; _free(pointer: number): void;
  _web_editor_create(): number; _web_editor_destroy(p: number): void;
  _web_editor_render(p: number, w: number, h: number): void; _web_editor_frame_data(p: number): number; _web_editor_frame_size(p: number): number;
  _web_editor_input_pointer(p: number, phase: number, x: number, y: number, button: number): number;
  _web_editor_input_key(p: number, key: number, length: number, command: number, shift: number): number;
  _web_editor_input_scroll(p: number, x: number, y: number, delta: number): void;
  _web_editor_text(p: number, data: number, size: number): void;
  _web_editor_layer_name(p: number, i: number): void;
  _web_editor_get_tool(p: number): number; _web_editor_get_active_layer(p: number): number;
  _web_editor_get_snap(p: number): number; _web_editor_get_snap_spacing(p: number): number;
  _web_editor_tool(p: number, tool: number): void; _web_editor_down(p: number, x: number, y: number): void;
  _web_editor_move(p: number, x: number, y: number): void; _web_editor_up(p: number, x: number, y: number): void;
  _web_editor_key(p: number, key: number): void; _web_editor_wheel(p: number, x: number, y: number, delta: number): void;
  _web_editor_resize(p: number, w: number, h: number): void; _web_editor_new(p: number): void;
  _web_editor_snap(p: number, enabled: number, spacing: number): void; _web_editor_undo(p: number): number; _web_editor_redo(p: number): number;
  _web_editor_delete(p: number): number; _web_editor_move_selected(p: number, dx: number, dy: number): number;
  _web_editor_shape_count(p: number): number; _web_editor_selected(p: number): number;
  _web_editor_add_shape(p: number, kind: number, coords: number, count: number, layer: number): number;
  _web_editor_shape_kind(p: number, i: number): number; _web_editor_shape_layer(p: number, i: number): number;
  _web_editor_shape_points(p: number, i: number): number; _web_editor_shape_coord(p: number, i: number, n: number, axis: number): number;
  _web_editor_layer_count(p: number): number; _web_editor_add_layer(p: number): number; _web_editor_active_layer(p: number, i: number): number;
  _web_editor_layer_visible(p: number, i: number): number; _web_editor_layer_locked(p: number, i: number): number;
  _web_editor_set_layer(p: number, i: number, visible: number, locked: number): number;
  _web_editor_zoom(p: number): number; _web_editor_world_coord(p: number, x: number, y: number, axis: number): number;
  _web_editor_load(p: number, data: number, size: number): number; _web_editor_save(p: number): number;
  _web_editor_transfer(p: number): number; _web_editor_transfer_size(p: number): number;
}

/** Owns one shared C++ editor and one host drawing surface. Dispose on unmount. */
export class Editor {
  private readonly native: EditorModule;
  private readonly handle: number;
  private readonly backend: SurfaceBackend;
  private disposed = false;
  constructor(public width: number, public height: number, context: WebGL2RenderingContext | CanvasRenderingContext2D, kind: 'gl2' | '2d') {
    if (!Number.isInteger(width) || !Number.isInteger(height) || width < 1 || height < 1) throw new Error('Invalid editor dimensions');
    const native = globalThis.Module as unknown as EditorModule | undefined;
    if (!native || typeof native._web_editor_create !== 'function') throw new Error('Load ccore-wasm.js before creating an Editor');
    this.native = native;
    this.backend = kind === 'gl2' ? new WebGL2Backend(context as WebGL2RenderingContext) : new Canvas2DBackend(context as CanvasRenderingContext2D);
    this.handle = native._web_editor_create();
    if (!this.handle) { this.backend.dispose(); throw new Error('Unable to create editor'); }
    native._web_editor_resize(this.handle, width, height);
  }
  private live(): void { if (this.disposed) throw new Error('Editor is disposed'); }
  render(): void {
    this.live(); this.native._web_editor_render(this.handle, this.width, this.height);
    const start = this.native._web_editor_frame_data(this.handle) / 4;
    const data = this.native.HEAPF32.subarray(start, start + this.native._web_editor_frame_size(this.handle));
    const background: Color = [data[0], data[1], data[2], data[3]], lines: Line[] = [];
    for (let i=4; i+8<data.length; i+=9) lines.push({x1:data[i], y1:data[i+1], x2:data[i+2], y2:data[i+3], color:[data[i+4],data[i+5],data[i+6],data[i+7]], width:data[i+8]});
    this.backend.render(this.width, this.height, background, lines);
  }
  resize(width: number, height: number): void { this.live(); if (!Number.isInteger(width) || !Number.isInteger(height) || width<1 || height<1) throw new Error('Invalid editor dimensions'); this.width=width; this.height=height; this.native._web_editor_resize(this.handle,width,height); }
  get tool(): EditorTool { this.live(); return tools[this.native._web_editor_get_tool(this.handle)]; }
  get activeLayer(): number { this.live(); return this.native._web_editor_get_active_layer(this.handle); }
  get snap(): boolean { this.live(); return !!this.native._web_editor_get_snap(this.handle); }
  get snapSpacing(): number { this.live(); return this.native._web_editor_get_snap_spacing(this.handle); }
  inputPointer(phase: 'down'|'move'|'up'|'cancel', x: number, y: number, button: 'primary'|'middle'|'secondary'='primary'): boolean {
    this.live(); const phases=['down','move','up','cancel'], buttons=['primary','middle','secondary'];
    const p=phases.indexOf(phase), b=buttons.indexOf(button); if (p<0 || b<0) throw new Error('Invalid pointer input');
    return !!this.native._web_editor_input_pointer(this.handle,p,x,y,b);
  }
  inputKey(key: string, command=false, shift=false): boolean {
    this.live(); const bytes=new TextEncoder().encode(key), ptr=this.native._malloc(Math.max(1,bytes.length));
    if (!ptr) throw new Error('WebAssembly allocation failed');
    try { this.native.HEAPU8.set(bytes,ptr); return !!this.native._web_editor_input_key(this.handle,ptr,bytes.length,+command,+shift); } finally { this.native._free(ptr); }
  }
  inputScroll(x: number,y: number,delta: number): void { this.live(); this.native._web_editor_input_scroll(this.handle,x,y,delta); }
  setText(text: string): void {
    this.live();
    const bytes = new TextEncoder().encode(text);
    const ptr = this.native._malloc(Math.max(bytes.length, 1));
    if (!ptr) throw new Error('WebAssembly allocation failed');
    try {
      this.native.HEAPU8.set(bytes, ptr);
      this.native._web_editor_text(this.handle, ptr, bytes.length);
    } finally { this.native._free(ptr); }
  }
  layerName(index: number): string {
    this.live();
    if (!Number.isInteger(index) || index < 0 || index >= this.native._web_editor_layer_count(this.handle))
      throw new RangeError('Unknown layer');
    this.native._web_editor_layer_name(this.handle, index);
    return this.transfer();
  }
  setTool(tool: EditorTool): void { this.live(); const n=tools.indexOf(tool); if (n<0) throw new Error('Invalid tool'); this.native._web_editor_tool(this.handle,n); }
  pointerDown(x: number,y: number): void { this.live(); this.native._web_editor_down(this.handle,x,y); }
  pointerMove(x: number,y: number): void { this.live(); this.native._web_editor_move(this.handle,x,y); }
  pointerUp(x: number,y: number): void { this.live(); this.native._web_editor_up(this.handle,x,y); }
  keyDown(key: EditorKey): void { this.live(); const n=keys.indexOf(key); if (n<0) throw new Error('Invalid key'); this.native._web_editor_key(this.handle,n); }
  wheel(x: number,y: number,delta: number): void { this.live(); this.native._web_editor_wheel(this.handle,x,y,delta); }
  setSnap(enabled: boolean,spacing=10): void { this.live(); if (!Number.isFinite(spacing) || spacing<=0) throw new Error('Invalid snap spacing'); this.native._web_editor_snap(this.handle,+enabled,spacing); }
  newDocument(): void { this.live(); this.native._web_editor_new(this.handle); }
  undo(): boolean { this.live(); return !!this.native._web_editor_undo(this.handle); }
  redo(): boolean { this.live(); return !!this.native._web_editor_redo(this.handle); }
  deleteSelected(): boolean { this.live(); return !!this.native._web_editor_delete(this.handle); }
  moveSelected(dx: number,dy: number): boolean { this.live(); return !!this.native._web_editor_move_selected(this.handle,dx,dy); }
  get shapeCount(): number { this.live(); return this.native._web_editor_shape_count(this.handle); }
  get selected(): number { this.live(); return this.native._web_editor_selected(this.handle); }
  get zoom(): number { this.live(); return this.native._web_editor_zoom(this.handle); }
  screenToWorld(x: number,y: number): Point { this.live(); return {x:this.native._web_editor_world_coord(this.handle,x,y,0), y:this.native._web_editor_world_coord(this.handle,x,y,1)}; }
  getShapes(): Shape[] { this.live(); return Array.from({length:this.shapeCount},(_,i)=>({kind:kinds[this.native._web_editor_shape_kind(this.handle,i)], layer:this.native._web_editor_shape_layer(this.handle,i),points:Array.from({length:this.native._web_editor_shape_points(this.handle,i)},(_,n)=>({x:this.native._web_editor_shape_coord(this.handle,i,n,0),y:this.native._web_editor_shape_coord(this.handle,i,n,1)}))})); }
  addShape(shape: Shape): boolean {
    this.live(); const kind=kinds.indexOf(shape.kind), data=shape.points.flatMap(p=>[p.x,p.y]);
    if (kind<0 || !data.every(Number.isFinite) || !Number.isInteger(shape.layer) || shape.layer<0) throw new Error('Invalid shape');
    const ptr=this.native._malloc(Math.max(8,data.length*8)); if (!ptr) throw new Error('WebAssembly allocation failed');
    try { this.native.HEAPF64.set(data,ptr/8); return !!this.native._web_editor_add_shape(this.handle,kind,ptr,shape.points.length,shape.layer); } finally { this.native._free(ptr); }
  }
  getLayers(): Layer[] { this.live(); return Array.from({length:this.native._web_editor_layer_count(this.handle)},(_,i)=>({visible:!!this.native._web_editor_layer_visible(this.handle,i),locked:!!this.native._web_editor_layer_locked(this.handle,i)})); }
  addLayer(): number { this.live(); return this.native._web_editor_add_layer(this.handle); }
  setActiveLayer(index: number): boolean { this.live(); return !!this.native._web_editor_active_layer(this.handle,index); }
  setLayer(index: number,layer: Layer): boolean { this.live(); if (!Number.isInteger(index) || index<0 || index>=this.getLayers().length) return false; return !!this.native._web_editor_set_layer(this.handle,index,+layer.visible,+layer.locked); }
  private transfer(): string { const start=this.native._web_editor_transfer(this.handle), n=this.native._web_editor_transfer_size(this.handle); return new TextDecoder().decode(this.native.HEAPU8.subarray(start,start+n)); }
  save(): string { this.live(); const ok=this.native._web_editor_save(this.handle), result=this.transfer(); if (!ok) throw new Error(result); return result; }
  load(source: string): void { this.live(); const bytes=new TextEncoder().encode(source), ptr=this.native._malloc(Math.max(1,bytes.length)); if (!ptr) throw new Error('WebAssembly allocation failed'); try { this.native.HEAPU8.set(bytes,ptr); if (!this.native._web_editor_load(this.handle,ptr,bytes.length)) throw new Error(this.transfer()); } finally { this.native._free(ptr); } }
  dispose(): void { if (!this.disposed) { this.backend.dispose(); this.native._web_editor_destroy(this.handle); this.disposed=true; } }
}
