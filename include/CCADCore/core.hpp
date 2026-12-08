#pragma once

#include "CCADCore/component.hpp"
#include "CCADCore/logic.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace CCADCore {

class DerakumaFont;

class Backend {
  public:
    virtual ~Backend() = default;
    virtual void begin_frame(int width, int height, Color background) = 0;
    virtual void draw_line(Point a, Point b, Color color, float width) = 0;
    virtual void end_frame() = 0;
};

// Matches CompassCAD NavigationTypes.
enum class Mode : int {
    AddPoint = 1,
    AddLine = 2,
    AddCircle = 3,
    AddRectangle = 4,
    AddArc = 5,
    AddMeasure = 6,
    AddLabel = 7,
    AddShape = 8,
    AddPicture = 9,
    AddPolygon = 10,
    AddBoundBox = 11,
    Delete = 20,
    Navigate = 22,
    Move = 23,
    Select = 25
};

// Minimal tool compatibility enum.
enum class Tool { Select, Line };

enum class LineEditAction { Offset, Trim, Length, Unlock };
enum class ZOrder { Front, Back };

struct Handle {
    double x = 0.0;
    double y = 0.0;
    std::string id;
};

struct Camera {
    double x = 0.0;
    double y = 0.0;
    double zoom = 1.0;
};

enum class Event {
    Startup,
    Tick,
    PointerDown,
    PointerMove,
    PointerUp,
    BeforeDraw,
    AfterDraw,
    DocumentNew,
    DocumentOpen,
    DocumentClose,
    ModeChanged,
    SelectionChanged,
    ComponentsChanged,
    ZoomChanged
};

struct EventData {
    double seconds = 0.0;
    Point point{};
    Backend *backend = nullptr;
};

class Engine;
using EventHandler = std::function<void(Engine &, Event, const EventData &)>;
using Subscription = std::uint64_t;

// Minimal 2D spatial index for frustum culling and pointer hit-testing.
class QuadTree {
  public:
    struct Entry {
        std::size_t index = 0;
        Bounds bounds{};
    };

    explicit QuadTree(Bounds bounds, int max_objects = 10, int max_levels = 6, int level = 0);
    void clear();
    void insert(std::size_t index, Bounds bounds);
    std::vector<Entry> query(Bounds area) const;

  private:
    void split();
    int child_index(Bounds bounds) const;
    static bool intersects(Bounds a, Bounds b);

    Bounds bounds_;
    int max_objects_;
    int max_levels_;
    int level_;
    std::vector<Entry> objects_;
    std::vector<std::unique_ptr<QuadTree>> nodes_;
};

// Engine owns document, camera, interaction, undo/redo, and rendering state;
// the host owns the window/surface and rendering Backend.
class Engine {
  public:
    Engine();
    ~Engine();
    Engine(const Engine &) = delete;
    Engine &operator=(const Engine &) = delete;

    // Events & lifecycle.
    Subscription subscribe(Event event, EventHandler handler);
    bool unsubscribe(Subscription subscription);
    void startup();
    void tick(double seconds);

    // Document lifecycle & interchange.
    void new_document();
    void open_document(const std::vector<Line> &lines);
    bool open_document_json(const std::string &json);
    void close_document();
    bool has_document() const { return document_open_; }
    std::string export_json() const { return logic_.export_json(); }
    bool import_json(const std::string &json);

    // Direct component & simple line access.
    LogicDisplay &logic() { return logic_; }
    const LogicDisplay &logic() const { return logic_; }
    bool add_component(Component component);
    bool add_line(Line line);
    std::vector<Line> lines() const;

    // Modes, tools, and active creation attributes.
    void set_mode(Mode mode);
    Mode mode() const { return mode_; }
    void set_tool(Tool tool);
    Tool tool() const;
    void set_readonly(bool ro);
    bool readonly() const { return readonly_; }
    void set_active_color(Color color) { active_color_ = color; }
    Color active_color() const { return active_color_; }
    void set_active_radius(double radius);
    double active_radius() const { return active_radius_; }
    void set_label_text(std::string text) { label_text_ = std::move(text); }
    const std::string &label_text() const { return label_text_; }
    void set_font_size(double size);
    double font_size() const { return font_size_; }
    void set_shape_template(Component shape);

    // Pointer, wheel, and gesture controls (coordinates in viewport pixels).
    void pointer_down(double x, double y, bool shift = false);
    void pointer_move(double x, double y);
    void pointer_up(double x, double y, bool shift = false);
    void middle_down(double x, double y);
    void middle_up(double x, double y);
    // Positive delta zooms in; coordinates are viewport pixels.
    void wheel(double x, double y, double delta);
    void set_zoom(double factor, Point screen_anchor);
    void cancel();
    void cancel_editing();
    bool finish_polygon();

