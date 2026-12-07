#include "CCADCore/drawing_io.hpp"
#include "CCADCore/core.hpp"
#include "CCADCore/editor.hpp"

#include <istream>
#include <iterator>
#include <ostream>
#include <stdexcept>
#include <string>

namespace CCADCore {

void save_drawing(const Engine &engine, std::ostream &output) {
    if (!output)
        throw std::runtime_error("Output stream is not writable");
    const std::string data = engine.logic().snapshot();
    output.write(data.data(), static_cast<std::streamsize>(data.size()));
    if (!output)
        throw std::runtime_error("Failed to write drawing");
}

void load_drawing(Engine &engine, std::istream &input) {
    if (!input)
        throw std::runtime_error("Input stream is not readable");
    std::string content((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    if (input.bad())
        throw std::runtime_error("Failed to read drawing");
    if (!engine.open_document_json(content))
        throw std::runtime_error("Invalid CompassCAD drawing format");
}

namespace editor {

void save_drawing(const Editor &editor, std::ostream &output) {
    CCADCore::save_drawing(editor.engine(), output);
}

void load_drawing(Editor &editor, std::istream &input) {
    Engine &eng = const_cast<Engine &>(editor.engine());
    CCADCore::load_drawing(eng, input);
}

} // namespace editor
} // namespace CCADCore
