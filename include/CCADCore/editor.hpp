#pragma once
#include "CCADCore/core.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace CCADCore::editor {

enum class Tool { Select, Point, Line, Rectangle, Circle, Arc, Polyline, Pan, Dimension, Text, Polygon };
enum class Kind { Point, Line, Rectangle, Circle, Arc, Polyline, Polygon, Dimension, Text };
enum class Key { Escape, Delete, Undo, Redo, Enter };

struct Shape {
    Kind kind = Kind::Line;
    std::vector<Point> points;
    std::size_t layer = 0;
    Color color{1.0f, 1.0f, 1.0f, 1.0f};
    std::uint64_t id = 0, group = 0;
    std::string text;
};
struct Layer {
    bool visible = true;
    bool locked = false;
    std::string name = "Layer 1";
};
struct Document {
    std::vector<Shape> shapes;
    std::vector<Layer> layers;
    std::size_t active_layer = 0;
};
struct Camera {
    Point pan{};
    double zoom = 1;
};

// Thin compatibility adapter delegating to CCADCore::Engine.
class Editor {
  public:
    Editor();

    Engine &engine() { return engine_; }
    const Engine &engine() const { return engine_; }

    void set_tool(Tool tool);
    void set_text(std::string text);
    Tool tool() const { return tool_; }
    void pointer_down(double x, double y);
    void pointer_move(double x, double y);
    void pointer_up(double x, double y);
    void key_down(Key key);
    void wheel(double x, double y, double delta);
    void resize(int width, int height);
    void render(Backend &backend, int width, int height);
    bool add_shape(const Shape &shape);
    bool select_at(Point screen, double tolerance = 7);
    bool delete_selected();
    bool move_selected(double dx, double dy);
    bool undo();
    bool redo();
    void new_document();
    Document document() const;
    bool open_document(const Document &document);
    const std::vector<Shape> &shapes() const;
    int selected() const;
    std::size_t add_layer();
    bool set_layer(std::size_t index, Layer layer);
    bool set_active_layer(std::size_t index);
    const std::vector<Layer> &layers() const;
    std::size_t active_layer() const;
    bool snap() const { return engine_.snap(); }
    double snap_spacing() const { return engine_.grid_spacing(); }
    void set_snap(bool enabled, double spacing = 10);
    Camera camera() const;
    void set_camera(Camera camera);
    Point screen_to_world(Point p) const;
    Point world_to_screen(Point p) const;

  private:
    void sync_caches() const;
    Mode tool_to_mode(Tool t) const;

    Engine engine_;
    Tool tool_ = Tool::Select;
    mutable std::vector<Shape> shapes_cache_;
    mutable std::vector<Layer> layers_cache_;
};

} // namespace CCADCore::editor
