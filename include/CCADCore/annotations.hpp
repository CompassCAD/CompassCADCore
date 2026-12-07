#pragma once

#include <CCADCore/core.hpp>

namespace CCADCore::editor {
struct Shape;
void draw_annotation(Backend& backend, const Shape& shape, Point first_screen,
                     Point second_screen, double zoom, Color color);
}
