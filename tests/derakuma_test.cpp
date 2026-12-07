#include <CCADCore/derakuma.hpp>
#include <cassert>
#include <cmath>
#include <iostream>
struct Backend : CCADCore::Backend {
    int lines = 0;
    void begin_frame(int, int, CCADCore::Color) override {}
    void draw_line(CCADCore::Point, CCADCore::Point, CCADCore::Color, float) override { ++lines; }
    void end_frame() override {}
};
int main() {
    auto font = CCADCore::DerakumaFont::load_file("assets/fonts/newstroke.bene");
    assert(font.metadata().name == "NewStroke Bene");
    assert(font.find_glyph(U'A'));
    assert(font.advance(U'A') > 0);
    Backend backend;
    font.draw_text(backend, "Hello 世界", {0, 30}, 2, {1, 1, 1, 1}, 1);
    assert(backend.lines > 10);
    auto arc = CCADCore::DerakumaFont::parse(
        "[format]\nformat_version=1.0.0\n---\n[0041]\n0,0,9;2,0\n[0042]\n@0041\n~2\n");
    assert(arc.find_glyph(U'A')->polylines[0].size() == 19);
    assert(arc.find_glyph(U'B')->whitespace == 2);
    bool failed = false;
    try {
        CCADCore::DerakumaFont::parse(
            "[format]\nformat_version=1.0.0\n---\n[0041]\n@0042\n[0042]\n@0041\n");
    } catch (...) {
        failed = true;
    }
    assert(failed);
    std::cout << "font and arc tests passed\n";
}
