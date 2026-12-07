# CompassCAD Core

CompassCAD Core is a clean-room C++17 embeddable CompassCAD drawing engine. The host supplies a rendering surface (`Backend` or C `CCADCore_render_callbacks`), forwards pointer/wheel input, and controls the render loop.

## Features

- **CompassCAD component model** (`CCADCore/component.hpp`): `Point`, `Line` (with optional `fixed_length`), `Circle`, `Rectangle`, `Arc`, `Measure`, `Label`, `Shape` (nested components), `Picture`, `Polygon`, and `BoundBox`, with rotation, opacity, grouping, and uniform transforms.
- **Document & layer display** (`CCADCore/logic.hpp`): `LogicDisplay` with `DrawingLayer` visibility, locking, active-layer assignment, paint-order sorting, undo/redo snapshots, and CompassCAD JSON export/import.
- **Direct engine & spatial index** (`CCADCore/core.hpp`, `CCADCore/core.h`): `Engine` & `GraphicsRenderer` implementing CompassCAD modes (`Select`, `Navigate`, `Move`, `Delete`, `AddPoint`, `AddLine`, `AddCircle`, `AddRectangle`, `AddArc`, `AddMeasure`, `AddLabel`, `AddShape`, `AddPolygon`, `AddBoundBox`), centered world/screen camera, zoom-around-cursor, adaptive power-of-2 dot grid, grid snap, `QuadTree` culling/hit-testing, selection box/move/scale gestures, handle & rotation dragging (`drag_rotated_handle_without_spring`), `edit_line` (`Offset`, `Trim`, `Length`, `Unlock`), and `DerakumaFont` stroke-text rendering.
- **Embeddable C & C++ APIs**: Pure C++17 core (`CCADCore::Core`), standalone C11 ABI (`CCADCore/core.h`), FontoBene parser/renderer (`CCADCore::Derakuma`), optional native `CCADCore::OpenGL` / `CCADCore::Skia` backends, and WebAssembly/TypeScript bindings.

## Run the core tests

From the project directory, with CMake 3.16 or newer and a C++17 compiler installed, run:

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

Add `-DBUILD_SHARED_LIBS=ON` at configure time to produce shared libraries.

## Try a drawing surface

| Host | Build and run |
| --- | --- |
| GTK 4 on Linux | Install GTK 4 and libepoxy development packages. Configure with `-DCCORE_BUILD_GTK=ON`, build, then run `./build/ccore-gtk`. |
| Qt 6 | Install Qt 6 Widgets and OpenGL development packages. Configure with `-DCCORE_BUILD_QT=ON`, build, then run `./build/ccore-qt`. |
| Plain HTML | Build the WASM runtime and TypeScript glue, serve the repository, then open `/tests/html/`. Follow the [browser guide](web/README.md). |
| React | Mount the [canvas component](examples/react/CompassCanvas.tsx) after loading the WASM runtime. The [browser guide](web/README.md) covers deployment and cleanup. |

## Embed and extend

- [Native embedding](docs/embedding.md) covers CMake linking, C and C++ initialization, choosing a backend, and rendering text.
- [Extension points](docs/extensions.md) covers input, the main loop, document events, and drawing overlays.
- [WebAssembly integration](web/README.md) covers building the runtime and [framework integration recipes](web/INTEGRATION.md).

## Source provenance

The C++ engine is a clean-room implementation modeled after CompassCAD (`Component`, `LogicDisplay`, `Selection`, `Engine`) and embeds FontoBene stroke rendering via `derakuma-cpp` (ported from MIT-licensed Derakuma 0.9.3) with the CC0-dedicated NewStroke Bene font. See [dependency notices](third_party/derakuma/NOTICE) and the [Derakuma license](third_party/derakuma/LICENSE).
