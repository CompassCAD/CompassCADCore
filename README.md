# CompassCAD Core

A rewrite of the CompassCAD engine in C++: full clean-room and proprietary-safe!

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


## Try the component editor

The [HTML drawing workspace](tests/html/index.html) runs the C++ editor through [its TypeScript adapter](web/editor.ts). Choose Rectangle and click two opposite corners, or choose Circle and click its center and rim. For a polygon, click at least three vertices and press Enter. Measure annotates the distance between two points. Label places the text entered in the toolbar.

Use the layer panel to choose where new geometry goes, hide a layer, or lock its contents. Scroll to zoom around the pointer and middle-drag to pan. Open and Save exchange the same JSON-based `.ccad` drawings as the GTK and Qt demos. The green readout shows the live component count, zoom, snap state and world coordinates.

The implementation starts in [component geometry](include/CCADCore/component.hpp), [drawing and layer logic](include/CCADCore/logic.hpp), [the engine](include/CCADCore/core.hpp), and [portable input](include/CCADCore/input.hpp).
