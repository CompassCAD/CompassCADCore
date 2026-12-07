#include "CCADCore/logic.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <locale>
#include <map>
#include <sstream>
#include <stdexcept>
#include <unordered_map>
#include <variant>

namespace CCADCore {
namespace {

std::string trim(const std::string &s) {
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
        return {};
    const auto last = s.find_last_not_of(" \t\r\n");
    return s.substr(first, last - first + 1);
}

std::string to_lower(std::string s) {
    for (char &ch : s)
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return s;
}

bool is_finite_point(Point p) { return std::isfinite(p.x) && std::isfinite(p.y); }

// Minimal strict JSON DOM + parser + serializer (no external dependencies).
struct JsonValue;
using JsonArray = std::vector<JsonValue>;
using JsonObject = std::map<std::string, JsonValue>;

struct JsonValue {
    using Storage = std::variant<std::nullptr_t, bool, double, std::string, JsonArray, JsonObject>;
    Storage data{nullptr};

    bool is_null() const { return std::holds_alternative<std::nullptr_t>(data); }
    bool is_bool() const { return std::holds_alternative<bool>(data); }
    bool is_number() const { return std::holds_alternative<double>(data); }
    bool is_string() const { return std::holds_alternative<std::string>(data); }
    bool is_array() const { return std::holds_alternative<JsonArray>(data); }
    bool is_object() const { return std::holds_alternative<JsonObject>(data); }

    bool as_bool(bool def = false) const {
        return is_bool() ? std::get<bool>(data) : def;
    }
    double as_number(double def = 0.0) const {
        return is_number() ? std::get<double>(data) : def;
    }
    const std::string &as_string() const { return std::get<std::string>(data); }
    const JsonArray &as_array() const { return std::get<JsonArray>(data); }
    const JsonObject &as_object() const { return std::get<JsonObject>(data); }
};

class JsonParser {
  public:
    explicit JsonParser(const std::string &src) : src_(src) {}

    JsonValue parse() {
        skip_ws();
        JsonValue val = parse_value();
        skip_ws();
        if (pos_ != src_.size())
            throw std::runtime_error("Trailing characters in JSON");
        return val;
    }

  private:
    const std::string &src_;
    std::size_t pos_ = 0;

    void skip_ws() {
        while (pos_ < src_.size() &&
               (src_[pos_] == ' ' || src_[pos_] == '\t' || src_[pos_] == '\n' ||
                src_[pos_] == '\r')) {
            ++pos_;
        }
    }

    char peek() const {
        if (pos_ >= src_.size())
            throw std::runtime_error("Unexpected end of JSON");
        return src_[pos_];
    }

    char get() {
        char c = peek();
        ++pos_;
        return c;
    }

    bool match(const char *lit) {
        std::size_t n = 0;
        while (lit[n]) {
            if (pos_ + n >= src_.size() || src_[pos_ + n] != lit[n])
                return false;
            ++n;
        }
        pos_ += n;
        return true;
    }

