import { GraphicsRenderer, HookRendererToSurface, InitializeInstance } from './index.js';

/** Mount after the canvas exists and ccore-wasm.js has loaded. Returns teardown. */
export function mount(canvas: HTMLCanvasElement): () => void {
  const renderer = new GraphicsRenderer(canvas.width, canvas.height);
  try {
    const gl = canvas.getContext('webgl2');
    if (gl) HookRendererToSurface(renderer, gl, 'gl2');
    else HookRendererToSurface(renderer, canvas.getContext('2d'), '2d');
    InitializeInstance(renderer);
    renderer.setTool('line');
  } catch (error) {
    renderer.dispose();
    throw error;
  }
  const point = (event: PointerEvent): [number, number] => {
    const bounds = canvas.getBoundingClientRect();
    return [(event.clientX - bounds.left) * canvas.width / bounds.width, (event.clientY - bounds.top) * canvas.height / bounds.height];
  };
  const down = (event: PointerEvent) => { canvas.setPointerCapture(event.pointerId); renderer.pointerDown(...point(event)); };
  const move = (event: PointerEvent) => renderer.pointerMove(...point(event));
  const up = (event: PointerEvent) => renderer.pointerUp(...point(event));
  const cancel = () => renderer.cancel();
  canvas.addEventListener('pointerdown', down); canvas.addEventListener('pointermove', move);
  canvas.addEventListener('pointerup', up); canvas.addEventListener('pointercancel', cancel);
  return () => {
    canvas.removeEventListener('pointerdown', down); canvas.removeEventListener('pointermove', move);
    canvas.removeEventListener('pointerup', up); canvas.removeEventListener('pointercancel', cancel);
    renderer.dispose();
  };
}
