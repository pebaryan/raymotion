// geo_mvt.cpp -- geo::vt: the Mapbox Vector Tile decoder, the layer mapping of the Protomaps and OpenMapTiles schemas,
// and a flat renderer for debugging (docs/planet.md, "S4").
#include "rmtn/geo_vt.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace rmtn {
namespace geo {
namespace vt {

namespace detail { int gBreak = 0; }
namespace {


struct Reader {
    const unsigned char* p;
    const unsigned char* end;
    bool done() const { return p >= end; }
    uint64_t varint() {
        uint64_t r = 0;
        for (int shift = 0; shift < 64; shift += 7) {
            if (p >= end) throw std::runtime_error("vector tile: truncated varint");
            const unsigned char b = *p++;
            r |= (uint64_t)(b & 0x7f) << shift;
            if (b < 0x80) return r;
        }
        throw std::runtime_error("vector tile: varint too long");
    }
    Reader bytes() {                                   // a length-delimited field
        const uint64_t n = varint();
        if (n > (uint64_t)(end - p)) throw std::runtime_error("vector tile: a field is longer than the tile");
        Reader sub{ p, p + n };
        p += n;
        return sub;
    }
    void skip(int wire) {
        if (wire == 0) varint();
        else if (wire == 1) advance(8);
        else if (wire == 2) bytes();
        else if (wire == 5) advance(4);
        else throw std::runtime_error("vector tile: unknown wire type " + std::to_string(wire));
    }
    void advance(size_t n) {
        if ((size_t)(end - p) < n) throw std::runtime_error("vector tile: truncated field");
        p += n;
    }
};

int64_t zigzag(uint64_t v) {
    if (detail::gBreak == 2) return (int64_t)(v >> 1);                     // broken: the sign is lost
    return (int64_t)(v >> 1) ^ -(int64_t)(v & 1);
}

Value readValue(Reader r) {
    Value v;
    while (!r.done()) {
        const uint64_t key = r.varint();
        const int field = (int)(key >> 3), wire = (int)(key & 7);
        if (field == 1 && wire == 2) {
            Reader s = r.bytes();
            v.kind = Value::String;
            v.text.assign((const char*)s.p, (size_t)(s.end - s.p));
        } else if (field == 2 && wire == 5) {
            float f;
            if (r.end - r.p < 4) throw std::runtime_error("vector tile: truncated float");
            std::memcpy(&f, r.p, 4);
            r.p += 4;
            v.kind = Value::Number; v.number = f;
        } else if (field == 3 && wire == 1) {
            double d;
            if (r.end - r.p < 8) throw std::runtime_error("vector tile: truncated double");
            std::memcpy(&d, r.p, 8);
            r.p += 8;
            v.kind = Value::Number; v.number = d;
        } else if ((field == 4 || field == 5) && wire == 0) {
            const uint64_t u = r.varint();
            v.kind = Value::Number; v.number = field == 4 ? (double)(int64_t)u : (double)u;
        } else if (field == 6 && wire == 0) {
            v.kind = Value::Number; v.number = (double)zigzag(r.varint());
        } else if (field == 7 && wire == 0) {
            v.kind = Value::Bool; v.number = r.varint() ? 1 : 0;
        } else {
            r.skip(wire);
        }
    }
    return v;
}

double ringArea2(const std::vector<Pt>& ring) {                    // twice the surveyor's area: positive for an outer ring in tile coordinates
    double a = 0;
    for (size_t i = 0, n = ring.size(); i < n; i++) {
        const Pt& u = ring[i];
        const Pt& v = ring[(i + 1) % n];
        a += (double)u.x * v.y - (double)v.x * u.y;
    }
    return a;
}

void readGeometry(Feature& f, const std::vector<uint32_t>& cmds) {
    int x = 0, y = 0;
    std::vector<Pt>* cur = nullptr;
    std::vector<std::vector<Pt>> rings;
    size_t i = 0;
    while (i < cmds.size()) {
        const uint32_t c = cmds[i++];
        const uint32_t id = c & 7, count = c >> 3;
        if (id == 7) {                                               // ClosePath: ends the ring (it closes itself)
            if (f.type == 3) cur = nullptr;
            continue;
        }
        if (id != 1 && id != 2) throw std::runtime_error("vector tile: bad geometry command " + std::to_string(id));
        if (i + (size_t)count * 2 > cmds.size()) throw std::runtime_error("vector tile: a geometry command runs past its data");
        for (uint32_t k = 0; k < count; k++) {
            x += (int)zigzag(cmds[i++]);
            y += (int)zigzag(cmds[i++]);
            if (f.type == 1) {
                f.points.push_back({ x, y });
            } else if (id == 1) {                                    // MoveTo: a new line or ring
                if (f.type == 2) { f.lines.emplace_back(); cur = &f.lines.back(); }
                else { rings.emplace_back(); cur = &rings.back(); }
                cur->push_back({ x, y });
            } else {                                                 // LineTo
                if (!cur) throw std::runtime_error("vector tile: LineTo with no MoveTo");
                cur->push_back({ x, y });
            }
        }
    }
    if (f.type == 3) {
        for (std::vector<Pt>& ring : rings) {
            if (ring.size() < 3) continue;
            const double a = ringArea2(ring);
            const bool outer = detail::gBreak == 3 ? true : a > 0;
            if (a == 0) continue;
            if (outer || f.polygons.empty()) f.polygons.emplace_back();
            f.polygons.back().push_back(std::move(ring));
        }
    }
}

Feature readFeature(Reader r, const std::vector<std::string>& keys, const std::vector<Value>& values) {
    Feature f;
    std::vector<uint32_t> tags, geom;
    while (!r.done()) {
        const uint64_t key = r.varint();
        const int field = (int)(key >> 3), wire = (int)(key & 7);
        if (field == 1 && wire == 0) { f.id = r.varint(); f.hasId = true; }
        else if (field == 3 && wire == 0) f.type = (int)r.varint();
        else if (field == 2 && wire == 2) { Reader s = r.bytes(); while (!s.done()) tags.push_back((uint32_t)s.varint()); }
        else if (field == 4 && wire == 2) { Reader s = r.bytes(); while (!s.done()) geom.push_back((uint32_t)s.varint()); }
        else r.skip(wire);
    }
    if (tags.size() % 2) throw std::runtime_error("vector tile: odd number of tag indices");
    for (size_t i = 0; i < tags.size(); i += 2) {
        if (tags[i] >= keys.size() || tags[i + 1] >= values.size()) throw std::runtime_error("vector tile: a tag points outside the layer's tables");
        f.tags.emplace_back(keys[tags[i]], values[tags[i + 1]]);
    }
    if (f.type < 0 || f.type > 3) throw std::runtime_error("vector tile: unknown geometry type");
    if (f.type != 0) readGeometry(f, geom);
    return f;
}

Layer readLayer(Reader r) {
    Layer layer;
    std::vector<std::string> keys;
    std::vector<Value> values;
    std::vector<Reader> features;
    while (!r.done()) {
        const uint64_t key = r.varint();
        const int field = (int)(key >> 3), wire = (int)(key & 7);
        if (field == 1 && wire == 2) { Reader s = r.bytes(); layer.name.assign((const char*)s.p, (size_t)(s.end - s.p)); }
        else if (field == 2 && wire == 2) features.push_back(r.bytes());
        else if (field == 3 && wire == 2) { Reader s = r.bytes(); keys.emplace_back((const char*)s.p, (size_t)(s.end - s.p)); }
        else if (field == 4 && wire == 2) values.push_back(readValue(r.bytes()));
        else if (field == 5 && wire == 0) layer.extent = (int)r.varint();
        else if (field == 15 && wire == 0) layer.version = (int)r.varint();
        else r.skip(wire);
    }
    layer.features.reserve(features.size());
    for (const Reader& f : features) layer.features.push_back(readFeature(f, keys, values));
    return layer;
}
} // namespace

void testBreak(int what) { detail::gBreak = what; }

// ---------------------------------------------------------------- values and features
std::string Value::str() const {
    if (kind == String) return text;
    if (kind == Bool) return number != 0 ? "true" : "false";
    if (kind == Number) {
        char buf[64];
        std::snprintf(buf, sizeof buf, "%g", number);
        return buf;
    }
    return "";
}
double Value::num(double fallback) const {
    if (kind == Number || kind == Bool) return number;
    if (kind == String) {
        char* end = nullptr;
        const double d = std::strtod(text.c_str(), &end);
        if (end != text.c_str()) return d;
    }
    return fallback;
}
const Value* Feature::tag(const std::string& key) const {
    for (const auto& t : tags)
        if (t.first == key) return &t.second;
    return nullptr;
}
std::string Feature::text(const std::string& key) const {
    const Value* v = tag(key);
    return v ? v->str() : std::string();
}
double Feature::number(const std::string& key, double fallback) const {
    const Value* v = tag(key);
    return v ? v->num(fallback) : fallback;
}
const Layer* Tile::find(const std::string& name) const {
    for (const Layer& l : layers)
        if (l.name == name) return &l;
    return nullptr;
}
size_t Tile::featureCount() const {
    size_t n = 0;
    for (const Layer& l : layers) n += l.features.size();
    return n;
}

Tile decode(const unsigned char* data, size_t size) {
    std::vector<unsigned char> inflated;
    if (size >= 2 && data[0] == 0x1f && data[1] == 0x8b) {
        inflated = gunzip(data, size);
        data = inflated.data();
        size = inflated.size();
    }
    Reader r{ data, data + size };
    Tile tile;
    while (!r.done()) {
        const uint64_t key = r.varint();
        const int field = (int)(key >> 3), wire = (int)(key & 7);
        if (field == 3 && wire == 2) tile.layers.push_back(readLayer(r.bytes()));
        else r.skip(wire);
    }
    return tile;
}

// ---------------------------------------------------------------- Web Mercator
LonLat tileToLonLat(int z, int tx, int ty, double px, double py, int extent) {
    const double n = std::ldexp(1.0, z);
    const double x = (tx + px / extent) / n, y = (ty + py / extent) / n;
    const double kPi = 3.14159265358979323846;
    return { x * 360.0 - 180.0, std::atan(std::sinh(kPi * (1.0 - 2.0 * y))) * 180.0 / kPi };
}
void lonLatToTile(LonLat p, int z, int& tx, int& ty, double& px, double& py, int extent) {
    const double kPi = 3.14159265358979323846;
    const double n = std::ldexp(1.0, z);
    const double lat = std::max(-85.0511287798, std::min(85.0511287798, p.lat)) * kPi / 180.0;
    const double x = (p.lon + 180.0) / 360.0 * n, y = (1.0 - std::asinh(std::tan(lat)) / kPi) / 2.0 * n;
    tx = (int)std::floor(x);
    ty = (int)std::floor(y);
    px = (x - tx) * extent;
    py = (y - ty) * extent;
}

// ---------------------------------------------------------------- schemas
const char* name(Schema s) {
    return s == Schema::Protomaps ? "protomaps" : s == Schema::OpenMapTiles ? "openmaptiles" : "unknown";
}

Schema schemaOf(const Tile& tile) {
    bool pm = false, omt = false;
    for (const Layer& l : tile.layers) {
        if (l.name == "roads" || l.name == "buildings" || l.name == "earth" || l.name == "places" || l.name == "natural") pm = true;
        if (l.name == "transportation" || l.name == "building" || l.name == "place" || l.name == "waterway" || l.name == "park" || l.name == "landcover") omt = true;
    }
    if (pm && !(omt && !tile.find("roads") && !tile.find("buildings"))) return Schema::Protomaps;
    if (omt) return Schema::OpenMapTiles;
    if (tile.find("water") || tile.find("landuse")) return Schema::Protomaps;
    return Schema::Unknown;
}

namespace {
bool in(const std::string& s, std::initializer_list<const char*> list) {
    for (const char* k : list)
        if (s == k) return true;
    return false;
}
bool railClass(const std::string& s) { return in(s, { "rail", "light_rail", "subway", "tram", "monorail", "narrow_gauge", "funicular", "transit", "preserved" }); }
bool parkClass(const std::string& s) {
    return in(s, { "park", "garden", "nature_reserve", "national_park", "protected_area", "playground", "pitch", "grass", "recreation_ground",
                   "golf_course", "dog_park", "village_green", "zoo", "allotments", "common", "meadow", "stadium", "track", "leisure" });
}
} // namespace

Item classify(Schema schema, const std::string& layer, const Feature& f) {
    Item it;
    if (schema == Schema::OpenMapTiles) {
        const std::string cls = f.text("class");
        it.detail = cls;
        if (layer == "water" || layer == "waterway") it.kind = Kind::Water;
        else if (layer == "park") { it.kind = Kind::Park; if (cls.empty()) it.detail = "park"; }
        else if (layer == "landcover") it.kind = Kind::Natural;
        else if (layer == "landuse") it.kind = parkClass(cls) ? Kind::Park : Kind::LandUse;
        else if (layer == "transportation") it.kind = railClass(cls) ? Kind::Rail : Kind::Road;
        else if (layer == "building") it.kind = Kind::Building;
        else if (layer == "place") it.kind = Kind::Place;
        else if (layer == "boundary") it.kind = Kind::Boundary;
        else if (layer == "poi") it.kind = Kind::Poi;
        return it;
    }
    const std::string kind = f.text("kind"), detail = f.text("kind_detail");
    it.detail = kind;
    if (layer == "earth") it.kind = Kind::Earth;
    else if (layer == "water") it.kind = Kind::Water;
    else if (layer == "natural" || layer == "landcover") it.kind = Kind::Natural;
    else if (layer == "landuse") it.kind = parkClass(kind) ? Kind::Park : Kind::LandUse;
    else if (layer == "roads" || layer == "transit") {
        it.kind = railClass(kind) || railClass(detail) ? Kind::Rail : in(kind, { "ferry" }) ? Kind::Other : Kind::Road;
        if (it.kind == Kind::Rail && !railClass(kind)) it.detail = detail;
    } else if (layer == "buildings") {
        it.kind = f.type == 3 ? Kind::Building : Kind::Other;
        if (it.kind == Kind::Other) it.detail = kind;
    } else if (layer == "places") {
        it.kind = Kind::Place;
        if (!detail.empty()) it.detail = detail;
    } else if (layer == "pois") it.kind = Kind::Poi;
    else if (layer == "boundaries") it.kind = Kind::Boundary;
    return it;
}

double buildingHeight(const Feature& f, double fallback, double levelHeight) {
    for (const char* k : { "height", "render_height" }) {
        const double h = f.number(k, -1);
        if (h > 0) return h;
    }
    for (const char* k : { "building:levels", "levels", "building_levels" }) {
        const double l = f.number(k, -1);
        if (l > 0) return l * levelHeight;
    }
    return fallback;
}
double buildingBase(const Feature& f) {
    for (const char* k : { "min_height", "render_min_height" }) {
        const double h = f.number(k, -1);
        if (h >= 0) return h;
    }
    return 0;
}
double roadWidth(const Item& road) {
    const std::string& d = road.detail;
    if (in(d, { "highway", "motorway", "trunk" })) return 14;
    if (in(d, { "major_road", "primary", "secondary" })) return 10;
    if (in(d, { "medium_road", "tertiary" })) return 8;
    if (in(d, { "minor_road", "minor", "service", "residential" })) return 6;
    if (in(d, { "path", "track", "footway", "cycleway", "pedestrian", "steps" })) return 2.2;
    if (road.kind == Kind::Rail) return 3;
    return 4;
}
std::string featureName(const Feature& f) {
    std::string n = f.text("name");
    return n.empty() ? f.text("name:en") : n;
}

// ---------------------------------------------------------------- the flat render
namespace {
// A 4 x 4 sub-pixel mask per pixel, so that shapes drawn into one mask join without seams.
struct Mask {
    int size;
    std::vector<uint16_t> bits;
    explicit Mask(int s) : size(s), bits((size_t)s * s, 0) {}
    void clear() { std::fill(bits.begin(), bits.end(), (uint16_t)0); }
};

struct Edge { double x0, y0, x1, y1; };

// Fills the polygon edges (pixel units) into the mask, even-odd, at 4 x 4 samples per pixel.
void fillEdges(Mask& m, const std::vector<Edge>& edges) {
    if (edges.empty()) return;
    const int S = m.size, rows = S * 4;
    double ymin = 1e30, ymax = -1e30;
    for (const Edge& e : edges) { ymin = std::min({ ymin, e.y0, e.y1 }); ymax = std::max({ ymax, e.y0, e.y1 }); }
    const int r0 = std::max(0, (int)std::ceil(ymin * 4 - 0.5)), r1 = std::min(rows - 1, (int)std::floor(ymax * 4 - 0.5));
    std::vector<double> xs;
    for (int r = r0; r <= r1; r++) {
        const double y = (r + 0.5) / 4.0;
        xs.clear();
        for (const Edge& e : edges) {
            if ((e.y0 <= y) == (e.y1 <= y)) continue;
            xs.push_back(e.x0 + (y - e.y0) / (e.y1 - e.y0) * (e.x1 - e.x0));
        }
        std::sort(xs.begin(), xs.end());
        const int py = r / 4, sy = r % 4;
        for (size_t i = 0; i + 1 < xs.size(); i += 2) {
            const int c0 = std::max(0, (int)std::ceil(xs[i] * 4 - 0.5)), c1 = std::min(S * 4 - 1, (int)std::floor(xs[i + 1] * 4 - 0.5));
            for (int c = c0; c <= c1; c++) m.bits[(size_t)py * S + c / 4] |= (uint16_t)(1u << (sy * 4 + c % 4));
        }
    }
}

int popcount16(uint16_t v) {
    int n = 0;
    while (v) { n += v & 1; v >>= 1; }
    return n;
}

void composite(const Mask& m, uint32_t rgba, std::vector<unsigned char>& out) {
    const int a8 = (int)(rgba & 255);
    if (!a8) return;
    for (size_t i = 0; i < m.bits.size(); i++) {
        const uint16_t b = m.bits[i];
        if (!b) continue;
        const double a = popcount16(b) / 16.0 * a8 / 255.0;
        unsigned char* px = &out[i * 4];
        const double oa = px[3] / 255.0, na = a + oa * (1 - a);
        if (na <= 0) continue;
        const unsigned char c[3] = { (unsigned char)(rgba >> 24), (unsigned char)(rgba >> 16), (unsigned char)(rgba >> 8) };
        for (int k = 0; k < 3; k++) px[k] = (unsigned char)std::lround((c[k] * a + px[k] * oa * (1 - a)) / na);
        px[3] = (unsigned char)std::lround(na * 255);
    }
}

// A line of width w (pixels) as quads and round-ish joints.
void strokeEdges(const std::vector<Pt>& line, double x0, double y0, double inv, double w, std::vector<std::vector<Edge>>& shapes) {
    const double h = std::max(w, 0.7) * 0.5;
    auto px = [&](const Pt& p) { return std::pair<double, double>{ (p.x - x0) * inv, (p.y - y0) * inv }; };
    for (size_t i = 0; i + 1 < line.size(); i++) {
        const auto a = px(line[i]), b = px(line[i + 1]);
        const double dx = b.first - a.first, dy = b.second - a.second, len = std::sqrt(dx * dx + dy * dy);
        if (len < 1e-9) continue;
        const double nx = -dy / len * h, ny = dx / len * h;
        const double q[4][2] = { { a.first + nx, a.second + ny }, { b.first + nx, b.second + ny }, { b.first - nx, b.second - ny }, { a.first - nx, a.second - ny } };
        std::vector<Edge> s;
        for (int k = 0; k < 4; k++) s.push_back({ q[k][0], q[k][1], q[(k + 1) % 4][0], q[(k + 1) % 4][1] });
        shapes.push_back(std::move(s));
    }
    if (h > 1.2)                                                      // wide: a disc at every vertex rounds the joints
        for (const Pt& p : line) {
            const auto c = px(p);
            std::vector<Edge> s;
            for (int k = 0; k < 8; k++) {
                const double a0 = k * 0.7853981634, a1 = (k + 1) * 0.7853981634;
                s.push_back({ c.first + h * std::cos(a0), c.second + h * std::sin(a0), c.first + h * std::cos(a1), c.second + h * std::sin(a1) });
            }
            shapes.push_back(std::move(s));
        }
}
} // namespace

void render(const Tile& tile, const Style& style, int size, double x0, double y0, double unitsPerPixel, double metresPerUnit,
            std::vector<unsigned char>& rgba) {
    rgba.assign((size_t)size * size * 4, 0);
    const double inv = 1.0 / unitsPerPixel;
    const Schema schema = schemaOf(tile);
    Mask mask(size);
    struct Op { int order; uint32_t colour; const Feature* f; Item item; int sub; };
    std::vector<Op> ops;
    for (const Layer& layer : tile.layers)
        for (const Feature& f : layer.features) {
            const Item it = classify(schema, layer.name, f);
            int order = -1;
            uint32_t colour = 0;
            switch (it.kind) {
                case Kind::Earth: order = 0; colour = style.earth; break;
                case Kind::LandUse: order = 1; colour = style.landuse; break;
                case Kind::Natural: order = 2; colour = style.natural; break;
                case Kind::Park: order = 3; colour = style.park; break;
                case Kind::Water: order = 4; colour = style.water; break;
                case Kind::Rail: if (style.roads) { order = 5; colour = style.rail; } break;
                case Kind::Road:
                    if (!style.roads) break;
                    {   // minor under major
                        const double w = roadWidth(it);
                        order = 6 + (w >= 14 ? 4 : w >= 10 ? 3 : w >= 6 ? 2 : w >= 4 ? 1 : 0);
                        colour = w >= 10 ? style.road : w >= 4 ? style.minorRoad : style.path;
                    }
                    break;
                case Kind::Building: if (style.buildings) { order = 11; colour = style.building; } break;
                default: break;
            }
            if (order < 0 || !(colour & 255)) continue;
            ops.push_back({ order, colour, &f, it, 0 });
        }
    std::stable_sort(ops.begin(), ops.end(), [](const Op& a, const Op& b) { return a.order < b.order; });
    size_t i = 0;
    while (i < ops.size()) {
        size_t j = i;
        while (j < ops.size() && ops[j].order == ops[i].order && ops[j].colour == ops[i].colour) j++;
        mask.clear();
        bool any = false;
        for (size_t k = i; k < j; k++) {
            const Feature& f = *ops[k].f;
            if (f.type == 3) {
                for (const auto& poly : f.polygons) {
                    std::vector<Edge> edges;
                    for (const auto& ring : poly)
                        for (size_t a = 0, n = ring.size(); a < n; a++) {
                            const Pt &u = ring[a], &v = ring[(a + 1) % n];
                            edges.push_back({ (u.x - x0) * inv, (u.y - y0) * inv, (v.x - x0) * inv, (v.y - y0) * inv });
                        }
                    fillEdges(mask, edges);
                    any = true;
                }
            } else if (f.type == 2) {
                const double widthMetres = ops[k].item.kind == Kind::Water ? 6.0 : roadWidth(ops[k].item) * style.roadScale;
                const double w = widthMetres / std::max(metresPerUnit, 1e-9) * inv;
                std::vector<std::vector<Edge>> shapes;
                for (const auto& line : f.lines) strokeEdges(line, x0, y0, inv, w, shapes);
                for (const auto& s : shapes) fillEdges(mask, s);
                any = any || !shapes.empty();
            }
        }
        if (any) composite(mask, ops[i].colour, rgba);
        if (any && ops[i].order == 11 && style.outlines && unitsPerPixel * metresPerUnit < 2.0) {   // building edges (one pixel wide: from further than 2 m a pixel they would be all there is of a building)
            mask.clear();
            std::vector<std::vector<Edge>> shapes;
            for (size_t k = i; k < j; k++)
                for (const auto& poly : ops[k].f->polygons)
                    for (const auto& ring : poly) {
                        std::vector<Pt> closed = ring;
                        closed.push_back(ring.front());
                        strokeEdges(closed, x0, y0, inv, 1.0, shapes);
                    }
            for (const auto& s : shapes) fillEdges(mask, s);
            composite(mask, 0x6a5030ffu, rgba);
        }
        i = j;
    }
}

} } } // rmtn::geo::vt