    static void append_utf8(std::string &out, uint32_t cp) {
        if (cp <= 0x7F) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FF) {
            out.push_back(static_cast<char>(0xC0 | ((cp >> 6) & 0x1F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0xFFFF) {
            out.push_back(static_cast<char>(0xE0 | ((cp >> 12) & 0x0F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0x10FFFF) {
            out.push_back(static_cast<char>(0xF0 | ((cp >> 18) & 0x07)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }

    uint32_t parse_hex4() {
        if (pos_ + 4 > src_.size())
            throw std::runtime_error("Incomplete unicode escape");
        uint32_t val = 0;
        for (int i = 0; i < 4; ++i) {
            char c = get();
            val <<= 4;
            if (c >= '0' && c <= '9')
                val |= static_cast<uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f')
                val |= static_cast<uint32_t>(10 + c - 'a');
            else if (c >= 'A' && c <= 'F')
                val |= static_cast<uint32_t>(10 + c - 'A');
            else
                throw std::runtime_error("Invalid unicode escape");
        }
        return val;
    }

    std::string parse_string() {
        if (get() != '"')
            throw std::runtime_error("Expected '\"'");
        std::string out;
        while (pos_ < src_.size()) {
            char c = get();
            if (c == '"')
                return out;
            if (static_cast<unsigned char>(c) < 0x20)
                throw std::runtime_error("Control character in JSON string");
            if (c == '\\') {
                char e = get();
                switch (e) {
                case '"':
                case '\\':
                case '/':
                    out.push_back(e);
                    break;
                case 'b':
                    out.push_back('\b');
                    break;
                case 'f':
                    out.push_back('\f');
                    break;
                case 'n':
                    out.push_back('\n');
                    break;
                case 'r':
                    out.push_back('\r');
                    break;
                case 't':
                    out.push_back('\t');
                    break;
                case 'u': {
                    uint32_t cp = parse_hex4();
                    if (cp >= 0xD800 && cp <= 0xDBFF && pos_ + 2 <= src_.size() &&
                        src_[pos_] == '\\' && src_[pos_ + 1] == 'u') {
                        pos_ += 2;
                        uint32_t lo = parse_hex4();
                        if (lo >= 0xDC00 && lo <= 0xDFFF)
                            cp = 0x10000 + (((cp - 0xD800) << 10) | (lo - 0xDC00));
                    }
                    append_utf8(out, cp);
                    break;
                }
                default:
                    throw std::runtime_error("Invalid escape sequence");
                }
            } else {
                out.push_back(c);
            }
        }
        throw std::runtime_error("Unterminated string");
    }

    double parse_number() {
        const std::size_t start = pos_;
        if (src_[pos_] == '-')
            ++pos_;
        if (pos_ >= src_.size() || !std::isdigit(static_cast<unsigned char>(src_[pos_])))
            throw std::runtime_error("Invalid JSON number");
        if (src_[pos_] == '0') {
            ++pos_;
        } else {
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_])))
                ++pos_;
        }
        if (pos_ < src_.size() && src_[pos_] == '.') {
            ++pos_;
            if (pos_ >= src_.size() || !std::isdigit(static_cast<unsigned char>(src_[pos_])))
                throw std::runtime_error("Invalid JSON fraction");
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_])))
                ++pos_;
        }
        if (pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-'))
                ++pos_;
            if (pos_ >= src_.size() || !std::isdigit(static_cast<unsigned char>(src_[pos_])))
                throw std::runtime_error("Invalid JSON exponent");
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_])))
                ++pos_;
        }
        const std::string token = src_.substr(start, pos_ - start);
        std::istringstream iss(token);
        iss.imbue(std::locale::classic());
        double v = 0.0;
        if (!(iss >> v) || !std::isfinite(v))
            throw std::runtime_error("Non-finite JSON number");
        return v;
    }

    JsonValue parse_value() {
        skip_ws();
        char c = peek();
        if (c == '"')
            return JsonValue{parse_string()};
        if (c == '{') {
            get();
            JsonObject obj;
            skip_ws();
            if (peek() == '}') {
                get();
                return JsonValue{std::move(obj)};
            }
            while (true) {
                skip_ws();
                std::string key = parse_string();
                skip_ws();
                if (get() != ':')
                    throw std::runtime_error("Expected ':'");
                obj[std::move(key)] = parse_value();
                skip_ws();
                char next = get();
                if (next == '}')
                    break;
                if (next != ',')
                    throw std::runtime_error("Expected ',' or '}'");
            }
            return JsonValue{std::move(obj)};
        }
        if (c == '[') {
            get();
            JsonArray arr;
            skip_ws();
            if (peek() == ']') {
                get();
                return JsonValue{std::move(arr)};
            }
            while (true) {
                arr.push_back(parse_value());
                skip_ws();
                char next = get();
                if (next == ']')
                    break;
                if (next != ',')
                    throw std::runtime_error("Expected ',' or ']'");
            }
            return JsonValue{std::move(arr)};
        }
        if (match("true"))
            return JsonValue{true};
        if (match("false"))
            return JsonValue{false};
        if (match("null"))
            return JsonValue{nullptr};
        return JsonValue{parse_number()};
    }
};

