# Native embedding

## Add Core to an application

Place the checkout in `vendor/CompassCADCore`. A C++ application can use the source tree directly:

```cmake
cmake_minimum_required(VERSION 3.16)
project(MyDrawingApp LANGUAGES CXX)
set(CCORE_ENABLE_OPENGL ON)
add_subdirectory(vendor/CompassCADCore)
add_executable(drawing main.cpp)
target_link_libraries(drawing PRIVATE CCADCore::Core CCADCore::OpenGL)
```

For a separately installed SDK, configure and build CompassCAD Core first. Set `BUILD_SHARED_LIBS=ON` for a shared build, or leave it off for static linking. Install the result and point your application's CMake at the install prefix:

```sh
cmake -S . -B build-sdk -DCMAKE_INSTALL_PREFIX="$PWD/sdk" -DCCORE_ENABLE_OPENGL=ON
cmake --build build-sdk --config Release
cmake --install build-sdk --config Release
cmake -S path/to/app -B build-app -DCMAKE_PREFIX_PATH="$PWD/sdk"
```

In the application's CMake, replace the `set` and `add_subdirectory` lines with `find_package(CompassCADCore CONFIG REQUIRED)`. Use `CCADCore::Core`, `CCADCore::Derakuma` or the optional `CCADCore::OpenGL` target. Link C++ hosts with a compatible C++ toolchain. A C host can include `CCADCore/core.h` and use the C ABI. Enable CXX in its CMake project to let CMake link the C++ runtime for static builds.

## Attach a native surface

Create the drawing area with the host toolkit and make its GL context current. The renderer borrows its backend. A Qt GL widget or window can use this initialization sequence:

```cpp
#include <CCADCore/core.hpp>
#include <CCADCore/backends/opengl.hpp>
#include <QOpenGLContext>

auto resolve = [](const char* name) -> void* {
    return reinterpret_cast<void*>(QOpenGLContext::currentContext()->getProcAddress(name));
};
CCADCore::OpenGLBackend backend(resolve);
CCADCore::GraphicsRenderer renderer(800, 600);
CCADCore::HookRendererToSurface(renderer, backend);
CCADCore::InitializeInstance(renderer);
renderer.engine().set_tool(CCADCore::Tool::Line);
```

Keep both objects alive across paints. On resize, pass framebuffer pixel dimensions to `renderer.resize(width, height)`. In the paint callback, make the same context current and call `renderer.render()`. Release the backend while its context is current. The OpenGL backend writes into the bound framebuffer and changes GL draw state. If the host also draws, rebind its GL state before its next pass. See the complete [GTK](../tests/gtk/main.cpp) and [Qt](../tests/qt/main.cpp) hosts.

In C, implement a table of three drawing callbacks and pass its address alongside a pointer to host state:

```c
#include <CCADCore/core.h>

void draw_surface(const CCADCore_render_callbacks *callbacks, void *host) {
    CCADCore_graphics_renderer *r = CCADCore_graphics_renderer_create(800, 600);
    if (!r) return;
    CCADCore_hook_renderer_to_surface(r, callbacks, host);
    CCADCore_initialize_instance(r);
    CCADCore_engine *doc = CCADCore_graphics_renderer_engine(r);
    CCADCore_add_line(doc, (CCADCore_line){{20, 20}, {120, 80}});
    CCADCore_graphics_renderer_render(r);
    CCADCore_graphics_renderer_destroy(r);
}
```

The renderer copies the callback table. Keep the host state valid until renderer destruction or reattachment. The engine returned by the renderer is borrowed.

## Choose a graphics backend

| Backend | Surface and selection |
| --- | --- |
| OpenGL | Build with `CCORE_ENABLE_OPENGL=ON`. Pass a GL procedure loader with a current desktop OpenGL 3.3+ context. |
| Skia | Build with `CCORE_ENABLE_SKIA=ON`. Supply a CMake target named `Skia::skia` or `skia`, or set `CCORE_SKIA_ROOT` and `CCORE_SKIA_LIBRARY` to compatible headers and a built library. Link `CCADCore::Skia`. When consuming the installed SDK, define the dependency target `Skia::skia` in the host project. Construct `CCADCore::SkiaBackend backend(canvas)` with a borrowed `SkCanvas&` and include `CCADCore/backends/skia.hpp`. The host owns surface presentation. |
| Canvas2D | Pass `canvas.getContext('2d')` and `'2d'` to the browser hook. |
| WebGL 2 | Pass `canvas.getContext('webgl2')` and `'gl2'` to the browser hook. |

Reattach a native renderer to a different backend to keep the same document. The web glue adapts the C++ backend's frame commands to either browser context. Switching browser context types requires a fresh canvas. A custom C++ backend implements `begin_frame`, `draw_line` and `end_frame`. Points use framebuffer pixels from the top left, width uses pixels and RGBA components range from 0 to 1. Draw each line command with flat ends and center its width on the given segment. The engine supplies the coverage for rounded strokes.

## Draw stroke text

Linking Core brings in the separate `derakuma-cpp` target. Load a UTF-8 FontoBene font once, then reuse it in a render callback:

```cpp
auto font = CCADCore::DerakumaFont::load_file("assets/fonts/newstroke.bene");
auto id = renderer.engine().subscribe(CCADCore::Event::AfterDraw,
    [&font](CCADCore::Engine&, CCADCore::Event, const CCADCore::EventData& frame) {
        font.draw_text(*frame.backend, "Elevation A", {16, 48}, 2, {0, 0, 0, 1}, 1);
    });
// Unsubscribe before destroying the captured font.
renderer.engine().unsubscribe(id);
```

Include `CCADCore/derakuma.hpp`. Use `DerakumaFont::parse` with UTF-8 font content for in-memory assets. The origin is the first line's baseline. Scale is pixels per font unit. The port implements the FontoBene subset used for stroke rendering, including glyph references, advances and arcs. The installed example font is at `share/CompassCADCore/fonts/newstroke.bene`.

### Cursor guides and drawing strokes

The drawing surface displays horizontal and vertical guides across the viewport after the first pointer event. They intersect at the drawing cursor and follow the grid when snapping is enabled. Call `engine.set_show_rules(false)` to hide the guides. The world-origin axes are controlled separately by `set_show_origin`.

Lines and arcs have round caps. Polygon edges and stroke text have round joins. Component stroke thickness is centered on the drawing path, with half the width on each side. Rectangles and selection outlines have subtly rounded screen-space corners. Dimension labels sit in a gap in the line when there is room and above the line on shorter dimensions.