    // Camera & coordinate conversion.
    void resize(int width, int height);
    int viewport_width() const { return width_; }
    int viewport_height() const { return height_; }
    Camera camera() const { return camera_; }
    void set_camera(Camera cam);
    Point world_to_screen(Point world) const;
    Point screen_to_world(Point screen) const;
    Point snap_point(Point world) const;

    // Grid, snap, measurement units, and font configuration.
    void set_snap(bool enabled, double spacing = 10.0);
    bool snap() const { return snap_; }
    double grid_spacing() const { return grid_spacing_; }
    void set_snap_tolerance(double tolerance);
    double snap_tolerance() const { return snap_tolerance_; }
    void set_show_grid(bool show) { show_grid_ = show; }
    bool show_grid() const { return show_grid_; }
    void set_show_origin(bool show) { show_origin_ = show; }
    bool show_origin() const { return show_origin_; }
    void set_show_rules(bool show) { show_rules_ = show; }
    bool show_rules() const { return show_rules_; }
    void set_grid_pointer(bool enabled) { grid_pointer_ = enabled; }
    bool grid_pointer() const { return grid_pointer_; }
    void set_background_color(Color color) { background_color_ = color; }
    Color background_color() const { return background_color_; }
    void set_measurement_units(std::string unit_name, double conversion_factor, int precision);
    void set_font(std::shared_ptr<const DerakumaFont> font);

    // Selection, picking, and handles.
    const std::vector<std::size_t> &get_selection() const { return selected_indices_; }
    void set_selection(const std::vector<std::size_t> &indices, bool expand_groups = true);
    void select_all();
    void clear_selection();
    std::optional<Bounds> selection_bounds() const;
    std::optional<std::size_t> find_intersection(double world_x, double world_y);
    std::vector<Handle> get_handles(const Component &component) const;

    // Editing & undo/redo.
    bool undo();
    bool redo();
    bool can_undo() const { return undo_stack_.size() > 1; }
    bool can_redo() const { return !redo_stack_.empty(); }
    bool delete_selection();
    bool move_selection(double dx, double dy);
    bool scale_selection(double factor);
    bool rotate_selected(double delta_degrees = 90.0);
    bool duplicate_selection();
    bool group_selection(bool ungroup = false, const std::string &base_name = "Group");
    bool rename_group(const std::string &group_id, const std::string &name);
    bool reorder_z(ZOrder destination);
    bool reorder_z(std::size_t boundary);
    bool edit_line(LineEditAction action, double value = 0.0);
    std::string copy_selection_json() const;
    bool paste_json(const std::string &json);

    // Layer management.
    std::string add_layer(const std::string &name);
    bool update_layer(const std::string &id, const std::optional<std::string> &name,
                      const std::optional<bool> &visible, const std::optional<bool> &locked);
    bool set_active_layer(const std::string &id);
    bool reorder_layer(const std::string &id, std::size_t boundary);
    bool remove_layer(const std::string &id);
    bool move_selection_to_layer(const std::string &id);

    // Rendering.
    void render(Backend &backend, int width, int height);

  private:
    struct Listener {
        Subscription id = 0;
        Event event = Event::Startup;
        EventHandler handler;
        bool active = true;
    };

    enum class SelectionGestureKind { None, Box, Move, Scale };
    struct SelectionGesture {
        SelectionGestureKind kind = SelectionGestureKind::None;
        Point start{};
        Point current{};
        Point anchor{};
        std::vector<Component> originals;
        std::vector<std::size_t> indices;
        bool additive = false;
    };

    void emit(Event event, const EventData &data = {});
    const DerakumaFont &active_font() const;

    Point raw_world(Point screen) const;
    Point snapped_world(Point screen) const;
    double effective_cam_x() const;
    double effective_cam_y() const;
    double clamp_zoom(double z) const;

    void rebuild_quadtree();
    void reset_temporary_state();
    void save_state(bool invalidate_spatial = true);
    void commit_state(bool invalidate_spatial = true);
    void enforce_fixed_lengths();
    std::vector<std::size_t> selectable_indices(const std::vector<std::size_t> &indices,
                                                bool expand) const;
    std::optional<Bounds> bounds_of(const std::vector<std::size_t> &indices) const;

    struct HitCandidate {
        std::size_t index = 0;
        double distance = 0.0;
        ComponentType type = ComponentType::None;
        std::string point_type;
    };
    std::optional<HitCandidate> calculate_intersection(std::size_t index, double wx,
                                                       double wy) const;
    std::size_t prioritized_intersection(std::vector<HitCandidate> &hits) const;
    bool drag_rotated_handle_without_spring(Component &component, const std::string &handle_id,
                                            Point target);
    bool handle_select_action(Point raw, Point snapped, int action, bool shift);
    bool move_component_to(std::size_t index, Point target);