void write_json_string(std::ostringstream &out, const std::string &s) {
    out << '"';
    for (unsigned char c : s) {
        switch (c) {
        case '"':
            out << "\\\"";
            break;
        case '\\':
            out << "\\\\";
            break;
        case '\b':
            out << "\\b";
            break;
        case '\f':
            out << "\\f";
            break;
        case '\n':
            out << "\\n";
            break;
        case '\r':
            out << "\\r";
            break;
        case '\t':
            out << "\\t";
            break;
        default:
            if (c < 0x20) {
                char buf[8];
                std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                out << buf;
            } else {
                out << static_cast<char>(c);
            }
        }
    }
    out << '"';
}

void write_json_number(std::ostringstream &out, double v) {
    if (!std::isfinite(v))
        out << '0';
    else if (v == 0.0)
        out << '0';
    else
        out << std::setprecision(15) << v;
}

void write_component_json(std::ostringstream &out, const Component &c) {
    out << '{';
    out << "\"type\":" << static_cast<int>(c.type);
    out << ",\"active\":" << (c.active ? "true" : "false");
    out << ",\"color\":";
    write_json_string(out, format_hex_color(c.color));
    out << ",\"radius\":";
    write_json_number(out, c.radius);
    out << ",\"opacity\":";
    write_json_number(out, c.opacity);
    out << ",\"rotation\":";
    write_json_number(out, c.rotation);
    out << ",\"name\":";
    write_json_string(out, c.name);
    if (!c.layer_id.empty() && c.layer_id != kDefaultLayerId) {
        out << ",\"layerId\":";
        write_json_string(out, c.layer_id);
    }
    if (!c.group_id.empty()) {
        out << ",\"groupId\":";
        write_json_string(out, c.group_id);
    }
    if (!c.group_name.empty()) {
        out << ",\"groupName\":";
        write_json_string(out, c.group_name);
    }
    switch (c.type) {
    case ComponentType::Point:
        out << ",\"x\":";
        write_json_number(out, c.x);
        out << ",\"y\":";
        write_json_number(out, c.y);
        break;
    case ComponentType::Label:
        out << ",\"x\":";
        write_json_number(out, c.x);
        out << ",\"y\":";
        write_json_number(out, c.y);
        out << ",\"text\":";
        write_json_string(out, c.text);
        out << ",\"fontSize\":";
        write_json_number(out, c.font_size);
        break;
    case ComponentType::Picture:
        out << ",\"x\":";
        write_json_number(out, c.x);
        out << ",\"y\":";
        write_json_number(out, c.y);
        out << ",\"pictureSource\":";
        write_json_string(out, c.picture_source);
        out << ",\"imageScale\":";
        write_json_number(out, c.image_scale);
        break;
    case ComponentType::Line:
    case ComponentType::Circle:
    case ComponentType::Rectangle:
    case ComponentType::Measure:
    case ComponentType::BoundBox:
        out << ",\"x1\":";
        write_json_number(out, c.x1);
        out << ",\"y1\":";
        write_json_number(out, c.y1);
        out << ",\"x2\":";
        write_json_number(out, c.x2);
        out << ",\"y2\":";
        write_json_number(out, c.y2);
        if (c.type == ComponentType::Line && c.fixed_length.has_value() && *c.fixed_length > 0.0) {
            out << ",\"fixedLength\":";
            write_json_number(out, *c.fixed_length);
        }
        break;
    case ComponentType::Arc:
        out << ",\"x1\":";
        write_json_number(out, c.x1);
        out << ",\"y1\":";
        write_json_number(out, c.y1);
        out << ",\"x2\":";
        write_json_number(out, c.x2);
        out << ",\"y2\":";
        write_json_number(out, c.y2);
        out << ",\"x3\":";
        write_json_number(out, c.x3);
        out << ",\"y3\":";
        write_json_number(out, c.y3);
        break;
    case ComponentType::Polygon:
        out << ",\"vectors\":[";
        for (std::size_t i = 0; i < c.vectors.size(); ++i) {
            if (i > 0)
                out << ',';
            out << "{\"x\":";
            write_json_number(out, c.vectors[i].x);
            out << ",\"y\":";
            write_json_number(out, c.vectors[i].y);
            out << '}';
        }
        out << "],\"strokeColor\":";
        write_json_string(out, format_hex_color(c.stroke_color));
        out << ",\"enableStroke\":" << (c.enable_stroke ? "true" : "false");
        break;
    case ComponentType::Shape:
        out << ",\"x\":";
        write_json_number(out, c.x);
        out << ",\"y\":";
        write_json_number(out, c.y);
        out << ",\"components\":[";
        for (std::size_t i = 0; i < c.children.size(); ++i) {
            if (i > 0)
                out << ',';
            write_component_json(out, c.children[i]);
        }
        out << ']';
        break;
    default:
        break;
    }
    out << '}';
}

