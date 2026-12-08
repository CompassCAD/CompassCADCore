#include "CCADCore/core.hpp"
#include "CCADCore/core.h"
#include "CCADCore/derakuma.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iomanip>
#include <limits>
#include <locale>
#include <new>
#include <sstream>
#include <unordered_set>
#include <utility>

namespace CCADCore {
namespace {
constexpr double kPi = 3.14159265358979323846;

enum PointerAction { kActionMove = 0, kActionDown = 1, kActionUp = 2 };

bool valid_point(Point p) { return std::isfinite(p.x) && std::isfinite(p.y); }
bool same_point(Point a, Point b) { return a.x == b.x && a.y == b.y; }
double dist(Point a, Point b) { return std::hypot(a.x - b.x, a.y - b.y); }

struct StrokeSegment {
    Point a, b, normal;
    double top, bottom;

    // A capsule's slice is the interval between its two long sides and end disks.
    std::pair<double, double> slice(double y, double radius) const {
        double left = std::numeric_limits<double>::infinity();
        double right = -left;
        for (Point end : {a, b}) {
            const double dy = std::abs(y - end.y);
            if (dy <= radius) {
                const double dx = std::sqrt((radius - dy) * (radius + dy));
                left = std::min(left, end.x - dx);
                right = std::max(right, end.x + dx);
            }
        }
        for (double side : {-1.0, 1.0}) {
            const double dy = y - a.y - side * normal.y;
            if (b.y > a.y && dy >= 0 && dy <= b.y - a.y) {
                const double x = a.x + side * normal.x + (b.x - a.x) * (dy / (b.y - a.y));
                left = std::min(left, x);
                right = std::max(right, x);
            }
        }
        return {left, right};
    }
};

// Union the round-capped segments before painting, so joins stay solid and
// overlapping parts of a translucent stroke keep the same opacity.
void round_stroke(Backend &backend, const std::vector<Line> &lines, Color color, float width,
                  int viewport_width, int viewport_height) {
    if (color.a <= 0 || !std::isfinite(width) || width <= 0)
        return;
    const double radius = width * 0.5;
    std::vector<StrokeSegment> segments;
    segments.reserve(lines.size());
    for (auto [a, b] : lines) {
        if (a.y > b.y)
            std::swap(a, b);
        if (!valid_point(a) || !valid_point(b) || b.y + radius <= 0 ||
            a.y - radius >= viewport_height || std::max(a.x, b.x) + radius <= 0 ||
            std::min(a.x, b.x) - radius >= viewport_width)
            continue;
        const double length = dist(a, b);
        const Point normal = length > 0 ? Point{-(b.y - a.y) / length * radius,
                                                 (b.x - a.x) / length * radius} : Point{};
        segments.push_back({a, b, normal, a.y - radius, b.y + radius});
    }
    if (segments.empty())
        return;
    std::sort(segments.begin(), segments.end(),
              [](const auto &a, const auto &b) { return a.top < b.top; });

    struct Span {
        int left, right, coverage;
        bool operator==(const Span &other) const {
            return left == other.left && right == other.right && coverage == other.coverage;
        }
    };
    std::vector<Span> row, previous;
    std::vector<const StrokeSegment *> active;
    std::vector<std::pair<double, double>> intervals;
    std::vector<std::pair<int, double>> edges;
    auto next = segments.begin();
    const int top = static_cast<int>(std::max(0.0, std::floor(next->top)));
    const double bottom = std::max_element(segments.begin(), segments.end(),
                         [](const auto &a, const auto &b) { return a.bottom < b.bottom; })->bottom;
    const int end = static_cast<int>(std::min<double>(viewport_height, std::ceil(bottom)));
    int first_row = top;
    auto flush = [&](int y) {
        for (const auto &span : previous) {
            Color ink = color;
            ink.a *= span.coverage / 255.0f;
            const double mid = first_row + (y - first_row) * 0.5;
            backend.draw_line({double(span.left), mid}, {double(span.right), mid}, ink,
                              static_cast<float>(y - first_row));
        }
    };
    for (int y = top; y < end; ++y) {
        active.erase(std::remove_if(active.begin(), active.end(),
                                   [&](const auto *s) { return s->bottom <= y; }), active.end());
        while (next != segments.end() && next->top < y + 1.0)
            active.push_back(&*next++);

        edges.clear();
        auto add_coverage = [&](int left, int right, double coverage) {
            if (right > left && coverage > 0) {
                edges.emplace_back(left, coverage);
                edges.emplace_back(right, -coverage);
            }
        };
        auto add_interval = [&](double left, double right) {
            const int first = static_cast<int>(std::floor(left));
            const int last = static_cast<int>(std::floor(right));
            if (first == last) {
                add_coverage(first, first + 1, right - left);
            } else {
                add_coverage(first, first + 1, first + 1 - left);
                add_coverage(first + 1, last, 1.0);
                if (right > last)
                    add_coverage(last, last + 1, right - last);
            }
        };
        constexpr int samples = 4;
        for (int i = 0; i < samples; ++i) {
            const double sample_y = y + (i + 0.5) / samples;
            intervals.clear();
            for (const auto *s : active) {
                if (sample_y < s->top || sample_y > s->bottom)
                    continue;
                auto [left, right] = s->slice(sample_y, radius);
                left = std::max(0.0, left);
                right = std::min<double>(viewport_width, right);
                if (left < right)
                    intervals.emplace_back(left, right);
            }
            std::sort(intervals.begin(), intervals.end());
            double left = 0, right = 0;
            for (auto [start, stop] : intervals) {
                if (start > right) {
                    add_interval(left, right);
                    left = start;
                }
                right = std::max(right, stop);
            }
            add_interval(left, right);
        }

        std::sort(edges.begin(), edges.end());
        row.clear();
        double coverage = 0;
        int x = 0;
        for (auto [edge, delta] : edges) {
            const int alpha = static_cast<int>(std::lround(std::clamp(coverage / samples, 0.0, 1.0) * 255));
            if (edge > x && alpha > 0) {
                if (!row.empty() && row.back().right == x && row.back().coverage == alpha)
                    row.back().right = edge;
                else
                    row.push_back({x, edge, alpha});
            }
            x = edge;
            coverage += delta;
        }
        if (row != previous) {
            flush(y);
            row.swap(previous);
            first_row = y;
        }
    }
    flush(end);
}

void round_arc(Backend &backend, Point center, double radius, double start, double sweep,
               Color color, float width, int viewport_width, int viewport_height) {
    if (!std::isfinite(radius) || !std::isfinite(start) || !std::isfinite(sweep))
        return;
    // Increase resolution with screen radius to keep the chord error subpixel.
    const int steps = static_cast<int>(std::clamp(std::ceil(sweep * std::sqrt(radius)), 8.0, 2048.0));
    const auto point_at = [&](double angle) -> Point {
        return {center.x + radius * std::cos(angle), center.y + radius * std::sin(angle)};
    };
    std::vector<Line> lines;
    lines.reserve(steps);
    Point previous = point_at(start);
    for (int i = 1; i <= steps; ++i) {
        const Point next = point_at(start + sweep * i / steps);
        lines.push_back({previous, next});
        previous = next;
    }
    round_stroke(backend, lines, color, width, viewport_width, viewport_height);
}

struct LineCapture final : Backend {
    std::vector<Line> lines;
    void begin_frame(int, int, Color) override {}
    void draw_line(Point a, Point b, Color, float) override { lines.push_back({a, b}); }
    void end_frame() override {}
};

// Rasterize the entire stroke as one band. A pixel belongs to at most one
// span, including where the straight sides meet the quarter circles.
void rounded_outline(Backend &backend, const Point (&corners)[4], double rounding,
                     Color color, float width, int viewport_width, int viewport_height) {
    const double length = dist(corners[0], corners[1]);
    const double height = dist(corners[0], corners[3]);
    if (length == 0 || height == 0) {
        round_stroke(backend, {{corners[0], corners[2]}}, color, width, viewport_width, viewport_height);
        return;
    }
    const Point axis{(corners[1].x - corners[0].x) / length,
                     (corners[1].y - corners[0].y) / length};
    const Point center{(corners[0].x + corners[2].x) / 2,
                       (corners[0].y + corners[2].y) / 2};
    const double radius = std::min({rounding, length / 2, height / 2});
    const double half_stroke = width / 2;
    const double extent_x = (length * std::abs(axis.x) + height * std::abs(axis.y)) / 2 + half_stroke + 1;
    const double extent_y = (length * std::abs(axis.y) + height * std::abs(axis.x)) / 2 + half_stroke + 1;
    auto clip = [](double value, int limit) {
        return static_cast<int>(std::clamp(value, 0.0, static_cast<double>(limit)));
    };
    const int left = clip(std::floor(center.x - extent_x), viewport_width);
    const int right = clip(std::ceil(center.x + extent_x), viewport_width);
    const int top = clip(std::floor(center.y - extent_y), viewport_height);
    const int bottom = clip(std::ceil(center.y + extent_y), viewport_height);
    // On axis-aligned rectangles the long vertical sides share an identical
    // span pattern. Submit that region as a single strip per side.
    const bool aligned = axis.x == 0 || axis.y == 0;
    const double middle = (axis.x == 0 ? length : height) / 2 - radius - half_stroke - 1;
    const int middle_top = clip(std::ceil(center.y - middle), bottom);
    const int middle_end = clip(std::floor(center.y + middle), bottom);
    for (int y = top; y < bottom;) {
        const int rows = aligned && y >= middle_top && y < middle_end ? middle_end - y : 1;
        int start = left;
        double previous = 0;
        auto flush = [&](int end) {
            if (previous > 0 && end > start) {
                Color ink = color;
                ink.a *= static_cast<float>(previous);
                const double mid_y = y + rows * 0.5;
                backend.draw_line({double(start), mid_y}, {double(end), mid_y}, ink,
                                  static_cast<float>(rows));
            }
        };
        for (int x = left; x < right;) {
            const double dx = x + 0.5 - center.x, dy = y + 0.5 - center.y;
            const double qx = std::abs(dx * axis.x + dy * axis.y) - (length / 2 - radius);
            const double qy = std::abs(dy * axis.x - dx * axis.y) - (height / 2 - radius);
            const double edge = std::hypot(std::max(qx, 0.0), std::max(qy, 0.0))
                              + std::min(std::max(qx, qy), 0.0) - radius;
            const double distance = std::abs(edge) - half_stroke;
            const double coverage = std::clamp(0.5 - distance, 0.0, 1.0);
            if (coverage != previous) {
                flush(x);
                start = x;
                previous = coverage;
            }
            // Signed distance changes by at most one per pixel. Skip across
            // uniform interiors and empty space without sampling every pixel.
            x += std::max(1, clip(std::abs(distance) - 0.5, right - x));
        }
        flush(right);
        y += rows;
    }
}

void selection_grip(Backend &backend, Point c, Color outline, int width, int height) {
    constexpr double r = 8;
    const Point corners[4] = {{c.x-r,c.y-r},{c.x+r,c.y-r},{c.x+r,c.y+r},{c.x-r,c.y+r}};
    backend.draw_line({c.x - r + 0.5, c.y}, {c.x + r - 0.5, c.y}, {1,1,1,1}, 7);
    rounded_outline(backend, corners, 1.25, outline, 1.5f, width, height);
}

float stroke_width(double radius, double zoom) {
    // Component radius stores the intended total thickness. Backends center
    // strokes on the path, so the visible edge extends by half on each side.
    return static_cast<float>(std::max(0.5, radius * zoom));
}

double segment_distance(Point p, Point a, Point b) {
    const double dx = b.x - a.x;
    const double dy = b.y - a.y;
    const double len2 = dx * dx + dy * dy;
    const double t = len2 > 0.0 ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / len2, 0.0, 1.0)
                                : 0.0;
    return std::hypot(p.x - (a.x + t * dx), p.y - (a.y + t * dy));
}

Color with_opacity(Color c, double opacity) {
    const float alpha = static_cast<float>(std::clamp(opacity, 0.0, 100.0) / 100.0);
    return {c.r, c.g, c.b, c.a * alpha};
}

std::string format_measurement(double length, double factor, int precision,
                               const std::string &unit) {
    std::ostringstream oss;
    oss.imbue(std::locale::classic());
    oss << std::fixed << std::setprecision(std::max(0, precision)) << (length * factor) << ' '
        << unit;
    return oss.str();
}

const DerakumaFont &embedded_font() {
    static const auto font = std::make_shared<DerakumaFont>(DerakumaFont::parse(
#include "editor_font.inc"
        ));
    return *font;
}

} // namespace

// --- QuadTree ---

QuadTree::QuadTree(Bounds bounds, int max_objects, int max_levels, int level)
    : bounds_(bounds), max_objects_(max_objects), max_levels_(max_levels), level_(level) {}

void QuadTree::clear() {
    objects_.clear();
    nodes_.clear();
}

bool QuadTree::intersects(Bounds a, Bounds b) {
    return a.max_x >= b.min_x && a.min_x <= b.max_x && a.max_y >= b.min_y && a.min_y <= b.max_y;
}

void QuadTree::split() {
    const double mid_x = (bounds_.min_x + bounds_.max_x) * 0.5;
    const double mid_y = (bounds_.min_y + bounds_.max_y) * 0.5;
    nodes_.reserve(4);
    nodes_.push_back(std::make_unique<QuadTree>(
        Bounds{mid_x, bounds_.min_y, bounds_.max_x, mid_y}, max_objects_, max_levels_, level_ + 1));
    nodes_.push_back(std::make_unique<QuadTree>(
        Bounds{bounds_.min_x, bounds_.min_y, mid_x, mid_y}, max_objects_, max_levels_, level_ + 1));
    nodes_.push_back(std::make_unique<QuadTree>(
        Bounds{bounds_.min_x, mid_y, mid_x, bounds_.max_y}, max_objects_, max_levels_, level_ + 1));
    nodes_.push_back(std::make_unique<QuadTree>(
        Bounds{mid_x, mid_y, bounds_.max_x, bounds_.max_y}, max_objects_, max_levels_, level_ + 1));
}

int QuadTree::child_index(Bounds b) const {
    const double mid_x = (bounds_.min_x + bounds_.max_x) * 0.5;
    const double mid_y = (bounds_.min_y + bounds_.max_y) * 0.5;
    const bool top = b.max_y < mid_y;
    const bool bottom = b.min_y > mid_y;
    if (b.min_x > mid_x) {
        if (top)
            return 0;
        if (bottom)
            return 3;
    } else if (b.max_x < mid_x) {
        if (top)
            return 1;
        if (bottom)
            return 2;
    }
    return -1;
}

