# Extension points

Register handlers before initialization to observe the first document and startup events. Each engine owns its own subscriptions. Dispatch is synchronous on the calling thread. Keep one host thread responsible for an engine, its backend and their callbacks.

| Event | When the host receives it |
| --- | --- |
| `DocumentNew`, `DocumentOpen`, `DocumentClose` | After a new document, replacement from an array of lines, or close. Use these to reset or load extension state. |
| `Startup` | Once, after the initial `DocumentNew`. |
| `Tick` | On `engine.tick(elapsedSeconds)`. The host schedules ticks and paints independently. |
| `PointerDown`, `PointerMove`, `PointerUp` | When input reaches the engine. Read the viewport coordinates in `data.point`. |
| `BeforeDraw`, `AfterDraw` | Inside a frame, before and after document geometry. Draw backgrounds or overlays through `data.backend`. |

For example, an application can add a page frame without changing the document or any backend:

```cpp
auto frame = engine.subscribe(CCADCore::Event::AfterDraw,
    [](CCADCore::Engine&, CCADCore::Event, const CCADCore::EventData& data) {
        CCADCore::Point corners[] = {{20, 20}, {620, 20}, {620, 460}, {20, 460}};
        for (int i = 0; i < 4; ++i)
            data.backend->draw_line(corners[i], corners[(i + 1) % 4],
                                    {0.45f, 0.45f, 0.45f, 1}, 1);
    });
engine.render(backend, 800, 600);
engine.unsubscribe(frame);
```

The frame backend is borrowed for that callback. Draw through it directly. Request another paint from the host event loop when a later frame is needed. Keep the renderer alive through dispatch.

To add a custom tool, leave the engine in its idle `Tool::Select` mode, subscribe to pointer events, and keep gesture state in your application. Use `engine.add_line({start, end})` to commit geometry. For the supplied line gesture, select `Tool::Line` and forward pointer down, move and up. Call `engine.cancel()` on gesture cancellation. Map logical input coordinates to framebuffer pixels using the same scale as the paint callback.

`engine.lines()` gives C++ callers a borrowed view for saving. Copy its contents before modifying the document. Restore with `engine.open_document(lines)`. Store application-specific metadata and extension geometry in the host's document format.

C callers use `CCADCore_subscribe` and `CCADCore_unsubscribe`. The event payload's render callback and user pointer allow overlays to draw in the current frame. In the browser use `renderer.on` and `renderer.addOverlay`. See the [web guide](../web/README.md) for examples.
