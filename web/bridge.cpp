#include "CCADCore/core.hpp"
#include "CCADCore/derakuma.hpp"
#include <string>
#include <emscripten/emscripten.h>
#include <vector>

namespace {
struct Frame : CCADCore::Backend {
    std::vector<float> values;
    void begin_frame(int, int, CCADCore::Color c) override { values = {c.r, c.g, c.b, c.a}; }
    void draw_line(CCADCore::Point a, CCADCore::Point b, CCADCore::Color c, float width) override {
        values.insert(values.end(),
                      {static_cast<float>(a.x), static_cast<float>(a.y), static_cast<float>(b.x),
                       static_cast<float>(b.y), c.r, c.g, c.b, c.a, width});
    }
    void end_frame() override {}
};
struct Instance {
    CCADCore::Engine engine;
    Frame frame;
    std::string transfer;
};
} // namespace
extern "C" {
EMSCRIPTEN_KEEPALIVE Instance *web_create() { return new Instance; }
EMSCRIPTEN_KEEPALIVE void web_destroy(Instance *p) { delete p; }
EMSCRIPTEN_KEEPALIVE void web_startup(Instance *p) { p->engine.startup(); }
EMSCRIPTEN_KEEPALIVE void web_tick(Instance *p, double seconds) { p->engine.tick(seconds); }
EMSCRIPTEN_KEEPALIVE void web_new_document(Instance *p) { p->engine.new_document(); }
EMSCRIPTEN_KEEPALIVE void web_open_document(Instance *p, const double *values, int count) {
    std::vector<CCADCore::Line> lines;
    lines.reserve(count);
    for (int i = 0; i < count; ++i)
        lines.push_back(
            {{values[4 * i], values[4 * i + 1]}, {values[4 * i + 2], values[4 * i + 3]}});
    p->engine.open_document(lines);
}
EMSCRIPTEN_KEEPALIVE double web_line_coordinate(Instance *p, int index, int component) {
    const auto l = p->engine.lines().at(index);
    switch (component) {
    case 0:
        return l.start.x;
    case 1:
        return l.start.y;
    case 2:
        return l.end.x;
    default:
        return l.end.y;
    }
}
EMSCRIPTEN_KEEPALIVE CCADCore::DerakumaFont *web_font_parse(const char *data, int length) {
    try {
        return new CCADCore::DerakumaFont(CCADCore::DerakumaFont::parse(std::string(data, length)));
    } catch (...) {
        return nullptr;
    }
}
EMSCRIPTEN_KEEPALIVE void web_font_destroy(CCADCore::DerakumaFont *font) { delete font; }
EMSCRIPTEN_KEEPALIVE void web_draw_line(Instance *p, double x1, double y1, double x2, double y2,
                                        float r, float g, float b, float a, float width) {
    p->frame.draw_line({x1, y1}, {x2, y2}, {r, g, b, a}, width);
}
EMSCRIPTEN_KEEPALIVE void web_draw_text(Instance *p, CCADCore::DerakumaFont *font, const char *text,
                                        int length, double x, double y, double scale, float r,
                                        float g, float b, float a, float width) {
    font->draw_text(p->frame, std::string(text, length), {x, y}, scale, {r, g, b, a}, width);
}
EMSCRIPTEN_KEEPALIVE void web_close_document(Instance *p) { p->engine.close_document(); }
EMSCRIPTEN_KEEPALIVE void web_set_tool(Instance *p, int line) {
    p->engine.set_tool(line ? CCADCore::Tool::Line : CCADCore::Tool::Select);
}
EMSCRIPTEN_KEEPALIVE void web_set_mode(Instance *p, int mode) {
    p->engine.set_mode(static_cast<CCADCore::Mode>(mode));
}
EMSCRIPTEN_KEEPALIVE int web_get_mode(Instance *p) { return static_cast<int>(p->engine.mode()); }
EMSCRIPTEN_KEEPALIVE void web_wheel(Instance *p, double x, double y, double delta) {
    p->engine.wheel(x, y, delta);
}
EMSCRIPTEN_KEEPALIVE void web_set_snap(Instance *p, int enabled, double spacing) {
    p->engine.set_snap(enabled != 0, spacing);
}
EMSCRIPTEN_KEEPALIVE void web_set_show_grid(Instance *p, int enabled) {
    p->engine.set_show_grid(enabled != 0);
}
EMSCRIPTEN_KEEPALIVE int web_undo(Instance *p) { return p->engine.undo() ? 1 : 0; }
EMSCRIPTEN_KEEPALIVE int web_redo(Instance *p) { return p->engine.redo() ? 1 : 0; }
EMSCRIPTEN_KEEPALIVE int web_delete_selection(Instance *p) {
    return p->engine.delete_selection() ? 1 : 0;
}
EMSCRIPTEN_KEEPALIVE int web_component_count(Instance *p) {
    return static_cast<int>(p->engine.logic().components.size());
}
EMSCRIPTEN_KEEPALIVE int web_open_document_json(Instance *p, const char *data, int size) {
    return p->engine.open_document_json(std::string(data, size)) ? 1 : 0;
}
EMSCRIPTEN_KEEPALIVE const char *web_export_json(Instance *p) {
    p->transfer = p->engine.export_json();
    return p->transfer.data();
}
EMSCRIPTEN_KEEPALIVE int web_export_json_size(Instance *p) {
    return static_cast<int>(p->transfer.size());
}
EMSCRIPTEN_KEEPALIVE void web_pointer_down(Instance *p, double x, double y) {
    p->engine.pointer_down(x, y);
}
EMSCRIPTEN_KEEPALIVE void web_pointer_move(Instance *p, double x, double y) {
    p->engine.pointer_move(x, y);
}
EMSCRIPTEN_KEEPALIVE void web_pointer_up(Instance *p, double x, double y) {
    p->engine.pointer_up(x, y);
}
EMSCRIPTEN_KEEPALIVE void web_cancel(Instance *p) { p->engine.cancel(); }
EMSCRIPTEN_KEEPALIVE int web_add_line(Instance *p, double x1, double y1, double x2, double y2) {
    return p->engine.add_line({{x1, y1}, {x2, y2}}) ? 1 : 0;
}
EMSCRIPTEN_KEEPALIVE int web_line_count(Instance *p) {
    return static_cast<int>(p->engine.lines().size());
}
EMSCRIPTEN_KEEPALIVE void web_render(Instance *p, int width, int height) {
    p->engine.render(p->frame, width, height);
}
EMSCRIPTEN_KEEPALIVE const float *web_frame_data(Instance *p) { return p->frame.values.data(); }
EMSCRIPTEN_KEEPALIVE int web_frame_size(Instance *p) {
    return static_cast<int>(p->frame.values.size());
}
}