void QuadTree::insert(std::size_t index, Bounds bounds) {
    if (!nodes_.empty()) {
        const int idx = child_index(bounds);
        if (idx >= 0) {
            nodes_[idx]->insert(index, bounds);
            return;
        }
    }
    objects_.push_back({index, bounds});
    if (static_cast<int>(objects_.size()) > max_objects_ && level_ < max_levels_) {
        if (nodes_.empty())
            split();
        std::size_t i = 0;
        while (i < objects_.size()) {
            const int idx = child_index(objects_[i].bounds);
            if (idx >= 0) {
                nodes_[idx]->insert(objects_[i].index, objects_[i].bounds);
                objects_[i] = objects_.back();
                objects_.pop_back();
            } else {
                ++i;
            }
        }
    }
}

std::vector<QuadTree::Entry> QuadTree::query(Bounds area) const {
    std::vector<Entry> out;
    if (!intersects(bounds_, area))
        return out;
    for (const auto &e : objects_) {
        if (intersects(e.bounds, area))
            out.push_back(e);
    }
    if (!nodes_.empty()) {
        const int idx = child_index(area);
        if (idx >= 0) {
            auto sub = nodes_[idx]->query(area);
            out.insert(out.end(), sub.begin(), sub.end());
        } else {
            for (const auto &child : nodes_) {
                auto sub = child->query(area);
                out.insert(out.end(), sub.begin(), sub.end());
            }
        }
    }
    return out;
}

// --- Engine ---

Engine::Engine() = default;
Engine::~Engine() = default;

Subscription Engine::subscribe(Event event, EventHandler handler) {
    if (!handler)
        return 0;
    const auto id = next_subscription_++;
    listeners_.push_back(std::make_shared<Listener>(Listener{id, event, std::move(handler), true}));
    return id;
}

bool Engine::unsubscribe(Subscription id) {
    auto it = std::find_if(listeners_.begin(), listeners_.end(),
                           [id](const auto &l) { return l->id == id; });
    if (it == listeners_.end())
        return false;
    (*it)->active = false;
    listeners_.erase(it);
    return true;
}

void Engine::emit(Event event, const EventData &data) {
    std::vector<std::shared_ptr<Listener>> pending;
    for (const auto &l : listeners_) {
        if (l->event == event)
            pending.push_back(l);
    }
    for (const auto &l : pending) {
        if (l->active)
            l->handler(*this, event, data);
    }
}

const DerakumaFont &Engine::active_font() const {
    if (font_)
        return *font_;
    return embedded_font();
}

void Engine::set_font(std::shared_ptr<const DerakumaFont> font) { font_ = std::move(font); }

void Engine::set_font_size(double size) {
    if (std::isfinite(size) && size > 0.0)
        font_size_ = size;
}

void Engine::set_active_radius(double radius) {
    if (std::isfinite(radius) && radius > 0.0)
        active_radius_ = radius;
}

void Engine::set_shape_template(Component shape) {
    shape.type = ComponentType::Shape;
    shape_template_ = std::move(shape);
}

void Engine::set_measurement_units(std::string unit_name, double conversion_factor, int precision) {
    if (!unit_name.empty())
        unit_measure_ = std::move(unit_name);
    if (std::isfinite(conversion_factor) && conversion_factor > 0.0)
        unit_conversion_factor_ = conversion_factor;
    measurement_precision_ = std::max(0, precision);
}

void Engine::startup() {
    if (started_)
        return;
    started_ = true;
    new_document();
    emit(Event::Startup);
}

void Engine::tick(double seconds) {
    EventData data;
    data.seconds = seconds;
    emit(Event::Tick, data);
}

void Engine::new_document() {
    logic_ = LogicDisplay{};
    selected_indices_.clear();
    hover_index_.reset();
    move_index_.reset();
    reset_temporary_state();
    undo_stack_.clear();
    redo_stack_.clear();
    undo_stack_.push_back(logic_.snapshot());
    document_open_ = true;
    quadtree_.reset();
    quadtree_dirty_ = true;
    set_mode(Mode::Select);
    emit(Event::DocumentNew);
}

void Engine::open_document(const std::vector<Line> &lines) {
    logic_ = LogicDisplay{};
    for (const auto &l : lines) {
        if (valid_point(l.start) && valid_point(l.end)) {
            logic_.components.push_back(
                Component::make_line(l.start.x, l.start.y, l.end.x, l.end.y));
        }
    }
    selected_indices_.clear();
    hover_index_.reset();
    move_index_.reset();
    reset_temporary_state();
    undo_stack_.clear();
    redo_stack_.clear();
    undo_stack_.push_back(logic_.snapshot());
    document_open_ = true;
    quadtree_.reset();
    quadtree_dirty_ = true;
    set_mode(Mode::Select);
    emit(Event::DocumentOpen);
}

bool Engine::open_document_json(const std::string &json) {
    LogicDisplay next;
    if (!next.import_json(json, true))
        return false;
    logic_ = std::move(next);
    selected_indices_.clear();
    hover_index_.reset();
    move_index_.reset();
    reset_temporary_state();
    undo_stack_.clear();
    redo_stack_.clear();
    undo_stack_.push_back(logic_.snapshot());
    document_open_ = true;
    quadtree_.reset();
    quadtree_dirty_ = true;
    set_mode(Mode::Select);
    emit(Event::DocumentOpen);
    return true;
}

bool Engine::import_json(const std::string &json) {
    if (!document_open_ || readonly_)
        return false;
    if (!logic_.import_json(json, false))
        return false;
    selected_indices_.clear();
    hover_index_.reset();
    reset_temporary_state();
    save_state();
    return true;
}

void Engine::close_document() {
    if (!document_open_)
        return;
    logic_ = LogicDisplay{};
    selected_indices_.clear();
    hover_index_.reset();
    move_index_.reset();
    reset_temporary_state();
    undo_stack_.clear();
    redo_stack_.clear();
    document_open_ = false;
    quadtree_.reset();
    quadtree_dirty_ = true;
    set_mode(Mode::Select);
    emit(Event::DocumentClose);
}

bool Engine::add_component(Component component) {
    if (!document_open_ || readonly_)
        return false;
    if (!logic_.add_component(std::move(component)))
        return false;
    save_state();
    return true;
}

bool Engine::add_line(Line line) {
    if (!document_open_ || readonly_ || !valid_point(line.start) || !valid_point(line.end) ||
        same_point(line.start, line.end))
        return false;
    return add_component(Component::make_line(line.start.x, line.start.y, line.end.x, line.end.y,
                                              active_radius_, active_color_));
}

std::vector<Line> Engine::lines() const {
    std::vector<Line> out;
    for (const auto &c : logic_.components) {
        if (c.active && c.type == ComponentType::Line)
            out.push_back({{c.x1, c.y1}, {c.x2, c.y2}});
    }
    return out;
}

void Engine::set_readonly(bool ro) {
    readonly_ = ro;
    if (readonly_)
        set_mode(Mode::Navigate);
}

void Engine::set_mode(Mode m) {
    clear_selection();
    reset_temporary_state();
    mode_ = readonly_ ? Mode::Navigate : m;
    emit(Event::ModeChanged);
}

void Engine::set_tool(Tool tool) { set_mode(tool == Tool::Line ? Mode::AddLine : Mode::Select); }

Tool Engine::tool() const { return mode_ == Mode::AddLine ? Tool::Line : Tool::Select; }

void Engine::reset_temporary_state() {
    temp_type_ = ComponentType::None;
    temp_vectors_.clear();
    drag_started_ = false;
    cam_moving_ = false;
    selection_gesture_ = SelectionGesture{};
    drag_handle_.clear();
    drag_rotation_origin_.reset();
    drag_handle_positions_.clear();
    drag_did_modify_ = false;
    move_index_.reset();
}

void Engine::cancel() {
    if (selection_gesture_.kind != SelectionGestureKind::None &&
        selection_gesture_.kind != SelectionGestureKind::Box) {
        for (std::size_t n = 0; n < selection_gesture_.indices.size(); ++n) {
            const std::size_t idx = selection_gesture_.indices[n];
            if (idx < logic_.components.size())
                logic_.components[idx] = selection_gesture_.originals[n];
        }
        quadtree_dirty_ = true;
    } else if (drag_did_modify_ && !undo_stack_.empty()) {
        logic_.restore_snapshot(undo_stack_.back());
        quadtree_dirty_ = true;
    }
    reset_temporary_state();
}

void Engine::cancel_editing() {
    cancel();
    set_mode(Mode::Select);
}

bool Engine::finish_polygon() {
    if (mode_ != Mode::AddPolygon || temp_vectors_.size() < 3)
        return false;
    auto poly = Component::make_polygon(temp_vectors_, active_color_, {1.0f, 1.0f, 1.0f, 1.0f},
                                        100.0, true);
    poly.radius = active_radius_;
    const bool ok = logic_.add_component(std::move(poly));
    temp_vectors_.clear();
    temp_type_ = ComponentType::None;
    if (ok)
        save_state();
    return ok;
}

void Engine::resize(int width, int height) {
    if (width > 0 && height > 0) {
        width_ = width;
        height_ = height;
    }
}

double Engine::clamp_zoom(double z) const { return std::clamp(z, 0.01, 100.0); }

void Engine::set_camera(Camera cam) {
    if (valid_point({cam.x, cam.y}) && std::isfinite(cam.zoom) && cam.zoom > 0.0) {
        camera_.x = cam.x;
        camera_.y = cam.y;
        camera_.zoom = clamp_zoom(cam.zoom);
    }
}

double Engine::effective_cam_x() const {
    if (cam_moving_)
        return camera_.x + (raw_world(last_screen_).x - pan_anchor_.x);
    return camera_.x;
}

double Engine::effective_cam_y() const {
    if (cam_moving_)
        return camera_.y + (raw_world(last_screen_).y - pan_anchor_.y);
    return camera_.y;
}

Point Engine::world_to_screen(Point world) const {
    const double cx = effective_cam_x();
    const double cy = effective_cam_y();
    return {width_ * 0.5 + (world.x + cx) * camera_.zoom,
            height_ * 0.5 + (world.y + cy) * camera_.zoom};
}

Point Engine::screen_to_world(Point screen) const {
    const double cx = effective_cam_x();
    const double cy = effective_cam_y();
    return {(screen.x - width_ * 0.5) / camera_.zoom - cx,
            (screen.y - height_ * 0.5) / camera_.zoom - cy};
}

Point Engine::raw_world(Point screen) const {
    return {(screen.x - width_ * 0.5) / camera_.zoom - camera_.x,
            (screen.y - height_ * 0.5) / camera_.zoom - camera_.y};
}

Point Engine::snap_point(Point world) const {
    if (!snap_ || grid_spacing_ <= 0.0)
        return world;
    return {std::round(world.x / grid_spacing_) * grid_spacing_,
            std::round(world.y / grid_spacing_) * grid_spacing_};
}

Point Engine::snapped_world(Point screen) const { return snap_point(raw_world(screen)); }

void Engine::set_snap(bool enabled, double spacing) {
    snap_ = enabled;
    if (std::isfinite(spacing) && spacing > 0.0)
        grid_spacing_ = spacing;
}

void Engine::set_snap_tolerance(double tolerance) {
    if (std::isfinite(tolerance) && tolerance > 0.0)
        snap_tolerance_ = tolerance;
}

void Engine::set_zoom(double factor, Point screen_anchor) {
    if (!std::isfinite(factor) || factor <= 0.0)
        return;
    const double next_zoom = clamp_zoom(camera_.zoom * factor);
    const double offset_x = (screen_anchor.x - width_ * 0.5) / camera_.zoom;
    const double offset_y = (screen_anchor.y - height_ * 0.5) / camera_.zoom;
    const double diff = next_zoom - camera_.zoom;
    camera_.x -= offset_x * (diff / next_zoom);
    camera_.y -= offset_y * (diff / next_zoom);
    camera_.zoom = next_zoom;
    emit(Event::ZoomChanged);
}

void Engine::wheel(double x, double y, double delta) {
    if (!valid_point({x, y}) || !std::isfinite(delta))
        return;
    const double clamped = std::clamp(delta, -100.0, 100.0);
    const double factor = std::exp(clamped * 0.0015);
    set_zoom(factor, {x, y});
}

void Engine::middle_down(double x, double y) {
    Point s{x, y};
    if (!valid_point(s))
        return;
    last_screen_ = s;
    cam_moving_ = true;
    pan_anchor_ = raw_world(s);
}

void Engine::middle_up(double x, double y) {
    Point s{x, y};
    if (!cam_moving_)
        return;
    if (valid_point(s))
        last_screen_ = s;
    const Point now = raw_world(last_screen_);
    camera_.x += now.x - pan_anchor_.x;
    camera_.y += now.y - pan_anchor_.y;
    cam_moving_ = false;
}

void Engine::enforce_fixed_lengths() {
    for (auto &c : logic_.components) {
        if (c.type != ComponentType::Line || !c.fixed_length.has_value() ||
            *c.fixed_length <= 0.0 || !logic_.can_edit_layer(c))
            continue;
        const double dx = c.x2 - c.x1;
        const double dy = c.y2 - c.y1;
        const double len = std::hypot(dx, dy);
        if (std::abs(len - *c.fixed_length) < 1e-10)
            continue;
        const double ux = len > 0.0 ? dx / len : 1.0;
        const double uy = len > 0.0 ? dy / len : 0.0;
        c.x2 = c.x1 + ux * (*c.fixed_length);
        c.y2 = c.y1 + uy * (*c.fixed_length);
    }
}

void Engine::save_state(bool invalidate_spatial) {
    enforce_fixed_lengths();
    commit_state(invalidate_spatial);
}

void Engine::commit_state(bool invalidate_spatial) {
    undo_stack_.push_back(logic_.snapshot());
    if (undo_stack_.size() > max_undo_)
        undo_stack_.erase(undo_stack_.begin(),
                          undo_stack_.begin() + static_cast<std::ptrdiff_t>(undo_stack_.size() - max_undo_));
    redo_stack_.clear();
    if (invalidate_spatial)
        quadtree_dirty_ = true;
    emit(Event::ComponentsChanged);
}

bool Engine::undo() {
    if (undo_stack_.size() <= 1)
        return false;
    redo_stack_.push_back(undo_stack_.back());
    undo_stack_.pop_back();
    logic_.restore_snapshot(undo_stack_.back());
    clear_selection();
    reset_temporary_state();
    quadtree_.reset();
    quadtree_dirty_ = true;
    emit(Event::ComponentsChanged);
    return true;
}

