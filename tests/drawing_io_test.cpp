#include "CCADCore/core.hpp"
#include "CCADCore/drawing_io.hpp"
#include "CCADCore/editor.hpp"

#include <cassert>
#include <cmath>
#include <iostream>
#include <sstream>
#include <stdexcept>

int main() {
    CCADCore::Engine src;
    src.startup();
    const std::string layer = src.add_layer("Guides");
    assert(!layer.empty());
    assert(src.add_component(CCADCore::Component::make_line(10, 20, 30, 40)));
    assert(src.add_component(CCADCore::Component::make_circle(0, 0, 25, 0)));
    assert(src.add_component(CCADCore::Component::make_arc(0, 0, 10, 0, 0, 10)));
    assert(src.add_component(CCADCore::Component::make_label(5, -5, "Plan A", 16)));
    assert(src.add_component(CCADCore::Component::make_measure(0, 0, 100, 0)));

    std::ostringstream out;
    CCADCore::save_drawing(src, out);
    assert(!out.str().empty());

    CCADCore::Engine dst;
    dst.startup();
    std::istringstream in(out.str());
    CCADCore::load_drawing(dst, in);
    assert(dst.logic().components.size() == 5);
    assert(dst.logic().layers.items.size() == 2);
    assert(dst.logic().layers.items[1].name == "Guides");
    assert(dst.logic().components[3].text == "Plan A");

    // Invalid JSON must throw and leave drawing intact.
    bool threw = false;
    try {
        std::istringstream bad("{not valid json");
        CCADCore::load_drawing(dst, bad);
    } catch (const std::runtime_error &) {
        threw = true;
    }
    assert(threw);
    assert(dst.logic().components.size() == 5);

    // Editor wrapper round-trip.
    CCADCore::editor::Editor ed;
    assert(ed.add_shape({CCADCore::editor::Kind::Rectangle, {{1, 2}, {3, 4}}, 0}));
    std::ostringstream ed_out;
    CCADCore::editor::save_drawing(ed, ed_out);

    CCADCore::editor::Editor ed2;
    std::istringstream ed_in(ed_out.str());
    CCADCore::editor::load_drawing(ed2, ed_in);
    assert(ed2.shapes().size() == 1);
    assert(std::abs(ed2.shapes()[0].points[1].x - 3.0) < 1e-6);

    std::cout << "Drawing IO tests passed\n";
    return 0;
}