void write_layers_json(std::ostringstream &out, const DrawingLayers &layers) {
    out << "{\"items\":[";
    for (std::size_t i = 0; i < layers.items.size(); ++i) {
        if (i > 0)
            out << ',';
        const auto &l = layers.items[i];
        out << "{\"id\":";
        write_json_string(out, l.id);
        out << ",\"name\":";
        write_json_string(out, l.name);
        out << ",\"visible\":" << (l.visible ? "true" : "false");
        out << ",\"locked\":" << (l.locked ? "true" : "false") << '}';
    }
    out << "],\"activeId\":";
    write_json_string(out, layers.active_id);
    out << '}';
}

const JsonValue *find_field(const JsonObject &obj, const std::string &key) {
    auto it = obj.find(key);
    return it == obj.end() ? nullptr : &it->second;
}

bool get_number(const JsonObject &obj, const std::string &key, double &out) {
    const auto *v = find_field(obj, key);
    if (!v || !v->is_number())
        return false;
    out = v->as_number();
    return std::isfinite(out);
}

bool parse_component_from_json(const JsonValue &val, Component &out, bool preserve_inactive,
                               bool &keep) {
    keep = false;
    if (!val.is_object())
        return false;
    const auto &obj = val.as_object();
    const auto *active_v = find_field(obj, "active");
    if (!active_v || !active_v->is_bool())
        return false;
    const bool active = active_v->as_bool();
    if (!preserve_inactive && !active)
        return true;

    double raw_type = 0.0;
    if (!get_number(obj, "type", raw_type))
        return false;
    const int type_int = static_cast<int>(raw_type);
    if (static_cast<double>(type_int) != raw_type)
        return false;

    const auto type = static_cast<ComponentType>(type_int);
    switch (type) {
    case ComponentType::Point: {
        double x, y;
        if (!get_number(obj, "x", x) || !get_number(obj, "y", y))
            return false;
        out = Component::make_point(x, y);
        break;
    }
    case ComponentType::Line:
    case ComponentType::Circle:
    case ComponentType::Rectangle:
    case ComponentType::Measure:
    case ComponentType::BoundBox: {
        double x1, y1, x2, y2;
        if (!get_number(obj, "x1", x1) || !get_number(obj, "y1", y1) ||
            !get_number(obj, "x2", x2) || !get_number(obj, "y2", y2))
            return false;
        if (type == ComponentType::Line) {
            out = Component::make_line(x1, y1, x2, y2);
            double fl = 0.0;
            if (get_number(obj, "fixedLength", fl) && fl > 0.0)
                out.fixed_length = fl;
        } else if (type == ComponentType::Circle) {
            out = Component::make_circle(x1, y1, x2, y2);
        } else if (type == ComponentType::Rectangle) {
            out = Component::make_rectangle(x1, y1, x2, y2);
        } else if (type == ComponentType::Measure) {
            out = Component::make_measure(x1, y1, x2, y2);
        } else {
            out = Component::make_bound_box(x1, y1, x2, y2);
        }
        break;
    }
    case ComponentType::Arc: {
        double x1, y1, x2, y2, x3, y3;
        if (!get_number(obj, "x1", x1) || !get_number(obj, "y1", y1) ||
            !get_number(obj, "x2", x2) || !get_number(obj, "y2", y2) ||
            !get_number(obj, "x3", x3) || !get_number(obj, "y3", y3))
            return false;
        out = Component::make_arc(x1, y1, x2, y2, x3, y3);
        break;
    }
    case ComponentType::Label: {
        double x, y, font_size;
        const auto *txt = find_field(obj, "text");
        if (!get_number(obj, "x", x) || !get_number(obj, "y", y) ||
            !get_number(obj, "fontSize", font_size) || !txt || !txt->is_string())
            return false;
        out = Component::make_label(x, y, txt->as_string(), font_size);
        break;
    }
    case ComponentType::Picture: {
        double x, y;
        const auto *src = find_field(obj, "pictureSource");
        if (!get_number(obj, "x", x) || !get_number(obj, "y", y) || !src || !src->is_string())
            return false;
        out = Component::make_picture(x, y, src->as_string());
        break;
    }
    case ComponentType::Polygon: {
        const auto *vecs = find_field(obj, "vectors");
        if (!vecs || !vecs->is_array())
            return false;
        std::vector<Point> pts;
        pts.reserve(vecs->as_array().size());
        for (const auto &pv : vecs->as_array()) {
            if (!pv.is_object())
                return false;
            double vx, vy;
            if (!get_number(pv.as_object(), "x", vx) || !get_number(pv.as_object(), "y", vy))
                return false;
            pts.push_back({vx, vy});
        }
        out = Component::make_polygon(std::move(pts));
        if (const auto *sc = find_field(obj, "strokeColor"); sc && sc->is_string())
            out.stroke_color = parse_hex_color(sc->as_string(), out.stroke_color);
        if (const auto *es = find_field(obj, "enableStroke"); es && es->is_bool())
            out.enable_stroke = es->as_bool();
        break;
    }
    case ComponentType::Shape: {
        double x, y;
        const auto *kids = find_field(obj, "components");
        if (!get_number(obj, "x", x) || !get_number(obj, "y", y) || !kids || !kids->is_array())
            return false;
        out = Component::make_shape(x, y);
        for (const auto &kv : kids->as_array()) {
            Component child;
            bool child_keep = false;
            if (!parse_component_from_json(kv, child, preserve_inactive, child_keep))
                return false;
            if (child_keep)
                out.children.push_back(std::move(child));
        }
        break;
    }
    default:
        return false;
    }

    out.active = active;
    if (const auto *col = find_field(obj, "color"); col && col->is_string())
        out.color = parse_hex_color(col->as_string(), out.color);
    if (double rad = 0.0; get_number(obj, "radius", rad) && rad >= 0.0)
        out.radius = rad;
    if (double op = 100.0; get_number(obj, "opacity", op))
        out.opacity = std::clamp(op, 0.0, 100.0);
    if (double rot = 0.0; get_number(obj, "rotation", rot))
        out.rotation = rot;
    if (const auto *nm = find_field(obj, "name"); nm && nm->is_string())
        out.name = nm->as_string();
    if (const auto *lid = find_field(obj, "layerId"); lid && lid->is_string())
        out.layer_id = lid->as_string();
    if (const auto *gid = find_field(obj, "groupId"); gid && gid->is_string())
        out.group_id = gid->as_string();
    if (const auto *gnm = find_field(obj, "groupName"); gnm && gnm->is_string())
        out.group_name = gnm->as_string();
    if (double iscale = 1.0; get_number(obj, "imageScale", iscale) && iscale > 0.0)
        out.image_scale = iscale;

    keep = true;
    return true;
}