bool Engine::redo() {
    if (redo_stack_.empty())
        return false;
    const std::string state = std::move(redo_stack_.back());
    redo_stack_.pop_back();
    undo_stack_.push_back(state);
    logic_.restore_snapshot(state);
    clear_selection();
    reset_temporary_state();
    quadtree_.reset();
    quadtree_dirty_ = true;
    emit(Event::ComponentsChanged);
    return true;
}

std::vector<std::size_t> Engine::selectable_indices(const std::vector<std::size_t> &indices,
                                                      bool expand) const {
    std::vector<std::size_t> filtered;
    std::unordered_set<std::size_t> seen;
    for (std::size_t idx : indices) {
        if (idx < logic_.components.size() && logic_.can_select(logic_.components[idx]) &&
            seen.insert(idx).second) {
            filtered.push_back(idx);
        }
    }
    if (!expand || filtered.empty())
        return filtered;
    auto expanded = expand_groups(logic_.components, filtered);
    std::vector<std::size_t> result;
    for (std::size_t idx : expanded) {
        if (logic_.can_select(logic_.components[idx]))
            result.push_back(idx);
    }
    return result;
}

void Engine::set_selection(const std::vector<std::size_t> &indices, bool expand_groups_flag) {
    selection_expands_groups_ = expand_groups_flag;
    selected_indices_ = selectable_indices(indices, expand_groups_flag);
    emit(Event::SelectionChanged);
}

void Engine::select_all() {
    set_mode(Mode::Select);
    std::vector<std::size_t> all(logic_.components.size());
    for (std::size_t i = 0; i < logic_.components.size(); ++i)
        all[i] = i;
    set_selection(all);
}

void Engine::clear_selection() {
    if (selected_indices_.empty())
        return;
    selected_indices_.clear();
    emit(Event::SelectionChanged);
}

std::optional<Bounds> Engine::bounds_of(const std::vector<std::size_t> &indices) const {
    if (indices.empty())
        return std::nullopt;
    bool first = true;
    Bounds total{};
    for (std::size_t idx : indices) {
        if (idx >= logic_.components.size())
            continue;
        const Bounds b = component_bounds(logic_.components[idx]);
        if (first) {
            total = b;
            first = false;
        } else {
            total.min_x = std::min(total.min_x, b.min_x);
            total.min_y = std::min(total.min_y, b.min_y);
            total.max_x = std::max(total.max_x, b.max_x);
            total.max_y = std::max(total.max_y, b.max_y);
        }
    }
    if (first)
        return std::nullopt;
    return total;
}

std::optional<Bounds> Engine::selection_bounds() const { return bounds_of(selected_indices_); }

void Engine::rebuild_quadtree() {
    if (logic_.components.empty()) {
        quadtree_.reset();
        quadtree_dirty_ = false;
        return;
    }
    bool any = false;
    Bounds world_b{};
    std::vector<QuadTree::Entry> items;
    items.reserve(logic_.components.size());
    for (std::size_t i = 0; i < logic_.components.size(); ++i) {
        const auto &c = logic_.components[i];
        if (!logic_.is_visible(c))
            continue;
        const Bounds b = component_bounds(c);
        items.push_back({i, b});
        if (!any) {
            world_b = b;
            any = true;
        } else {
            world_b.min_x = std::min(world_b.min_x, b.min_x);
            world_b.min_y = std::min(world_b.min_y, b.min_y);
            world_b.max_x = std::max(world_b.max_x, b.max_x);
            world_b.max_y = std::max(world_b.max_y, b.max_y);
        }
    }
    if (!any) {
        quadtree_.reset();
        quadtree_dirty_ = false;
        return;
    }
    constexpr double kMargin = 100.0;
    auto tree = std::make_unique<QuadTree>(Bounds{world_b.min_x - kMargin, world_b.min_y - kMargin,
                                                  world_b.max_x + kMargin, world_b.max_y + kMargin});
    for (const auto &entry : items)
        tree->insert(entry.index, entry.bounds);
    quadtree_ = std::move(tree);
    quadtree_dirty_ = false;
}

std::optional<Engine::HitCandidate> Engine::calculate_intersection(std::size_t index, double wx,
                                                                   double wy) const {
    const Component &c = logic_.components[index];
    const double tol = snap_tolerance_ / camera_.zoom;
    Point p{wx, wy};
    if (c.rotation != 0.0)
        p = rotate_point(p, rotation_origin(c), -c.rotation);

    switch (c.type) {
    case ComponentType::Point:
    case ComponentType::Label:
    case ComponentType::Picture:
    case ComponentType::Shape: {
        const double d = dist(p, {c.x, c.y});
        if (d <= tol)
            return HitCandidate{index, d, c.type, "center"};
        if (c.type == ComponentType::Label || c.type == ComponentType::Shape) {
            const Bounds b = unrotated_bounds(c);
            if (p.x >= b.min_x - tol && p.x <= b.max_x + tol && p.y >= b.min_y - tol &&
                p.y <= b.max_y + tol)
                return HitCandidate{index, tol * 0.9, c.type, "body"};
        }
        break;
    }
    case ComponentType::Line:
    case ComponentType::Measure: {
        const double d1 = dist(p, {c.x1, c.y1});
        const double d2 = dist(p, {c.x2, c.y2});
        if (d1 <= tol || d2 <= tol)
            return HitCandidate{index, std::min(d1, d2), c.type, d1 < d2 ? "start" : "end"};
        const double seg = segment_distance(p, {c.x1, c.y1}, {c.x2, c.y2});
        if (seg <= tol)
            return HitCandidate{index, seg + 0.15, c.type, "body"};
        break;
    }
    case ComponentType::Circle: {
        const double d1 = dist(p, {c.x1, c.y1});
        const double d2 = dist(p, {c.x2, c.y2});
        if (d1 <= tol || d2 <= tol)
            return HitCandidate{index, std::min(d1, d2), c.type, d1 < d2 ? "start" : "end"};
        const double r = std::hypot(c.x2 - c.x1, c.y2 - c.y1);
        const double edge_d = std::abs(dist(p, {c.x1, c.y1}) - r);
        if (edge_d <= tol)
            return HitCandidate{index, edge_d + 0.15, c.type, "body"};
        break;
    }
    case ComponentType::Rectangle:
    case ComponentType::BoundBox: {
        const double nw = dist(p, {c.x1, c.y1});
        const double ne = dist(p, {c.x2, c.y1});
        const double sw = dist(p, {c.x1, c.y2});
        const double se = dist(p, {c.x2, c.y2});
        const double best = std::min({nw, ne, sw, se});
        if (best <= tol) {
            std::string pt = "se";
            if (best == nw)
                pt = "nw";
            else if (best == ne)
                pt = "ne";
            else if (best == sw)
                pt = "sw";
            return HitCandidate{index, best, c.type, std::move(pt)};
        }
        const Point corners[4] = {{c.x1, c.y1}, {c.x2, c.y1}, {c.x2, c.y2}, {c.x1, c.y2}};
        double edge_d = std::numeric_limits<double>::infinity();
        for (int i = 0; i < 4; ++i)
            edge_d = std::min(edge_d, segment_distance(p, corners[i], corners[(i + 1) % 4]));
        if (edge_d <= tol)
            return HitCandidate{index, edge_d + 0.15, c.type, "body"};
        break;
    }
    case ComponentType::Arc: {
        const double dc = dist(p, {c.x1, c.y1});
        const double ds = dist(p, {c.x2, c.y2});
        const double de = dist(p, {c.x3, c.y3});
        const double best = std::min({dc, ds, de});
        if (best <= tol) {
            const char *pt = best == dc ? "center" : best == ds ? "start" : "end";
            return HitCandidate{index, best, c.type, pt};
        }
        const double r = std::hypot(c.x2 - c.x1, c.y2 - c.y1);
        if (r > 0.0) {
            const double start = std::atan2(c.y2 - c.y1, c.x2 - c.x1);
            const double end = std::atan2(c.y3 - c.y1, c.x3 - c.x1);
            auto norm = [](double a) {
                a = std::fmod(a, 2.0 * kPi);
                return a < 0.0 ? a + 2.0 * kPi : a;
            };
            const double sweep = norm(end - start);
            const double ang = norm(std::atan2(p.y - c.y1, p.x - c.x1) - start);
            const double radial = std::abs(dist(p, {c.x1, c.y1}) - r);
            if (radial <= tol && (sweep == 0.0 || ang <= sweep + 0.05))
                return HitCandidate{index, radial + 0.15, c.type, "body"};
        }
        break;
    }
    case ComponentType::Polygon: {
        for (std::size_t i = 0; i < c.vectors.size(); ++i) {
            const double d = dist(p, c.vectors[i]);
            if (d <= tol)
                return HitCandidate{index, d, c.type, "vector-" + std::to_string(i)};
        }
        if (c.vectors.size() >= 2) {
            double edge_d = std::numeric_limits<double>::infinity();
            for (std::size_t i = 0; i < c.vectors.size(); ++i) {
                edge_d = std::min(
                    edge_d,
                    segment_distance(p, c.vectors[i], c.vectors[(i + 1) % c.vectors.size()]));
            }
            if (edge_d <= tol)
                return HitCandidate{index, edge_d + 0.15, c.type, "body"};
        }
        break;
    }
    default:
        break;
    }
    return std::nullopt;
}

std::size_t Engine::prioritized_intersection(std::vector<HitCandidate> &hits) const {
    auto type_rank = [](ComponentType t) -> int {
        switch (t) {
        case ComponentType::Point:
            return 1;
        case ComponentType::Label:
        case ComponentType::Picture:
            return 2;
        case ComponentType::Shape:
            return 3;
        case ComponentType::Line:
            return 4;
        case ComponentType::Circle:
            return 5;
        case ComponentType::Rectangle:
            return 6;
        case ComponentType::Arc:
            return 7;
        case ComponentType::Measure:
            return 8;
        case ComponentType::Polygon:
            return 9;
        case ComponentType::BoundBox:
            return 10;
        default:
            return 99;
        }
    };
    auto point_rank = [](const std::string &pt) -> int {
        if (pt == "center")
            return 1;
        if (pt == "start")
            return 2;
        if (pt == "end")
            return 3;
        if (pt == "body")
            return 4;
        return 0;
    };
    std::sort(hits.begin(), hits.end(), [&](const HitCandidate &a, const HitCandidate &b) {
        if (std::abs(a.distance - b.distance) > 0.1)
            return a.distance < b.distance;
        const int ta = type_rank(a.type), tb = type_rank(b.type);
        if (ta != tb)
            return ta < tb;
        const int pa = point_rank(a.point_type), pb = point_rank(b.point_type);
        if (pa != pb)
            return pa < pb;
        const auto la = logic_.layer_paint_index(logic_.components[a.index].layer_id);
        const auto lb = logic_.layer_paint_index(logic_.components[b.index].layer_id);
        if (la != lb)
            return la > lb;
        return a.index > b.index;
    });
    return hits.front().index;
}

std::optional<std::size_t> Engine::find_intersection(double wx, double wy) {
    if (!document_open_ || logic_.components.empty())
        return std::nullopt;
    if (quadtree_dirty_ || !quadtree_)
        rebuild_quadtree();
    const double box = snap_tolerance_ / camera_.zoom;
    std::vector<HitCandidate> hits;
    if (quadtree_) {
        const auto candidates = quadtree_->query({wx - box, wy - box, wx + box, wy + box});
        for (const auto &entry : candidates) {
            if (entry.index >= logic_.components.size() ||
                !logic_.can_select(logic_.components[entry.index]))
                continue;
            if (auto h = calculate_intersection(entry.index, wx, wy))
                hits.push_back(std::move(*h));
        }
    } else {
        for (std::size_t i = 0; i < logic_.components.size(); ++i) {
            if (!logic_.can_select(logic_.components[i]))
                continue;
            if (auto h = calculate_intersection(i, wx, wy))
                hits.push_back(std::move(*h));
        }
    }
    if (hits.empty())
        return std::nullopt;
    return prioritized_intersection(hits);
}

std::vector<Handle> Engine::get_handles(const Component &c) const {
    std::vector<Handle> handles;
    switch (c.type) {
    case ComponentType::Rectangle:
    case ComponentType::BoundBox:
        handles.push_back({c.x1, c.y1, "start"});
        handles.push_back({c.x2, c.y1, "top-right"});
        handles.push_back({c.x2, c.y2, "bottom-right"});
        handles.push_back({c.x1, c.y2, "bottom-left"});
        break;
    case ComponentType::Line:
    case ComponentType::Measure:
    case ComponentType::Circle:
        handles.push_back({c.x1, c.y1, "start"});
        handles.push_back({c.x2, c.y2, "end"});
        break;
    case ComponentType::Arc:
        handles.push_back({c.x1, c.y1, "start"});
        handles.push_back({c.x2, c.y2, "mid"});
        handles.push_back({c.x3, c.y3, "end"});
        break;
    case ComponentType::Point:
    case ComponentType::Label:
    case ComponentType::Picture:
    case ComponentType::Shape:
        handles.push_back({c.x, c.y, "miscellaneous"});
        break;
    case ComponentType::Polygon:
        for (std::size_t i = 0; i < c.vectors.size(); ++i)
            handles.push_back({c.vectors[i].x, c.vectors[i].y, "handle-" + std::to_string(i)});
        break;
    default:
        break;
    }

    if (c.rotation != 0.0 && !is_self_pivoting(c.type)) {
        const Point origin = rotation_origin(c);
        for (auto &h : handles) {
            const Point rp = rotate_point({h.x, h.y}, origin, c.rotation);
            h.x = rp.x;
            h.y = rp.y;
        }
    }
    if (!is_self_pivoting(c.type) && !handles.empty()) {
        const Point origin = rotation_origin(c);
        handles.push_back({origin.x, origin.y, "rotate"});
    }
    return handles;
}

