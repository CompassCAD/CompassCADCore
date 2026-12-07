#include "CCADCore/core.hpp"
#include "CCADCore/core.h"

#include <cassert>
#include <cmath>
#include <cstring>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace {
struct Recorder : CCADCore::Backend {
    int begins = 0, ends = 0, width = 0, height = 0;
    CCADCore::Color last_bg{};
    std::vector<CCADCore::Line> drawn;
    void begin_frame(int w, int h, CCADCore::Color c) override {
        ++begins;
        width = w;
        height = h;
        last_bg = c;
    }
    void draw_line(CCADCore::Point a, CCADCore::Point b, CCADCore::Color, float) override {
        drawn.push_back({a, b});
    }
    void end_frame() override { ++ends; }
};

bool approx(double a, double b, double eps = 1e-6) { return std::abs(a - b) <= eps; }

void c_overlay(CCADCore_engine *, CCADCore_event, const CCADCore_event_data *d, void *user) {
    ++*static_cast<int *>(user);
    d->render_callbacks->draw_line(d->render_user, {0, 0}, {10, 0}, {0, 0, 0, 1}, 1);
}
} // namespace

int main() {
    // 1. Event dispatch & safe unsubscription during callback.
    {
        CCADCore::Engine dispatch;
        std::vector<int> counts;
        CCADCore::Subscription removed = 0;
        dispatch.subscribe(CCADCore::Event::Tick,
                           [&, count = 0](auto &, auto, const auto &) mutable {
                               counts.push_back(++count);
                               dispatch.unsubscribe(removed);
                           });
        removed = dispatch.subscribe(CCADCore::Event::Tick,
                                     [](auto &, auto, const auto &) { assert(false); });
        dispatch.tick(0);
        dispatch.tick(0);
        assert((counts == std::vector<int>{1, 2}));
    }

    // 2. Startup, DocumentNew, BeforeDraw/AfterDraw, GraphicsRenderer hook & initialization.
    {
        CCADCore::Engine events;
        events.set_show_grid(false);
        events.set_show_rules(false);
        std::vector<int> order;
        auto startup = events.subscribe(CCADCore::Event::Startup,
                                        [&](auto &, auto, const auto &) { order.push_back(1); });
        events.subscribe(CCADCore::Event::DocumentNew,
                         [&](auto &, auto, const auto &) { order.push_back(0); });
        events.subscribe(CCADCore::Event::Tick, [&](auto &, auto, const auto &d) {
            assert(d.seconds == 0.5);
            order.push_back(2);
        });
        events.startup();
        events.startup();
        events.tick(0.5);
        assert((order == std::vector<int>{0, 1, 2}));
        assert(events.unsubscribe(startup) && !events.unsubscribe(startup));

        events.subscribe(CCADCore::Event::BeforeDraw, [&](auto &, auto, const auto &d) {
            order.push_back(3);
            d.backend->draw_line({0, 0}, {1, 0}, {0, 0, 0, 1}, 1);
        });
        events.subscribe(CCADCore::Event::AfterDraw, [&](auto &, auto, const auto &d) {
            order.push_back(4);
            d.backend->draw_line({0, 1}, {1, 1}, {0, 0, 0, 1}, 1);
        });
        assert(events.add_line({{2, 2}, {3, 3}}));
        Recorder overlay;
        events.render(overlay, 10, 10);
        // World (2,2) -> screen (7,7) with centered 10x10 viewport.
        assert(overlay.drawn.size() == 3);
        assert(approx(overlay.drawn[0].start.y, 0.0));
        assert(approx(overlay.drawn[1].start.x, 7.0) && approx(overlay.drawn[1].start.y, 7.0));
        assert(approx(overlay.drawn[2].start.y, 1.0));
        assert(order[3] == 3 && order[4] == 4);

        CCADCore::GraphicsRenderer renderer(320, 240);
        Recorder surface;
        CCADCore::HookRendererToSurface(renderer, surface);
        CCADCore::InitializeInstance(renderer);
        renderer.resize(800, 600);
        renderer.render();
        assert(surface.width == 800 && surface.height == 600);
        assert(surface.begins == 1 && surface.ends == 1);
    }

    // 3. Camera, zoom around anchor, pan, grid & snap.
    {
        CCADCore::Engine e;
        e.startup();
        e.resize(800, 600);
        assert(approx(e.world_to_screen({0, 0}).x, 400.0));
        assert(approx(e.world_to_screen({0, 0}).y, 300.0));

        const CCADCore::Point screen_anchor{500.0, 250.0};
        const auto world_before = e.screen_to_world(screen_anchor);
        e.set_zoom(2.0, screen_anchor);
        const auto world_after = e.screen_to_world(screen_anchor);
        assert(approx(world_before.x, world_after.x) && approx(world_before.y, world_after.y));
        assert(approx(e.camera().zoom, 2.0));

        const auto cam_before_pan = e.camera();
        e.set_mode(CCADCore::Mode::Navigate);
        e.pointer_down(100, 100);
        e.pointer_move(140, 120);
        e.pointer_up(140, 120);
        assert(approx(e.camera().x - cam_before_pan.x, 20.0) &&
               approx(e.camera().y - cam_before_pan.y, 10.0));

        assert(e.snap());
        const auto snapped = e.snap_point({14.0, -16.0});
        assert(approx(snapped.x, 10.0) && approx(snapped.y, -20.0));
    }

    // 4. All CompassCAD component modes, line chaining, polygon closing, undo/redo.
    {
        CCADCore::Engine e;
        e.startup();
        e.resize(800, 600);
        e.set_snap(false);

        // Line click-move-click chaining + drag-draw.
        e.set_tool(CCADCore::Tool::Line);
        e.pointer_down(400, 300); // world (0, 0)
        e.pointer_up(400, 300);
        e.pointer_move(430, 300); // preview -> (30, 0)
        Recorder preview;
        e.set_show_grid(false);
        e.set_show_rules(false);
        e.render(preview, 800, 600);
        assert(preview.drawn.size() == 1 && e.lines().empty());

        e.pointer_down(430, 300); // commits (0,0)-(30,0) and chains from (30,0)
        e.pointer_up(430, 300);
        assert(e.lines().size() == 1 && approx(e.lines()[0].end.x, 30.0));

        e.pointer_down(430, 340); // commits chained (30,0)-(30,40)
        e.pointer_up(430, 340);
        assert(e.lines().size() == 2);

        e.cancel();
        e.pointer_down(410, 310);
        e.pointer_up(450, 310); // press-drag-release commits 3rd line
        assert(e.lines().size() == 3);

        // Point, Circle, Rectangle, Arc, Measure, Label, Polygon, Shape, BoundBox.
        e.set_mode(CCADCore::Mode::AddPoint);
        e.pointer_down(410, 310);
        e.pointer_up(410, 310);

        e.set_mode(CCADCore::Mode::AddCircle);
        e.pointer_down(400, 300);
        e.pointer_up(400, 300);
        e.pointer_down(450, 300);
        e.pointer_up(450, 300);

        e.set_mode(CCADCore::Mode::AddRectangle);
        e.pointer_down(400, 300);
        e.pointer_up(400, 300);
        e.pointer_down(440, 320);
        e.pointer_up(440, 320);

        e.set_mode(CCADCore::Mode::AddArc);
        e.pointer_down(400, 300);
        e.pointer_up(400, 300);
        e.pointer_down(430, 300);
        e.pointer_up(430, 300);
        e.pointer_down(400, 330);
        e.pointer_up(400, 330);

        e.set_mode(CCADCore::Mode::AddMeasure);
        e.pointer_down(400, 300);
        e.pointer_up(400, 300);
        e.pointer_down(500, 300);
        e.pointer_up(500, 300);

        e.set_mode(CCADCore::Mode::AddLabel);
        e.set_label_text("CompassCAD");
        e.pointer_down(420, 320);
        e.pointer_up(420, 320);

        e.set_mode(CCADCore::Mode::AddPolygon);
        e.pointer_down(400, 300);
        e.pointer_down(440, 300);
        e.pointer_down(420, 340);
        e.pointer_down(402, 301); // closes polygon near first vertex

        auto tmpl = CCADCore::Component::make_shape(0, 0, "Valve");
        tmpl.children.push_back(CCADCore::Component::make_line(-10, -10, 10, 10));
        tmpl.children.push_back(CCADCore::Component::make_circle(0, 0, 10, 0));
        e.set_shape_template(tmpl);
        e.set_mode(CCADCore::Mode::AddShape);
        e.pointer_down(500, 350);

        e.set_mode(CCADCore::Mode::AddBoundBox);
        e.pointer_down(390, 290);
        e.pointer_up(390, 290);
        e.pointer_down(410, 310);
        e.pointer_up(410, 310);

        assert(e.logic().components.size() == 12);

        // Render all 12 component types cleanly via Backend.
        Recorder all_render;
        e.render(all_render, 800, 600);
        assert(all_render.drawn.size() > 50);

        // Undo & redo.
        assert(e.undo());
        assert(e.logic().components.size() == 11);
        assert(e.redo());
        assert(e.logic().components.size() == 12);
    }

    // 5. Selection, box select, grouping, rotated handle drag without spring, edit_line, layers.
    {
        CCADCore::Engine e;
        e.startup();
        e.resize(800, 600);
        e.set_snap(false);

        auto l1 = CCADCore::Component::make_line(0, 0, 100, 0);
        l1.rotation = 90.0;
        assert(e.add_component(l1));
        e.set_selection({0});
        // Rotate 90 deg around (50,0) places 'start' at (50,-50) and 'end' at (50,50).
        const auto handles = e.get_handles(e.logic().components[0]);
        assert(handles.size() == 3);
        assert(approx(handles[0].x, 50.0) && approx(handles[0].y, -50.0));
        assert(approx(handles[1].x, 50.0) && approx(handles[1].y, 50.0));

        // Dragging 'start' handle to (50, -80) must keep 'end' handle pinned at (50, 50).
        const auto start_screen = e.world_to_screen({50.0, -50.0});
        const auto target_screen = e.world_to_screen({50.0, -80.0});
        e.pointer_down(start_screen.x, start_screen.y);
        e.pointer_move(target_screen.x, target_screen.y);
        e.pointer_up(target_screen.x, target_screen.y);
        const auto updated_handles = e.get_handles(e.logic().components[0]);
        assert(approx(updated_handles[0].x, 50.0) && approx(updated_handles[0].y, -80.0));
        assert(approx(updated_handles[1].x, 50.0) && approx(updated_handles[1].y, 50.0));

        // Grouping & expand_groups.
        assert(e.add_line({{10, 10}, {40, 10}}));
        assert(e.add_line({{10, 20}, {40, 20}}));
        e.set_selection({1, 2});
        assert(e.group_selection(false, "Panel"));
        e.set_selection({1});
        assert(e.get_selection().size() == 2); // expanded to both group members
        assert(e.scale_selection(2.0));
        assert(e.move_selection(5.0, -5.0));

        // Box selection.
        e.clear_selection();
        const auto b0 = e.world_to_screen({-500, -500});
        const auto b1 = e.world_to_screen({500, 500});
        e.pointer_down(b0.x, b0.y);
        e.pointer_move(b1.x, b1.y);
        e.pointer_up(b1.x, b1.y);
        assert(e.get_selection().size() == 3);

        // edit_line: Offset, Trim, Length, Unlock.
        e.new_document();
        assert(e.add_line({{0, 0}, {100, 0}}));
        assert(e.add_line({{50, -20}, {50, 20}}));
        e.set_selection({0});
        assert(e.edit_line(CCADCore::LineEditAction::Offset, 10.0));
        assert(e.logic().components.size() == 3);
        assert(approx(e.logic().components[2].y1, 10.0));

        e.set_selection({0, 1});
        assert(e.edit_line(CCADCore::LineEditAction::Trim));
        assert(approx(e.logic().components[0].x2, 50.0));

        e.set_selection({0});
        assert(e.edit_line(CCADCore::LineEditAction::Length, 80.0));
        assert(approx(e.logic().components[0].x2, 80.0));
        assert(e.edit_line(CCADCore::LineEditAction::Unlock));
        assert(!e.logic().components[0].fixed_length.has_value());

        // Layers & JSON round-trip.
        const std::string layer_id = e.add_layer("Dimensions");
        assert(!layer_id.empty());
        assert(e.add_component(CCADCore::Component::make_measure(0, 0, 80, 0)));
        assert(e.logic().components.back().layer_id == layer_id);
        assert(e.update_layer(layer_id, std::nullopt, std::nullopt, true));
        assert(!e.logic().can_select(e.logic().components.back()));

        const std::string json = e.export_json();
        CCADCore::Engine restored;
        assert(restored.open_document_json(json));
        assert(restored.logic().components.size() == e.logic().components.size());
    }

    // 6. C ABI.
    {
        CCADCore_graphics_renderer *cr = CCADCore_graphics_renderer_create(50, 60);
        assert(cr);
        CCADCore_initialize_instance(cr);
        assert(CCADCore_has_document(CCADCore_graphics_renderer_engine(cr)));
        CCADCore_graphics_renderer_render(cr);
        CCADCore_graphics_renderer_destroy(cr);

        CCADCore_engine *c = CCADCore_create();
        assert(c);
        CCADCore_startup(c);
        assert(CCADCore_has_document(c));
        CCADCore_set_show_grid(c, 0);
        int called = 0;
        auto subscription = CCADCore_subscribe(c, CCORE_AFTER_DRAW, c_overlay, &called);
        assert(subscription);
        CCADCore_render_callbacks callbacks{};
        CCADCore_render(c, 10, 10, &callbacks, nullptr);
        assert(called == 1);
        assert(CCADCore_unsubscribe(c, subscription));
        CCADCore_render(c, 10, 10, &callbacks, nullptr);
        assert(called == 1);

        CCADCore_line lines[] = {{{1, 2}, {3, 4}}}, out{};
        assert(CCADCore_open_document(c, lines, 1));
        lines[0].start.x = 99;
        assert(CCADCore_get_line(c, 0, &out) && out.start.x == 1);
        assert(!CCADCore_open_document(c, nullptr, 1) && CCADCore_line_count(c) == 1);
        CCADCore_line bad{};
        bad.start.x = std::numeric_limits<double>::quiet_NaN();
        assert(!CCADCore_open_document(c, &bad, 1) && CCADCore_line_count(c) == 1);

        char buf[1024] = {};
        const size_t n = CCADCore_export_json(c, buf, sizeof(buf));
        assert(n > 2 && n < sizeof(buf));
        CCADCore_new_document(c);
        assert(CCADCore_component_count(c) == 0);
        assert(CCADCore_open_document_json(c, buf));
        assert(CCADCore_component_count(c) == 1);

        CCADCore_set_mode(c, CCORE_MODE_ADD_CIRCLE);
        assert(CCADCore_get_mode(c) == CCORE_MODE_ADD_CIRCLE);
        CCADCore_close_document(c);
        assert(!CCADCore_has_document(c));
        CCADCore_destroy(c);
    }

    std::cout << "CompassCAD core engine tests passed\n";
    return 0;
}
