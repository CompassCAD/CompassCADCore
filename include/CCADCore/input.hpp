#pragma once

#include <CCADCore/editor.hpp>
#include <string_view>

namespace CCADCore::editor {
enum class Button { Primary, Middle, Secondary };
enum class PointerPhase { Down, Move, Up, Cancel };

// Toolkit-neutral input for a single drawing surface. Screen positions use
// framebuffer pixels. The host owns pointer capture and forwards focus loss as Cancel.
class Input {
public:
    explicit Input(Editor& editor) : editor_(editor) {}
    bool pointer(PointerPhase phase, Point screen, Button button = Button::Primary);
    void scroll(Point screen, double delta);
    // command is Ctrl on Linux/Windows or Command on macOS. Returns true when handled.
    bool key(std::string_view key, bool command = false, bool shift = false);

private:
    Editor& editor_;
    bool panning_ = false;
    Point previous_{};
};
}