bool Engine::drag_rotated_handle_without_spring(Component &c, const std::string &handle_id,
                                                Point target) {
    if (drag_handle_positions_.empty() || c.rotation == 0.0)
        return false;
    auto locked = [&](const std::string &id) -> std::optional<Point> {
        auto it = drag_handle_positions_.find(id);
        return it == drag_handle_positions_.end() ? std::nullopt : std::optional<Point>(it->second);
    };
    auto unrotate = [&](Point p, Point center) { return rotate_point(p, center, -c.rotation); };

    if (c.type == ComponentType::Line || c.type == ComponentType::Measure) {
        const auto fixed = locked(handle_id == "start" ? "end" : handle_id == "end" ? "start" : "");
        if (!fixed)
            return false;
        const Point center{(target.x + fixed->x) * 0.5, (target.y + fixed->y) * 0.5};
        const Point s = unrotate(handle_id == "start" ? target : *fixed, center);
        const Point e = unrotate(handle_id == "end" ? target : *fixed, center);
        c.x1 = s.x;
        c.y1 = s.y;
        c.x2 = e.x;
        c.y2 = e.y;
        return true;
    }

    if (c.type == ComponentType::Rectangle || c.type == ComponentType::BoundBox) {
        std::string opp;
        if (handle_id == "start")
            opp = "bottom-right";
        else if (handle_id == "top-right")
            opp = "bottom-left";
        else if (handle_id == "bottom-left")
            opp = "top-right";
        else if (handle_id == "bottom-right")
            opp = "start";
        const auto fixed = locked(opp);
        if (!fixed)
            return false;
        const Point center{(target.x + fixed->x) * 0.5, (target.y + fixed->y) * 0.5};
        const Point dm = unrotate(target, center);
        const Point fm = unrotate(*fixed, center);
        if (handle_id == "start" || handle_id == "bottom-right") {
            c.x1 = handle_id == "start" ? dm.x : fm.x;
            c.y1 = handle_id == "start" ? dm.y : fm.y;
            c.x2 = handle_id == "bottom-right" ? dm.x : fm.x;
            c.y2 = handle_id == "bottom-right" ? dm.y : fm.y;
        } else {
            c.x1 = handle_id == "bottom-left" ? dm.x : fm.x;
            c.y1 = handle_id == "top-right" ? dm.y : fm.y;
            c.x2 = handle_id == "top-right" ? dm.x : fm.x;
            c.y2 = handle_id == "bottom-left" ? dm.y : fm.y;
        }
        return true;
    }

    if (c.type == ComponentType::Circle && handle_id == "start") {
        const auto fixed = locked("end");
        if (!fixed)
            return false;
        c.x1 = target.x;
        c.y1 = target.y;
        const Point end = unrotate(*fixed, target);
        c.x2 = end.x;
        c.y2 = end.y;
        return true;
    }

    if (c.type == ComponentType::Arc && handle_id == "start") {
        const auto mid = locked("mid");
        const auto end = locked("end");
        if (!mid || !end)
            return false;
        c.x1 = target.x;
        c.y1 = target.y;
        const Point mm = unrotate(*mid, target);
        const Point me = unrotate(*end, target);
        c.x2 = mm.x;
        c.y2 = mm.y;
        c.x3 = me.x;
        c.y3 = me.y;
        return true;
    }

    if (c.type == ComponentType::Polygon && handle_id.rfind("handle-", 0) == 0) {
        const std::size_t idx = static_cast<std::size_t>(std::stoul(handle_id.substr(7)));
        if (idx >= c.vectors.size())
            return false;
        std::vector<Point> rendered;
        rendered.reserve(c.vectors.size());
        for (std::size_t i = 0; i < c.vectors.size(); ++i) {
            const auto p = locked("handle-" + std::to_string(i));
            if (!p)
                return false;
            rendered.push_back(*p);
        }
        rendered[idx] = target;
        Point center{};
        for (const auto &p : rendered) {
            center.x += p.x;
            center.y += p.y;
        }
        center.x /= static_cast<double>(rendered.size());
        center.y /= static_cast<double>(rendered.size());
        for (std::size_t i = 0; i < c.vectors.size(); ++i)
            c.vectors[i] = unrotate(rendered[i], center);
        return true;
    }

    return false;
}

bool Engine::move_component_to(std::size_t index, Point target) {
    if (index >= logic_.components.size() || !logic_.can_select(logic_.components[index]))
        return false;
    auto &c = logic_.components[index];
    switch (c.type) {
    case ComponentType::Point:
    case ComponentType::Label:
    case ComponentType::Picture:
    case ComponentType::Shape:
        c.x = target.x;
        c.y = target.y;
        break;
    case ComponentType::Line:
    case ComponentType::Circle:
    case ComponentType::Rectangle:
    case ComponentType::BoundBox:
    case ComponentType::Measure: {
        const double dx = target.x - c.x1;
        const double dy = target.y - c.y1;
        c.x1 += dx;
        c.y1 += dy;
        c.x2 += dx;
        c.y2 += dy;
        break;
    }
    case ComponentType::Arc: {
        const double dx = target.x - c.x1;
        const double dy = target.y - c.y1;
        c.x1 += dx;
        c.y1 += dy;
        c.x2 += dx;
        c.y2 += dy;
        c.x3 += dx;
        c.y3 += dy;
        break;
    }
    case ComponentType::Polygon: {
        if (!c.vectors.empty()) {
            const double dx = target.x - c.vectors[0].x;
            const double dy = target.y - c.vectors[0].y;
            for (auto &v : c.vectors) {
                v.x += dx;
                v.y += dy;
            }
        }
        break;
    }
    default:
        return false;
    }
    quadtree_dirty_ = true;
    return true;
}

bool Engine::handle_select_action(Point raw, Point snapped, int action, bool shift) {
    if (selection_gesture_.kind != SelectionGestureKind::None) {
        selection_gesture_.current = raw;
        if (action == kActionMove && selection_gesture_.kind != SelectionGestureKind::Box) {
            const double initial = dist(selection_gesture_.start, selection_gesture_.anchor);
            const double k =
                selection_gesture_.kind == SelectionGestureKind::Scale
                    ? std::max(0.001, dist(raw, selection_gesture_.anchor) / (initial > 0 ? initial : 1.0))
                    : 1.0;
            auto snap_delta = [&](double v) {
                return snap_ && grid_spacing_ > 0.0 ? std::round(v / grid_spacing_) * grid_spacing_
                                                    : v;
            };
            const double dx = snap_delta(raw.x - selection_gesture_.start.x);
            const double dy = snap_delta(raw.y - selection_gesture_.start.y);
            for (std::size_t n = 0; n < selection_gesture_.indices.size(); ++n) {
                const std::size_t idx = selection_gesture_.indices[n];
                if (idx >= logic_.components.size())
                    continue;
                logic_.components[idx] = selection_gesture_.originals[n];
                transform_component(
                    logic_.components[idx], k,
                    selection_gesture_.kind == SelectionGestureKind::Scale
                        ? selection_gesture_.anchor.x * (1.0 - k)
                        : dx,
                    selection_gesture_.kind == SelectionGestureKind::Scale
                        ? selection_gesture_.anchor.y * (1.0 - k)
                        : dy);
            }
            quadtree_dirty_ = true;
        } else if (action == kActionUp) {
            if (selection_gesture_.kind == SelectionGestureKind::Box) {
                const Bounds box{std::min(raw.x, selection_gesture_.start.x),
                                 std::min(raw.y, selection_gesture_.start.y),
                                 std::max(raw.x, selection_gesture_.start.x),
                                 std::max(raw.y, selection_gesture_.start.y)};
                std::vector<std::size_t> next;
                if (selection_gesture_.additive)
                    next = selection_gesture_.indices;
                for (std::size_t i = 0; i < logic_.components.size(); ++i) {
                    if (!logic_.can_select(logic_.components[i]))
                        continue;
                    const Bounds cb = component_bounds(logic_.components[i]);
                    if (cb.min_x >= box.min_x && cb.max_x <= box.max_x && cb.min_y >= box.min_y &&
                        cb.max_y <= box.max_y) {
                        next.push_back(i);
                    }
                }
                set_selection(next);
            } else if (!same_point(raw, selection_gesture_.start)) {
                save_state();
            }
            selection_gesture_ = SelectionGesture{};
        }
        return true;
    }

    if (action == kActionMove && selected_indices_.size() == 1 && !drag_handle_.empty()) {
        const std::size_t idx = selected_indices_[0];
        if (idx < logic_.components.size()) {
            Component &c = logic_.components[idx];
            if (drag_handle_ == "rotate" && drag_rotation_origin_) {
                const double angle =
                    std::atan2(raw.y - drag_rotation_origin_->y, raw.x - drag_rotation_origin_->x) *
                        180.0 / kPi +
                    90.0;
                const double rot = normalize_rotation(angle);
                if (c.rotation != rot) {
                    c.rotation = rot;
                    drag_did_modify_ = true;
                    quadtree_dirty_ = true;
                }
                return true;
            }
            if (drag_rotated_handle_without_spring(c, drag_handle_, snapped)) {
                drag_did_modify_ = true;
                quadtree_dirty_ = true;
                return true;
            }
            Point model = snapped;
            if (c.rotation != 0.0 && !is_self_pivoting(c.type))
                model = rotate_point(snapped, rotation_origin(c), -c.rotation);

            bool modified = false;
            switch (c.type) {
            case ComponentType::Line:
            case ComponentType::Measure:
            case ComponentType::Circle:
                if (drag_handle_ == "start" && (c.x1 != model.x || c.y1 != model.y)) {
                    c.x1 = model.x;
                    c.y1 = model.y;
                    modified = true;
                } else if (drag_handle_ == "end" && (c.x2 != model.x || c.y2 != model.y)) {
                    c.x2 = model.x;
                    c.y2 = model.y;
                    modified = true;
                }
                break;
            case ComponentType::Rectangle:
            case ComponentType::BoundBox:
                if (drag_handle_ == "start" && (c.x1 != model.x || c.y1 != model.y)) {
                    c.x1 = model.x;
                    c.y1 = model.y;
                    modified = true;
                } else if (drag_handle_ == "top-right" && (c.x2 != model.x || c.y1 != model.y)) {
                    c.x2 = model.x;
                    c.y1 = model.y;
                    modified = true;
                } else if (drag_handle_ == "bottom-left" && (c.x1 != model.x || c.y2 != model.y)) {
                    c.x1 = model.x;
                    c.y2 = model.y;
                    modified = true;
                } else if (drag_handle_ == "bottom-right" && (c.x2 != model.x || c.y2 != model.y)) {
                    c.x2 = model.x;
                    c.y2 = model.y;
                    modified = true;
                }
                break;
            case ComponentType::Arc:
                if (drag_handle_ == "start" && (c.x1 != model.x || c.y1 != model.y)) {
                    c.x1 = model.x;
                    c.y1 = model.y;
                    modified = true;
                } else if (drag_handle_ == "mid" && (c.x2 != model.x || c.y2 != model.y)) {
                    c.x2 = model.x;
                    c.y2 = model.y;
                    modified = true;
                } else if (drag_handle_ == "end" && (c.x3 != model.x || c.y3 != model.y)) {
                    c.x3 = model.x;
                    c.y3 = model.y;
                    modified = true;
                }
                break;
            case ComponentType::Point:
            case ComponentType::Label:
            case ComponentType::Picture:
            case ComponentType::Shape:
                if (c.x != snapped.x || c.y != snapped.y) {
                    c.x = snapped.x;
                    c.y = snapped.y;
                    modified = true;
                }
                break;
            case ComponentType::Polygon:
                if (drag_handle_.rfind("handle-", 0) == 0) {
                    const std::size_t vi = static_cast<std::size_t>(std::stoul(drag_handle_.substr(7)));
                    if (vi < c.vectors.size() &&
                        (c.vectors[vi].x != model.x || c.vectors[vi].y != model.y)) {
                        c.vectors[vi] = model;
                        modified = true;
                    }
                }
                break;
            default:
                break;
            }
            if (modified) {
                drag_did_modify_ = true;
                quadtree_dirty_ = true;
            }
        }
        return true;
    }

    if (action == kActionUp) {
        if (drag_did_modify_) {
            save_state(false);
            drag_did_modify_ = false;
        }
        drag_handle_.clear();
        drag_rotation_origin_.reset();
        drag_handle_positions_.clear();
        return true;
    }

    if (action != kActionDown) {
        hover_index_ = find_intersection(raw.x, raw.y);
        return true;
    }

    // Down in Select mode:
    const auto b = selection_bounds();
    if (b.has_value() && (selected_indices_.size() > 1 || shift)) {
        const Point corners[4] = {
            {b->min_x, b->min_y}, {b->max_x, b->min_y}, {b->min_x, b->max_y}, {b->max_x, b->max_y}};
        for (const auto &corner : corners) {
            if (dist(corner, raw) <= 8.0 / camera_.zoom) {
                selection_gesture_.kind = SelectionGestureKind::Scale;
                selection_gesture_.start = raw;
                selection_gesture_.current = raw;
                selection_gesture_.anchor = {corner.x == b->min_x ? b->max_x : b->min_x,
                                             corner.y == b->min_y ? b->max_y : b->min_y};
                selection_gesture_.indices = selected_indices_;
                selection_gesture_.originals.clear();
                for (std::size_t idx : selected_indices_)
                    selection_gesture_.originals.push_back(logic_.components[idx]);
                selection_gesture_.additive = false;
                return true;
            }
        }
    }

    if (selected_indices_.size() == 1) {
        const auto &c = logic_.components[selected_indices_[0]];
        if (c.type != ComponentType::Point && c.type != ComponentType::Picture) {
            auto handles = get_handles(c);
            std::stable_sort(handles.begin(), handles.end(), [](const Handle &a, const Handle &b) {
                return (a.id == "rotate") > (b.id == "rotate");
            });
            for (const auto &h : handles) {
                const double hit_size = (h.id == "rotate" ? 8.0 : 5.0) / camera_.zoom;
                if (dist({h.x, h.y}, raw) < hit_size) {
                    drag_handle_ = h.id;
                    drag_handle_positions_.clear();
                    for (const auto &all_h : handles)
                        drag_handle_positions_[all_h.id] = {all_h.x, all_h.y};
                    if (h.id == "rotate")
                        drag_rotation_origin_ = rotation_origin(c);
                    else
                        drag_rotation_origin_.reset();
                    return true;
                }
            }
        }
    }

    const auto hit = find_intersection(raw.x, raw.y);
    if (shift && hit.has_value()) {
        const auto grp = selectable_indices({*hit}, true);
        std::unordered_set<std::size_t> grp_set(grp.begin(), grp.end());
        const bool already = std::find(selected_indices_.begin(), selected_indices_.end(), *hit) !=
                             selected_indices_.end();
        std::vector<std::size_t> next;
        if (already) {
            for (std::size_t idx : selected_indices_) {
                if (!grp_set.count(idx))
                    next.push_back(idx);
            }
        } else {
            next = selected_indices_;
            next.insert(next.end(), grp.begin(), grp.end());
        }
        set_selection(next);
        return true;
    }

    if (hit.has_value()) {
        if (std::find(selected_indices_.begin(), selected_indices_.end(), *hit) ==
            selected_indices_.end()) {
            set_selection({*hit});
        }
        selection_gesture_.kind = SelectionGestureKind::Move;
        selection_gesture_.start = raw;
        selection_gesture_.current = raw;
        selection_gesture_.anchor = raw;
        selection_gesture_.indices = selected_indices_;
        selection_gesture_.originals.clear();
        for (std::size_t idx : selected_indices_)
            selection_gesture_.originals.push_back(logic_.components[idx]);
        selection_gesture_.additive = false;
        return true;
    }

    selection_gesture_.kind = SelectionGestureKind::Box;
    selection_gesture_.start = raw;
    selection_gesture_.current = raw;
    selection_gesture_.anchor = raw;
    selection_gesture_.indices = selected_indices_;
    selection_gesture_.originals.clear();
    selection_gesture_.additive = shift;
    if (!shift)
        clear_selection();
    return true;
}

