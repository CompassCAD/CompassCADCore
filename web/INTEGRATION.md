# Integrate into an existing app

These steps use a `/CCADCore/` URL and assume the app is hosted at the site root. Adjust the script URL for a base path. The app must serve the generated files over HTTP(S).

## 1. Build and copy

From the engine repository, with Emscripten and npm available:

```sh
emcmake cmake -S . -B build-web
cmake --build build-web --target ccore-wasm
(cd web && npm install && npm run build)
```

From the app repository root, replace `/path/to/NextEngine` with the actual engine path:

```sh
mkdir -p public/CCADCore src/CCADCore
cp /path/to/NextEngine/build-web/ccore-wasm.js public/CCADCore/ccore-wasm.js
cp /path/to/NextEngine/web/dist/*.js /path/to/NextEngine/web/dist/*.d.ts src/CCADCore/
```

This copies `index.js`, `backends.js`, `mount.js` and their corresponding `.d.ts` files. Keep them together so relative module imports resolve. Vite and current Angular projects serve `public/` at the URL root; if your build uses another static-assets directory, copy `ccore-wasm.js` there so its URL is `/CCADCore/ccore-wasm.js`. For an Angular project with a different assets configuration, configure its assets to copy `public/CCADCore` to `CCADCore`, or adjust the path and URL together.

Add this classic script to the document head before the app entry script (for example `index.html` in Vite, or `src/index.html` in Angular):

```html
<script src="/CCADCore/ccore-wasm.js"></script>
```

Do not add `async` or `type="module"`: the generated file initializes the embedded WASM synchronously. On a server-rendered site, include this script in the HTML shell before client hydration; execute the mount only in the browser after the canvas exists. This import is safe to evaluate on the server, but constructing a renderer requires the script and browser APIs. Check browser developer tools for a failed script request if initialization reports that the module is missing.

## 2. Mount and clean up

The copied `src/CCADCore/mount.js` exports `mount(canvas)`. It creates the renderer, tries WebGL 2 then Canvas 2D, starts a line tool and attaches pointer listeners. It returns a cleanup function that removes the listeners and releases the renderer. Use a canvas with explicit pixel dimensions and `touch-action: none`. For control over documents, fonts, events or overlays, use the lower-level exports from `src/CCADCore/index.js`; see [README.md](README.md).

### Plain JavaScript

For a non-bundled app, copy the generated JS and `.d.ts` files to `public/CCADCore/` as well, then add the script from step 1 and:

```html
<canvas id="drawing" width="800" height="600" style="touch-action:none"></canvas>
<script type="module">
  import { mount } from '/CCADCore/mount.js';
  const cleanup = mount(document.querySelector('#drawing'));
  // When removing the canvas: cleanup();
</script>
```

### React

Place this at `src/Compass.tsx` (in a React Server Components app, the first line marks this as a client component). Effects do not run during server rendering.

```tsx
'use client';
import { useEffect, useRef } from 'react';
import { mount } from './CCADCore/mount.js';

export function Compass() {
  const canvas = useRef<HTMLCanvasElement>(null);
  useEffect(() => mount(canvas.current!), []);
  return <canvas ref={canvas} width={800} height={600} style={{ touchAction: 'none' }} />;
}
```

### Angular

Place this standalone component at `src/app/CCADCore.component.ts`. `isPlatformBrowser` avoids using the DOM during server rendering; Angular calls `ngOnDestroy` for cleanup.

```ts
import { AfterViewInit, Component, ElementRef, Inject, OnDestroy, PLATFORM_ID, ViewChild } from '@angular/core';
import { isPlatformBrowser } from '@angular/common';
import { mount } from '../CCADCore/mount.js';

@Component({
  selector: 'app-CCADCore', standalone: true,
  template: '<canvas #canvas width="800" height="600" style="touch-action:none"></canvas>'
})
export class CompassComponent implements AfterViewInit, OnDestroy {
  @ViewChild('canvas') canvas!: ElementRef<HTMLCanvasElement>;
  private cleanup?: () => void;
  constructor(@Inject(PLATFORM_ID) private platform: object) {}
  ngAfterViewInit(): void {
    if (isPlatformBrowser(this.platform)) this.cleanup = mount(this.canvas.nativeElement);
  }
  ngOnDestroy(): void { this.cleanup?.(); }
}
```

### Vue

Place at `src/Compass.vue`. `onMounted` is client-only and `onUnmounted` disposes the renderer.

```vue
<script setup lang="ts">
import { ref, onMounted, onUnmounted } from 'vue';
import { mount } from './CCADCore/mount.js';
const canvas = ref<HTMLCanvasElement | null>(null);
let cleanup: (() => void) | undefined;
onMounted(() => { cleanup = mount(canvas.value!); });
onUnmounted(() => cleanup?.());
</script>
<template><canvas ref="canvas" width="800" height="600" style="touch-action:none" /></template>
```

### Svelte

Place at `src/Compass.svelte`. `onMount` only runs in the browser; its returned function runs on unmount.

```svelte
<script lang="ts">
  import { onMount } from 'svelte';
  import { mount } from './CCADCore/mount.js';
  let canvas: HTMLCanvasElement;
  onMount(() => mount(canvas));
</script>
<canvas bind:this={canvas} width="800" height="600" style="touch-action:none"></canvas>
```