bool parse_layers_from_json(const JsonValue &val, DrawingLayers &out) {
    if (!val.is_object())
        return false;
    const auto &obj = val.as_object();
    const auto *items_v = find_field(obj, "items");
    if (!items_v || !items_v->is_array() || items_v->as_array().empty())
        return false;
    DrawingLayers next;
    for (const auto &lv : items_v->as_array()) {
        if (!lv.is_object())
            return false;
        const auto &lo = lv.as_object();
        const auto *id = find_field(lo, "id");
        const auto *name = find_field(lo, "name");
        if (!id || !id->is_string() || id->as_string().empty() || !name || !name->is_string() ||
            trim(name->as_string()).empty())
            return false;
        DrawingLayer layer;
        layer.id = id->as_string();
        layer.name = trim(name->as_string());
        if (const auto *vis = find_field(lo, "visible"); vis && vis->is_bool())
            layer.visible = vis->as_bool();
        if (const auto *lck = find_field(lo, "locked"); lck && lck->is_bool())
            layer.locked = lck->as_bool();
        next.items.push_back(std::move(layer));
    }
    std::string preferred = next.items.front().id;
    if (const auto *aid = find_field(obj, "activeId"); aid && aid->is_string())
        preferred = aid->as_string();
    next.active_id = pick_active_layer(next.items, preferred);
    out = std::move(next);
    return true;
}

