#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace CCADCore {

struct Point {
    double x = 0.0;
    double y = 0.0;
};

struct Color {
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    float a = 1.0f;
};

struct Line {
    Point start{};
    Point end{};
};

struct Bounds {
    double min_x = 0.0;
    double min_y = 0.0;
    double max_x = 0.0;
    double max_y = 0.0;
};

enum class ComponentType : int {
    None = 0,
    Point = 1,
    Line = 2,
    Circle = 3,
    Rectangle = 4,
    Arc = 5,
    Measure = 6,
    Label = 7,
    Shape = 8,
    Picture = 9,
    Polygon = 10,
    BoundBox = 11
};

struct Component {
    ComponentType type = ComponentType::Line;
    bool active = true;
    Color color{1.0f, 1.0f, 1.0f, 1.0f};
    double radius = 2.0;
    double opacity = 100.0;
    double rotation = 0.0;
    std::string name;
    std::string layer_id;
    std::string group_id;
    std::string group_name;

    // Anchor coordinates for Point, Label, Shape, Picture.
    double x = 0.0;
    double y = 0.0;

    // Endpoints / control points for Line, Circle, Rectangle, Measure, BoundBox, Arc.
    double x1 = 0.0;
    double y1 = 0.0;
    double x2 = 0.0;
    double y2 = 0.0;
    double x3 = 0.0;
    double y3 = 0.0;

    std::optional<double> fixed_length;

    // Label fields.
    std::string text = "Sample text";
    double font_size = 18.0;

    // Picture metadata.
    std::string picture_source;
    double image_scale = 1.0;

    // Polygon fields.
    std::vector<Point> vectors;
    Color stroke_color{0.0f, 0.0f, 0.0f, 1.0f};
    bool enable_stroke = true;

    // Nested Shape children (coordinates relative to Shape's (x, y)).
    std::vector<Component> children;

    static Component make_point(double px, double py, double op = 100.0,
                                const std::string &comp_name = "Point", double rot = 0.0);
    static Component make_line(double ax, double ay, double bx, double by, double width = 2.0,
                               Color col = {1.0f, 1.0f, 1.0f, 1.0f}, double op = 100.0,
                               const std::string &comp_name = "Line", double rot = 0.0);
    static Component make_circle(double cx, double cy, double ex, double ey, double width = 2.0,
                                 Color col = {1.0f, 1.0f, 1.0f, 1.0f}, double op = 100.0,
                                 const std::string &comp_name = "Circle", double rot = 0.0);
    static Component make_rectangle(double ax, double ay, double bx, double by, double width = 2.0,
                                    Color col = {1.0f, 1.0f, 1.0f, 1.0f}, double op = 100.0,
                                    const std::string &comp_name = "Rectangle", double rot = 0.0);
    static Component make_arc(double cx, double cy, double sx, double sy, double ex, double ey,
                              double width = 2.0, Color col = {1.0f, 1.0f, 1.0f, 1.0f},
                              double op = 100.0, const std::string &comp_name = "Arc",
                              double rot = 0.0);
    static Component make_measure(double ax, double ay, double bx, double by, double width = 2.0,
                                  double op = 100.0, const std::string &comp_name = "Measure",
                                  double rot = 0.0);
    static Component make_label(double px, double py, std::string txt = "Sample text",
                                double size = 18.0, double op = 100.0,
                                const std::string &comp_name = "Label", double rot = 0.0);
    static Component make_shape(double px, double py, const std::string &comp_name = "Shape",
                                double rot = 0.0);
    static Component make_picture(double px, double py, std::string source = {}, double op = 100.0,
                                  const std::string &comp_name = "Picture", double rot = 0.0);
    static Component make_polygon(std::vector<Point> pts,
                                  Color fill = {1.0f, 1.0f, 1.0f, 1.0f},
                                  Color stroke = {0.0f, 0.0f, 0.0f, 1.0f}, double op = 100.0,
                                  bool stroked = true, const std::string &comp_name = "Polygon",
                                  double rot = 0.0);
    static Component make_bound_box(double ax, double ay, double bx, double by,
                                    const std::string &comp_name = "Boundbox");
};

Point rotate_point(Point p, Point origin, double degrees);
Point rotation_origin(const Component &component);
bool is_self_pivoting(ComponentType type);
double normalize_rotation(double degrees);

Bounds unrotated_bounds(const Component &component);
Bounds component_bounds(const Component &component);

void transform_component(Component &component, double scale, double dx, double dy);
std::vector<std::size_t> expand_groups(const std::vector<Component> &components,
                                       const std::vector<std::size_t> &indices);
std::vector<std::string> wrap_label_lines(const std::string &text, std::size_t max_length = 24);

Color parse_hex_color(const std::string &hex, Color fallback = {1.0f, 1.0f, 1.0f, 1.0f});
std::string format_hex_color(Color color);

} // namespace CCADCore
