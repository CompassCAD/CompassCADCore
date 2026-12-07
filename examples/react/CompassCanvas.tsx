import { useEffect, useRef } from 'react';
import { GraphicsRenderer, HookRendererToSurface, InitializeInstance } from '../../web/dist/index.js';

// Load build-web/ccore-wasm.js as a classic script before mounting this component.
export function CompassCanvas() {
  const canvasRef = useRef<HTMLCanvasElement>(null);
  useEffect(() => {
    const canvas = canvasRef.current!;
    const renderer = new GraphicsRenderer(800, 600);
    HookRendererToSurface(renderer, canvas.getContext('webgl2'), 'gl2');
    InitializeInstance(renderer);
    renderer.newDocument();
    renderer.setTool('line');
    const point = (e: PointerEvent): [number, number] => {
      const bounds = canvas.getBoundingClientRect();
      return [(e.clientX - bounds.left) * canvas.width / bounds.width, (e.clientY - bounds.top) * canvas.height / bounds.height];
    };
    const down = (e: PointerEvent) => { canvas.setPointerCapture(e.pointerId); renderer.pointerDown(...point(e)); };
    const move = (e: PointerEvent) => renderer.pointerMove(...point(e));
    const up = (e: PointerEvent) => renderer.pointerUp(...point(e));
    const cancel = () => renderer.cancel();
    canvas.addEventListener('pointerdown', down); canvas.addEventListener('pointermove', move);
    canvas.addEventListener('pointerup', up); canvas.addEventListener('pointercancel', cancel);
    return () => { canvas.removeEventListener('pointerdown', down); canvas.removeEventListener('pointermove', move); canvas.removeEventListener('pointerup', up); canvas.removeEventListener('pointercancel', cancel); renderer.dispose(); };
  }, []);
  return <canvas ref={canvasRef} width={800} height={600} style={{ border: '1px solid #888', touchAction: 'none', maxWidth: '100%' }} />;
}
