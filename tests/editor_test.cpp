#include "CCADCore/editor.hpp"
#include "CCADCore/input.hpp"

#include <cassert>
#include <cmath>
#include <iostream>

namespace {
struct MockBackend final : CCADCore::Backend {
    int frames = 0;
    int lines = 0;
    void begin_frame(int, int, CCADCore::Color) override { ++frames; }
    void draw_line(CCADCore::Point, CCADCore::Point, CCADCore::Color, float) override { ++lines; }
    void end_frame() override {}
};
} // namespace

int main() {
    CCADCore::editor::Editor editor;
    CCADCore::editor::Input input(editor);
    editor.resize(800, 600);

    editor.set_camera({{}, 2});
    const auto origin = editor.world_to_screen({0, 0});
    input.pointer(CCADCore::editor::PointerPhase::Down, origin, CCADCore::editor::Button::Middle);
    input.pointer(CCADCore::editor::PointerPhase::Up, {origin.x + 30, origin.y - 18},
                  CCADCore::editor::Button::Middle);
    const auto shifted = editor.world_to_screen({0, 0});
    assert(std::abs(shifted.x - origin.x - 30) < 1e-9);
    assert(std::abs(shifted.y - origin.y + 18) < 1e-9);
    editor.set_camera({{}, 1});
    assert(input.key("l"));
    assert(editor.tool() == CCADCore::editor::Tool::Line);
    assert(input.key("g"));
    assert(editor.snap());
    assert(input.key("g"));
    assert(!editor.snap());

    assert(editor.add_shape({CCADCore::editor::Kind::Line, {{0, 0}, {40, 0}}, 0}));
    assert(editor.shapes().size() == 1);

    const auto screen_pt = editor.world_to_screen({20, 0});
    assert(editor.select_at(screen_pt));
    assert(editor.selected() == 0);
    assert(editor.move_selected(10, -5));
    assert(std::abs(editor.shapes()[0].points[0].x - 10.0) < 1e-6);

    assert(input.key("z", true, false)); // undo
    assert(std::abs(editor.shapes()[0].points[0].x - 0.0) < 1e-6);
    assert(input.key("z", true, true)); // redo
    assert(std::abs(editor.shapes()[0].points[0].x - 10.0) < 1e-6);

    assert(editor.select_at(editor.world_to_screen({30, -5})));
    assert(editor.delete_selected());
    assert(editor.shapes().empty());

    const auto l1 = editor.add_layer();
    assert(l1 == 1);
    assert(editor.active_layer() == 1);
    assert(editor.set_layer(1, {true, true, "LockedLayer"}));
    assert(!editor.add_shape({CCADCore::editor::Kind::Point, {{5, 5}}, 1}));

    MockBackend backend;
    editor.render(backend, 800, 600);
    assert(backend.frames == 1 && backend.lines > 0);

    std::cout << "Editor adapter and input tests passed\n";
    return 0;
}
