#pragma once

#include "CCADCore/component.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace CCADCore {

inline constexpr const char *kDefaultLayerId = "default";

struct DrawingLayer {
    std::string id = kDefaultLayerId;
    std::string name = "Layer 1";
    bool visible = true;
    bool locked = false;
};

struct DrawingLayers {
    std::vector<DrawingLayer> items;
    std::string active_id = kDefaultLayerId;
};

DrawingLayers default_drawing_layers();
bool has_layer_changes(const DrawingLayers &layers);
bool is_writable_layer(const DrawingLayer *layer);
bool is_available_layer_name(const std::vector<DrawingLayer> &items, const std::string &name,
                             const std::string &ignore_id = {});
std::string pick_active_layer(const std::vector<DrawingLayer> &items,
                              const std::string &preferred_id);

class LogicDisplay {
  public:
    LogicDisplay();

    std::vector<Component> components;
    DrawingLayers layers;

    const DrawingLayer *get_layer(const std::string &id = {}) const;
    DrawingLayer *get_layer_mut(const std::string &id = {});
    std::size_t layer_paint_index(const std::string &id = {}) const;
    std::vector<std::size_t> indices_in_paint_order() const;

    bool is_visible(const Component &c) const;
    bool can_edit_layer(const Component &c) const;
    bool can_select(const Component &c) const;
    bool can_draw_on_active_layer() const;

    void assign_active_layer(Component &c) const;
    void normalize_layer_assignments();
    bool add_component(Component c);

    static bool is_valid_component(const Component &c);
    static bool is_valid_component_list(const std::vector<Component> &list);

    std::string export_json() const;
    bool import_json(const std::string &json, bool preserve_inactive = false);

    std::string snapshot() const;
    bool restore_snapshot(const std::string &snapshot_json);
};

} // namespace CCADCore