void Engine::pointer_down(double x, double y, bool shift) {
    Point screen{x, y};
    EventData data;
    data.point = screen;
    emit(Event::PointerDown, data);
    if (!document_open_ || !valid_point(screen))
        return;

    last_screen_ = screen;
    has_pointer_ = true;
    const Point raw = raw_world(screen);
    const Point snapped = snap_point(raw);

    if (mode_ == Mode::Navigate) {
        cam_moving_ = true;
        pan_anchor_ = raw;
        return;
    }

    if (readonly_)
        return;

    if (mode_ == Mode::Select) {
        handle_select_action(raw, snapped, kActionDown, shift);
        return;
    }

    if (static_cast<int>(mode_) >= static_cast<int>(Mode::AddPoint) &&
        static_cast<int>(mode_) <= static_cast<int>(Mode::AddBoundBox) &&
        !logic_.can_draw_on_active_layer()) {
        return;
    }

    switch (mode_) {
    case Mode::AddPoint: {
        auto pt = Component::make_point(snapped.x, snapped.y);
        pt.color = active_color_;
        if (logic_.add_component(std::move(pt)))
            save_state();
        break;
    }
    case Mode::AddLabel: {
        auto lbl = Component::make_label(snapped.x, snapped.y, label_text_, font_size_);
        lbl.color = active_color_;
        lbl.radius = active_radius_;
        if (logic_.add_component(std::move(lbl)))
            save_state();
        break;
    }
    case Mode::AddShape: {
        Component placed = shape_template_;
        placed.type = ComponentType::Shape;
        placed.x = snapped.x;
        placed.y = snapped.y;
        if (logic_.add_component(std::move(placed)))
            save_state();
        break;
    }
    case Mode::AddLine:
    case Mode::AddCircle:
    case Mode::AddRectangle:
    case Mode::AddBoundBox:
    case Mode::AddMeasure: {
        const ComponentType target_type =
            mode_ == Mode::AddLine       ? ComponentType::Line
            : mode_ == Mode::AddCircle   ? ComponentType::Circle
            : mode_ == Mode::AddRectangle ? ComponentType::Rectangle
            : mode_ == Mode::AddBoundBox ? ComponentType::BoundBox
                                         : ComponentType::Measure;
        if (temp_type_ != target_type) {
            temp_type_ = target_type;
            temp_p1_ = snapped;
            temp_p2_ = snapped;
            press_world_ = snapped;
            drag_started_ = true;
        } else {
            temp_p2_ = snapped;
            if (!same_point(temp_p1_, temp_p2_)) {
                Component c =
                    target_type == ComponentType::Line
                        ? Component::make_line(temp_p1_.x, temp_p1_.y, temp_p2_.x, temp_p2_.y,
                                               active_radius_, active_color_)
                    : target_type == ComponentType::Circle
                        ? Component::make_circle(temp_p1_.x, temp_p1_.y, temp_p2_.x, temp_p2_.y,
                                                 active_radius_, active_color_)
                    : target_type == ComponentType::Rectangle
                        ? Component::make_rectangle(temp_p1_.x, temp_p1_.y, temp_p2_.x, temp_p2_.y,
                                                    active_radius_, active_color_)
                    : target_type == ComponentType::BoundBox
                        ? Component::make_bound_box(temp_p1_.x, temp_p1_.y, temp_p2_.x, temp_p2_.y)
                        : Component::make_measure(temp_p1_.x, temp_p1_.y, temp_p2_.x, temp_p2_.y,
                                                  active_radius_);
                if (logic_.add_component(std::move(c)))
                    save_state();
            }
            if (mode_ == Mode::AddLine) {
                temp_p1_ = temp_p2_;
                drag_started_ = false;
            } else {
                temp_type_ = ComponentType::None;
                drag_started_ = false;
            }
        }
        break;
    }
    case Mode::AddArc: {
        if (temp_type_ != ComponentType::Circle && temp_type_ != ComponentType::Arc) {
            temp_type_ = ComponentType::Circle;
            temp_p1_ = snapped;
            temp_p2_ = snapped;
        } else if (temp_type_ == ComponentType::Circle) {
            temp_type_ = ComponentType::Arc;
            temp_p2_ = snapped;
            temp_p3_ = snapped;
        } else {
            temp_p3_ = snapped;
            auto arc = Component::make_arc(temp_p1_.x, temp_p1_.y, temp_p2_.x, temp_p2_.y,
                                           temp_p3_.x, temp_p3_.y, active_radius_, active_color_);
            if (logic_.add_component(std::move(arc)))
                save_state();
            temp_type_ = ComponentType::None;
        }
        break;
    }
    case Mode::AddPolygon: {
        if (temp_vectors_.empty()) {
            temp_type_ = ComponentType::Polygon;
            temp_vectors_.push_back(snapped);
            temp_p2_ = snapped;
        } else {
            const double close_tol = 10.0 / camera_.zoom;
            if (temp_vectors_.size() >= 3 &&
                (same_point(snapped, temp_vectors_.front()) ||
                 dist(snapped, temp_vectors_.front()) < close_tol)) {
                finish_polygon();
            } else {
                temp_vectors_.push_back(snapped);
            }
        }
        break;
    }
    case Mode::Move: {
        if (!move_index_.has_value()) {
            move_index_ = find_intersection(raw.x, raw.y);
            drag_did_modify_ = false;
        } else {
            move_index_.reset();
            if (drag_did_modify_) {
                save_state(false);
                drag_did_modify_ = false;
            }
        }
        break;
    }
    case Mode::Delete: {
        if (auto hit = find_intersection(raw.x, raw.y)) {
            if (*hit < logic_.components.size() && logic_.can_select(logic_.components[*hit])) {
                logic_.components.erase(logic_.components.begin() +
                                        static_cast<std::ptrdiff_t>(*hit));
                hover_index_.reset();
                save_state();
            }
        }
        break;
    }
    default:
        break;
    }
}

void Engine::pointer_move(double x, double y) {
    Point screen{x, y};
    EventData data;
    data.point = screen;
    emit(Event::PointerMove, data);
    if (!document_open_ || !valid_point(screen))
        return;

    last_screen_ = screen;
    has_pointer_ = true;
    const Point raw = raw_world(screen);
    const Point snapped = snap_point(raw);

    if (mode_ == Mode::Navigate || cam_moving_)
        return;

    if (mode_ == Mode::Select && !readonly_) {
        handle_select_action(raw, snapped, kActionMove, false);
        return;
    }

    switch (mode_) {
    case Mode::AddPoint:
    case Mode::AddLabel:
    case Mode::AddShape:
        temp_p1_ = snapped;
        break;
    case Mode::AddLine:
    case Mode::AddCircle:
    case Mode::AddRectangle:
    case Mode::AddBoundBox:
    case Mode::AddMeasure:
        if (temp_type_ == ComponentType::None)
            temp_p1_ = snapped;
        else
            temp_p2_ = snapped;
        break;
    case Mode::AddArc:
        if (temp_type_ == ComponentType::Circle)
            temp_p2_ = snapped;
        else if (temp_type_ == ComponentType::Arc)
            temp_p3_ = snapped;
        else
            temp_p1_ = snapped;
        break;
    case Mode::AddPolygon:
        temp_p2_ = snapped;
        break;
    case Mode::Move:
        if (!move_index_.has_value()) {
            hover_index_ = find_intersection(raw.x, raw.y);
        } else if (move_component_to(*move_index_, snapped)) {
            drag_did_modify_ = true;
        }
        break;
    case Mode::Delete:
        hover_index_ = find_intersection(raw.x, raw.y);
        break;
    default:
        break;
    }
}

void Engine::pointer_up(double x, double y, bool shift) {
    Point screen{x, y};
    EventData data;
    data.point = screen;
    emit(Event::PointerUp, data);
    if (!document_open_ || !valid_point(screen))
        return;

    last_screen_ = screen;
    const Point raw = raw_world(screen);
    const Point snapped = snap_point(raw);

    if (mode_ == Mode::Navigate && cam_moving_) {
        camera_.x += raw.x - pan_anchor_.x;
        camera_.y += raw.y - pan_anchor_.y;
        cam_moving_ = false;
        return;
    }

    if (readonly_)
        return;

    if (mode_ == Mode::Select) {
        handle_select_action(raw, snapped, kActionUp, shift);
        return;
    }

    // Support press-drag-release creation for 2-point tools.
    if (drag_started_ && (mode_ == Mode::AddLine || mode_ == Mode::AddCircle ||
                          mode_ == Mode::AddRectangle || mode_ == Mode::AddBoundBox ||
                          mode_ == Mode::AddMeasure)) {
        drag_started_ = false;
        if (!same_point(press_world_, snapped) && !same_point(temp_p1_, snapped)) {
            Component c =
                mode_ == Mode::AddLine
                    ? Component::make_line(temp_p1_.x, temp_p1_.y, snapped.x, snapped.y,
                                           active_radius_, active_color_)
                : mode_ == Mode::AddCircle
                    ? Component::make_circle(temp_p1_.x, temp_p1_.y, snapped.x, snapped.y,
                                             active_radius_, active_color_)
                : mode_ == Mode::AddRectangle
                    ? Component::make_rectangle(temp_p1_.x, temp_p1_.y, snapped.x, snapped.y,
                                                active_radius_, active_color_)
                : mode_ == Mode::AddBoundBox
                    ? Component::make_bound_box(temp_p1_.x, temp_p1_.y, snapped.x, snapped.y)
                    : Component::make_measure(temp_p1_.x, temp_p1_.y, snapped.x, snapped.y,
                                              active_radius_);
            if (logic_.add_component(std::move(c)))
                save_state();
            temp_type_ = ComponentType::None;
        }
    }
}

bool Engine::delete_selection() {
    if (!document_open_ || readonly_ || selected_indices_.empty())
        return false;
    std::unordered_set<std::size_t> to_remove(selected_indices_.begin(), selected_indices_.end());
    std::vector<Component> kept;
    kept.reserve(logic_.components.size());
    for (std::size_t i = 0; i < logic_.components.size(); ++i) {
        if (!to_remove.count(i))
            kept.push_back(std::move(logic_.components[i]));
    }
    logic_.components = std::move(kept);
    clear_selection();
    save_state();
    return true;
}

bool Engine::move_selection(double dx, double dy) {
    if (!document_open_ || readonly_ || !std::isfinite(dx) || !std::isfinite(dy) ||
        (dx == 0.0 && dy == 0.0) || selected_indices_.empty())
        return false;
    for (std::size_t idx : selected_indices_)
        transform_component(logic_.components[idx], 1.0, dx, dy);
    save_state();
    return true;
}

bool Engine::scale_selection(double factor) {
    if (!document_open_ || readonly_ || !std::isfinite(factor) || factor <= 0.0 || factor == 1.0 ||
        selected_indices_.empty())
        return false;
    const auto b = selection_bounds();
    if (!b)
        return false;
    const double cx = (b->min_x + b->max_x) * 0.5;
    const double cy = (b->min_y + b->max_y) * 0.5;
    for (std::size_t idx : selected_indices_)
        transform_component(logic_.components[idx], factor, cx * (1.0 - factor), cy * (1.0 - factor));
    save_state();
    return true;
}

bool Engine::rotate_selected(double delta_degrees) {
    if (!document_open_ || readonly_ || !std::isfinite(delta_degrees) || selected_indices_.empty())
        return false;
    for (std::size_t idx : selected_indices_) {
        auto &c = logic_.components[idx];
        c.rotation = normalize_rotation(c.rotation + delta_degrees);
    }
    save_state();
    return true;
}

bool Engine::duplicate_selection() {
    if (!document_open_ || readonly_ || selected_indices_.empty())
        return false;
    std::vector<std::size_t> sorted = selected_indices_;
    std::sort(sorted.begin(), sorted.end());
    std::map<std::string, std::string> group_map;
    std::vector<std::size_t> new_indices;
    for (std::size_t idx : sorted) {
        Component copy = logic_.components[idx];
        if (!copy.group_id.empty()) {
            auto it = group_map.find(copy.group_id);
            if (it == group_map.end())
                it = group_map.emplace(copy.group_id, "grp-" + std::to_string(next_id_seq_++)).first;
            copy.group_id = it->second;
        }
        transform_component(copy, 1.0, grid_spacing_, grid_spacing_);
        new_indices.push_back(logic_.components.size());
        logic_.components.push_back(std::move(copy));
    }
    set_selection(new_indices);
    save_state();
    return true;
}

bool Engine::group_selection(bool ungroup, const std::string &base_name) {
    if (!document_open_ || readonly_ || selected_indices_.empty())
        return false;
    if (!ungroup && selected_indices_.size() < 2)
        return false;
    std::string group_id;
    std::string group_name;
    if (!ungroup) {
        group_id = "grp-" + std::to_string(next_id_seq_++);
        std::unordered_set<std::string> used;
        for (const auto &c : logic_.components) {
            if (!c.group_name.empty())
                used.insert(c.group_name);
        }
        std::size_t num = 1;
        while (used.count(base_name + " " + std::to_string(num)))
            ++num;
        group_name = base_name + " " + std::to_string(num);
    }
    for (std::size_t idx : selected_indices_) {
        if (ungroup) {
            logic_.components[idx].group_id.clear();
            logic_.components[idx].group_name.clear();
        } else {
            logic_.components[idx].group_id = group_id;
            logic_.components[idx].group_name = group_name;
        }
    }
    save_state();
    set_selection(selected_indices_);
    return true;
}