// Editor bridge is separate from the minimal embedding renderer above.
#include "CCADCore/editor.hpp"
#include "CCADCore/input.hpp"
#include "CCADCore/drawing_io.hpp"
#include <sstream>
namespace {
struct WebEditor { CCADCore::editor::Editor editor; CCADCore::editor::Input input{editor}; Frame frame; std::string transfer; };
}
extern "C" {
EMSCRIPTEN_KEEPALIVE WebEditor *web_editor_create() { return new WebEditor; }
EMSCRIPTEN_KEEPALIVE void web_editor_destroy(WebEditor *e) { delete e; }
EMSCRIPTEN_KEEPALIVE void web_editor_render(WebEditor *e, int width, int height) { e->editor.render(e->frame, width, height); }
EMSCRIPTEN_KEEPALIVE const float *web_editor_frame_data(WebEditor *e) { return e->frame.values.data(); }
EMSCRIPTEN_KEEPALIVE int web_editor_frame_size(WebEditor *e) { return static_cast<int>(e->frame.values.size()); }
EMSCRIPTEN_KEEPALIVE int web_editor_input_pointer(WebEditor *e, int phase, double x, double y, int button) { return e->input.pointer(static_cast<CCADCore::editor::PointerPhase>(phase), {x,y}, static_cast<CCADCore::editor::Button>(button)); }
EMSCRIPTEN_KEEPALIVE int web_editor_input_key(WebEditor *e, const char *key, int length, int command, int shift) { return e->input.key(std::string_view(key,length), command, shift); }
EMSCRIPTEN_KEEPALIVE void web_editor_input_scroll(WebEditor *e, double x, double y, double delta) { e->input.scroll({x,y},delta); }
EMSCRIPTEN_KEEPALIVE void web_editor_text(WebEditor *e, const char *data, int size) {
    e->editor.set_text(std::string(data, size));
}
EMSCRIPTEN_KEEPALIVE void web_editor_layer_name(WebEditor *e, int index) {
    e->transfer = e->editor.layers().at(index).name;
}
EMSCRIPTEN_KEEPALIVE int web_editor_get_tool(WebEditor *e) { return static_cast<int>(e->editor.tool()); }
EMSCRIPTEN_KEEPALIVE int web_editor_get_active_layer(WebEditor *e) { return static_cast<int>(e->editor.active_layer()); }
EMSCRIPTEN_KEEPALIVE int web_editor_get_snap(WebEditor *e) { return e->editor.snap(); }
EMSCRIPTEN_KEEPALIVE double web_editor_get_snap_spacing(WebEditor *e) { return e->editor.snap_spacing(); }
EMSCRIPTEN_KEEPALIVE void web_editor_tool(WebEditor *e, int tool) { e->editor.set_tool(static_cast<CCADCore::editor::Tool>(tool)); }
EMSCRIPTEN_KEEPALIVE void web_editor_down(WebEditor *e, double x, double y) { e->editor.pointer_down(x, y); }
EMSCRIPTEN_KEEPALIVE void web_editor_move(WebEditor *e, double x, double y) { e->editor.pointer_move(x, y); }
EMSCRIPTEN_KEEPALIVE void web_editor_up(WebEditor *e, double x, double y) { e->editor.pointer_up(x, y); }
EMSCRIPTEN_KEEPALIVE void web_editor_key(WebEditor *e, int key) { e->editor.key_down(static_cast<CCADCore::editor::Key>(key)); }
EMSCRIPTEN_KEEPALIVE void web_editor_wheel(WebEditor *e, double x, double y, double delta) { e->editor.wheel(x, y, delta); }
EMSCRIPTEN_KEEPALIVE void web_editor_resize(WebEditor *e, int w, int h) { e->editor.resize(w, h); }
EMSCRIPTEN_KEEPALIVE void web_editor_new(WebEditor *e) { e->editor.new_document(); }
EMSCRIPTEN_KEEPALIVE void web_editor_snap(WebEditor *e, int enabled, double spacing) { e->editor.set_snap(enabled, spacing); }
EMSCRIPTEN_KEEPALIVE int web_editor_undo(WebEditor *e) { return e->editor.undo(); }
EMSCRIPTEN_KEEPALIVE int web_editor_redo(WebEditor *e) { return e->editor.redo(); }
EMSCRIPTEN_KEEPALIVE int web_editor_delete(WebEditor *e) { return e->editor.delete_selected(); }
EMSCRIPTEN_KEEPALIVE int web_editor_move_selected(WebEditor *e, double dx, double dy) { return e->editor.move_selected(dx,dy); }
EMSCRIPTEN_KEEPALIVE int web_editor_shape_count(WebEditor *e) { return static_cast<int>(e->editor.shapes().size()); }
EMSCRIPTEN_KEEPALIVE int web_editor_selected(WebEditor *e) { return e->editor.selected(); }
EMSCRIPTEN_KEEPALIVE int web_editor_add_shape(WebEditor *e, int kind, const double *coords, int count, int layer) {
    CCADCore::editor::Shape shape; shape.kind = static_cast<CCADCore::editor::Kind>(kind); shape.layer = layer;
    for (int i=0; i<count; ++i) shape.points.push_back({coords[i*2], coords[i*2+1]});
    return e->editor.add_shape(shape);
}
EMSCRIPTEN_KEEPALIVE int web_editor_shape_kind(WebEditor *e, int index) { return static_cast<int>(e->editor.shapes().at(index).kind); }
EMSCRIPTEN_KEEPALIVE int web_editor_shape_layer(WebEditor *e, int index) { return static_cast<int>(e->editor.shapes().at(index).layer); }
EMSCRIPTEN_KEEPALIVE int web_editor_shape_points(WebEditor *e, int index) { return static_cast<int>(e->editor.shapes().at(index).points.size()); }
EMSCRIPTEN_KEEPALIVE double web_editor_shape_coord(WebEditor *e, int index, int point, int axis) { const auto& p=e->editor.shapes().at(index).points.at(point); return axis ? p.y : p.x; }
EMSCRIPTEN_KEEPALIVE int web_editor_layer_count(WebEditor *e) { return static_cast<int>(e->editor.layers().size()); }
EMSCRIPTEN_KEEPALIVE int web_editor_add_layer(WebEditor *e) { return static_cast<int>(e->editor.add_layer()); }
EMSCRIPTEN_KEEPALIVE int web_editor_active_layer(WebEditor *e, int index) { return e->editor.set_active_layer(index); }
EMSCRIPTEN_KEEPALIVE int web_editor_layer_visible(WebEditor *e, int index) { return e->editor.layers().at(index).visible; }
EMSCRIPTEN_KEEPALIVE int web_editor_layer_locked(WebEditor *e, int index) { return e->editor.layers().at(index).locked; }
EMSCRIPTEN_KEEPALIVE int web_editor_set_layer(WebEditor *e, int index, int visible, int locked) { auto layer=e->editor.layers().at(index); layer.visible=visible; layer.locked=locked; return e->editor.set_layer(index,layer); }
EMSCRIPTEN_KEEPALIVE double web_editor_zoom(WebEditor *e) { return e->editor.camera().zoom; }
EMSCRIPTEN_KEEPALIVE double web_editor_world_coord(WebEditor *e, double x, double y, int axis) { auto point=e->editor.screen_to_world({x,y}); return axis ? point.y : point.x; }
EMSCRIPTEN_KEEPALIVE int web_editor_load(WebEditor *e, const char *data, int size) {
    try { std::istringstream input(std::string(data, size));
      CCADCore::editor::load_drawing(e->editor, input);
      e->transfer.clear(); return 1; }
    catch(const std::exception& error) { e->transfer=error.what(); return 0; }
}
EMSCRIPTEN_KEEPALIVE int web_editor_save(WebEditor *e) {
    try { std::ostringstream output;
      CCADCore::editor::save_drawing(e->editor, output);
      e->transfer = output.str(); return 1; }
    catch(const std::exception& error) { e->transfer=error.what(); return 0; }
}
EMSCRIPTEN_KEEPALIVE const char *web_editor_transfer(WebEditor *e) { return e->transfer.data(); }
EMSCRIPTEN_KEEPALIVE int web_editor_transfer_size(WebEditor *e) { return static_cast<int>(e->transfer.size()); }
}