void normalize_recursive(std::vector<Component> &list, const LogicDisplay &display, bool top_level) {
    for (auto &c : list) {
        if (!top_level || c.layer_id.empty() || c.layer_id == kDefaultLayerId ||
            !display.get_layer(c.layer_id)) {
            c.layer_id.clear();
        }
        if (c.type == ComponentType::Shape)
            normalize_recursive(c.children, display, false);
    }
}

} // namespace

DrawingLayers default_drawing_layers() {
    DrawingLayers dl;
    dl.items = {{kDefaultLayerId, "Layer 1", true, false}};
    dl.active_id = kDefaultLayerId;
    return dl;
}

bool has_layer_changes(const DrawingLayers &layers) {
    if (layers.items.size() != 1)
        return true;
    const auto &l = layers.items.front();
    return l.id != kDefaultLayerId || l.name != "Layer 1" || !l.visible || l.locked ||
           layers.active_id != kDefaultLayerId;
}

bool is_writable_layer(const DrawingLayer *layer) {
    return layer != nullptr && layer->visible && !layer->locked;
}

bool is_available_layer_name(const std::vector<DrawingLayer> &items, const std::string &name,
                             const std::string &ignore_id) {
    const std::string trimmed = trim(name);
    if (trimmed.empty())
        return false;
    const std::string lowered = to_lower(trimmed);
    for (const auto &item : items) {
        if (!ignore_id.empty() && item.id == ignore_id)
            continue;
        if (to_lower(item.name) == lowered)
            return false;
    }
    return true;
}

std::string pick_active_layer(const std::vector<DrawingLayer> &items,
                              const std::string &preferred_id) {
    auto writable = [&](const std::string &id) -> const DrawingLayer * {
        for (const auto &item : items) {
            if (item.id == id && item.visible && !item.locked)
                return &item;
        }
        return nullptr;
    };
    if (writable(preferred_id))
        return preferred_id;
    if (writable(kDefaultLayerId))
        return kDefaultLayerId;
    for (const auto &item : items) {
        if (item.visible && !item.locked)
            return item.id;
    }
    return items.empty() ? std::string(kDefaultLayerId) : items.front().id;
}

LogicDisplay::LogicDisplay() : layers(default_drawing_layers()) {}

const DrawingLayer *LogicDisplay::get_layer(const std::string &id) const {
    const std::string &target = id.empty() ? std::string(kDefaultLayerId) : id;
    for (const auto &item : layers.items) {
        if (item.id == target)
            return &item;
    }
    return nullptr;
}

DrawingLayer *LogicDisplay::get_layer_mut(const std::string &id) {
    const std::string &target = id.empty() ? std::string(kDefaultLayerId) : id;
    for (auto &item : layers.items) {
        if (item.id == target)
            return &item;
    }
    return nullptr;
}

std::size_t LogicDisplay::layer_paint_index(const std::string &id) const {
    const std::string &target = id.empty() ? std::string(kDefaultLayerId) : id;
    std::size_t default_idx = 0;
    for (std::size_t i = 0; i < layers.items.size(); ++i) {
        if (layers.items[i].id == target)
            return i;
        if (layers.items[i].id == kDefaultLayerId)
            default_idx = i;
    }
    return default_idx;
}

std::vector<std::size_t> LogicDisplay::indices_in_paint_order() const {
    std::vector<std::size_t> indices(components.size());
    for (std::size_t i = 0; i < components.size(); ++i)
        indices[i] = i;
    if (layers.items.size() > 1) {
        std::stable_sort(indices.begin(), indices.end(), [&](std::size_t a, std::size_t b) {
            return layer_paint_index(components[a].layer_id) <
                   layer_paint_index(components[b].layer_id);
        });
    }
    return indices;
}

bool LogicDisplay::is_visible(const Component &c) const {
    if (!c.active)
        return false;
    const auto *layer = get_layer(c.layer_id);
    return !layer || layer->visible;
}

bool LogicDisplay::can_edit_layer(const Component &c) const {
    const auto *layer = get_layer(c.layer_id);
    return !layer || (layer->visible && !layer->locked);
}

bool LogicDisplay::can_select(const Component &c) const {
    return c.active && can_edit_layer(c);
}