bool Engine::rename_group(const std::string &group_id, const std::string &name) {
    if (!document_open_ || readonly_ || group_id.empty())
        return false;
    const auto first = name.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
        return false;
    const auto last = name.find_last_not_of(" \t\r\n");
    const std::string trimmed = name.substr(first, last - first + 1);
    std::vector<std::size_t> members;
    for (std::size_t i = 0; i < logic_.components.size(); ++i) {
        if (logic_.components[i].group_id == group_id) {
            if (!logic_.can_edit_layer(logic_.components[i]))
                return false;
            members.push_back(i);
        }
    }
    if (members.empty())
        return false;
    bool all_same = true;
    for (std::size_t idx : members) {
        if (logic_.components[idx].group_name != trimmed) {
            all_same = false;
            logic_.components[idx].group_name = trimmed;
        }
    }
    if (all_same)
        return false;
    save_state();
    return true;
}

bool Engine::reorder_z(ZOrder destination) {
    return reorder_z(destination == ZOrder::Front ? logic_.components.size() : 0);
}

bool Engine::reorder_z(std::size_t boundary) {
    if (!document_open_ || readonly_ || selected_indices_.empty() ||
        boundary > logic_.components.size())
        return false;
    auto moving_vec = selectable_indices(selected_indices_, false);
    std::unordered_set<std::size_t> moving(moving_vec.begin(), moving_vec.end());
    std::vector<std::size_t> before, moved, after;
    for (std::size_t i = 0; i < logic_.components.size(); ++i) {
        if (moving.count(i))
            moved.push_back(i);
        else if (i < boundary)
            before.push_back(i);
        else
            after.push_back(i);
    }
    std::vector<std::size_t> order;
    order.reserve(logic_.components.size());
    order.insert(order.end(), before.begin(), before.end());
    order.insert(order.end(), moved.begin(), moved.end());
    order.insert(order.end(), after.begin(), after.end());
    bool unchanged = true;
    for (std::size_t pos = 0; pos < order.size(); ++pos) {
        if (order[pos] != pos) {
            unchanged = false;
            break;
        }
    }
    if (unchanged)
        return false;

    std::unordered_set<std::size_t> sel_set(selected_indices_.begin(), selected_indices_.end());
    std::vector<Component> reordered;
    reordered.reserve(order.size());
    std::vector<std::size_t> next_sel;
    for (std::size_t pos = 0; pos < order.size(); ++pos) {
        reordered.push_back(std::move(logic_.components[order[pos]]));
        if (sel_set.count(order[pos]))
            next_sel.push_back(pos);
    }
    logic_.components = std::move(reordered);
    set_selection(next_sel, selection_expands_groups_);
    save_state();
    return true;
}

bool Engine::edit_line(LineEditAction action, double value) {
    if (!document_open_ || readonly_ || !std::isfinite(value))
        return false;
    const std::size_t expected = action == LineEditAction::Trim ? 2 : 1;
    if (selected_indices_.size() != expected)
        return false;
    for (std::size_t idx : selected_indices_) {
        if (logic_.components[idx].type != ComponentType::Line)
            return false;
    }

    auto world_ends = [](const Component &l) -> std::pair<Point, Point> {
        const Point origin = rotation_origin(l);
        return {rotate_point({l.x1, l.y1}, origin, l.rotation),
                rotate_point({l.x2, l.y2}, origin, l.rotation)};
    };

    Component &line = logic_.components[selected_indices_[0]];
    const auto [a, b] = world_ends(line);
    const double dx = b.x - a.x;
    const double dy = b.y - a.y;
    const double len = std::hypot(dx, dy);
    if (len == 0.0)
        return false;

    if (action == LineEditAction::Offset) {
        if (value == 0.0)
            return false;
        Component copy = line;
        copy.group_id.clear();
        copy.group_name.clear();
        transform_component(copy, 1.0, -dy * value / len, dx * value / len);
        const std::size_t new_idx = logic_.components.size();
        logic_.components.push_back(std::move(copy));
        set_selection({new_idx});
        save_state();
        return true;
    }

    if (action == LineEditAction::Trim) {
        if (line.fixed_length.has_value())
            return false;
        const auto [c, d] = world_ends(logic_.components[selected_indices_[1]]);
        const double sx = d.x - c.x;
        const double sy = d.y - c.y;
        const double cross = dx * sy - dy * sx;
        if (cross == 0.0)
            return false;
        const double t = ((c.x - a.x) * sy - (c.y - a.y) * sx) / cross;
        const double u = ((c.x - a.x) * dy - (c.y - a.y) * dx) / cross;
        if (!(t > 0.0 && t < 1.0 && u >= 0.0 && u <= 1.0))
            return false;
        line.x1 = a.x;
        line.y1 = a.y;
        line.x2 = a.x + dx * t;
        line.y2 = a.y + dy * t;
        line.rotation = 0.0;
    } else if (action == LineEditAction::Length) {
        if (value <= 0.0)
            return false;
        line.fixed_length = value;
    } else {
        if (!line.fixed_length.has_value())
            return false;
        line.fixed_length.reset();
    }

    save_state();
    return true;
}

std::string Engine::copy_selection_json() const {
    if (selected_indices_.empty())
        return "[]";
    LogicDisplay temp;
    std::vector<std::size_t> sorted = selected_indices_;
    std::sort(sorted.begin(), sorted.end());
    for (std::size_t idx : sorted) {
        if (idx < logic_.components.size())
            temp.components.push_back(logic_.components[idx]);
    }
    return temp.export_json();
}

bool Engine::paste_json(const std::string &json) {
    if (!document_open_ || readonly_ || !logic_.can_draw_on_active_layer())
        return false;
    LogicDisplay staged;
    if (!staged.import_json(json, false) || staged.components.empty())
        return false;
    std::map<std::string, std::string> group_map;
    std::vector<std::size_t> new_indices;
    for (auto &c : staged.components) {
        if (!c.group_id.empty()) {
            auto it = group_map.find(c.group_id);
            if (it == group_map.end())
                it = group_map.emplace(c.group_id, "grp-" + std::to_string(next_id_seq_++)).first;
            c.group_id = it->second;
        }
        transform_component(c, 1.0, grid_spacing_, grid_spacing_);
        logic_.assign_active_layer(c);
        new_indices.push_back(logic_.components.size());
        logic_.components.push_back(std::move(c));
    }
    set_selection(new_indices);
    save_state();
    return true;
}

// --- Layers ---

std::string Engine::add_layer(const std::string &name) {
    if (!document_open_ || readonly_ || !is_available_layer_name(logic_.layers.items, name))
        return {};
    const auto first = name.find_first_not_of(" \t\r\n");
    const auto last = name.find_last_not_of(" \t\r\n");
    DrawingLayer layer;
    layer.id = "layer-" + std::to_string(next_id_seq_++);
    layer.name = name.substr(first, last - first + 1);
    logic_.layers.items.push_back(layer);
    logic_.layers.active_id = layer.id;
    commit_state(false);
    return layer.id;
}

bool Engine::update_layer(const std::string &id, const std::optional<std::string> &name,
                          const std::optional<bool> &visible, const std::optional<bool> &locked) {
    if (!document_open_ || readonly_)
        return false;
    DrawingLayer *layer = logic_.get_layer_mut(id);
    if (!layer)
        return false;
    std::string next_name = layer->name;
    if (name.has_value()) {
        const auto first = name->find_first_not_of(" \t\r\n");
        if (first == std::string::npos)
            return false;
        const auto last = name->find_last_not_of(" \t\r\n");
        next_name = name->substr(first, last - first + 1);
        if (id == kDefaultLayerId && next_name != layer->name)
            return false;
        if (!is_available_layer_name(logic_.layers.items, next_name, id))
            return false;
    }
    const bool next_vis = visible.value_or(layer->visible);
    const bool next_lock = locked.value_or(layer->locked);
    if (next_name == layer->name && next_vis == layer->visible && next_lock == layer->locked)
        return true;
    layer->name = next_name;
    layer->visible = next_vis;
    layer->locked = next_lock;
    logic_.layers.active_id = pick_active_layer(logic_.layers.items, logic_.layers.active_id);

    auto next_sel = selectable_indices(selected_indices_, selection_expands_groups_);
    if (next_sel != selected_indices_)
        set_selection(next_sel, selection_expands_groups_);
    commit_state(true);
    return true;
}

bool Engine::set_active_layer(const std::string &id) {
    if (!document_open_ || readonly_)
        return false;
    const DrawingLayer *layer = logic_.get_layer(id);
    if (!is_writable_layer(layer))
        return false;
    if (logic_.layers.active_id == id)
        return true;
    logic_.layers.active_id = id;
    commit_state(false);
    return true;
}

bool Engine::reorder_layer(const std::string &id, std::size_t boundary) {
    if (!document_open_ || readonly_ || boundary > logic_.layers.items.size())
        return false;
    auto &items = logic_.layers.items;
    auto it = std::find_if(items.begin(), items.end(), [&](const auto &l) { return l.id == id; });
    if (it == items.end())
        return false;
    const std::size_t from = static_cast<std::size_t>(it - items.begin());
    const std::size_t dest = boundary > from ? boundary - 1 : boundary;
    if (from == dest)
        return true;
    DrawingLayer moved = std::move(*it);
    items.erase(it);
    items.insert(items.begin() + static_cast<std::ptrdiff_t>(dest), std::move(moved));
    commit_state(false);
    return true;
}

bool Engine::remove_layer(const std::string &id) {
    if (!document_open_ || readonly_ || id == kDefaultLayerId)
        return false;
    const DrawingLayer *layer = logic_.get_layer(id);
    const DrawingLayer *base = logic_.get_layer(kDefaultLayerId);
    if (!layer || layer->locked)
        return false;
    bool has_members = false;
    for (const auto &c : logic_.components) {
        if (c.layer_id == id) {
            has_members = true;
            break;
        }
    }
    if (has_members && !is_writable_layer(base))
        return false;
    for (auto &c : logic_.components) {
        if (c.layer_id == id)
            c.layer_id.clear();
    }
    auto &items = logic_.layers.items;
    items.erase(std::remove_if(items.begin(), items.end(), [&](const auto &l) { return l.id == id; }),
                items.end());
    logic_.layers.active_id = pick_active_layer(items, logic_.layers.active_id);
    commit_state(true);
    return true;
}

bool Engine::move_selection_to_layer(const std::string &id) {
    if (!document_open_ || readonly_ || selected_indices_.empty())
        return false;
    const DrawingLayer *target = logic_.get_layer(id);
    if (!is_writable_layer(target))
        return false;
    bool changed = false;
    for (std::size_t idx : selected_indices_) {
        if (idx >= logic_.components.size())
            continue;
        auto &c = logic_.components[idx];
        const std::string cur = c.layer_id.empty() ? std::string(kDefaultLayerId) : c.layer_id;
        if (cur != id) {
            if (id == kDefaultLayerId)
                c.layer_id.clear();
            else
                c.layer_id = id;
            changed = true;
        }
    }
    if (!changed)
        return false;
    commit_state(false);
    return true;
}

// --- Rendering ---

void Engine::draw_grid(Backend &backend) const {
    const double base_px = grid_spacing_ * camera_.zoom;
    if (!std::isfinite(base_px) || base_px <= 0.0)
        return;
    constexpr double kTargetPx = 40.0;
    constexpr double kMinPx = 4.0;
    constexpr int kMajorMult = 10;
    const double raw_skip = kTargetPx / base_px;
    const int skip_pow = std::max(0, static_cast<int>(std::llround(std::log2(std::max(raw_skip, 1.0)))));
    const int skip_factor = 1 << std::min(skip_pow, 20);
    const double eff_px = base_px * skip_factor;
    if (eff_px < kMinPx)
        return;

    const double cam_px_x = width_ * 0.5 + effective_cam_x() * camera_.zoom;
    const double cam_px_y = height_ * 0.5 + effective_cam_y() * camera_.zoom;
    const int ix0 = static_cast<int>(std::floor(-cam_px_x / eff_px)) - 1;
    const int ix1 = static_cast<int>(std::ceil((width_ - cam_px_x) / eff_px)) + 1;
    const int iy0 = static_cast<int>(std::floor(-cam_px_y / eff_px)) - 1;
    const int iy1 = static_cast<int>(std::ceil((height_ - cam_px_y) / eff_px)) + 1;

    const Color dot_color{0.8f, 0.8f, 0.8f, 0.46f};
    for (int ix = ix0; ix <= ix1; ++ix) {
        const double sx = ix * eff_px + cam_px_x;
        if (sx < 0.0 || sx > width_)
            continue;
        const bool major_x = (ix * skip_factor) % kMajorMult == 0;
        for (int iy = iy0; iy <= iy1; ++iy) {
            const double sy = iy * eff_px + cam_px_y;
            if (sy < 0.0 || sy > height_)
                continue;
            const bool major = major_x && ((iy * skip_factor) % kMajorMult == 0);
            const float size = major ? 2.5f : 1.0f;
            backend.draw_line({sx - size * 0.5, sy}, {sx + size * 0.5, sy}, dot_color, size);
        }
    }
}

void Engine::draw_origin(Backend &backend) const {
    const Point origin = world_to_screen({0.0, 0.0});
    const Color c{1.0f, 1.0f, 1.0f, 0.55f};
    backend.draw_line({origin.x, 0.0}, {origin.x, static_cast<double>(height_)}, c, 1.0f);
    backend.draw_line({0.0, origin.y}, {static_cast<double>(width_), origin.y}, c, 1.0f);
}

void Engine::draw_rules(Backend &backend) const {
    if (!show_rules_ || !grid_pointer_ || !has_pointer_)
        return;
    const Point s = world_to_screen(snap_point(screen_to_world(last_screen_)));
    const Color c{0.8f, 0.8f, 0.8f, 0.25f};
    backend.draw_line({s.x, 0.0}, {s.x, static_cast<double>(height_)}, c, 2.0f);
    backend.draw_line({0.0, s.y}, {static_cast<double>(width_), s.y}, c, 2.0f);
}

void Engine::draw_point_geom(Backend &backend, Point p, Color color, double, double opacity,
                             double rotation, bool as_handle) const {
    const Point sc = world_to_screen(p);
    if (as_handle) {
        const double r = 4.0;
        Point corners[4] = {{sc.x - r, sc.y - r}, {sc.x + r, sc.y - r}, {sc.x + r, sc.y + r},
                            {sc.x - r, sc.y + r}};
        if (rotation != 0.0) {
            for (auto &pt : corners)
                pt = rotate_point(pt, sc, rotation);
        }
        rounded_outline(backend, corners, 1.25, selected_color_, 2.0f, width_, height_);
        return;
    }
    const Color col = with_opacity(color, opacity);
    const double r = std::max(1.5, 2.0 * camera_.zoom);
    const float w = static_cast<float>(std::max(1.0, 2.0 * camera_.zoom));
    round_arc(backend, sc, r, 0, 2 * kPi, col, w, width_, height_);
}

