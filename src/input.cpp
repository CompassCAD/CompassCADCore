#include <CCADCore/input.hpp>
#include <cmath>

namespace CCADCore::editor {
bool Input::pointer(PointerPhase phase, Point screen, Button button) {
    if (phase == PointerPhase::Cancel) {
        panning_ = false;
        editor_.key_down(Key::Escape);
        return true;
    }
    if (!std::isfinite(screen.x) || !std::isfinite(screen.y)) return false;
    if (phase == PointerPhase::Down && button == Button::Middle) {
        panning_ = true;
        previous_ = screen;
        return true;
    }
    if (panning_) {
        if (phase == PointerPhase::Move || (phase == PointerPhase::Up && button == Button::Middle)) {
            auto camera = editor_.camera();
            camera.pan.x += (screen.x - previous_.x) / camera.zoom;
            camera.pan.y += (screen.y - previous_.y) / camera.zoom;
            editor_.set_camera(camera);
            previous_ = screen;
            if (phase == PointerPhase::Up) panning_ = false;
        }
        return true;
    }
    if (button == Button::Secondary && phase == PointerPhase::Down) {
        editor_.key_down(Key::Escape);
        return true;
    }
    if (button != Button::Primary && phase != PointerPhase::Move) return false;
    switch (phase) {
        case PointerPhase::Down: editor_.pointer_down(screen.x, screen.y); break;
        case PointerPhase::Move: editor_.pointer_move(screen.x, screen.y); break;
        case PointerPhase::Up: editor_.pointer_up(screen.x, screen.y); break;
        default: return false;
    }
    return true;
}

void Input::scroll(Point screen, double delta) {
    if (std::isfinite(screen.x) && std::isfinite(screen.y) && std::isfinite(delta))
        editor_.wheel(screen.x, screen.y, delta);
}

bool Input::key(std::string_view name, bool command, bool shift) {
    char letter = name.size() == 1 ? name[0] : 0;
    if (letter >= 'A' && letter <= 'Z') letter += 'a' - 'A';
    if (command) {
        if (letter == 'z') editor_.key_down(shift ? Key::Redo : Key::Undo);
        else if (letter == 'y') editor_.key_down(Key::Redo);
        else return false;
        return true;
    }
    if (name == "Escape") return pointer(PointerPhase::Cancel, {});
    if (name == "Delete" || name == "Backspace") editor_.key_down(Key::Delete);
    else if (name == "Enter" || name == "Return") editor_.key_down(Key::Enter);
    else {
        switch (letter) {
            case 'v': editor_.set_tool(Tool::Select); break;
            case 'p': editor_.set_tool(Tool::Point); break;
            case 'l': editor_.set_tool(Tool::Line); break;
            case 'r': editor_.set_tool(Tool::Rectangle); break;
            case 'c': editor_.set_tool(Tool::Circle); break;
            case 'a': editor_.set_tool(Tool::Arc); break;
            case 'w': editor_.set_tool(Tool::Polyline); break;
            case 'f': editor_.set_tool(Tool::Polygon); break;
            case 'd': editor_.set_tool(Tool::Dimension); break;
            case 't': editor_.set_tool(Tool::Text); break;
            case 'h': editor_.set_tool(Tool::Pan); break;
            case 'g': editor_.set_snap(!editor_.snap(), editor_.snap_spacing()); break;
            default: return false;
        }
    }
    return true;
}
}
