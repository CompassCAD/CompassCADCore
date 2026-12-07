#include <CCADCore/annotations.hpp>
#include <CCADCore/derakuma.hpp>
#include <CCADCore/editor.hpp>

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>

namespace CCADCore::editor {
namespace {
const DerakumaFont& drawing_font() {
    static const auto font = DerakumaFont::parse(
#include "editor_font.inc"
    );
    return font;
}
}

void draw_annotation(Backend& backend, const Shape& shape, Point a, Point b,
                     double zoom, Color color) {
    const auto& font = drawing_font();
    if (shape.kind == Kind::Text) {
        const auto height = std::abs(a.y - b.y);
        const auto left = std::min(a.x, b.x);
        const auto bottom = std::max(a.y, b.y);
        font.draw_text(backend, shape.text, {left, bottom}, height / 9.0, color, 1.25f);
        return;
    }
    const double dx = b.x - a.x, dy = b.y - a.y;
    const double length = std::hypot(dx, dy);
    if (length == 0 || zoom <= 0) return;
    const Point tangent{dx / length, dy / length};
    const Point normal{-tangent.y, tangent.x};
    auto offset = [&](Point p, double along, double across) -> Point {
        return {p.x + along * tangent.x + across * normal.x,
                p.y + along * tangent.y + across * normal.y};
    };
    backend.draw_line(a, b, color, 1);
    const double tip = std::min(8.0, length * .2);
    for (double side : {-1., 1.}) {
        backend.draw_line(a, offset(a, tip, side * tip * .35), color, 1);
        backend.draw_line(b, offset(b, -tip, side * tip * .35), color, 1);
    }
    std::ostringstream value;
    value.imbue(std::locale::classic());
    value << std::setprecision(6) << length / zoom;
    const auto label = value.str();
    double width = 0;
    for (unsigned char c : label) width += font.advance(c);
    font.draw_text(backend, label, {(a.x + b.x - width) * .5, (a.y + b.y) * .5 - 5},
                   1, color, 1.25f);
}
}