    void draw_grid(Backend &backend) const;
    void draw_origin(Backend &backend) const;
    void draw_rules(Backend &backend) const;
    void draw_component(Backend &backend, const Component &c, Point offset,
                        bool highlight_point = false) const;
    void draw_temporary(Backend &backend) const;
    void draw_selection_tools(Backend &backend) const;
    void draw_point_geom(Backend &backend, Point p, Color color, double radius, double opacity,
                         double rotation, bool as_handle) const;
    void draw_line_geom(Backend &backend, Point a, Point b, Color color, double radius,
                        double opacity, double rotation) const;
    void draw_circle_geom(Backend &backend, Point center, Point edge, Color color, double radius,
                          double opacity, double rotation) const;
    void draw_rect_geom(Backend &backend, Point a, Point b, Color color, double radius,
                        double opacity, double rotation) const;
    void draw_arc_geom(Backend &backend, Point center, Point start_pt, Point end_pt, Color color,
                       double radius, double opacity, double rotation) const;
    void draw_measure_geom(Backend &backend, Point a, Point b, Color color, double radius,
                           double opacity, double rotation) const;
    void draw_label_geom(Backend &backend, Point pos, const std::string &text, Color color,
                         double font_size, double radius, double opacity, double rotation) const;
    void draw_polygon_geom(Backend &backend, const std::vector<Point> &pts, Color stroke,
                           Color fill, double radius, double opacity, bool enable_stroke,
                           double rotation, Point offset) const;
    void draw_shape_geom(Backend &backend, const Component &shape, double rotation) const;
    void draw_stroke_text_world(Backend &backend, const std::string &utf8, Point world_pos,
                                double scale, Color color, float width, double rotation_deg,
                                Point rotation_pivot) const;

    std::vector<std::shared_ptr<Listener>> listeners_;
    Subscription next_subscription_ = 1;

    LogicDisplay logic_;
    std::vector<std::string> undo_stack_;
    std::vector<std::string> redo_stack_;
    std::size_t max_undo_ = 50;

    bool started_ = false;
    bool document_open_ = false;
    bool readonly_ = false;
    Mode mode_ = Mode::Select;

    Camera camera_{};
    int width_ = 800;
    int height_ = 600;
    bool cam_moving_ = false;
    Point pan_anchor_{};
    Point last_screen_{};

    bool show_grid_ = true;
    bool show_origin_ = false;
    bool show_rules_ = true;
    bool grid_pointer_ = true;
    bool snap_ = true;
    double grid_spacing_ = 10.0;
    double snap_tolerance_ = 10.0;

    Color background_color_{0.114f, 0.114f, 0.114f, 1.0f}; // #1d1d1d
    Color active_color_{1.0f, 1.0f, 1.0f, 1.0f};
    Color selected_color_{0.0f, 0.502f, 1.0f, 1.0f}; // #0080ff
    double active_radius_ = 2.0;
    double font_size_ = 18.0;
    std::string label_text_ = "Label";
    Component shape_template_ = Component::make_shape(0.0, 0.0);

    int measurement_precision_ = 2;
    double unit_conversion_factor_ = 0.01;
    std::string unit_measure_ = "m";

    std::vector<std::size_t> selected_indices_;
    bool selection_expands_groups_ = true;
    std::optional<std::size_t> hover_index_;
    std::optional<std::size_t> move_index_;

    SelectionGesture selection_gesture_;
    std::string drag_handle_;
    std::optional<Point> drag_rotation_origin_;
    std::map<std::string, Point> drag_handle_positions_;
    bool drag_did_modify_ = false;

    ComponentType temp_type_ = ComponentType::None;
    Point temp_p1_{};
    Point temp_p2_{};
    Point temp_p3_{};
    std::vector<Point> temp_vectors_;
    bool drag_started_ = false;
    Point press_world_{};
    bool has_pointer_ = false;

    std::unique_ptr<QuadTree> quadtree_;
    bool quadtree_dirty_ = true;

    mutable std::shared_ptr<const DerakumaFont> font_;
    std::uint64_t next_id_seq_ = 1;
};

// The backend is borrowed and must outlive its attachment to the renderer.
class GraphicsRenderer {
  public:
    GraphicsRenderer(int width, int height) : width_(width), height_(height) {
        engine_.resize(width, height);
    }
    Engine &engine() { return engine_; }
    const Engine &engine() const { return engine_; }
    void resize(int width, int height) {
        width_ = width;
        height_ = height;
        engine_.resize(width, height);
    }
    void hook(Backend &backend) { backend_ = &backend; }
    void render() {
        if (backend_)
            engine_.render(*backend_, width_, height_);
    }

  private:
    Engine engine_;
    Backend *backend_ = nullptr;
    int width_, height_;
};

inline void HookRendererToSurface(GraphicsRenderer &renderer, Backend &backend) {
    renderer.hook(backend);
}
inline void InitializeInstance(GraphicsRenderer &renderer) { renderer.engine().startup(); }

} // namespace CCADCore
