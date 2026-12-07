# Agent guide

## Project overview

CompassCAD Core is an embeddable C++17 2D drawing engine. The host owns the
window, input event loop, and rendering surface; the engine owns drawing
documents, components, layers, editing state, and render commands.

The public C++ API is under `include/CCADCore/`. `CCADCore::Engine` is the
primary engine API, `CCADCore::editor::Editor` is a compatibility adapter over
that engine, and `CCADCore/core.h` exposes a C ABI. Optional OpenGL and Skia
backends and the Emscripten/TypeScript frontend adapt render commands to host
surfaces.

## Where to make changes

- `include/CCADCore/` and `src/`: public interfaces and core implementation.
  `component` covers component geometry and transforms; `logic` covers
  documents, layers, validation, and JSON snapshots; `core` contains engine
  behavior, events, tools, selection, undo/redo, and rendering; `editor` and
  `input` provide the toolkit-neutral editor adapter and input mapping.
- `src/drawing_io.cpp`: stream-based drawing save/load. Related public
  declarations are in `include/CCADCore/drawing_io.hpp`.
- `src/derakuma.cpp`, `include/CCADCore/derakuma.hpp`, and
  `third_party/derakuma/`: FontoBene stroke-font support and its notices.
- `src/backends/` and `include/CCADCore/backends/`: optional native rendering
  backends. They draw to a host-owned surface; they do not create a window or
  graphics context.
- `web/`: TypeScript wrappers, browser surface backends, and the Emscripten
  bridge. `web/editor.ts` is a separate editor-facing wrapper; `web/index.ts`
  wraps the core renderer.
- `tests/`: standalone C++ test executables, optional backend smoke tests, and
  a browser-wrapper test in `tests/html/web_test.mjs`. `tests/gtk/` and
  `tests/qt/` are host demos.
- `docs/`, `web/README.md`, and `web/INTEGRATION.md`: embedding, extension, and
  web integration guidance. Update relevant documentation when changing a
  public API or its lifecycle.

`build/`, `build-web/`, `web/dist/`, and `web/node_modules/` are generated or
ignored. Do not edit generated outputs. `references/` is ignored reference
material, not the implementation. Preserve the third-party notices and
licenses when changing bundled dependency or font assets.

## Build and test

The default native build requires CMake 3.16+ and a C++17 compiler:

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

The default CTest suite has `core`, `derakuma`, `editor`, and `drawing_io`
tests. Tests are standalone C++ programs using `assert`; add focused coverage
to the relevant existing test executable.

Native backends are opt-in: configure with `-DCCORE_ENABLE_OPENGL=ON` or
`-DCCORE_ENABLE_SKIA=ON`. GTK and Qt demos are separately opt-in with
`-DCCORE_BUILD_GTK=ON` and `-DCCORE_BUILD_QT=ON`; those options enable OpenGL
and require their respective system development packages. Backend smoke tests
are opt-in with `-DCCORE_BACKEND_SMOKE_TESTS=ON` and require a working
surfaceless EGL setup for OpenGL.

For WebAssembly, use an activated Emscripten SDK and TypeScript:

```sh
emcmake cmake -S . -B build-web
cmake --build build-web --target ccore-wasm
cd web && npm run build
cd ..
node tests/html/web_test.mjs
```

`web/tsconfig.json` enables strict TypeScript checking; `npm run build` runs
that compiler and emits declarations and JavaScript into the ignored
`web/dist/` directory. The web test imports that output, so build it first.
The web build and its mock-based Node test are separate from the default CTest
suite.

## Implementation conventions and invariants

- Keep changes focused and follow the surrounding file's C++ or TypeScript
  style. C++ code uses the `CCADCore` namespace and C++17; public headers
  declare APIs implemented in `src/`. TypeScript uses ES modules with `.js`
  import specifiers and strict type checking.
- Keep the C++ engine as the source of drawing and editing behavior. When
  changing a public C++ operation, update its related C ABI or web bridge only
  when that API is exposed there, and keep wrappers, tests, and docs aligned.
- Treat drawing coordinates and input positions as viewport/framebuffer pixels
  at the surface boundary; the engine handles world/screen conversion.
  Rendering backends receive line commands through `Backend`.
- Respect ownership and callback lifetimes: native renderer backends and
  `SkCanvas` are borrowed; C callback user data remains borrowed; event
  dispatch is synchronous. Draw-event backend access is valid only during the
  callback. Web renderers, fonts, overlays, and listeners have explicit
  disposal/unsubscribe lifecycles; preserve cleanup in wrappers and examples.
- Keep document validation and failure behavior consistent. JSON import
  rejects invalid documents without replacing the existing drawing; stream
  save/load reports errors with exceptions. Add regression tests for changes
  to serialization or validation.
- The editor font include is generated from `assets/fonts/newstroke.bene`
  during CMake configuration. Edit the source asset when needed, not
  `build/generated/editor_font.inc`.
