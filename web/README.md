# Browser integration

Build with an activated Emscripten SDK and TypeScript installed:

```sh
emcmake cmake -S . -B build-web
cmake --build build-web --target ccore-wasm
cd web && npm install && npm run build && cd ..
python3 -m http.server 8000
```

Open `http://localhost:8000/tests/html/`. The generated `build-web/ccore-wasm.js` embeds the WebAssembly binary and initializes it synchronously as a classic script. Load that script before importing `web/dist/index.js` or mounting the React example. Serve files over HTTP rather than opening the HTML from a file URL.

```js
const renderer = new GraphicsRenderer(800, 600);
HookRendererToSurface(renderer, canvas.getContext('webgl2'), 'gl2');
InitializeInstance(renderer);
renderer.newDocument();
renderer.setTool('line');
```

Pass a Canvas 2D context and `'2d'` to use that backend. Forward pointer events in canvas pixel coordinates to `pointerDown`, `pointerMove`, and `pointerUp`; call `cancel` on pointer cancellation. Call `dispose` when the renderer is no longer used. `examples/react/CompassCanvas.tsx` demonstrates cleanup in React.

## Documents, events and overlays

`openDocument([{x1, y1, x2, y2}, ...])` copies line data into the engine; `getLines()` returns a copy. `addLine(line)`, `newDocument()`, `closeDocument()`, `setTool()`, `resize()`, `tick()` and the pointer methods can all be called from application code. `tick()` takes a `requestAnimationFrame` timestamp in milliseconds.

Subscribe with `const unsubscribe = renderer.on('afterRender', callback)`. Events are `initialized`, `tick`, `beforeRender`, `afterRender`, `documentNew`, `documentOpened`, `documentClosed`, `toolChanged`, `pointerDown`, `pointerMove`, `pointerUp`, `canceled`, `resized`, and `disposed`. The callback receives an object with event-specific values. Remove listeners with the returned function. Register `initialized` before calling `InitializeInstance`.

Load a FontoBene file as UTF-8, then create a native stroke font and draw it in a retained overlay. The first line's origin is its baseline, and coordinates use viewport pixels. Both the font and overlay must be disposed when no longer needed.

```js
const source = await (await fetch('/assets/fonts/newstroke.bene')).text();
const font = renderer.createFont(source);
const removeOverlay = renderer.addOverlay(draw => {
  draw.line({ x1: 20, y1: 20, x2: 160, y2: 20, color: [1, 0, 0, 1], width: 2 });
  draw.text(font, 'Hello', 20, 70, 2, [0, 0, 0, 1], 1);
});
renderer.render();
// On teardown: removeOverlay(); font.dispose(); renderer.dispose();
```

The overlay callback runs each time a frame is rendered. Do not call `render()` recursively from a render event or overlay callback. Renderer disposal releases the engine and graphics resources; fonts are independently owned and require `font.dispose()`.

## Framework lifecycle

Load the generated `ccore-wasm.js` as a classic script before application startup, and compile the TypeScript glue as above. In each framework, create and initialize the renderer only after the canvas element exists. Forward pointer events in canvas pixel coordinates, retain unsubscribe functions, and cancel any animation frame loop during teardown. Dispose overlays and fonts before the renderer.

- **React:** `examples/react/CompassCanvas.tsx` initializes in `useEffect` and removes listeners and disposes the renderer in the effect cleanup.
- **Angular:** obtain the canvas through `@ViewChild`, initialize in `ngAfterViewInit`, and remove listeners, unsubscribe, and dispose in `ngOnDestroy` (or use `DestroyRef.onDestroy`).
- **Vue:** use a template ref, initialize in `onMounted`, and remove listeners, unsubscribe, and dispose in `onUnmounted`.
- **Svelte:** bind the canvas with `bind:this`, initialize in `onMount`, and return a cleanup function from `onMount` to remove listeners, unsubscribe, and dispose.
- **Plain JavaScript:** see `tests/html/main.js`; if the canvas is removed dynamically, unregister the event handlers and call `renderer.dispose()` first.

For copyable deployment steps and complete framework components, see [INTEGRATION.md](INTEGRATION.md).

## Embed the component editor

Import `Editor` from `dist/editor.js` for the same component and layer tools as the native demos. After loading `ccore-wasm.js`, construct it with the canvas framebuffer size, context and backend name:

```js
const editor = new Editor(canvas.width, canvas.height, canvas.getContext('2d'), '2d');
editor.setTool('rectangle');
editor.inputPointer('down', 60, 80);
editor.inputPointer('up', 60, 80);
editor.inputPointer('down', 180, 140);
editor.inputPointer('up', 180, 140);
editor.render();
```

The host requests a render after input or resize. Use `setText('Section A')` before placing a text label. Read layer names with `layerName(index)`, and use `save()` and `load(source)` to exchange drawings with other hosts. Call `dispose()` when the surface is removed. The [HTML host](../tests/html/main.js) shows pointer capture, keyboard shortcuts, device-pixel scaling and file handling.
