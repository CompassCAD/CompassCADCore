#include "CCADCore/editor.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace CCADCore::editor {
namespace {
std::string lower(std::string s) {
    for (char &c : s)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool finite(Point p) { return std::isfinite(p.x) && std::isfinite(p.y); }

Component shape_to_component(const Shape &s, const std::string &layer_id) {
    Component c;
    switch (s.kind) {
    case Kind::Point:
        c = Component::make_point(s.points[0].x, s.points[0].y);
        break;
    case Kind::Line:
        c = Component::make_line(s.points[0].x, s.points[0].y, s.points[1].x, s.points[1].y);
        break;
    case Kind::Rectangle:
        c = Component::make_rectangle(s.points[0].x, s.points[0].y, s.points[1].x, s.points[1].y);
        break;
    case Kind::Circle:
        c = Component::make_circle(s.points[0].x, s.points[0].y, s.points[1].x, s.points[1].y);
        break;
    case Kind::Arc:
        c = Component::make_arc(s.points[0].x, s.points[0].y, s.points[1].x, s.points[1].y,
                                s.points[2].x, s.points[2].y);
        break;
    case Kind::Dimension:
        c = Component::make_measure(s.points[0].x, s.points[0].y, s.points[1].x, s.points[1].y);
        break;
    case Kind::Text:
        c = Component::make_label(s.points[0].x, s.points[0].y,
                                  s.text.empty() ? "Label" : s.text);
        break;
    case Kind::Polyline:
    case Kind::Polygon:
        c = Component::make_polygon(s.points);
        break;
    }
    c.color = s.color;
    if (!layer_id.empty() && layer_id != kDefaultLayerId)
        c.layer_id = layer_id;
    if (s.group != 0)
        c.group_id = "grp-" + std::to_string(s.group);
    return c;
}

Shape component_to_shape(const Component &c, std::size_t layer_index, std::uint64_t id) {
    Shape s;
    s.id = id;
    s.layer = layer_index;
    s.color = c.color;
    switch (c.type) {
    case ComponentType::Point:
        s.kind = Kind::Point;
        s.points = {{c.x, c.y}};
        break;
    case ComponentType::Line:
        s.kind = Kind::Line;
        s.points = {{c.x1, c.y1}, {c.x2, c.y2}};
        break;
    case ComponentType::Rectangle:
    case ComponentType::BoundBox:
        s.kind = Kind::Rectangle;
        s.points = {{c.x1, c.y1}, {c.x2, c.y2}};
        break;
    case ComponentType::Circle:
        s.kind = Kind::Circle;
        s.points = {{c.x1, c.y1}, {c.x2, c.y2}};
        break;
    case ComponentType::Arc:
        s.kind = Kind::Arc;
        s.points = {{c.x1, c.y1}, {c.x2, c.y2}, {c.x3, c.y3}};
        break;
    case ComponentType::Measure:
        s.kind = Kind::Dimension;
        s.points = {{c.x1, c.y1}, {c.x2, c.y2}};
        break;
    case ComponentType::Label:
        s.kind = Kind::Text;
        s.points = {{c.x, c.y}};
        s.text = c.text;
        break;
    case ComponentType::Polygon:
        s.kind = Kind::Polygon;
        s.points = c.vectors;
        break;
    default:
        s.kind = Kind::Point;
        s.points = {{c.x, c.y}};
        break;
    }
    return s;
}
} // namespace

Editor::Editor() {
    engine_.startup();
    engine_.set_snap(false, 10.0);
}

Mode Editor::tool_to_mode(Tool t) const {
    switch (t) {
    case Tool::Select:
        return Mode::Select;
    case Tool::Point:
        return Mode::AddPoint;
    case Tool::Line:
        return Mode::AddLine;
    case Tool::Rectangle:
        return Mode::AddRectangle;
    case Tool::Circle:
        return Mode::AddCircle;
    case Tool::Arc:
        return Mode::AddArc;
    case Tool::Polyline:
    case Tool::Polygon:
        return Mode::AddPolygon;
    case Tool::Pan:
        return Mode::Navigate;
    case Tool::Dimension:
        return Mode::AddMeasure;
    case Tool::Text:
        return Mode::AddLabel;
    }
    return Mode::Select;
}

void Editor::set_tool(Tool tool) {
    tool_ = tool;
    engine_.set_mode(tool_to_mode(tool));
}

void Editor::set_text(std::string text) { engine_.set_label_text(std::move(text)); }

void Editor::pointer_down(double x, double y) { engine_.pointer_down(x, y); }
void Editor::pointer_move(double x, double y) { engine_.pointer_move(x, y); }
void Editor::pointer_up(double x, double y) { engine_.pointer_up(x, y); }

void Editor::key_down(Key key) {
    switch (key) {
    case Key::Escape:
        engine_.cancel();
        break;
    case Key::Delete:
        engine_.delete_selection();
        break;
    case Key::Undo:
        engine_.undo();
        break;
    case Key::Redo:
        engine_.redo();
        break;
    case Key::Enter:
        engine_.finish_polygon();
        break;
    }
}

void Editor::wheel(double x, double y, double delta) { engine_.wheel(x, y, delta); }
void Editor::resize(int width, int height) { engine_.resize(width, height); }
void Editor::render(Backend &backend, int width, int height) { engine_.render(backend, width, height); }

bool Editor::add_shape(const Shape &shape) {
    const auto &items = engine_.logic().layers.items;
    const std::size_t min_pts =
        shape.kind == Kind::Point || shape.kind == Kind::Text ? 1
        : shape.kind == Kind::Arc || shape.kind == Kind::Polygon ? 3
                                                                 : 2;
    if (shape.layer >= items.size() || shape.points.size() < min_pts ||
        !std::all_of(shape.points.begin(), shape.points.end(), finite))
        return false;
    const auto &layer = items[shape.layer];
    if (!layer.visible || layer.locked)
        return false;
    Component c = shape_to_component(shape, layer.id);
    if (!engine_.logic().is_valid_component(c))
        return false;
    const std::string saved_active = engine_.logic().layers.active_id;
    engine_.logic().layers.active_id = layer.id;
    const bool ok = engine_.add_component(std::move(c));
    engine_.logic().layers.active_id = saved_active;
    return ok;
}

bool Editor::select_at(Point screen, double tolerance) {
    if (!finite(screen) || !std::isfinite(tolerance) || tolerance < 0.0)
        return false;
    const double saved = engine_.snap_tolerance();
    engine_.set_snap_tolerance(tolerance);
    const Point w = engine_.screen_to_world(screen);
    const auto hit = engine_.find_intersection(w.x, w.y);
    engine_.set_snap_tolerance(saved);
    if (!hit.has_value()) {
        engine_.clear_selection();
        return false;
    }
    engine_.set_selection({*hit});
    return true;
}

bool Editor::delete_selected() { return engine_.delete_selection(); }
bool Editor::move_selected(double dx, double dy) { return engine_.move_selection(dx, dy); }
bool Editor::undo() { return engine_.undo(); }
bool Editor::redo() { return engine_.redo(); }
void Editor::new_document() {
    engine_.new_document();
    tool_ = Tool::Select;
}

void Editor::sync_caches() const {
    const auto &logic = engine_.logic();
    layers_cache_.clear();
    layers_cache_.reserve(logic.layers.items.size());
    for (const auto &l : logic.layers.items)
        layers_cache_.push_back({l.visible, l.locked, l.name});

    shapes_cache_.clear();
    shapes_cache_.reserve(logic.components.size());
    for (std::size_t i = 0; i < logic.components.size(); ++i) {
        const auto &c = logic.components[i];
        const std::size_t li = logic.layer_paint_index(c.layer_id);
        shapes_cache_.push_back(component_to_shape(c, li, static_cast<std::uint64_t>(i + 1)));
    }
}

Document Editor::document() const {
    sync_caches();
    return {shapes_cache_, layers_cache_, active_layer()};
}

bool Editor::open_document(const Document &d) {
    if (d.layers.empty() || d.active_layer >= d.layers.size())
        return false;
    for (std::size_t i = 0; i < d.layers.size(); ++i) {
        if (d.layers[i].name.empty())
            return false;
        for (std::size_t j = 0; j < i; ++j) {
            if (lower(d.layers[i].name) == lower(d.layers[j].name))
                return false;
        }
    }
    for (std::size_t i = 0; i < d.shapes.size(); ++i) {
        const auto &s = d.shapes[i];
        const std::size_t min_pts =
            s.kind == Kind::Point || s.kind == Kind::Text ? 1
            : s.kind == Kind::Arc || s.kind == Kind::Polygon ? 3
                                                             : 2;
        if (s.layer >= d.layers.size() || s.points.size() < min_pts ||
            !std::all_of(s.points.begin(), s.points.end(), finite) || !s.id)
            return false;
        for (std::size_t j = 0; j < i; ++j) {
            if (d.shapes[j].id == s.id)
                return false;
        }
    }

    LogicDisplay next;
    next.layers.items.clear();
    for (std::size_t i = 0; i < d.layers.size(); ++i) {
        const std::string id = i == 0 ? std::string(kDefaultLayerId) : "layer-" + std::to_string(i);
        next.layers.items.push_back({id, d.layers[i].name, d.layers[i].visible, d.layers[i].locked});
    }
    next.layers.active_id = next.layers.items[d.active_layer].id;
    for (const auto &s : d.shapes)
        next.components.push_back(shape_to_component(s, next.layers.items[s.layer].id));
    return engine_.open_document_json(next.snapshot());
}

const std::vector<Shape> &Editor::shapes() const {
    sync_caches();
    return shapes_cache_;
}

int Editor::selected() const {
    const auto &sel = engine_.get_selection();
    return sel.empty() ? -1 : static_cast<int>(sel.front());
}

std::size_t Editor::add_layer() {
    std::size_t n = engine_.logic().layers.items.size() + 1;
    std::string id;
    while (id.empty()) {
        id = engine_.add_layer("Layer " + std::to_string(n++));
    }
    return engine_.logic().layers.items.size() - 1;
}

bool Editor::set_layer(std::size_t index, Layer layer) {
    const auto &items = engine_.logic().layers.items;
    if (index >= items.size() || layer.name.empty())
        return false;
    const std::string id = items[index].id;
    const std::optional<std::string> name_opt =
        id == kDefaultLayerId ? std::nullopt : std::optional<std::string>(layer.name);
    return engine_.update_layer(id, name_opt, layer.visible, layer.locked);
}

bool Editor::set_active_layer(std::size_t index) {
    const auto &items = engine_.logic().layers.items;
    if (index >= items.size())
        return false;
    return engine_.set_active_layer(items[index].id);
}

const std::vector<Layer> &Editor::layers() const {
    sync_caches();
    return layers_cache_;
}

std::size_t Editor::active_layer() const {
    const auto &l = engine_.logic().layers;
    for (std::size_t i = 0; i < l.items.size(); ++i) {
        if (l.items[i].id == l.active_id)
            return i;
    }
    return 0;
}

void Editor::set_snap(bool enabled, double spacing) { engine_.set_snap(enabled, spacing); }

Camera Editor::camera() const {
    const auto c = engine_.camera();
    return {{c.x, c.y}, c.zoom};
}

void Editor::set_camera(Camera cam) { engine_.set_camera({cam.pan.x, cam.pan.y, cam.zoom}); }
Point Editor::screen_to_world(Point p) const { return engine_.screen_to_world(p); }
Point Editor::world_to_screen(Point p) const { return engine_.world_to_screen(p); }

} // namespace CCADCore::editor
