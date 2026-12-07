#pragma once
#include <CCADCore/core.hpp>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace CCADCore {
// Derakuma 0.9.3-compatible FontoBene stroke fonts. Text is UTF-8.
class DerakumaFont {
  public:
    struct Glyph {
        std::vector<std::vector<Point>> polylines;
        double whitespace = 0, min_x = 0, max_x = 0;
    };
    struct Metadata {
        std::string name, id, format_version;
        double letter_spacing = 0, line_spacing = 9;
        std::optional<double> monospace_width;
    };
    static DerakumaFont parse(const std::string &bene_utf8);
    static DerakumaFont load_file(const std::string &path);
    const Metadata &metadata() const { return metadata_; }
    const Glyph *find_glyph(char32_t codepoint) const;
    double advance(char32_t codepoint) const;
    // Origin is the baseline of the first line in viewport coordinates.
    // Font y increases upward; viewport y increases downward.
    void draw_text(Backend &, const std::string &utf8, Point origin, double scale, Color,
                   float stroke_width) const;

  private:
    Metadata metadata_;
    std::map<char32_t, Glyph> glyphs_;
};
} // namespace CCADCore