void Engine::draw_line_geom(Backend &backend, Point a, Point b, Color color, double radius,
                            double opacity, double rotation) const {
    if (rotation != 0.0) {
        const Point origin{(a.x + b.x) * 0.5, (a.y + b.y) * 0.5};
        a = rotate_point(a, origin, rotation);
        b = rotate_point(b, origin, rotation);
    }
    round_stroke(backend, {{world_to_screen(a), world_to_screen(b)}}, with_opacity(color, opacity),
                 stroke_width(radius, camera_.zoom), width_, height_);
}

void Engine::draw_circle_geom(Backend &backend, Point center, Point edge, Color color, double radius,
                              double opacity, double rotation) const {
    if (rotation != 0.0)
        edge = rotate_point(edge, center, rotation);
    const double r = dist(center, edge);
    if (r <= 0.0)
        return;
    round_arc(backend, world_to_screen(center), r * camera_.zoom, 0, 2 * kPi,
              with_opacity(color, opacity), stroke_width(radius, camera_.zoom), width_, height_);
}

void Engine::draw_rect_geom(Backend &backend, Point a, Point b, Color color, double radius,
                            double opacity, double rotation) const {
    Point corners[4] = {{a.x, a.y}, {b.x, a.y}, {b.x, b.y}, {a.x, b.y}};
    if (rotation != 0.0) {
        const Point origin{(a.x + b.x) * 0.5, (a.y + b.y) * 0.5};
        for (auto &pt : corners)
            pt = rotate_point(pt, origin, rotation);
    }
    const Color col = with_opacity(color, opacity);
    const float w = stroke_width(radius, camera_.zoom);
    for (auto &pt : corners)
        pt = world_to_screen(pt);
    rounded_outline(backend, corners, 2.5, col, w, width_, height_);
}

void Engine::draw_arc_geom(Backend &backend, Point center, Point start_pt, Point end_pt, Color color,
                           double radius, double opacity, double rotation) const {
    if (rotation != 0.0) {
        start_pt = rotate_point(start_pt, center, rotation);
        end_pt = rotate_point(end_pt, center, rotation);
    }
    const double r = dist(center, start_pt);
    if (r <= 0.0)
        return;
    const double a0 = std::atan2(start_pt.y - center.y, start_pt.x - center.x);
    const double a1 = std::atan2(end_pt.y - center.y, end_pt.x - center.x);
    double sweep = std::fmod(a1 - a0, 2.0 * kPi);
    if (sweep < 0.0)
        sweep += 2.0 * kPi;
    if (sweep == 0.0)
        sweep = 2.0 * kPi;
    round_arc(backend, world_to_screen(center), r * camera_.zoom, a0, sweep,
              with_opacity(color, opacity), stroke_width(radius, camera_.zoom), width_, height_);
}

void Engine::draw_stroke_text_world(Backend &backend, const std::string &utf8, Point world_pos,
                                    double scale, Color color, float width, double rotation_deg,
                                    Point rotation_pivot) const {
    LineCapture capture;
    active_font().draw_text(capture, utf8, world_pos, scale, color, width);
    for (auto &[a, b] : capture.lines) {
        a = world_to_screen(rotate_point(a, rotation_pivot, rotation_deg));
        b = world_to_screen(rotate_point(b, rotation_pivot, rotation_deg));
    }
    round_stroke(backend, capture.lines, color, width, width_, height_);
}

void Engine::draw_measure_geom(Backend &backend, Point a, Point b, Color color, double radius,
                               double opacity, double rotation) const {
    const double length = dist(a, b);
    if (length <= 0.0)
        return;
    const Color col = with_opacity(color, opacity);
    const float w = stroke_width(radius, camera_.zoom);
    const Point mid{(a.x + b.x) * 0.5, (a.y + b.y) * 0.5};
    const double angle_rad = std::atan2(b.y - a.y, b.x - a.x) + rotation * kPi / 180.0;
    const double cos_a = std::cos(angle_rad);
    const double sin_a = std::sin(angle_rad);
    auto local_to_world = [&](double lx, double ly) -> Point {
        return {mid.x + lx * cos_a - ly * sin_a, mid.y + lx * sin_a + ly * cos_a};
    };

    const std::string label =
        format_measurement(length, unit_conversion_factor_, measurement_precision_, unit_measure_);
    // Match CompassCAD's world-space dimension layout using the actual glyph bounds.
    constexpr double scale = 2.0;
    LineCapture capture;
    active_font().draw_text(capture, label, {}, scale, col, w);
    Bounds text{0, 0, scale, 0};
    for (const auto &[start, end] : capture.lines) {
        text.min_x = std::min({text.min_x, start.x, end.x});
        text.min_y = std::min({text.min_y, start.y, end.y});
        text.max_x = std::max({text.max_x, start.x, end.x});
        text.max_y = std::max({text.max_y, start.y, end.y});
    }
    const double half = length * 0.5;
    const double gap = (text.max_x - text.min_x + 20.0) * 0.5;
    const double arrow = std::min(25.0, length * 0.25);
    const bool short_dimension = half < gap + arrow;
    const double text_x = -(text.min_x + text.max_x) * 0.5;
    const double text_y = short_dimension ? -text.max_y - 15.0 : -(text.min_y + text.max_y) * 0.5;
    for (auto &[start, end] : capture.lines) {
        start = local_to_world(start.x + text_x, start.y + text_y);
        end = local_to_world(end.x + text_x, end.y + text_y);
    }
    auto add_line = [&](double x1, double y1, double x2, double y2) {
        capture.lines.push_back({local_to_world(x1, y1), local_to_world(x2, y2)});
    };
    if (short_dimension) {
        add_line(-half, 0, half, 0);
    } else {
        add_line(-half, 0, -gap, 0);
        add_line(gap, 0, half, 0);
    }
    for (double side : {-1.0, 1.0}) {
        add_line(-half, 0, -half + arrow, side * arrow / 5);
        add_line(half, 0, half - arrow, side * arrow / 5);
    }
    for (auto &[start, end] : capture.lines) {
        start = world_to_screen(start);
        end = world_to_screen(end);
    }
    round_stroke(backend, capture.lines, col, w, width_, height_);
}

void Engine::draw_label_geom(Backend &backend, Point pos, const std::string &text, Color color,
                             double font_size, double radius, double opacity,
                             double rotation) const {
    const Color col = with_opacity(color, opacity);
    const float w = static_cast<float>(std::max(0.5, (radius * 0.5) * camera_.zoom));
    const double scale = font_size / 10.0;
    const double row_step = 30.0 + font_size * 0.5;
    const auto lines = wrap_label_lines(text);
    for (std::size_t row = 0; row < lines.size(); ++row) {
        const Point row_pos{pos.x - 5.0, pos.y + static_cast<double>(row) * row_step};
        draw_stroke_text_world(backend, lines[row], row_pos, scale, col, w, rotation, pos);
    }
}

void Engine::draw_polygon_geom(Backend &backend, const std::vector<Point> &pts, Color stroke,
                               Color fill, double radius, double opacity, bool enable_stroke,
                               double rotation, Point offset) const {
    if (pts.size() < 2)
        return;
    std::vector<Point> draw_pts = pts;
    for (auto &p : draw_pts) {
        p.x += offset.x;
        p.y += offset.y;
    }
    if (rotation != 0.0) {
        Point center{};
        for (const auto &p : draw_pts) {
            center.x += p.x;
            center.y += p.y;
        }
        center.x /= static_cast<double>(draw_pts.size());
        center.y /= static_cast<double>(draw_pts.size());
        for (auto &p : draw_pts)
            p = rotate_point(p, center, rotation);
    }
    const Color col = with_opacity(enable_stroke ? stroke : fill, opacity);
    const float w = stroke_width(radius, camera_.zoom);
    std::vector<Line> edges;
    edges.reserve(draw_pts.size());
    Point previous = world_to_screen(draw_pts.back());
    for (Point point : draw_pts) {
        const Point next = world_to_screen(point);
        edges.push_back({previous, next});
        previous = next;
    }
    round_stroke(backend, edges, col, w, width_, height_);
}

void Engine::draw_shape_geom(Backend &backend, const Component &shape, double rotation) const {
    for (const auto &child : shape.children) {
        if (!child.active)
            continue;
        if (rotation != 0.0) {
            Component rotated = child;
            auto rot_xy = [&](double &cx, double &cy) {
                const Point p = rotate_point({cx, cy}, {0.0, 0.0}, rotation);
                cx = p.x;
                cy = p.y;
            };
            rot_xy(rotated.x, rotated.y);
            rot_xy(rotated.x1, rotated.y1);
            rot_xy(rotated.x2, rotated.y2);
            rot_xy(rotated.x3, rotated.y3);
            for (auto &v : rotated.vectors)
                v = rotate_point(v, {0.0, 0.0}, rotation);
            rotated.rotation += rotation;
            draw_component(backend, rotated, {shape.x, shape.y});
        } else {
            draw_component(backend, child, {shape.x, shape.y});
        }
    }
    draw_point_geom(backend, {shape.x, shape.y}, shape.color, shape.radius, shape.opacity, rotation,
                    false);
}

void Engine::draw_component(Backend &backend, const Component &c, Point offset,
                            bool highlight_point) const {
    switch (c.type) {
    case ComponentType::Point:
        draw_point_geom(backend, {c.x + offset.x, c.y + offset.y}, c.color, c.radius, c.opacity,
                        c.rotation, highlight_point);
        break;
    case ComponentType::Line:
        draw_line_geom(backend, {c.x1 + offset.x, c.y1 + offset.y},
                       {c.x2 + offset.x, c.y2 + offset.y}, c.color, c.radius, c.opacity,
                       c.rotation);
        break;
    case ComponentType::Circle:
        draw_circle_geom(backend, {c.x1 + offset.x, c.y1 + offset.y},
                         {c.x2 + offset.x, c.y2 + offset.y}, c.color, c.radius, c.opacity,
                         c.rotation);
        break;
    case ComponentType::Rectangle:
        draw_rect_geom(backend, {c.x1 + offset.x, c.y1 + offset.y},
                       {c.x2 + offset.x, c.y2 + offset.y}, c.color, c.radius, c.opacity,
                       c.rotation);
        break;
    case ComponentType::BoundBox:
        draw_rect_geom(backend, {c.x1 + offset.x, c.y1 + offset.y},
                       {c.x2 + offset.x, c.y2 + offset.y}, {0.914f, 0.914f, 0.914f, 1.0f}, 2.0,
                       50.0, c.rotation);
        break;
    case ComponentType::Arc:
        draw_arc_geom(backend, {c.x1 + offset.x, c.y1 + offset.y},
                      {c.x2 + offset.x, c.y2 + offset.y}, {c.x3 + offset.x, c.y3 + offset.y},
                      c.color, c.radius, c.opacity, c.rotation);
        break;
    case ComponentType::Measure:
        draw_measure_geom(backend, {c.x1 + offset.x, c.y1 + offset.y},
                          {c.x2 + offset.x, c.y2 + offset.y}, c.color, c.radius, c.opacity,
                          c.rotation);
        break;
    case ComponentType::Label:
        draw_label_geom(backend, {c.x + offset.x, c.y + offset.y}, c.text, c.color, c.font_size,
                        c.radius, c.opacity, c.rotation);
        break;
    case ComponentType::Polygon:
        draw_polygon_geom(backend, c.vectors, c.stroke_color, c.color, c.radius, c.opacity,
                          c.enable_stroke, c.rotation, offset);
        break;
    case ComponentType::Shape:
        draw_shape_geom(backend, c, c.rotation);
        break;
    case ComponentType::Picture:
        draw_point_geom(backend, {c.x + offset.x, c.y + offset.y}, {0.0f, 1.0f, 1.0f, 1.0f}, 2.0,
                        c.opacity, c.rotation, false);
        break;
    default:
        break;
    }
}

void Engine::draw_temporary(Backend &backend) const {
    switch (temp_type_) {
    case ComponentType::Line:
        if (!same_point(temp_p1_, temp_p2_))
            draw_line_geom(backend, temp_p1_, temp_p2_, selected_color_, active_radius_, 100.0, 0.0);
        break;
    case ComponentType::Circle:
        draw_circle_geom(backend, temp_p1_, temp_p2_, selected_color_, active_radius_, 100.0, 0.0);
        if (mode_ == Mode::AddCircle)
            draw_measure_geom(backend, temp_p1_, temp_p2_, selected_color_, active_radius_, 100.0,
                              0.0);
        break;
    case ComponentType::Rectangle:
    case ComponentType::BoundBox:
        draw_rect_geom(backend, temp_p1_, temp_p2_, selected_color_, active_radius_, 100.0, 0.0);
        draw_measure_geom(backend, temp_p1_, {temp_p2_.x, temp_p1_.y}, selected_color_,
                          active_radius_, 100.0, 0.0);
        draw_measure_geom(backend, temp_p1_, {temp_p1_.x, temp_p2_.y}, selected_color_,
                          active_radius_, 100.0, 0.0);
        break;
    case ComponentType::Measure:
        draw_measure_geom(backend, temp_p1_, temp_p2_, selected_color_, active_radius_, 100.0,
                          0.0);
        break;
    case ComponentType::Arc:
        draw_arc_geom(backend, temp_p1_, temp_p2_, temp_p3_, selected_color_, active_radius_, 100.0,
                      0.0);
        break;
    case ComponentType::Polygon:
        if (!temp_vectors_.empty()) {
            auto pts = temp_vectors_;
            pts.push_back(temp_p2_);
            draw_polygon_geom(backend, pts, {1.0f, 1.0f, 1.0f, 1.0f}, selected_color_,
                              active_radius_, 100.0, true, 0.0, {0.0, 0.0});
        }
        break;
    default:
        break;
    }
}