bool LogicDisplay::can_draw_on_active_layer() const {
    const auto *layer = get_layer(layers.active_id);
    return !layer || (layer->visible && !layer->locked);
}

void LogicDisplay::assign_active_layer(Component &c) const {
    if (!layers.active_id.empty() && layers.active_id != kDefaultLayerId)
        c.layer_id = layers.active_id;
    else
        c.layer_id.clear();
}

void LogicDisplay::normalize_layer_assignments() {
    normalize_recursive(components, *this, true);
}

bool LogicDisplay::add_component(Component c) {
    if (!can_draw_on_active_layer() || !is_valid_component(c))
        return false;
    assign_active_layer(c);
    components.push_back(std::move(c));
    return true;
}

bool LogicDisplay::is_valid_component(const Component &c) {
    if (!std::isfinite(c.radius) || !std::isfinite(c.opacity) || !std::isfinite(c.rotation))
        return false;
    switch (c.type) {
    case ComponentType::Point:
        return is_finite_point({c.x, c.y});
    case ComponentType::Label:
        return is_finite_point({c.x, c.y}) && std::isfinite(c.font_size);
    case ComponentType::Picture:
        return is_finite_point({c.x, c.y}) && std::isfinite(c.image_scale);
    case ComponentType::Line:
    case ComponentType::Circle:
    case ComponentType::Rectangle:
    case ComponentType::Measure:
    case ComponentType::BoundBox:
        return is_finite_point({c.x1, c.y1}) && is_finite_point({c.x2, c.y2});
    case ComponentType::Arc:
        return is_finite_point({c.x1, c.y1}) && is_finite_point({c.x2, c.y2}) &&
               is_finite_point({c.x3, c.y3});
    case ComponentType::Polygon:
        return std::all_of(c.vectors.begin(), c.vectors.end(), is_finite_point);
    case ComponentType::Shape:
        return is_finite_point({c.x, c.y}) && is_valid_component_list(c.children);
    default:
        return false;
    }
}

bool LogicDisplay::is_valid_component_list(const std::vector<Component> &list) {
    return std::all_of(list.begin(), list.end(), is_valid_component);
}

std::string LogicDisplay::export_json() const {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << '[';
    for (std::size_t i = 0; i < components.size(); ++i) {
        if (i > 0)
            out << ',';
        write_component_json(out, components[i]);
    }
    out << ']';
    return out.str();
}

bool LogicDisplay::import_json(const std::string &json, bool preserve_inactive) {
    try {
        JsonParser parser(json);
        JsonValue root = parser.parse();
        std::vector<Component> parsed_components;
        DrawingLayers parsed_layers = layers;
        bool has_layers_field = false;

        const JsonArray *arr = nullptr;
        if (root.is_array()) {
            arr = &root.as_array();
        } else if (root.is_object()) {
            const auto &obj = root.as_object();
            const auto *comps_v = find_field(obj, "components");
            if (!comps_v || !comps_v->is_array())
                return false;
            arr = &comps_v->as_array();
            if (const auto *layers_v = find_field(obj, "layers")) {
                if (!parse_layers_from_json(*layers_v, parsed_layers))
                    return false;
                has_layers_field = true;
            }
        } else {
            return false;
        }

        parsed_components.reserve(arr->size());
        for (const auto &item : *arr) {
            Component comp;
            bool keep = false;
            if (!parse_component_from_json(item, comp, preserve_inactive, keep))
                return false;
            if (keep)
                parsed_components.push_back(std::move(comp));
        }

        components = std::move(parsed_components);
        if (has_layers_field)
            layers = std::move(parsed_layers);
        normalize_layer_assignments();
        return true;
    } catch (...) {
        return false;
    }
}

std::string LogicDisplay::snapshot() const {
    if (!has_layer_changes(layers))
        return export_json();
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << "{\"components\":" << export_json() << ",\"layers\":";
    write_layers_json(out, layers);
    out << '}';
    return out.str();
}

bool LogicDisplay::restore_snapshot(const std::string &snapshot_json) {
    DrawingLayers previous = layers;
    layers = default_drawing_layers();
    if (!import_json(snapshot_json, true)) {
        layers = std::move(previous);
        return false;
    }
    return true;
}

} // namespace CCADCore
