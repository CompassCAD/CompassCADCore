#include "CCADCore/component.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <limits>
#include <sstream>
#include <unordered_set>

namespace CCADCore {
namespace {
constexpr double kPi = 3.14159265358979323846;

int hex_digit(char ch) {
    if (ch >= '0' && ch <= '9')
        return ch - '0';
    if (ch >= 'a' && ch <= 'f')
        return 10 + (ch - 'a');
    if (ch >= 'A' && ch <= 'F')
        return 10 + (ch - 'A');
    return -1;
}

int hex_byte(const std::string &s, std::size_t pos) {
    int hi = hex_digit(s[pos]);
    int lo = hex_digit(s[pos + 1]);
    return (hi < 0 || lo < 0) ? -1 : ((hi << 4) | lo);
}

void merge_point(Bounds &b, bool &empty, double x, double y) {
    if (empty) {
        b = {x, y, x, y};
        empty = false;
    } else {
        b.min_x = std::min(b.min_x, x);
        b.min_y = std::min(b.min_y, y);
        b.max_x = std::max(b.max_x, x);
        b.max_y = std::max(b.max_y, y);
    }
}
} // namespace

Component Component::make_point(double px, double py, double op, const std::string &comp_name,
                                double rot) {
    Component c;
    c.type = ComponentType::Point;
    c.radius = 3.0;
    c.x = px;
    c.y = py;
    c.opacity = op;
    c.name = comp_name;
    c.rotation = rot;
    return c;
}

Component Component::make_line(double ax, double ay, double bx, double by, double width, Color col,
                               double op, const std::string &comp_name, double rot) {
    Component c;
    c.type = ComponentType::Line;
    c.x1 = ax;
    c.y1 = ay;
    c.x2 = bx;
    c.y2 = by;
    c.radius = width;
    c.color = col;
    c.opacity = op;
    c.name = comp_name;
    c.rotation = rot;
    return c;
}

Component Component::make_circle(double cx, double cy, double ex, double ey, double width,
                                 Color col, double op, const std::string &comp_name, double rot) {
    Component c = make_line(cx, cy, ex, ey, width, col, op, comp_name, rot);
    c.type = ComponentType::Circle;
    return c;
}

Component Component::make_rectangle(double ax, double ay, double bx, double by, double width,
                                    Color col, double op, const std::string &comp_name,
                                    double rot) {
    Component c = make_line(ax, ay, bx, by, width, col, op, comp_name, rot);
    c.type = ComponentType::Rectangle;
    return c;
}

Component Component::make_arc(double cx, double cy, double sx, double sy, double ex, double ey,
                              double width, Color col, double op, const std::string &comp_name,
                              double rot) {
    Component c;
    c.type = ComponentType::Arc;
    c.x1 = cx;
    c.y1 = cy;
    c.x2 = sx;
    c.y2 = sy;
    c.x3 = ex;
    c.y3 = ey;
    c.radius = width;
    c.color = col;
    c.opacity = op;
    c.name = comp_name;
    c.rotation = rot;
    return c;
}

Component Component::make_measure(double ax, double ay, double bx, double by, double width,
                                  double op, const std::string &comp_name, double rot) {
    Component c = make_line(ax, ay, bx, by, width, {1.0f, 1.0f, 0.2f, 1.0f}, op, comp_name, rot);
    c.type = ComponentType::Measure;
    return c;
}

Component Component::make_label(double px, double py, std::string txt, double size, double op,
                                const std::string &comp_name, double rot) {
    Component c = make_point(px, py, op, comp_name, rot);
    c.type = ComponentType::Label;
    c.color = {0.933f, 0.933f, 0.933f, 1.0f};
    c.text = std::move(txt);
    c.font_size = size;
    return c;
}

Component Component::make_shape(double px, double py, const std::string &comp_name, double rot) {
    Component c;
    c.type = ComponentType::Shape;
    c.radius = 1.0;
    c.x = px;
    c.y = py;
    c.name = comp_name;
    c.rotation = rot;
    return c;
}

Component Component::make_picture(double px, double py, std::string source, double op,
                                  const std::string &comp_name, double rot) {
    Component c = make_point(px, py, op, comp_name, rot);
    c.type = ComponentType::Picture;
    c.picture_source = std::move(source);
    return c;
}

Component Component::make_polygon(std::vector<Point> pts, Color fill, Color stroke, double op,
                                  bool stroked, const std::string &comp_name, double rot) {
    Component c;
    c.type = ComponentType::Polygon;
    c.radius = 1.0;
    c.vectors = std::move(pts);
    c.color = fill;
    c.stroke_color = stroke;
    c.opacity = op;
    c.enable_stroke = stroked;
    c.name = comp_name;
    c.rotation = rot;
    return c;
}

Component Component::make_bound_box(double ax, double ay, double bx, double by,
                                    const std::string &comp_name) {
    Component c = make_rectangle(ax, ay, bx, by, 2.0, {1.0f, 1.0f, 1.0f, 1.0f}, 100.0, comp_name);
    c.type = ComponentType::BoundBox;
    return c;
}

Point rotate_point(Point p, Point origin, double degrees) {
    if (degrees == 0.0)
        return p;
    const double rad = degrees * kPi / 180.0;
    const double c = std::cos(rad);
    const double s = std::sin(rad);
    const double dx = p.x - origin.x;
    const double dy = p.y - origin.y;
    return {origin.x + dx * c - dy * s, origin.y + dx * s + dy * c};
}

Point rotation_origin(const Component &component) {
    switch (component.type) {
    case ComponentType::Line:
    case ComponentType::Measure:
    case ComponentType::Rectangle:
    case ComponentType::BoundBox:
        return {(component.x1 + component.x2) * 0.5, (component.y1 + component.y2) * 0.5};
    case ComponentType::Circle:
    case ComponentType::Arc:
        return {component.x1, component.y1};
    case ComponentType::Polygon: {
        if (component.vectors.empty())
            return {0.0, 0.0};
        double sx = 0.0, sy = 0.0;
        for (const auto &v : component.vectors) {
            sx += v.x;
            sy += v.y;
        }
        const double inv = 1.0 / static_cast<double>(component.vectors.size());
        return {sx * inv, sy * inv};
    }
    case ComponentType::Label:
    case ComponentType::Point:
    case ComponentType::Picture:
    case ComponentType::Shape:
    default:
        return {component.x, component.y};
    }
}

bool is_self_pivoting(ComponentType type) {
    return type == ComponentType::Point || type == ComponentType::Picture ||
           type == ComponentType::Shape;
}

double normalize_rotation(double degrees) {
    double r = std::fmod(degrees, 360.0);
    if (r < 0.0)
        r += 360.0;
    return r;
}

std::vector<std::string> wrap_label_lines(const std::string &text, std::size_t max_length) {
    std::vector<std::string> lines;
    std::size_t len = 0;
    std::string current;
    std::istringstream stream(text);
    std::string word;
    bool any_word = false;
    while (std::getline(stream, word, ' ')) {
        any_word = true;
        len += word.size() + 1;
        if (!current.empty())
            current.push_back(' ');
        current += word;
        if (len > max_length) {
            lines.push_back(current);
            len = 0;
            current.clear();
        }
    }
    if (!any_word)
        return {""};
    const auto trimmed_end = current.find_last_not_of(" \t\r\n");
    if (trimmed_end != std::string::npos)
        lines.push_back(current);
    if (lines.empty())
        lines.push_back("");
    return lines;
}

Bounds unrotated_bounds(const Component &c) {
    switch (c.type) {
    case ComponentType::Point:
        return {c.x - c.radius, c.y - c.radius, c.x + c.radius, c.y + c.radius};
    case ComponentType::Line:
    case ComponentType::Rectangle:
    case ComponentType::Measure:
    case ComponentType::BoundBox:
        return {std::min(c.x1, c.x2), std::min(c.y1, c.y2), std::max(c.x1, c.x2),
                std::max(c.y1, c.y2)};
    case ComponentType::Circle: {
        const double r = std::hypot(c.x2 - c.x1, c.y2 - c.y1);
        return {c.x1 - r, c.y1 - r, c.x1 + r, c.y1 + r};
    }
    case ComponentType::Arc: {
        const double r = std::hypot(c.x2 - c.x1, c.y2 - c.y1) + c.radius * 0.5;
        return {c.x1 - r, c.y1 - r, c.x1 + r, c.y1 + r};
    }
    case ComponentType::Polygon: {
        if (c.vectors.empty())
            return {};
        Bounds b;
        bool empty = true;
        for (const auto &v : c.vectors)
            merge_point(b, empty, v.x, v.y);
        return b;
    }
    case ComponentType::Picture: {
        const double dim = 512.0 * c.image_scale;
        return {c.x - c.radius, c.y - c.radius, c.x + dim, c.y + dim};
    }
    case ComponentType::Label: {
        const double font_size = c.font_size > 0.0 ? c.font_size : 14.0;
        const double row_step = 30.0 + font_size * 0.5;
        const double avg_char_w = font_size * 0.6;
        std::vector<std::string> wrapped;
        std::istringstream ls(c.text);
        std::string raw_line;
        while (std::getline(ls, raw_line, '\n')) {
            auto parts = wrap_label_lines(raw_line);
            wrapped.insert(wrapped.end(), parts.begin(), parts.end());
        }
        if (wrapped.empty())
            wrapped.push_back("");
        std::size_t longest = 1;
        for (const auto &l : wrapped)
            longest = std::max(longest, l.size());
        const double approx_w = static_cast<double>(longest) * avg_char_w;
        const double approx_h = static_cast<double>(wrapped.size() - 1) * row_step + font_size * 1.2;
        const double vpad = font_size * 1.5;
        return {c.x - avg_char_w, c.y - approx_h - vpad, c.x + approx_w, c.y + vpad};
    }
    case ComponentType::Shape: {
        if (c.children.empty())
            return {c.x, c.y, c.x, c.y};
        Bounds b{c.x, c.y, c.x, c.y};
        for (const auto &child : c.children) {
            const Bounds cb = component_bounds(child);
            b.min_x = std::min(b.min_x, cb.min_x + c.x);
            b.min_y = std::min(b.min_y, cb.min_y + c.y);
            b.max_x = std::max(b.max_x, cb.max_x + c.x);
            b.max_y = std::max(b.max_y, cb.max_y + c.y);
        }
        return b;
    }
    default:
        return {};
    }
}

Bounds component_bounds(const Component &c) {
    const Bounds b = unrotated_bounds(c);
    if (c.rotation == 0.0)
        return b;
    const Point origin = rotation_origin(c);
    const Point corners[4] = {
        rotate_point({b.min_x, b.min_y}, origin, c.rotation),
        rotate_point({b.max_x, b.min_y}, origin, c.rotation),
        rotate_point({b.max_x, b.max_y}, origin, c.rotation),
        rotate_point({b.min_x, b.max_y}, origin, c.rotation),
    };
    Bounds out{corners[0].x, corners[0].y, corners[0].x, corners[0].y};
    for (int i = 1; i < 4; ++i) {
        out.min_x = std::min(out.min_x, corners[i].x);
        out.min_y = std::min(out.min_y, corners[i].y);
        out.max_x = std::max(out.max_x, corners[i].x);
        out.max_y = std::max(out.max_y, corners[i].y);
    }
    return out;
}

void transform_component(Component &c, double scale, double dx, double dy) {
    switch (c.type) {
    case ComponentType::Point:
    case ComponentType::Label:
    case ComponentType::Picture:
    case ComponentType::Shape:
        c.x = c.x * scale + dx;
        c.y = c.y * scale + dy;
        break;
    case ComponentType::Line:
    case ComponentType::Circle:
    case ComponentType::Rectangle:
    case ComponentType::Measure:
    case ComponentType::BoundBox:
        c.x1 = c.x1 * scale + dx;
        c.y1 = c.y1 * scale + dy;
        c.x2 = c.x2 * scale + dx;
        c.y2 = c.y2 * scale + dy;
        if (c.fixed_length.has_value())
            *c.fixed_length *= scale;
        break;
    case ComponentType::Arc:
        c.x1 = c.x1 * scale + dx;
        c.y1 = c.y1 * scale + dy;
        c.x2 = c.x2 * scale + dx;
        c.y2 = c.y2 * scale + dy;
        c.x3 = c.x3 * scale + dx;
        c.y3 = c.y3 * scale + dy;
        break;
    case ComponentType::Polygon:
        for (auto &v : c.vectors) {
            v.x = v.x * scale + dx;
            v.y = v.y * scale + dy;
        }
        break;
    default:
        break;
    }

    if (c.type == ComponentType::Label)
        c.font_size *= scale;
    if (c.type == ComponentType::Picture)
        c.image_scale *= scale;
    if (c.type == ComponentType::Shape) {
        for (auto &child : c.children)
            transform_component(child, scale, 0.0, 0.0);
    }
}

std::vector<std::size_t> expand_groups(const std::vector<Component> &components,
                                       const std::vector<std::size_t> &indices) {
    std::unordered_set<std::size_t> selected(indices.begin(), indices.end());
    std::unordered_set<std::string> groups;
    for (std::size_t i : indices) {
        if (i < components.size() && !components[i].group_id.empty())
            groups.insert(components[i].group_id);
    }
    std::vector<std::size_t> expanded;
    expanded.reserve(components.size());
    for (std::size_t i = 0; i < components.size(); ++i) {
        const auto &comp = components[i];
        if (!comp.active)
            continue;
        if (selected.count(i) || (!comp.group_id.empty() && groups.count(comp.group_id)))
            expanded.push_back(i);
    }
    return expanded;
}

Color parse_hex_color(const std::string &hex, Color fallback) {
    if (hex.empty())
        return fallback;
    std::string s = hex;
    if (s[0] == '#')
        s.erase(0, 1);
    if (s.size() == 3 || s.size() == 4) {
        std::string expanded;
        expanded.reserve(s.size() * 2);
        for (char ch : s) {
            expanded.push_back(ch);
            expanded.push_back(ch);
        }
        s = std::move(expanded);
    }
    if (s.size() != 6 && s.size() != 8)
        return fallback;
    const int r = hex_byte(s, 0);
    const int g = hex_byte(s, 2);
    const int b = hex_byte(s, 4);
    const int a = s.size() == 8 ? hex_byte(s, 6) : 255;
    if (r < 0 || g < 0 || b < 0 || a < 0)
        return fallback;
    return {static_cast<float>(r) / 255.0f, static_cast<float>(g) / 255.0f,
            static_cast<float>(b) / 255.0f, static_cast<float>(a) / 255.0f};
}

std::string format_hex_color(Color color) {
    auto clamp8 = [](float v) -> unsigned {
        float c = std::clamp(v, 0.0f, 1.0f);
        return static_cast<unsigned>(std::lround(c * 255.0f));
    };
    char buf[16];
    std::snprintf(buf, sizeof(buf), "#%02x%02x%02x", clamp8(color.r), clamp8(color.g),
                  clamp8(color.b));
    return std::string(buf);
}

} // namespace CCADCore
