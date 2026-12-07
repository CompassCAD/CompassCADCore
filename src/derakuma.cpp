// Port of Derakuma 0.9.3; see third_party/derakuma/LICENSE and NOTICE.
#include <CCADCore/derakuma.hpp>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <functional>
#include <iterator>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <unordered_set>

namespace CCADCore {
namespace {
struct RawPoint {
    double x, y, bulge;
};
struct Instruction {
    enum Kind { Line, Reference, Space } kind;
    std::vector<RawPoint> line;
    char32_t ref = 0;
    double space = 0;
};
using RawGlyph = std::vector<Instruction>;
std::string trim(std::string s) {
    const auto a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
std::vector<std::string> split(const std::string &s, char delimiter) {
    std::vector<std::string> out;
    std::istringstream in(s);
    std::string part;
    while (std::getline(in, part, delimiter))
        out.push_back(trim(part));
    return out;
}
double number(const std::string &s) {
    static const std::regex re(R"(-?(?:\d+\.?\d*|\.\d+))");
    if (!std::regex_match(s, re))
        throw std::runtime_error("Invalid FontoBene number: " + s);
    double n = std::stod(s);
    if (!std::isfinite(n))
        throw std::runtime_error("Non-finite FontoBene number");
    return n;
}
char32_t hex(const std::string &s) {
    if (s.size() < 4 || s.size() > 6 ||
        s.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos)
        throw std::runtime_error("Invalid FontoBene codepoint: " + s);
    return static_cast<char32_t>(std::stoul(s, nullptr, 16));
}
void append_arc(std::vector<Point> &out, RawPoint a, RawPoint b) {
    constexpr double pi = 3.14159265358979323846;
    double theta = a.bulge * pi / 9, dx = b.x - a.x, dy = b.y - a.y, chord = std::hypot(dx, dy);
    if (std::abs(theta) < 1e-9 || chord < 1e-9) {
        out.push_back({b.x, b.y});
        return;
    }
    if (std::abs(a.bulge) > 9)
        throw std::runtime_error("FontoBene bulge outside [-9, 9]");
    double half = theta / 2, offset = chord / (2 * std::sin(half)) * std::cos(half),
           cx = (a.x + b.x) / 2 - dy / chord * offset, cy = (a.y + b.y) / 2 + dx / chord * offset;
    double radius = std::hypot(a.x - cx, a.y - cy), angle = std::atan2(a.y - cy, a.x - cx);
    int count = std::max(2, static_cast<int>(std::ceil(std::abs(theta) / (pi / 18))));
    for (int i = 1; i < count; ++i) {
        double t = angle + theta * i / count;
        out.push_back({cx + radius * std::cos(t), cy + radius * std::sin(t)});
    }
    out.push_back({b.x, b.y});
}
std::vector<char32_t> utf8(const std::string &text) {
    std::vector<char32_t> out;
    for (size_t i = 0; i < text.size();) {
        unsigned char c = text[i++];
        char32_t cp = 0;
        int n = 0;
        if (c < 0x80)
            cp = c;
        else if (c >= 0xc2 && c <= 0xdf) {
            cp = c & 31;
            n = 1;
        } else if (c >= 0xe0 && c <= 0xef) {
            cp = c & 15;
            n = 2;
        } else if (c >= 0xf0 && c <= 0xf4) {
            cp = c & 7;
            n = 3;
        } else {
            out.push_back(0xfffd);
            continue;
        }
        size_t start = i;
        bool valid = i + static_cast<size_t>(n) <= text.size();
        for (int j = 0; valid && j < n; ++j) {
            unsigned char v = text[i++];
            if ((v & 0xc0) != 0x80) {
                valid = false;
                break;
            }
            cp = (cp << 6) | (v & 63);
        }
        if (!valid || (n == 2 && cp < 0x800) || (n == 3 && cp < 0x10000) || cp > 0x10ffff ||
            (cp >= 0xd800 && cp <= 0xdfff)) {
            out.push_back(0xfffd);
            i = start;
        } else
            out.push_back(cp);
    }
    return out;
}
bool whitespace(char32_t c) {
    return c == 0x20 || (c >= 9 && c <= 13) || c == 0xa0 || c == 0x1680 ||
           (c >= 0x2000 && c <= 0x200a) || c == 0x2028 || c == 0x2029 || c == 0x202f ||
           c == 0x205f || c == 0x3000 || c == 0xfeff;
}
} // namespace
DerakumaFont DerakumaFont::parse(const std::string &raw) {
    DerakumaFont font;
    std::map<char32_t, RawGlyph> parsed;
    const std::string content = raw.compare(0, 3, "\xef\xbb\xbf") == 0 ? raw.substr(3) : raw;
    std::istringstream input(content);
    std::string line, section;
    bool separator = false, any_header = false, has_current = false;
    char32_t current = 0;
    while (std::getline(input, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#')
            continue;
        if (!separator) {
            if (line == "---") {
                separator = true;
                continue;
            }
            if (line.front() == '[' && line.back() == ']') {
                section = trim(line.substr(1, line.size() - 2));
                continue;
            }
            auto eq = line.find('=');
            if (eq == std::string::npos || section.empty())
                continue;
            any_header = true;
            auto key = section + "." + trim(line.substr(0, eq)), value = trim(line.substr(eq + 1));
            if (key == "format.format_version")
                font.metadata_.format_version = value;
            else if (key == "font.name")
                font.metadata_.name = value;
            else if (key == "font.id")
                font.metadata_.id = value;
            else if (key == "font.letter_spacing")
                font.metadata_.letter_spacing = number(value);
            else if (key == "font.line_spacing")
                font.metadata_.line_spacing = number(value);
            else if (key == "font.monospace_width")
                font.metadata_.monospace_width = number(value);
            continue;
        }
        if (line[0] == '[') {
            auto close = line.find(']');
            if (close != std::string::npos) {
                current = hex(line.substr(1, close - 1));
                parsed[current] = {};
                has_current = true;
                continue;
            }
        }
        if (!has_current)
            continue;
        if (line[0] == '@') {
            Instruction in;
            in.kind = Instruction::Reference;
            in.ref = hex(trim(line.substr(1)));
            parsed[current].push_back(in);
            continue;
        }
        if (line[0] == '~') {
            Instruction in;
            in.kind = Instruction::Space;
            in.space = number(trim(line.substr(1)));
            parsed[current].push_back(in);
            continue;
        }
        Instruction in;
        in.kind = Instruction::Line;
        for (const auto &token : split(line, ';')) {
            if (token.empty())
                continue;
            auto p = split(token, ',');
            if (p.size() < 2)
                throw std::runtime_error("Invalid FontoBene point");
            in.line.push_back(
                {number(p[0]), number(p[1]), p.size() > 2 && !p[2].empty() ? number(p[2]) : 0});
        }
        if (!in.line.empty())
            parsed[current].push_back(std::move(in));
    }
    if (!separator)
        throw std::runtime_error("Missing FontoBene separator");
    if ((any_header || !parsed.empty()) && font.metadata_.format_version.empty())
        throw std::runtime_error("Missing FontoBene format_version");
    if (!font.metadata_.format_version.empty() &&
        !std::regex_match(font.metadata_.format_version, std::regex(R"(\d+\.\d+\.\d+)")))
        throw std::runtime_error("Invalid FontoBene format_version");
    std::unordered_set<char32_t> visiting;
    std::function<const Glyph &(char32_t)> resolve = [&](char32_t cp) -> const Glyph & {
        auto cached = font.glyphs_.find(cp);
        if (cached != font.glyphs_.end())
            return cached->second;
        auto it = parsed.find(cp);
        if (it == parsed.end())
            throw std::runtime_error("Unknown FontoBene reference");
        if (!visiting.insert(cp).second)
            throw std::runtime_error("Circular FontoBene reference");
        Glyph g;
        for (const auto &in : it->second) {
            if (in.kind == Instruction::Space)
                g.whitespace = in.space;
            else if (in.kind == Instruction::Reference) {
                const auto &ref = resolve(in.ref);
                g.polylines.insert(g.polylines.end(), ref.polylines.begin(), ref.polylines.end());
                g.whitespace = ref.whitespace;
            } else {
                std::vector<Point> path;
                path.push_back({in.line[0].x, in.line[0].y});
                for (size_t j = 1; j < in.line.size(); ++j) {
                    if (in.line[j - 1].bulge)
                        append_arc(path, in.line[j - 1], in.line[j]);
                    else
                        path.push_back({in.line[j].x, in.line[j].y});
                }
                g.polylines.push_back(std::move(path));
            }
        }
        bool first = true;
        for (const auto &path : g.polylines)
            for (auto p : path) {
                if (first) {
                    g.min_x = g.max_x = p.x;
                    first = false;
                } else {
                    g.min_x = std::min(g.min_x, p.x);
                    g.max_x = std::max(g.max_x, p.x);
                }
            }
        visiting.erase(cp);
        return font.glyphs_.emplace(cp, std::move(g)).first->second;
    };
    for (const auto &item : parsed)
        resolve(item.first);
    return font;
}
DerakumaFont DerakumaFont::load_file(const std::string &path) {
    std::ifstream in(path, std::ios::binary);
    if (!in)
        throw std::runtime_error("Cannot open font: " + path);
    return parse(std::string(std::istreambuf_iterator<char>(in), {}));
}
const DerakumaFont::Glyph *DerakumaFont::find_glyph(char32_t cp) const {
    auto it = glyphs_.find(cp);
    if (it != glyphs_.end())
        return &it->second;
    if (whitespace(cp))
        return nullptr;
    it = glyphs_.find(0xfffd);
    return it == glyphs_.end() ? nullptr : &it->second;
}
double DerakumaFont::advance(char32_t cp) const {
    const auto *g = find_glyph(cp);
    if (!g && whitespace(cp))
        return metadata_.monospace_width.value_or(
                   (metadata_.line_spacing > 0 ? metadata_.line_spacing : 9) * .5) +
               metadata_.letter_spacing;
    double fallback = (metadata_.line_spacing > 0 ? metadata_.line_spacing : 9) * .6;
    double max_x = g ? std::max(g->max_x, 0.0) : fallback * .9;
    return metadata_.monospace_width.value_or(max_x) + (g ? g->whitespace : 0) +
           metadata_.letter_spacing;
}
void DerakumaFont::draw_text(Backend &backend, const std::string &text, Point origin, double scale,
                             Color color, float width) const {
    double x = origin.x, y = origin.y;
    auto chars = utf8(text);
    for (size_t i = 0; i < chars.size(); ++i) {
        char32_t cp = chars[i];
        if (cp == '\r' || cp == '\n') {
            if (cp == '\r' && i + 1 < chars.size() && chars[i + 1] == '\n')
                ++i;
            x = origin.x;
            y += metadata_.line_spacing * scale;
            continue;
        }
        auto *g = find_glyph(cp);
        Glyph fallback;
        if (!g && !whitespace(cp)) {
            double h = metadata_.line_spacing > 0 ? metadata_.line_spacing : 9,
                   w = metadata_.monospace_width.value_or(h * .6), inset = std::min(w, h) * .1,
                   x0 = inset, x1 = std::max(w - inset, x0 + .001), y0 = inset,
                   y1 = std::max(h - inset, y0 + .001);
            fallback.polylines = {{{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}, {x0, y0}},
                                  {{x0, y0}, {x1, y1}},
                                  {{x0, y1}, {x1, y0}}};
            g = &fallback;
        }
        if (g)
            for (const auto &path : g->polylines)
                for (size_t j = 1; j < path.size(); ++j)
                    backend.draw_line({x + path[j - 1].x * scale, y - path[j - 1].y * scale},
                                      {x + path[j].x * scale, y - path[j].y * scale}, color, width);
        x += advance(cp) * scale;
    }
}
} // namespace CCADCore
