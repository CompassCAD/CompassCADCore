#pragma once

#include <iosfwd>

namespace CCADCore {
class Engine;
void save_drawing(const Engine &engine, std::ostream &output);
void load_drawing(Engine &engine, std::istream &input);

namespace editor {
class Editor;

// Versioned, UTF-8 CompassCAD drawing interchange. Stream or format
// errors throw std::runtime_error. Invalid input leaves the drawing intact.
void save_drawing(const Editor &editor, std::ostream &output);
void load_drawing(Editor &editor, std::istream &input);
} // namespace editor
} // namespace CCADCore