void Engine::draw_selection_tools(Backend &backend) const {
    const bool is_box = selection_gesture_.kind == SelectionGestureKind::Box;
    std::optional<Bounds> box_bounds;
    if (is_box) {
        box_bounds = Bounds{std::min(selection_gesture_.start.x, selection_gesture_.current.x),
                            std::min(selection_gesture_.start.y, selection_gesture_.current.y),
                            std::max(selection_gesture_.start.x, selection_gesture_.current.x),
                            std::max(selection_gesture_.start.y, selection_gesture_.current.y)};
    } else if (!selected_indices_.empty()) {
        box_bounds = selection_bounds();
    }

    if (box_bounds) {
        const Point tl = world_to_screen({box_bounds->min_x, box_bounds->min_y});
        const Point br = world_to_screen({box_bounds->max_x, box_bounds->max_y});
        const Point corners[4] = {tl, {br.x, tl.y}, br, {tl.x, br.y}};
        rounded_outline(backend, corners, 2.5, selected_color_, 2.0f, width_, height_);
        if (!is_box)
            for (Point corner : corners)
                selection_grip(backend, corner, selected_color_, width_, height_);
    }

    if (selected_indices_.size() == 1 && selected_indices_[0] < logic_.components.size()) {
        const auto &c = logic_.components[selected_indices_[0]];
        if (c.type == ComponentType::Line) {
            const Point origin = rotation_origin(c);
            const Point a = rotate_point({c.x1, c.y1}, origin, c.rotation);
            const Point b = rotate_point({c.x2, c.y2}, origin, c.rotation);
            backend.draw_line(world_to_screen(a), world_to_screen(b), selected_color_, 3.0f);
        }
        for (const auto &h : get_handles(c)) {
            const Point sc = world_to_screen({h.x, h.y});
            if (h.id == "rotate") {
                backend.draw_line({sc.x - 7.0, sc.y}, {sc.x + 7.0, sc.y}, selected_color_, 2.5f);
                backend.draw_line({sc.x, sc.y - 7.0}, {sc.x, sc.y + 7.0}, selected_color_, 2.5f);
            } else {
                selection_grip(backend, sc, selected_color_, width_, height_);
            }
        }
    }
}

void Engine::render(Backend &backend, int width, int height) {
    resize(width, height);
    backend.begin_frame(width_, height_, background_color_);
    EventData data;
    data.backend = &backend;
    emit(Event::BeforeDraw, data);

    if (document_open_) {
        if (show_grid_)
            draw_grid(backend);
        if (show_origin_)
            draw_origin(backend);

        if (quadtree_dirty_ || !quadtree_)
            rebuild_quadtree();

        constexpr double kCullPad = 50.0;
        const Bounds viewport{
            (-width_ * 0.5 - kCullPad) / camera_.zoom - effective_cam_x(),
            (-height_ * 0.5 - kCullPad) / camera_.zoom - effective_cam_y(),
            (width_ * 0.5 + kCullPad) / camera_.zoom - effective_cam_x(),
            (height_ * 0.5 + kCullPad) / camera_.zoom - effective_cam_y(),
        };

        std::vector<QuadTree::Entry> candidates;
        if (quadtree_) {
            candidates = quadtree_->query(viewport);
        } else {
            for (std::size_t i = 0; i < logic_.components.size(); ++i)
                candidates.push_back({i, component_bounds(logic_.components[i])});
        }

        const bool layered = logic_.layers.items.size() > 1;
        std::sort(candidates.begin(), candidates.end(),
                  [&](const QuadTree::Entry &a, const QuadTree::Entry &b) {
                      if (layered) {
                          const auto la = logic_.layer_paint_index(logic_.components[a.index].layer_id);
                          const auto lb = logic_.layer_paint_index(logic_.components[b.index].layer_id);
                          if (la != lb)
                              return la < lb;
                      }
                      return a.index < b.index;
                  });

        for (const auto &entry : candidates) {
            if (entry.index >= logic_.components.size())
                continue;
            const auto &c = logic_.components[entry.index];
            if (!logic_.is_visible(c))
                continue;
            const double screen_w = (entry.bounds.max_x - entry.bounds.min_x) * camera_.zoom;
            const double screen_h = (entry.bounds.max_y - entry.bounds.min_y) * camera_.zoom;
            double footprint = std::max(screen_w, screen_h);
            if (c.type == ComponentType::Point)
                footprint = c.radius * camera_.zoom * 2.0;
            else if (c.type == ComponentType::Label)
                footprint = c.font_size * camera_.zoom;
            else if (c.type == ComponentType::Picture)
                footprint = std::numeric_limits<double>::infinity();
            if (footprint < 1.0)
                continue;

            const bool point_highlight =
                mode_ == Mode::Move ||
                (selected_indices_.size() == 1 && selected_indices_[0] == entry.index);
            draw_component(backend, c, {0.0, 0.0}, point_highlight);
        }

        if (temp_type_ != ComponentType::None)
            draw_temporary(backend);
        draw_rules(backend);
        draw_selection_tools(backend);
    }

    emit(Event::AfterDraw, data);
    backend.end_frame();
}

} // namespace CCADCore

// --- C ABI ---

struct CCADCore_engine {
    CCADCore::Engine value;
};

namespace {
CCADCore_point to_c_point(CCADCore::Point p) { return {p.x, p.y}; }
CCADCore_color to_c_color(CCADCore::Color c) { return {c.r, c.g, c.b, c.a}; }

class CallbackBackend : public CCADCore::Backend {
    const CCADCore_render_callbacks &cb_;
    void *user_;

  public:
    CallbackBackend(const CCADCore_render_callbacks &cb, void *user) : cb_(cb), user_(user) {}
    void begin_frame(int w, int h, CCADCore::Color c) override {
        if (cb_.begin_frame)
            cb_.begin_frame(user_, w, h, to_c_color(c));
    }
    void draw_line(CCADCore::Point a, CCADCore::Point b, CCADCore::Color c, float w) override {
        if (cb_.draw_line)
            cb_.draw_line(user_, to_c_point(a), to_c_point(b), to_c_color(c), w);
    }
    void end_frame() override {
        if (cb_.end_frame)
            cb_.end_frame(user_);
    }
};

void event_draw_line(void *user, CCADCore_point a, CCADCore_point b, CCADCore_color c, float width) {
    static_cast<CCADCore::Backend *>(user)->draw_line({a.x, a.y}, {b.x, b.y}, {c.r, c.g, c.b, c.a},
                                                     width);
}
} // namespace

struct CCADCore_graphics_renderer {
    CCADCore_engine engine;
    CCADCore_render_callbacks callbacks{};
    void *user = nullptr;
    int width, height;
    CCADCore_graphics_renderer(int w, int h) : width(w), height(h) {
        engine.value.resize(w, h);
    }
};

extern "C" {

uint64_t CCADCore_subscribe(CCADCore_engine *e, CCADCore_event event, CCADCore_event_handler handler,
                           void *user) {
    if (!e || !handler || event < CCORE_STARTUP || event > CCORE_ZOOM_CHANGED)
        return 0;
    try {
        return e->value.subscribe(
            static_cast<CCADCore::Event>(event),
            [e, handler, user](CCADCore::Engine &, CCADCore::Event ev, const CCADCore::EventData &d) {
                CCADCore_render_callbacks callbacks{};
                callbacks.draw_line = event_draw_line;
                CCADCore_event_data data{d.seconds, to_c_point(d.point),
                                        d.backend ? &callbacks : nullptr, d.backend};
                handler(e, static_cast<CCADCore_event>(ev), &data, user);
            });
    } catch (...) {
        return 0;
    }
}

int CCADCore_unsubscribe(CCADCore_engine *e, uint64_t id) { return e && e->value.unsubscribe(id); }

int CCADCore_add_line(CCADCore_engine *e, CCADCore_line l) {
    if (!e)
        return 0;
    try {
        return e->value.add_line({{l.start.x, l.start.y}, {l.end.x, l.end.y}});
    } catch (...) {
        return 0;
    }
}

CCADCore_graphics_renderer *CCADCore_graphics_renderer_create(int w, int h) {
    return new (std::nothrow) CCADCore_graphics_renderer(w, h);
}

void CCADCore_graphics_renderer_destroy(CCADCore_graphics_renderer *r) { delete r; }

void CCADCore_hook_renderer_to_surface(CCADCore_graphics_renderer *r,
                                      const CCADCore_render_callbacks *cb, void *user) {
    if (r) {
        r->callbacks = cb ? *cb : CCADCore_render_callbacks{};
        r->user = user;
    }
}

void CCADCore_initialize_instance(CCADCore_graphics_renderer *r) {
    if (r)
        r->engine.value.startup();
}

void CCADCore_graphics_renderer_resize(CCADCore_graphics_renderer *r, int w, int h) {
    if (r) {
        r->width = w;
        r->height = h;
        r->engine.value.resize(w, h);
    }
}

void CCADCore_graphics_renderer_render(CCADCore_graphics_renderer *r) {
    if (r) {
        CallbackBackend b(r->callbacks, r->user);
        r->engine.value.render(b, r->width, r->height);
    }
}

CCADCore_engine *CCADCore_graphics_renderer_engine(CCADCore_graphics_renderer *r) {
    return r ? &r->engine : nullptr;
}

CCADCore_engine *CCADCore_create(void) { return new (std::nothrow) CCADCore_engine; }
void CCADCore_destroy(CCADCore_engine *e) { delete e; }
void CCADCore_startup(CCADCore_engine *e) {
    if (e)
        e->value.startup();
}
void CCADCore_tick(CCADCore_engine *e, double s) {
    if (e)
        e->value.tick(s);
}
void CCADCore_new_document(CCADCore_engine *e) {
    if (e)
        e->value.new_document();
}

int CCADCore_open_document(CCADCore_engine *e, const CCADCore_line *lines, size_t count) {
    if (!e || (count && !lines))
        return 0;
    try {
        std::vector<CCADCore::Line> copy;
        copy.reserve(count);
        for (size_t i = 0; i < count; ++i) {
            auto a = lines[i].start, b = lines[i].end;
            if (!std::isfinite(a.x) || !std::isfinite(a.y) || !std::isfinite(b.x) ||
                !std::isfinite(b.y))
                return 0;
            copy.push_back({{a.x, a.y}, {b.x, b.y}});
        }
        e->value.open_document(copy);
        return 1;
    } catch (...) {
        return 0;
    }
}

int CCADCore_open_document_json(CCADCore_engine *e, const char *json) {
    if (!e || !json)
        return 0;
    try {
        return e->value.open_document_json(json) ? 1 : 0;
    } catch (...) {
        return 0;
    }
}

size_t CCADCore_export_json(const CCADCore_engine *e, char *out_buf, size_t capacity) {
    if (!e)
        return 0;
    try {
        const std::string json = e->value.export_json();
        if (out_buf && capacity > 0) {
            const size_t n = std::min(json.size(), capacity - 1);
            std::memcpy(out_buf, json.data(), n);
            out_buf[n] = '\0';
        }
        return json.size();
    } catch (...) {
        return 0;
    }
}

void CCADCore_close_document(CCADCore_engine *e) {
    if (e)
        e->value.close_document();
}
int CCADCore_has_document(const CCADCore_engine *e) { return e && e->value.has_document(); }
size_t CCADCore_line_count(const CCADCore_engine *e) { return e ? e->value.lines().size() : 0; }

int CCADCore_get_line(const CCADCore_engine *e, size_t i, CCADCore_line *out) {
    if (!e || !out)
        return 0;
    const auto all = e->value.lines();
    if (i >= all.size())
        return 0;
    *out = {to_c_point(all[i].start), to_c_point(all[i].end)};
    return 1;
}

size_t CCADCore_component_count(const CCADCore_engine *e) {
    return e ? e->value.logic().components.size() : 0;
}

size_t CCADCore_selection_count(const CCADCore_engine *e) {
    return e ? e->value.get_selection().size() : 0;
}

void CCADCore_set_mode(CCADCore_engine *e, CCADCore_mode mode) {
    if (e)
        e->value.set_mode(static_cast<CCADCore::Mode>(mode));
}

CCADCore_mode CCADCore_get_mode(const CCADCore_engine *e) {
    return e ? static_cast<CCADCore_mode>(e->value.mode()) : CCORE_MODE_SELECT;
}

void CCADCore_set_tool_line(CCADCore_engine *e) {
    if (e)
        e->value.set_tool(CCADCore::Tool::Line);
}
void CCADCore_set_tool_select(CCADCore_engine *e) {
    if (e)
        e->value.set_tool(CCADCore::Tool::Select);
}
void CCADCore_pointer_down(CCADCore_engine *e, double x, double y) {
    CCADCore_pointer_down_ex(e, x, y, 0);
}
void CCADCore_pointer_down_ex(CCADCore_engine *e, double x, double y, int shift) {
    if (e)
        try {
            e->value.pointer_down(x, y, shift != 0);
        } catch (...) {
        }
}
void CCADCore_pointer_move(CCADCore_engine *e, double x, double y) {
    if (e)
        e->value.pointer_move(x, y);
}
void CCADCore_pointer_up(CCADCore_engine *e, double x, double y) {
    CCADCore_pointer_up_ex(e, x, y, 0);
}
void CCADCore_pointer_up_ex(CCADCore_engine *e, double x, double y, int shift) {
    if (e)
        try {
            e->value.pointer_up(x, y, shift != 0);
        } catch (...) {
        }
}
void CCADCore_wheel(CCADCore_engine *e, double x, double y, double delta) {
    if (e)
        e->value.wheel(x, y, delta);
}
void CCADCore_cancel(CCADCore_engine *e) {
    if (e)
        e->value.cancel();
}
int CCADCore_finish_polygon(CCADCore_engine *e) {
    return e && e->value.finish_polygon() ? 1 : 0;
}
void CCADCore_set_snap(CCADCore_engine *e, int enabled, double spacing) {
    if (e)
        e->value.set_snap(enabled != 0, spacing);
}
void CCADCore_set_show_grid(CCADCore_engine *e, int enabled) {
    if (e)
        e->value.set_show_grid(enabled != 0);
}
void CCADCore_set_camera(CCADCore_engine *e, double x, double y, double zoom) {
    if (e)
        e->value.set_camera({x, y, zoom});
}
void CCADCore_get_camera(const CCADCore_engine *e, double *x, double *y, double *zoom) {
    if (!e)
        return;
    const auto cam = e->value.camera();
    if (x)
        *x = cam.x;
    if (y)
        *y = cam.y;
    if (zoom)
        *zoom = cam.zoom;
}
int CCADCore_undo(CCADCore_engine *e) { return e && e->value.undo() ? 1 : 0; }
int CCADCore_redo(CCADCore_engine *e) { return e && e->value.redo() ? 1 : 0; }
int CCADCore_delete_selection(CCADCore_engine *e) {
    return e && e->value.delete_selection() ? 1 : 0;
}
void CCADCore_select_all(CCADCore_engine *e) {
    if (e)
        e->value.select_all();
}
void CCADCore_clear_selection(CCADCore_engine *e) {
    if (e)
        e->value.clear_selection();
}

void CCADCore_render(CCADCore_engine *e, int w, int h, const CCADCore_render_callbacks *cb,
                    void *user) {
    if (e && cb) {
        CallbackBackend backend(*cb, user);
        e->value.render(backend, w, h);
    }
}

} // extern "C"
