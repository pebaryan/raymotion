// planet_labels.cpp -- planet:: S6 of 0.16: map labels with collision and fade. The candidates (Natural Earth countries and cities,
// a table of oceans and seas, and the names in the vector tiles of an archive), their projection, the windows that decide how
// visible each one is at this scale, the greedy pass that lowers a label by the higher ones it touches, the road-following placement
// of street names, and the drawing. Everything up to draw() is plain CPU code and needs no window. See include/rmtn/planet_labels.hpp
// and docs/planet.md ("S6").
#include "rmtn/planet_labels.hpp"
#include "rmtn/fonts.hpp"
#include "rmtn/geo.hpp"
#include "rmtn/geo_vt.hpp"
#include "rmtn/draw.hpp"
#include <raymath.h>
#include <rlgl.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <unordered_map>

namespace rmtn {
namespace planet {
namespace labels {

namespace {
constexpr double DEG = kPi / 180;
int g_break = 0;

// ------------------------------------------------------------------ small maths
double smooth(double a, double b, double x) {          // 0 at a, 1 at b; a > b runs the other way
    if (a == b) return x < a ? 0.0 : 1.0;
    const double t = std::clamp((x - a) / (b - a), 0.0, 1.0);
    return t * t * (3 - 2 * t);
}
uint64_t fnv(const std::string& s, uint64_t h = 1469598103934665603ull) {
    for (unsigned char c : s) { h ^= c; h *= 1099511628211ull; }
    return h;
}
uint64_t mix(uint64_t h, uint64_t v) { h ^= v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2); return h; }

// ------------------------------------------------------------------ text: UTF-8, capitals, the font's advances
std::vector<int> codepoints(const std::string& s) {
    std::vector<int> out;
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = (unsigned char)s[i];
        int cp = 0, n = 1;
        if (c < 0x80) cp = c;
        else if ((c >> 5) == 6 && i + 1 < s.size()) { cp = ((c & 31) << 6) | (s[i + 1] & 63); n = 2; }
        else if ((c >> 4) == 14 && i + 2 < s.size()) { cp = ((c & 15) << 12) | ((s[i + 1] & 63) << 6) | (s[i + 2] & 63); n = 3; }
        else if ((c >> 3) == 30 && i + 3 < s.size()) { cp = ((c & 7) << 18) | ((s[i + 1] & 63) << 12) | ((s[i + 2] & 63) << 6) | (s[i + 3] & 63); n = 4; }
        else cp = 0xFFFD;
        out.push_back(cp);
        i += (size_t)n;
    }
    return out;
}
std::string utf8(int cp) {
    std::string s;
    if (cp < 0x80) s += (char)cp;
    else if (cp < 0x800) { s += (char)(0xC0 | (cp >> 6)); s += (char)(0x80 | (cp & 63)); }
    else if (cp < 0x10000) { s += (char)(0xE0 | (cp >> 12)); s += (char)(0x80 | ((cp >> 6) & 63)); s += (char)(0x80 | (cp & 63)); }
    else { s += (char)(0xF0 | (cp >> 18)); s += (char)(0x80 | ((cp >> 12) & 63)); s += (char)(0x80 | ((cp >> 6) & 63)); s += (char)(0x80 | (cp & 63)); }
    return s;
}
int upperOf(int c) {                                    // Latin, Greek and Cyrillic; anything else stays as it is
    if (c >= 'a' && c <= 'z') return c - 32;
    if (c >= 0xE0 && c <= 0xFE && c != 0xF7) return c - 32;
    if (c == 0xFF) return 0x178;
    if (c >= 0x100 && c <= 0x17F) {
        if ((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E)) return (c % 2 == 0) ? c - 1 : c;      // the odd ones are the capitals here
        if (c == 0x131) return 'I';
        if (c == 0x17F) return 'S';
        return (c % 2 == 1 && c != 0x138 && c != 0x149) ? c - 1 : c;
    }
    if (c >= 0x3B1 && c <= 0x3C9 && c != 0x3C2) return c - 32;
    if (c == 0x3C2) return 0x3A3;
    if (c >= 0x3AC && c <= 0x3AF) return c == 0x3AC ? 0x386 : c - 37;
    if (c >= 0x430 && c <= 0x44F) return c - 32;
    if (c >= 0x450 && c <= 0x45F) return c - 80;
    if (c >= 0x1EA0 && c <= 0x1EF9) return (c % 2 == 1) ? c - 1 : c;
    return c;
}
std::vector<int> upperCps(const std::vector<int>& in) {
    std::vector<int> out;
    for (int c : in) { if (c == 0xDF) { out.push_back('S'); out.push_back('S'); } else out.push_back(upperOf(c)); }
    return out;
}

// The letters the labels may use (Inter has all of them): ASCII, Latin-1, Latin Extended-A, Vietnamese, Greek, Cyrillic, a few marks.
const std::vector<int>& glyphSet() {
    static const std::vector<int> set = [] {
        std::vector<int> v;
        for (int c = 0x20; c <= 0x7E; c++) v.push_back(c);
        for (int c = 0xA1; c <= 0xFF; c++) if (c != 0xAD) v.push_back(c);
        for (int c = 0x100; c <= 0x17F; c++) v.push_back(c);
        for (int c = 0x1EA0; c <= 0x1EF9; c++) v.push_back(c);
        for (int c = 0x386; c <= 0x3CE; c++) if (c != 0x387 && c != 0x38B && c != 0x38D && c != 0x3A2) v.push_back(c);
        for (int c = 0x401; c <= 0x45F; c++) if (c != 0x40D && c != 0x450 && c != 0x45D) v.push_back(c);
        for (int c : { 0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2026 }) v.push_back(c);
        return v;
    }();
    return set;
}
constexpr int kBase = 64;                               // the size the advances and the drawn atlas are made at

struct Advances {
    std::unordered_map<int, float> adv;                 // pixels at kBase
    bool ready = false;
};
const Advances& advances(bool bold) {
    static Advances table[2];
    Advances& a = table[bold ? 1 : 0];
    if (a.ready) return a;
    a.ready = true;
    const std::string path = fonts::find(bold ? "Inter-Bold.ttf" : "Inter-Regular.ttf");
    std::ifstream f(path, std::ios::binary);
    if (!f) return a;
    const std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    const std::vector<int>& cps = glyphSet();
    int count = 0;
    GlyphInfo* g = LoadFontData(bytes.data(), (int)bytes.size(), kBase, cps.data(), (int)cps.size(), FONT_DEFAULT, &count);
    if (!g) return a;
    for (int i = 0; i < count; i++) a.adv[g[i].value] = (float)(g[i].advanceX > 0 ? g[i].advanceX : g[i].image.width + g[i].offsetX);   // glyphs the face lacks are left out by raylib: keyed by value, not by position
    UnloadFontData(g, count);
    return a;
}
double advanceOf(int cp, double size, bool bold) {      // -1: the font has no such letter
    const Advances& a = advances(bold);
    const auto it = a.adv.find(cp);
    return it == a.adv.end() ? -1.0 : it->second * size / kBase;
}
bool drawable(const std::string& s, bool bold = false) {
    const std::vector<int> cps = codepoints(s);
    if (cps.empty()) return false;
    for (int c : cps) if (advanceOf(c, kBase, bold) < 0) return false;
    return true;
}

// ------------------------------------------------------------------ the projection
struct Proj {
    DVec3 pos, fwd, up, right;
    double tanY = 1, tanX = 1, K = 1;                   // K: pixels per unit tangent, i.e. H / (2 tan(fov / 2))
    int W = 1, H = 1;
    Proj(const Camera& c, int w, int h) : pos(c.position), W(w), H(h) {
        fwd = normalize(c.forward);
        right = normalize(cross(fwd, c.up));
        up = cross(right, fwd);
        tanY = std::tan(c.fov * 0.5 * DEG);
        tanX = tanY * (double)w / (double)h;
        K = (double)h / (2 * tanY);
    }
    double operator()(const DVec3& p, double& x, double& y) const {
        const DVec3 d = p - pos;
        const double z = dot(d, fwd);
        if (z <= 1e-3) return z;
        x = W * 0.5 + dot(d, right) / z / tanX * W * 0.5;
        y = H * 0.5 - dot(d, up) / z / tanY * H * 0.5;
        return z;
    }
};

// ------------------------------------------------------------------ styles
struct Style { double size, tracking; bool upper, bold, water; };
Style styleOf(Kind k) {
    switch (k) {
        case Kind::Ocean:   return { 25, 0.34, true, false, true };
        case Kind::Sea:     return { 19, 0.24, true, false, true };
        case Kind::Country: return { 26, 0.22, true, false, false };
        case Kind::Region:  return { 20, 0.22, true, false, false };
        case Kind::Capital: return { 21, 0.0, false, true, false };
        case Kind::City:    return { 16, 0.0, false, false, false };
        case Kind::District:return { 14, 0.15, true, false, false };
        case Kind::Lake:    return { 15, 0.14, true, false, true };
        case Kind::River:   return { 15, 0.20, true, false, true };
        case Kind::Street:  return { 16, 0.02, false, false, false };
    }
    return { 14, 0, false, false, false };
}
double basePriority(Kind k) {
    switch (k) {
        case Kind::Country: return 1000;  case Kind::Region: return 800;  case Kind::Capital: return 700;
        case Kind::City: return 600;      case Kind::Ocean: return 580;   case Kind::Sea: return 560;
        case Kind::District: return 400;  case Kind::Lake: return 380;    case Kind::River: return 370;
        case Kind::Street: return 300;
    }
    return 0;
}

// ------------------------------------------------------------------ the bundled data (Natural Earth 1:50m and a table)
struct Place {                                          // a point that is labelled
    uint64_t id = 0;
    Kind kind = Kind::City;
    std::string text;
    double lon = 0, lat = 0, pop = 0, extent = 0, rank = 0;     // extent: metres across (countries, oceans); rank: district class 0..2
    DVec3 ecef;
    uint64_t group = 0;                                 // the same place under two names (Vienna and Wien): at most one is shown
    double boost = 0;                                   // added to the priority (the tiles' name beats Natural Earth's)
    double height = 0;                                  // metres above the sphere (the terrain at the place)
    bool archive = false;
};

double extentOf(const geo::Feature& f) {                // east-west width of the biggest polygon, or 0.6 of its height if more
    double best = -1, ext = 0;
    for (const auto& poly : f.geometry.polygons) {
        if (poly.empty()) continue;
        double w = 1e9, e = -1e9, s = 1e9, n = -1e9;
        for (const geo::LonLat& p : poly[0]) { w = std::min(w, p.lon); e = std::max(e, p.lon); s = std::min(s, p.lat); n = std::max(n, p.lat); }
        const double area = (e - w) * (n - s);
        if (area > best) {
            best = area;
            const double width = (e - w) * 111195.0 * std::cos((s + n) * 0.5 * DEG), height = (n - s) * 111195.0;
            ext = std::max(width, 0.6 * height);
        }
    }
    return ext;
}

struct World50 {
    std::vector<Place> countries, cities, seas;
};
const World50& world50() {
    static const World50 w = [] {
        World50 out;
        for (const geo::Feature& f : geo::countries(geo::Detail::M50).features) {
            Place p;
            p.kind = Kind::Country;
            p.text = f.name();
            const geo::LonLat at = f.labelPoint();
            p.lon = at.lon; p.lat = at.lat;
            p.pop = f.properties.num("pop", 0);
            p.extent = extentOf(f);
            p.id = fnv(p.text, 11);
            p.ecef = toEcef({ p.lon, p.lat, 0 });
            if (!p.text.empty() && p.extent > 0) out.countries.push_back(p);
        }
        for (const geo::Feature& f : geo::cities(geo::Detail::M50).features) {
            Place p;
            p.text = f.name();
            const geo::LonLat at = f.labelPoint();
            p.lon = at.lon; p.lat = at.lat;
            p.pop = f.properties.num("pop", 0);
            p.kind = f.properties.flag("capital", false) ? Kind::Capital : Kind::City;
            p.id = mix(fnv(p.text, 23), (uint64_t)std::llround((p.lon + 180) * 100) * 100003ull + (uint64_t)std::llround((p.lat + 90) * 100));
            p.ecef = toEcef({ p.lon, p.lat, 0 });
            p.group = p.id;
            if (!p.text.empty()) out.cities.push_back(p);
        }
        // Oceans and seas: centre points chosen by hand (approximate), extents in metres. The Natural Earth files carry no sea names.
        struct S { const char* name; double lon, lat, ext; bool ocean; };
        const S table[] = {
            { "North Pacific Ocean", -155, 24, 6.0e6, true }, { "South Pacific Ocean", -125, -30, 6.0e6, true },
            { "North Atlantic Ocean", -40, 30, 4.5e6, true }, { "South Atlantic Ocean", -15, -25, 4.0e6, true },
            { "Indian Ocean", 80, -18, 5.0e6, true },         { "Arctic Ocean", 0, 85, 2.5e6, true },
            { "Southern Ocean", 60, -62, 6.0e6, true },
            { "Mediterranean Sea", 18, 35, 2.6e6, false },    { "North Sea", 3, 56, 7.0e5, false },
            { "Black Sea", 34.5, 43.3, 9.0e5, false },        { "Baltic Sea", 19.5, 58.5, 8.0e5, false },
            { "Caribbean Sea", -75, 15, 2.0e6, false },       { "Red Sea", 38.5, 20.5, 1.3e6, false },
            { "Arabian Sea", 65, 15, 2.0e6, false },          { "Caspian Sea", 50.5, 42, 8.0e5, false },
            { "Sea of Japan", 134, 40, 9.0e5, false },        { "South China Sea", 113, 12, 1.8e6, false },
            { "Gulf of Mexico", -90, 25, 1.5e6, false },      { "Bay of Bengal", 88, 14, 1.5e6, false },
            { "Adriatic Sea", 15.2, 42.8, 4.0e5, false } };
        for (const S& s : table) {
            Place p;
            p.kind = s.ocean ? Kind::Ocean : Kind::Sea;
            p.text = s.name; p.lon = s.lon; p.lat = s.lat; p.extent = s.ext;
            p.id = fnv(p.text, 31);
            p.ecef = toEcef({ p.lon, p.lat, 0 });
            out.seas.push_back(p);
        }
        return out;
    }();
    return w;
}

// ------------------------------------------------------------------ the vector tiles
struct Piece {                                          // a named line of one tile, with its anchors
    Kind kind = Kind::Street;
    std::string text;
    double rank = 0;
    bool major = false;
    std::vector<DVec3> p;
    std::vector<DVec3> anchors;
};
struct TileLabels { std::vector<Place> points; std::vector<Piece> pieces; };

struct Cache {
    std::map<std::string, std::shared_ptr<const TileLabels>> tiles;
    std::map<uint64_t, double> heights;                 // by place id, for the Natural Earth places (per terrain key below)
    std::string heightsKey;
};
Cache& cache() { static Cache c; return c; }

std::string terrainKey(const Options& o) { return o.terrain ? o.terrain->key() : std::string("sphere"); }
double groundHeight(const Options& o, double lon, double lat, double res) {
    return o.terrain ? o.terrain->height(lon, lat, res) : 0.0;
}

std::string pickName(const geo::vt::Feature& f, const std::string& language) {
    std::vector<std::string> keys;
    if (language != "local" && !language.empty()) keys.push_back("name:" + language);
    keys.push_back("name");
    keys.push_back("name:en");
    for (const std::string& k : keys) {
        const std::string s = f.text(k);
        if (!s.empty() && drawable(s)) return s;
    }
    return {};
}

double roadRank(const std::string& kind, const std::string& detail) {
    if (kind == "highway") return 5.0;
    if (kind == "major_road") {
        if (detail.rfind("primary", 0) == 0 || detail == "trunk") return 4.6;
        if (detail.rfind("secondary", 0) == 0) return 4.3;
        return 4.0;
    }
    if (kind == "minor_road") return detail == "service" ? 2.0 : 3.0;
    if (kind == "path") return detail == "pedestrian" ? 3.6 : 0.0;
    if (kind == "other") return detail == "living_street" || detail == "pedestrian" ? 3.2 : 0.0;
    return 0.0;
}

std::shared_ptr<const TileLabels> loadTile(const geo::vt::Archive& archive, const std::string& archiveKey, int z, int x, int y, const Options& o) {
    const std::string key = archiveKey + "|" + terrainKey(o) + "|" + o.language + "|" + std::to_string(z) + "/" + std::to_string(x) + "/" + std::to_string(y);
    Cache& c = cache();
    const auto hit = c.tiles.find(key);
    if (hit != c.tiles.end()) return hit->second;
    if (c.tiles.size() > 600) c.tiles.clear();
    auto out = std::make_shared<TileLabels>();
    geo::vt::Tile tile;
    bool have = false;
    try { have = archive.vector(z, x, y, tile); } catch (const std::exception&) { have = false; }
    if (have) {
        const geo::vt::Schema schema = geo::vt::schemaOf(tile);
        auto at = [&](const geo::vt::Layer& L, const geo::vt::Pt& p) { return geo::vt::tileToLonLat(z, x, y, p.x, p.y, L.extent); };
        for (const geo::vt::Layer& L : tile.layers) {
            const bool places = L.name == "places" || L.name == "place";
            const bool water = L.name == "water" || L.name == "water_name" || L.name == "waterway";
            const bool roads = L.name == "roads" || L.name == "transportation_name";
            if (!places && !water && !roads) continue;
            for (const geo::vt::Feature& f : L.features) {
                const std::string text = pickName(f, o.language);
                if (text.empty()) continue;
                const std::string kind = f.text("kind").empty() ? f.text("class") : f.text("kind");
                const std::string detail = f.text("kind_detail");
                if (roads && (f.type == 2)) {
                    if (f.text("is_tunnel") == "true" || f.number("is_tunnel", 0) > 0) continue;
                    const double rank = roadRank(kind, detail);
                    if (rank <= 0) continue;
                    for (const auto& line : f.lines) {
                        if (line.size() < 2) continue;
                        Piece pc;
                        pc.kind = Kind::Street; pc.text = text; pc.rank = rank; pc.major = rank >= 4.0;
                        for (const geo::vt::Pt& p : line) {
                            const geo::LonLat ll = at(L, p);
                            pc.p.push_back(toEcef({ ll.lon, ll.lat, groundHeight(o, ll.lon, ll.lat, 6) + 0.6 }));
                        }
                        out->pieces.push_back(std::move(pc));
                    }
                } else if (water && f.type == 2) {
                    if (kind != "river" && kind != "canal" && kind != "stream" && kind != "drain") continue;
                    if (kind == "stream" || kind == "drain") continue;
                    for (const auto& line : f.lines) {
                        if (line.size() < 2) continue;
                        Piece pc;
                        pc.kind = Kind::River; pc.text = text; pc.rank = kind == "river" ? 2 : 1;
                        for (const geo::vt::Pt& p : line) {
                            const geo::LonLat ll = at(L, p);
                            pc.p.push_back(toEcef({ ll.lon, ll.lat, groundHeight(o, ll.lon, ll.lat, 6) + 0.2 }));
                        }
                        out->pieces.push_back(std::move(pc));
                    }
                } else if ((places || water) && (f.type == 1 || f.type == 3)) {
                    Place p;
                    geo::LonLat ll{ 0, 0 };
                    if (f.type == 1 && !f.points.empty()) ll = at(L, f.points[0]);
                    else if (f.type == 3 && !f.polygons.empty() && !f.polygons[0].empty() && !f.polygons[0][0].empty()) {
                        double sx = 0, sy = 0;
                        for (const geo::vt::Pt& q : f.polygons[0][0]) { sx += q.x; sy += q.y; }
                        const double n = (double)f.polygons[0][0].size();
                        ll = at(L, { (int)std::lround(sx / n), (int)std::lround(sy / n) });
                    } else continue;
                    p.text = text; p.lon = ll.lon; p.lat = ll.lat; p.archive = true;
                    p.pop = f.number("population", 0);
                    if (places) {
                        if (kind == "country") continue;                         // Natural Earth's countries are the whole planet's
                        if (kind == "region" || kind == "macroregion" || kind == "state" || kind == "county") p.kind = Kind::Region;
                        else if (kind == "locality" || kind == "city" || kind == "town" || kind == "village") {
                            const std::string cap = f.text("capital");
                            p.kind = (!cap.empty() && cap != "no" && cap != "false" && cap != "0") ? Kind::Capital : Kind::City;
                            p.rank = detail == "city" || kind == "city" ? 2 : detail == "town" || kind == "town" ? 1 : 0;
                        } else if (kind == "macrohood" || kind == "neighbourhood" || kind == "borough" || kind == "suburb" || kind == "quarter") {
                            p.kind = Kind::District;
                            p.rank = (detail == "suburb" || kind == "borough" || kind == "suburb") ? 2 : (kind == "macrohood" || kind == "quarter") ? 1 : 0;
                        } else if (kind == "sea" || kind == "ocean") p.kind = Kind::Sea;
                        else continue;
                    } else {
                        if (kind == "lake" || kind == "reservoir" || detail == "lake") p.kind = Kind::Lake;
                        else if (kind == "sea" || kind == "ocean" || kind == "bay") p.kind = Kind::Sea;
                        else continue;
                    }
                    p.height = groundHeight(o, p.lon, p.lat, 10);
                    p.ecef = toEcef({ p.lon, p.lat, p.height });
                    p.id = mix(fnv(p.text, 41 + (uint64_t)p.kind), (uint64_t)std::llround((p.lon + 180) * 2000) * 1000003ull + (uint64_t)std::llround((p.lat + 90) * 2000));
                    out->points.push_back(std::move(p));
                }
            }
        }
        // anchors: along each piece at fixed arc lengths from its start (a function of the tile's data alone)
        for (Piece& pc : out->pieces) {
            std::vector<double> cum(1, 0.0);
            for (size_t i = 1; i < pc.p.size(); i++) cum.push_back(cum.back() + length(pc.p[i] - pc.p[i - 1]));
            const double len = cum.back();
            const double spacing = pc.kind == Kind::River ? 900.0 : 220.0;
            const int n = std::max(1, (int)std::lround(len / spacing));
            for (int k = 0; k < n; k++) {
                const double s = (k + 0.5) * len / n;
                size_t i = 1;
                while (i + 1 < cum.size() && cum[i] < s) i++;
                const double seg = std::max(1e-9, cum[i] - cum[i - 1]), f = std::clamp((s - cum[i - 1]) / seg, 0.0, 1.0);
                pc.anchors.push_back(pc.p[i - 1] + (pc.p[i] - pc.p[i - 1]) * f);
            }
        }
    }
    c.tiles[key] = out;
    return out;
}

// The pieces of one name joined end to end into chains (one frame's tile set), their anchors found again on the chain.
struct Chain {
    Kind kind = Kind::Street;
    std::string text;
    double rank = 0;
    bool major = false;
    uint64_t id = 0;
    std::vector<DVec3> p;
    std::vector<double> cum;
    std::vector<double> anchorArcs;
    std::vector<DVec3> anchors;
    double length = 0;
};
struct FrameSet {
    std::vector<Place> points;
    std::vector<Chain> chains;
    int tiles = 0;
};

double arcOnChain(const Chain& ch, const DVec3& q) {
    double best = 1e30, arc = 0;
    for (size_t i = 1; i < ch.p.size(); i++) {
        const DVec3 a = ch.p[i - 1], b = ch.p[i], ab = b - a;
        const double l2 = std::max(1e-9, dot(ab, ab));
        const double f = std::clamp(dot(q - a, ab) / l2, 0.0, 1.0);
        const double d = length(q - (a + ab * f));
        if (d < best) { best = d; arc = ch.cum[i - 1] + f * (ch.cum[i] - ch.cum[i - 1]); }
    }
    return arc;
}

FrameSet buildSet(std::vector<std::shared_ptr<const TileLabels>>& parts) {
    FrameSet fs;
    fs.tiles = (int)parts.size();
    // points: one of each name and kind within 60 m
    std::vector<Place> all;
    for (const auto& t : parts) all.insert(all.end(), t->points.begin(), t->points.end());
    std::stable_sort(all.begin(), all.end(), [](const Place& a, const Place& b) {
        if (a.text != b.text) return a.text < b.text;
        if (a.kind != b.kind) return a.kind < b.kind;
        return a.lon < b.lon;
    });
    for (const Place& p : all) {
        bool dup = false;
        for (auto it = fs.points.rbegin(); it != fs.points.rend() && it->text == p.text; ++it)
            if (it->kind == p.kind && length(it->ecef - p.ecef) < 60.0) { dup = true; break; }
        if (!dup) fs.points.push_back(p);
    }
    // lines: pieces sorted by name and position, then joined where their ends meet
    std::vector<const Piece*> pieces;
    for (const auto& t : parts) for (const Piece& p : t->pieces) pieces.push_back(&p);
    std::stable_sort(pieces.begin(), pieces.end(), [](const Piece* a, const Piece* b) {
        if (a->text != b->text) return a->text < b->text;
        if (a->kind != b->kind) return a->kind < b->kind;
        if (a->major != b->major) return a->major < b->major;
        if (a->p.front().x != b->p.front().x) return a->p.front().x < b->p.front().x;
        return a->p.front().y < b->p.front().y;
    });
    size_t i = 0;
    while (i < pieces.size()) {
        size_t j = i;
        std::vector<Chain> group;
        while (j < pieces.size() && pieces[j]->text == pieces[i]->text && pieces[j]->kind == pieces[i]->kind && pieces[j]->major == pieces[i]->major) {
            Chain c;
            c.kind = pieces[j]->kind; c.text = pieces[j]->text; c.rank = pieces[j]->rank; c.major = pieces[j]->major;
            c.p = pieces[j]->p; c.anchors = pieces[j]->anchors;
            group.push_back(std::move(c));
            j++;
        }
        const double tol = 3.0;
        bool changed = true;
        while (changed) {
            changed = false;
            for (size_t a = 0; a < group.size() && !changed; a++)
                for (size_t b = a + 1; b < group.size() && !changed; b++) {
                    Chain& A = group[a];
                    Chain& B = group[b];
                    const bool ee = length(A.p.back() - B.p.front()) < tol, ec = length(A.p.back() - B.p.back()) < tol;
                    const bool se = length(A.p.front() - B.p.back()) < tol, ss = length(A.p.front() - B.p.front()) < tol;
                    if (!ee && !ec && !se && !ss) continue;
                    std::vector<DVec3> joined;
                    if (ee) { joined = A.p; joined.insert(joined.end(), B.p.begin() + 1, B.p.end()); }
                    else if (ec) { joined = A.p; joined.insert(joined.end(), B.p.rbegin() + 1, B.p.rend()); }
                    else if (se) { joined = B.p; joined.insert(joined.end(), A.p.begin() + 1, A.p.end()); }
                    else { joined.assign(B.p.rbegin(), B.p.rend()); joined.insert(joined.end(), A.p.begin() + 1, A.p.end()); }
                    A.p = std::move(joined);
                    A.anchors.insert(A.anchors.end(), B.anchors.begin(), B.anchors.end());
                    group.erase(group.begin() + (long)b);
                    changed = true;
                }
        }
        for (Chain& c : group) {
            c.cum.assign(1, 0.0);
            for (size_t k = 1; k < c.p.size(); k++) c.cum.push_back(c.cum.back() + length(c.p[k] - c.p[k - 1]));
            c.length = c.cum.back();
            for (const DVec3& a : c.anchors) c.anchorArcs.push_back(arcOnChain(c, a));
            c.id = mix(fnv(c.text, 53 + (uint64_t)c.kind), c.major ? 1 : 0);
            fs.chains.push_back(std::move(c));
        }
        i = j;
    }
    return fs;
}

// Which tiles the view needs: the ground the screen's rays meet, as a longitude/latitude box.
struct Footprint { bool any = false; double w = 0, s = 0, e = 0, n = 0; };
Footprint footprint(const Proj& pj, const Camera& cam) {
    Footprint f;
    double w = 1e9, e = -1e9, s = 1e9, n = -1e9;
    const double R = radius;
    for (int iy = 0; iy <= 4; iy++)
        for (int ix = 0; ix <= 6; ix++) {
            const double sx = (ix / 6.0 * 2 - 1) * pj.tanX, sy = (1 - iy / 4.0 * 2) * pj.tanY;
            const DVec3 d = normalize(pj.fwd + pj.right * sx + pj.up * sy);
            const double b = dot(cam.position, d), c = dot(cam.position, cam.position) - R * R;
            const double disc = b * b - c;
            if (disc < 0) continue;
            const double t = -b - std::sqrt(disc);
            if (t <= 0) continue;
            const Geo g = toGeo(cam.position + d * t);
            w = std::min(w, g.lon); e = std::max(e, g.lon); s = std::min(s, g.lat); n = std::max(n, g.lat);
            f.any = true;
        }
    if (f.any) { f.w = w; f.e = e; f.s = s; f.n = n; }
    return f;
}

// The tiles at zoom z that cover the box (padded), at most `cap` of them, nearest the camera first.
std::vector<std::array<int, 3>> tilesFor(const Footprint& f, int z, int cap, double camLon, double camLat) {
    std::vector<std::array<int, 3>> out;
    if (!f.any || f.e - f.w > 40) return out;
    const double padLon = (f.e - f.w) * 0.2, padLat = (f.n - f.s) * 0.2;
    int x0, y0, x1, y1;
    double px, py;
    geo::vt::lonLatToTile({ f.w - padLon, std::min(85.0, f.n + padLat) }, z, x0, y0, px, py);
    geo::vt::lonLatToTile({ f.e + padLon, std::max(-85.0, f.s - padLat) }, z, x1, y1, px, py);
    const int span = 1 << z;
    x0 = std::clamp(x0, 0, span - 1); x1 = std::clamp(x1, 0, span - 1); y0 = std::clamp(y0, 0, span - 1); y1 = std::clamp(y1, 0, span - 1);
    int cx, cy;
    geo::vt::lonLatToTile({ camLon, camLat }, z, cx, cy, px, py);
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) out.push_back({ x, y, (x - cx) * (x - cx) + (y - cy) * (y - cy) });
    std::stable_sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a[2] != b[2] ? a[2] < b[2] : (a[1] != b[1] ? a[1] < b[1] : a[0] < b[0]); });
    if ((int)out.size() > cap) out.resize((size_t)cap);
    return out;
}

// The merged lines and points of a frame's tile set, kept for as long as the set stays the same.
const FrameSet& frameSet(const Options& o, const Proj& pj, const Camera& cam, double mppCentre) {
    static std::map<std::string, std::shared_ptr<FrameSet>> sets;
    static const FrameSet none;
    if (o.archive.empty()) return none;
    std::shared_ptr<const geo::vt::Archive> archive;
    try { archive = geo::vt::openArchive(o.archive); } catch (const std::exception&) { return none; }
    if (archive->info().type != geo::vt::ArchiveInfo::TileType::Mvt) return none;
    const Footprint fp = footprint(pj, cam);
    if (!fp.any) return none;
    const Geo here = toGeo(cam.position);
    const double circumference = 40075016.686 * std::cos(std::clamp((fp.s + fp.n) * 0.5, -80.0, 80.0) * DEG);
    const double zf = std::log2(std::max(1.0, circumference / std::max(1.0, pj.W * mppCentre)));
    const int zMin = archive->info().minZoom, zMax = archive->info().maxZoom;
    std::vector<std::shared_ptr<const TileLabels>> parts;
    std::string key = o.archive + "|" + terrainKey(o) + "|" + o.language;
    // places: from zoom 5, to 12 (finer tiles hold no towns); lines and water: as fine as the tiles go
    const int zPlaces = std::clamp((int)std::ceil(zf) + 1, std::max(5, zMin), std::min(12, zMax));
    const int zLines = std::clamp((int)std::ceil(zf) + 1, std::max(9, zMin), zMax);
    int zs[2] = { zPlaces, zLines };
    for (int k = 0; k < (k == 0 && zs[0] == zs[1] ? 1 : 2); k++) {
        int z = zs[k];
        std::vector<std::array<int, 3>> ts;
        for (; z >= std::max(0, zMin); z--) { ts = tilesFor(fp, z, 36, here.lon, here.lat); if ((int)ts.size() < 36 || z <= std::max(0, zMin)) break; }
        for (const auto& t : ts) {
            auto tl = loadTile(*archive, o.archive, z, t[0], t[1], o);
            if (k == 0 && zs[0] != zs[1]) {
                // the places zoom: only the points of this tile (its roads would be a second, coarser copy of the lines' tiles)
                auto only = std::make_shared<TileLabels>();
                only->points = tl->points;
                parts.push_back(only);
            } else if (k == 1 && zs[0] != zs[1]) {
                auto only = std::make_shared<TileLabels>();
                only->pieces = tl->pieces;
                for (const Place& p : tl->points) if (p.kind == Kind::Lake || p.kind == Kind::Sea) only->points.push_back(p);
                parts.push_back(only);
            } else parts.push_back(tl);
            key += "|" + std::to_string(z) + "/" + std::to_string(t[0]) + "/" + std::to_string(t[1]) + (zs[0] == zs[1] ? "" : (k == 0 ? "p" : "l"));
        }
    }
    auto hit = sets.find(key);
    if (hit == sets.end()) {
        if (sets.size() > 6) sets.clear();
        auto fs = std::make_shared<FrameSet>(buildSet(parts));
        // a place the tiles name that Natural Earth has too: the two share a group, and the tiles' name wins
        const World50& w = world50();
        for (Place& p : fs->points) {
            if (p.kind != Kind::City && p.kind != Kind::Capital) continue;
            double best = 10000;
            for (const Place& c : w.cities) {
                const double d = length(c.ecef - p.ecef);
                if (d < best) {
                    best = d;
                    p.group = c.group;
                    p.pop = std::max(p.pop, c.pop);                     // the city's rank and capital flag follow the better record
                    p.kind = c.kind == Kind::Capital ? Kind::Capital : p.kind;
                }
            }
            p.boost = p.group ? 4 : 0;
        }
        hit = sets.emplace(key, fs).first;
    }
    return *hit->second;
}

// ------------------------------------------------------------------ one frame
struct Box { double x0, y0, x1, y1; };
struct Sample { double x, y, w; };
struct Cand {
    uint64_t id = 0, group = 0, textHash = 0;
    Kind kind = Kind::City;
    std::string text;
    double prio = 0;
    Placed out;                                         // geometry and the factors
    std::vector<Box> boxes;                             // collision boxes (padded)
    std::vector<Sample> samples;                        // where the depth picture is asked
    double anchorX = 0, anchorY = 0, reach = 0;         // for the same-name rule
    double alpha = 0;
};

struct Pass {
    const Options& o;
    const Proj& pj;
    const Camera& cam;
    int W, H;
    double S;                                           // the size scale: H / 1080 x sizeScale
    double K;
    std::vector<Cand> cands;
    Pass(const Options& opt, const Proj& p, const Camera& c, int w, int h) : o(opt), pj(p), cam(c), W(w), H(h) {
        S = (double)h / 1080.0 * opt.sizeScale;
        K = p.K;
    }
};

double spaceWeight(const Camera& cam);
double horizonFactor(const Camera& cam, const DVec3& p) {
    const DVec3 to = cam.position - p;
    const double d = length(to);
    if (d < 1e-6) return 1;
    const double f = dot(p, to) / (length(p) * d);          // sine of the camera's elevation seen from the place
    return smooth(0.0, 0.003 + 0.16 * spaceWeight(cam), f);   // near the limb from far up: fades well before the edge
}

void layoutText(Cand& c, const Style& st, double size, const std::vector<int>& cps, double tracking, double& width) {
    width = 0;
    for (size_t i = 0; i < cps.size(); i++) {
        const double a = advanceOf(cps[i], size, st.bold);
        width += a + (i + 1 < cps.size() ? tracking : 0);
    }
}

// A horizontal label: centred on (ax, ay), or (city) to the right of a dot at (ax, ay).
bool placeFlat(Pass& fr, Cand& c, const Style& st, double size, double ax, double ay, bool rightOfDot, double dotR) {
    std::vector<int> cps = codepoints(c.text);
    if (st.upper) cps = upperCps(cps);
    const double tracking = st.tracking * size;
    double width = 0;
    for (int cp : cps) if (advanceOf(cp, size, st.bold) < 0) return false;
    layoutText(c, st, size, cps, tracking, width);
    const double gap = rightOfDot ? dotR + 4.5 * fr.S : 0;
    const double left = rightOfDot ? ax + gap : ax - width * 0.5;
    double pen = left;
    Placed& p = c.out;
    p.glyphs.clear();
    for (size_t i = 0; i < cps.size(); i++) {
        const double a = advanceOf(cps[i], size, st.bold);
        p.glyphs.push_back({ cps[i], (float)(pen + a * 0.5), (float)ay, 0.f, (float)a });
        pen += a + tracking;
    }
    p.size = (float)size; p.tracking = (float)tracking; p.bold = st.bold;
    p.x0 = (float)(rightOfDot ? ax - dotR : left); p.x1 = (float)(left + width); p.y0 = (float)(ay - size * 0.5); p.y1 = (float)(ay + size * 0.5);
    p.text = c.text;
    return true;
}

// From far enough up the planet is a disc against black space: a label whose box leaves the disc is lowered by the share of its
// sample points that look past the sphere (rays through the pixels), weighted by how high the camera is (continuous in altitude).
double spaceWeight(const Camera& cam) {
    return smooth(80e3, 400e3, length(cam.position) - radius);
}
double discFactor(const Pass& fr, double x0, double y0, double x1, double y1) {
    const double wgt = spaceWeight(fr.cam);
    if (wgt <= 0 || !fr.o.occlusion || g_break == 4) return 1;
    const double dist = length(fr.pj.pos), limb = std::asin(std::min(1.0, radius / dist));
    double worst = 1;
    for (int iy = 0; iy < 3; iy++)
        for (int ix = 0; ix < 7; ix++) {
            const double x = x0 + (x1 - x0) * ix / 6.0, y = y0 + (y1 - y0) * iy / 2.0;
            const DVec3 d = normalize(fr.pj.fwd + fr.pj.right * ((x - fr.W * 0.5) / (fr.W * 0.5) * fr.pj.tanX) + fr.pj.up * (-(y - fr.H * 0.5) / (fr.H * 0.5) * fr.pj.tanY));
            const double alpha = std::acos(std::clamp(-dot(fr.pj.pos, d) / dist, -1.0, 1.0));   // angle from the direction to the planet's centre
            const double marginPx = (limb - alpha) * fr.K;                                       // inside the disc: positive
            worst = std::min(worst, smooth(2.0 * fr.S, 14.0 * fr.S + 2.0, marginPx));
        }
    return 1 - wgt * (1 - worst);
}

double edgeFactor(const Pass& fr, double x0, double y0, double x1, double y1) {
    const double w = std::max(1.0, x1 - x0), h = std::max(1.0, y1 - y0);
    const double ix = std::max(0.0, std::min(x1, (double)fr.W) - std::max(x0, 0.0)), iy = std::max(0.0, std::min(y1, (double)fr.H) - std::max(y0, 0.0));
    return smooth(0.55, 0.95, (ix * iy) / (w * h)) * discFactor(fr, x0, y0, x1, y1);
}

void finishFlat(Pass& fr, Cand& c, double window, double horizon, double sx, double sy, double w) {
    Placed& p = c.out;
    p.window = (float)window; p.horizon = (float)horizon;
    p.edge = (float)edgeFactor(fr, p.x0, p.y0, p.x1, p.y1);
    const double pad = std::max(3.0, 5.0 * fr.S);
    c.boxes.assign(1, { p.x0 - pad, p.y0 - pad, p.x1 + pad, p.y1 + pad });
    c.samples.assign(1, { sx, sy, w });
    c.anchorX = (p.x0 + p.x1) * 0.5; c.anchorY = (p.y0 + p.y1) * 0.5;
    c.reach = (p.x1 - p.x0) * 1.1;
}

// Natural Earth's places sit on the sphere; with a terrain given they stand on the ground (found once per place and kept).
double placeHeight(const Options& o, const Place& pl) {
    if (pl.archive || !o.terrain) return pl.height;
    Cache& c = cache();
    const std::string tk = terrainKey(o);
    if (c.heightsKey != tk) { c.heights.clear(); c.heightsKey = tk; }
    const auto it = c.heights.find(pl.id);
    if (it != c.heights.end()) return it->second;
    const double h = o.terrain->height(pl.lon, pl.lat, 200);
    c.heights[pl.id] = h;
    return h;
}

void addPlace(Pass& fr, const Place& pl) {
    const Camera& cam = fr.cam;
    DVec3 P = pl.ecef;
    double sx, sy;
    double z = fr.pj(P, sx, sy);
    if (z <= 0.5) return;
    const double dist = length(P - cam.position), mpp = dist / fr.K;
    Style st = styleOf(pl.kind);
    double window = 1;
    double size = st.size * fr.S;
    bool dot = false, ring = false;
    switch (pl.kind) {
        case Kind::Country: case Kind::Ocean: case Kind::Sea: case Kind::Region: {
            if (!(pl.kind == Kind::Country ? fr.o.countries : pl.kind == Kind::Region ? fr.o.regions : fr.o.water)) return;
            if (pl.extent > 0) {
                const double extPx = pl.extent / mpp;
                // the label must fit in the shape, and the shape must not outgrow the screen
                std::vector<int> cps = codepoints(pl.text);
                if (st.upper) cps = upperCps(cps);
                double wTxt = 0;
                for (int cp : cps) wTxt += std::max(0.0, advanceOf(cp, size, st.bold)) + st.tracking * size;
                window = smooth(1.15, 1.95, extPx / std::max(1.0, wTxt)) * (1 - smooth(1.5 * fr.H, 2.6 * fr.H, extPx));
            } else if (pl.kind == Kind::Region) window = smooth(600e3, 400e3, mpp) * smooth(1500, 3000, mpp);
            else window = smooth(200e3, 120e3, mpp) * smooth(300, 600, mpp);
            break;
        }
        case Kind::Capital: case Kind::City: {
            if (!fr.o.cities) return;
            const double lp = std::log10(std::max(pl.pop, 1000.0));
            const double maxMpp = 60000.0 * std::sqrt(std::max(pl.pop, 3000.0) / 1e7) * (pl.kind == Kind::Capital ? 1.8 : 1.0);
            window = smooth(maxMpp, 0.7 * maxMpp, mpp) * smooth(10, 28, mpp);
            size = (pl.kind == Kind::Capital ? 17.0 + 4.0 * std::clamp((lp - 5.0) / 2.5, 0.0, 1.0) : 13.0 + 6.0 * std::clamp((lp - 4.5) / 2.5, 0.0, 1.0)) * fr.S;
            dot = true; ring = pl.kind == Kind::Capital;
            break;
        }
        case Kind::District: {
            if (!fr.o.districts) return;
            if (pl.rank >= 2) window = smooth(90, 60, mpp) * smooth(0.18, 0.32, mpp);
            else if (pl.rank >= 1) window = smooth(60, 38, mpp) * smooth(0.40, 0.70, mpp);
            else window = smooth(18, 11, mpp) * smooth(0.45, 0.80, mpp);
            size = (pl.rank >= 2 ? 15.5 : pl.rank >= 1 ? 14.0 : 12.5) * fr.S;
            break;
        }
        case Kind::Lake: if (!fr.o.water) return; window = smooth(8000, 5000, mpp) * smooth(5, 12, mpp); break;
        default: return;
    }
    if (window < 0.004) return;
    size = std::max(size, 8.0);
    Cand c;
    c.kind = pl.kind;
    c.text = pl.text;
    c.id = pl.id;
    c.group = pl.group;
    c.textHash = fnv(pl.text, (uint64_t)pl.kind);
    c.prio = basePriority(pl.kind) + pl.boost + (pl.kind == Kind::Country ? 10 * std::log10(pl.pop + 10) : (pl.kind == Kind::City || pl.kind == Kind::Capital) ? 5 * std::log10(pl.pop + 10) : pl.kind == Kind::District ? 10 * pl.rank : 0);
    c.out.id = c.id; c.out.kind = pl.kind; c.out.priority = (float)c.prio;
    if (!pl.archive && fr.o.terrain) {                  // on the ground: the anchor, the horizon and the depth sample use its height
        P = toEcef({ pl.lon, pl.lat, placeHeight(fr.o, pl) });
        z = fr.pj(P, sx, sy);
        if (z <= 0.5) return;
    }
    const double dotR = dot ? (ring ? 4.2 : 3.0) * fr.S + 0.6 : 0;
    if (!placeFlat(fr, c, st, size, sx, sy, dot, dotR)) return;
    if (dot) { c.out.dot = true; c.out.ring = ring; c.out.dotX = (float)sx; c.out.dotY = (float)sy; c.out.dotRadius = (float)std::max(2.2, dotR); }
    finishFlat(fr, c, window, fr.o.occlusion ? horizonFactor(cam, P) : 1.0, sx, sy, z);
    if (g_break == 4) c.out.horizon = 1;
    if (c.out.edge < 0.004) return;
    fr.cands.push_back(std::move(c));
}

// ---- street names along the road
struct SPt { double x, y, w; };

bool placeAlong(Pass& fr, Cand& c, const Chain& ch, double arc, const Style& st, double size) {
    std::vector<int> cps = codepoints(c.text);
    if (st.upper) cps = upperCps(cps);
    const double tracking = st.tracking * size;
    std::vector<double> adv;
    double T = 0;
    for (size_t i = 0; i < cps.size(); i++) {
        const double a = advanceOf(cps[i], size, st.bold);
        if (a < 0) return false;
        adv.push_back(a);
        T += a + (i + 1 < cps.size() ? tracking : 0);
    }
    // the anchor on the chain
    size_t k = 1;
    while (k + 1 < ch.cum.size() && ch.cum[k] < arc) k++;
    const double seg = std::max(1e-9, ch.cum[k] - ch.cum[k - 1]), f = std::clamp((arc - ch.cum[k - 1]) / seg, 0.0, 1.0);
    const DVec3 A = ch.p[k - 1] + (ch.p[k] - ch.p[k - 1]) * f;
    SPt a0;
    a0.w = fr.pj(A, a0.x, a0.y);
    if (a0.w <= 0.5) return false;
    // the screen polyline round it: backwards from the anchor, then forwards, until the text's half length is covered
    auto walk = [&](int dir, std::vector<SPt>& out) {
        double acc = 0;
        SPt prev = a0;
        int i = dir > 0 ? (int)k : (int)k - 1;
        while (i >= 0 && i < (int)ch.p.size() && acc < T * 0.5 + 6) {
            SPt q;
            q.w = fr.pj(ch.p[(size_t)i], q.x, q.y);
            if (q.w <= 0.5) break;
            const double d = std::hypot(q.x - prev.x, q.y - prev.y);
            if (d > 1e-6) { out.push_back(q); acc += d; prev = q; }
            i += dir;
        }
        return acc;
    };
    std::vector<SPt> fwd, back;
    const double lenFwd = walk(1, fwd), lenBack = walk(-1, back);
    std::vector<SPt> line(back.rbegin(), back.rend());
    line.push_back(a0);
    line.insert(line.end(), fwd.begin(), fwd.end());
    std::vector<double> cum(1, 0.0);
    for (size_t i = 1; i < line.size(); i++) cum.push_back(cum.back() + std::hypot(line[i].x - line[i - 1].x, line[i].y - line[i - 1].y));
    const double sA = cum[back.size()], total = cum.back();
    const double avail = std::min(sA, total - sA) / std::max(1.0, T * 0.5);
    (void)lenFwd; (void)lenBack;
    if (avail < 0.5) return false;
    auto at = [&](double s, double& x, double& y, double& w) {
        s = std::clamp(s, 0.0, total);
        size_t i = 1;
        while (i + 1 < cum.size() && cum[i] < s) i++;
        const double l = std::max(1e-9, cum[i] - cum[i - 1]), t = std::clamp((s - cum[i - 1]) / l, 0.0, 1.0);
        x = line[i - 1].x + (line[i].x - line[i - 1].x) * t;
        y = line[i - 1].y + (line[i].y - line[i - 1].y) * t;
        const double iw = (1 / line[i - 1].w) * (1 - t) + (1 / line[i].w) * t;
        w = 1 / iw;
    };
    // upright: the text runs left to right on the screen (bottom to top when the road is vertical)
    double sx0, sy0, sw0, sx1, sy1, sw1;
    at(sA - T * 0.5, sx0, sy0, sw0);
    at(sA + T * 0.5, sx1, sy1, sw1);
    bool reversed = (sx1 - sx0) < -1e-6 || (std::fabs(sx1 - sx0) <= 1e-6 && (sy1 - sy0) > 0);
    if (g_break == 3) reversed = false;
    Placed& p = c.out;
    p.glyphs.clear();
    double pen = 0, minX = 1e30, minY = 1e30, maxX = -1e30, maxY = -1e30, prevAngle = 0, maxStep = 0, turn = 0;
    c.boxes.clear();
    c.samples.clear();
    const double pad = std::max(2.5, 4.0 * fr.S);
    for (size_t i = 0; i < cps.size(); i++) {
        const double u = pen + adv[i] * 0.5 - T * 0.5;
        const double s = reversed ? sA - u : sA + u;
        double x, y, w;
        at(s, x, y, w);
        double ax, ay, aw, bx, by, bw;
        at(s - adv[i] * 0.5, ax, ay, aw);
        at(s + adv[i] * 0.5, bx, by, bw);
        double angle = std::atan2(by - ay, bx - ax) / DEG;
        if (reversed) angle = std::atan2(ay - by, ax - bx) / DEG;
        if (g_break == 2) {                                      // a straight line through the anchor along the first chord
            const double dx = sx1 - sx0, dy = sy1 - sy0, l = std::max(1e-9, std::hypot(dx, dy));
            x = a0.x + dx / l * u * (reversed ? -1 : 1); y = a0.y + dy / l * u * (reversed ? -1 : 1);
            angle = std::atan2(reversed ? -dy : dy, reversed ? -dx : dx) / DEG;
        }
        if (i > 0) {
            double d = angle - prevAngle;
            while (d > 180) d -= 360;
            while (d < -180) d += 360;
            maxStep = std::max(maxStep, std::fabs(d));
            turn += std::fabs(d);
        }
        prevAngle = angle;
        p.glyphs.push_back({ cps[i], (float)x, (float)y, (float)angle, (float)adv[i] });
        const double hs = size * 0.52;
        minX = std::min(minX, x - hs); maxX = std::max(maxX, x + hs); minY = std::min(minY, y - hs); maxY = std::max(maxY, y + hs);
        if (i % 2 == 0 || i + 1 == cps.size()) c.boxes.push_back({ x - hs - pad, y - hs - pad, x + hs + pad, y + hs + pad });
        if (i % std::max<size_t>(1, cps.size() / 6) == 0) c.samples.push_back({ x, y, w });
        pen += adv[i] + tracking;
    }
    p.size = (float)size; p.tracking = (float)tracking; p.bold = st.bold; p.along = true; p.text = c.text;
    p.x0 = (float)minX; p.y0 = (float)minY; p.x1 = (float)maxX; p.y1 = (float)maxY;
    // a road too short on the screen, or too curved for its letters, fades out instead of being dropped
    p.shape = (float)(smooth(0.78, 1.0, avail) * (1 - smooth(22, 38, maxStep)) * (1 - smooth(70, 130, turn)));
    p.edge = (float)edgeFactor(fr, p.x0, p.y0, p.x1, p.y1);
    c.anchorX = a0.x; c.anchorY = a0.y; c.reach = T * 1.15;
    return true;
}

void addChain(Pass& fr, const Chain& ch) {
    const bool river = ch.kind == Kind::River;
    if (river ? !fr.o.water : !fr.o.streets) return;
    Style st = styleOf(ch.kind);
    const double size = std::max(8.0, (river ? st.size : st.size * (ch.rank >= 4.3 ? 1.08 : 1.0)) * fr.S);
    for (size_t ai = 0; ai < ch.anchors.size(); ai++) {
        const DVec3& A = ch.anchors[ai];
        double sx, sy;
        const double z = fr.pj(A, sx, sy);
        if (z <= 0.5) continue;
        const double mpp = length(A - fr.cam.position) / fr.K;
        double window;
        if (river) window = smooth(800, 500, mpp) * smooth(0.10, 0.20, mpp);
        else window = ch.major ? smooth(7.0, 5.0, mpp) : smooth(2.4, 1.6, mpp);
        if (window < 0.004) continue;
        const double margin = 220 * fr.S + 60;
        if (sx < -margin || sy < -margin || sx > fr.W + margin || sy > fr.H + margin) continue;
        Cand c;
        c.kind = ch.kind;
        c.text = ch.text;
        c.id = mix(ch.id, (uint64_t)std::llround((ch.anchorArcs[ai])));
        c.textHash = fnv(ch.text, (uint64_t)ch.kind);
        c.prio = basePriority(ch.kind) + (river ? 5 * ch.rank : 10 * ch.rank + std::min(9.0, ch.length / 300.0));
        c.out.id = c.id; c.out.kind = ch.kind; c.out.priority = (float)c.prio;
        if (!placeAlong(fr, c, ch, ch.anchorArcs[ai], st, size)) continue;
        c.out.window = (float)window;
        c.out.horizon = (float)(fr.o.occlusion && g_break != 4 ? horizonFactor(fr.cam, A) : 1.0);
        if (c.out.edge < 0.004 || c.out.shape < 0.004) continue;
        fr.cands.push_back(std::move(c));
    }
}

// How much of a label the depth picture hides: the share of its sample points (each three by three pixels) that sit behind
// something nearer than the label's own ground.
double hiddenFactor(const Pass& fr, const Cand& c, const g3d::DepthPicture& d) {
    if (!d.valid || d.width <= 0) return 1;
    const double sc = (double)d.width / std::max(1, fr.W);
    double visible = 0;
    int n = 0;
    for (const Sample& s : c.samples) {
        const double mpp = s.w / fr.K;
        const double tol = 0.008 * s.w + 2.0 + 2.5 * mpp;
        int seen = 0, tot = 0;
        for (int dy = -1; dy <= 1; dy++)
            for (int dx = -1; dx <= 1; dx++) {
                const int px = (int)std::lround(s.x * sc) + dx * 2, py = (int)std::lround(s.y * sc) + dy * 2;
                if (px < 0 || py < 0 || px >= d.width || py >= d.height) { seen++; tot++; continue; }
                tot++;
                if (!(d.distance(px, py) < s.w - tol)) seen++;
            }
        visible += (double)seen / std::max(1, tot);
        n++;
    }
    if (!n) return 1;
    return smooth(0.30, 0.75, visible / n);
}

double penetration(const std::vector<Box>& a, const std::vector<Box>& b) {
    double best = -1e9;
    for (const Box& p : a)
        for (const Box& q : b) {
            const double ox = std::min(p.x1, q.x1) - std::max(p.x0, q.x0), oy = std::min(p.y1, q.y1) - std::max(p.y0, q.y0);
            if (ox > 0 && oy > 0) best = std::max(best, std::min(ox, oy));
        }
    return best;
}

std::map<uint64_t, float>& carried() { static std::map<uint64_t, float> m; return m; }

} // namespace

// ------------------------------------------------------------------ the public functions
const char* name(Kind kind) {
    switch (kind) {
        case Kind::Ocean: return "ocean";   case Kind::Sea: return "sea";       case Kind::Country: return "country";
        case Kind::Region: return "region"; case Kind::Capital: return "capital"; case Kind::City: return "city";
        case Kind::District: return "district"; case Kind::Lake: return "lake"; case Kind::River: return "river";
        case Kind::Street: return "street";
    }
    return "?";
}

const Placed* Layout::find(uint64_t id) const {
    for (const Placed& p : labels) if (p.id == id) return &p;
    return nullptr;
}
const Placed* Layout::find(const std::string& text) const {
    const Placed* best = nullptr;
    for (const Placed& p : labels) if (p.text == text && (!best || p.alpha > best->alpha)) best = &p;
    return best;
}
int Layout::count(Kind kind, float minAlpha) const {
    int n = 0;
    for (const Placed& p : labels) if (p.kind == kind && p.alpha >= minAlpha) n++;
    return n;
}

double metresPerPixel(double distance, double fov, int height) { return distance / ((double)height / (2 * std::tan(fov * 0.5 * DEG))); }

double project(const Camera& camera, int width, int height, const DVec3& ecef, double& x, double& y) {
    return Proj(camera, width, height)(ecef, x, y);
}

double textWidth(const std::string& s, double size, double tracking, bool bold) {
    const std::vector<int> cps = codepoints(s);
    double w = 0;
    for (size_t i = 0; i < cps.size(); i++) {
        const double a = advanceOf(cps[i], size, bold);
        if (a < 0) return -1;
        w += a + (i + 1 < cps.size() ? tracking : 0);
    }
    return w;
}

void testBreak(int what) { g_break = what; carried().clear(); }

Layout layout(const Camera& camera, int width, int height, const Options& options, const g3d::DepthPicture* depth) {
    Layout out;
    out.width = width; out.height = height;
    if (width < 8 || height < 8) return out;
    const Proj pj(camera, width, height);
    Pass fr(options, pj, camera, width, height);
    const World50& w = world50();
    if (options.countries) for (const Place& p : w.countries) addPlace(fr, p);
    if (options.water) for (const Place& p : w.seas) addPlace(fr, p);
    if (options.cities) for (const Place& p : w.cities) addPlace(fr, p);
    double mppCentre = 0;
    {
        // the ground resolution where the camera looks: the sphere under the screen centre, else the camera's altitude
        const DVec3 d = pj.fwd;
        const double b = dot(camera.position, d), cc = dot(camera.position, camera.position) - radius * radius, disc = b * b - cc;
        double t = std::max(1.0, length(camera.position) - radius);
        if (disc >= 0 && -b - std::sqrt(disc) > 0) t = -b - std::sqrt(disc);
        mppCentre = t / pj.K;
    }
    const FrameSet& set = frameSet(options, pj, camera, mppCentre);
    out.tiles = set.tiles;
    for (const Place& p : set.points) addPlace(fr, p);
    for (const Chain& ch : set.chains) addChain(fr, ch);
    out.candidates = (int)fr.cands.size();

    // visibility behind things: the horizon is in each candidate already; the depth picture lowers the rest
    if (options.occlusion && depth)
        for (Cand& c : fr.cands) c.out.hidden = (float)hiddenFactor(fr, c, *depth);
    // the greedy pass: highest priority first, ties by id
    std::stable_sort(fr.cands.begin(), fr.cands.end(), [](const Cand& a, const Cand& b) { return a.prio != b.prio ? a.prio > b.prio : a.id < b.id; });
    struct Done { const Cand* c; double alpha; };
    std::vector<Done> placed;
    const double P = std::max(4.0, 5.0 * fr.S);                     // a padded box this deep in another one hides the lower label
    for (Cand& c : fr.cands) {
        double a = c.out.window * c.out.horizon * c.out.edge * c.out.shape * c.out.hidden;
        if (g_break == 1) {                                          // the forbidden history: keep the last frame's opacity as a floor
            const auto& m = carried();
            const auto it = m.find(c.id);
            if (it != m.end()) a = std::max(a, 0.9 * (double)it->second);
        }
        if (a < 0.004) { c.alpha = 0; continue; }
        double crowd = 1;
        if (options.collision) {
            for (const Done& d : placed) {
                if (d.alpha < 0.02) continue;
                double pen = -1;
                if (c.group && c.group == d.c->group) pen = 1e9;      // the same place under another name
                else {
                    if (c.out.x1 + 60 < d.c->out.x0 || d.c->out.x1 + 60 < c.out.x0 || c.out.y1 + 60 < d.c->out.y0 || d.c->out.y1 + 60 < c.out.y0) {
                        if (!(c.textHash == d.c->textHash)) continue;
                    }
                    pen = penetration(c.boxes, d.c->boxes);
                    if (c.textHash == d.c->textHash) {               // one name once in a stretch
                        const double r = std::max(c.reach, d.c->reach) * 2.0, dist = std::hypot(c.anchorX - d.c->anchorX, c.anchorY - d.c->anchorY);
                        pen = std::max(pen, (r - dist) * 0.5);
                    }
                }
                if (pen <= 0) continue;
                const double s = smooth(0, P, pen), g = smooth(0.05, 0.35, d.alpha);
                crowd *= 1 - s * g;
            }
        }
        c.out.crowd = (float)crowd;
        a *= crowd;
        c.alpha = a;
        placed.push_back({ &c, a });
    }
    if (g_break == 1) {
        auto& m = carried();
        m.clear();
        for (const Cand& c : fr.cands) if (c.alpha > 0.004) m[c.id] = (float)c.alpha;
    }
    // keep the highest priorities, drawn lowest first
    // The last fifth of the allowance fades out by rank, so a name does not pop when another rises above it.
    int kept = 0;
    std::vector<std::pair<const Cand*, double>> keep;
    for (const Cand& c : fr.cands) {
        if (c.alpha <= 0.004) continue;
        if (++kept > options.maxLabels) break;
        const double lo = 0.8 * options.maxLabels, fade = options.maxLabels > 8 ? 1.0 - smooth(lo, (double)options.maxLabels + 1.0, (double)kept) : 1.0;
        keep.push_back({ &c, fade });
    }
    for (auto it = keep.rbegin(); it != keep.rend(); ++it) {
        Placed p = it->first->out;
        p.alpha = (float)(it->first->alpha * it->second);
        out.labels.push_back(std::move(p));
    }
    return out;
}

// ------------------------------------------------------------------ drawing
namespace {
std::string sampleText() {
    std::string s;
    for (int c : glyphSet()) s += utf8(c);
    return s;
}
Font labelFont(bool bold) {
    static const std::string sample = sampleText();
    return fonts::loadFor({ bold ? "Inter-Bold.ttf" : "Inter-Regular.ttf" }, sample, kBase);
}
Color withA(Color c, double a) { c.a = (unsigned char)std::clamp((int)std::lround(c.a * a), 0, 255); return c; }
}

void draw(const Layout& layout, const Ctx& c, Rectangle vp, const Options& o) {
    if (layout.labels.empty()) return;
    const Font fonts2[2] = { labelFont(false), labelFont(true) };
    rlDrawRenderBatchActive();
    for (const Placed& p : layout.labels) {
        const Font font = fonts2[p.bold ? 1 : 0];
        const Color fill = withA(p.kind == Kind::Ocean || p.kind == Kind::Sea || p.kind == Kind::Lake || p.kind == Kind::River ? o.waterColour : o.text, p.alpha * c.a);
        const Color halo = withA(o.halo, 0.88 * p.alpha * c.a);
        const double R = std::max(1.0, p.size * 0.085) * c.s;
        auto at = [&](double x, double y) { return mapP(c, { (float)(vp.x + x), (float)(vp.y + y) }); };
        if (p.dot) {
            const Vector2 d = at(p.dotX, p.dotY);
            const float r = p.dotRadius * c.s;
            DrawCircleV(d, r + (float)R * 1.2f, halo);
            DrawCircleV(d, r, fill);
            if (p.ring) { DrawCircleV(d, r * 0.5f, halo); DrawCircleV(d, r * 0.22f, fill); }
        }
        static const double dirs[8][2] = { { 1, 0 }, { 0.7071, 0.7071 }, { 0, 1 }, { -0.7071, 0.7071 }, { -1, 0 }, { -0.7071, -0.7071 }, { 0, -1 }, { 0.7071, -0.7071 } };
        for (int pass = 0; pass < 2; pass++) {
            for (const Glyph& g : p.glyphs) {
                if (g.codepoint == ' ') continue;
                const std::string s = utf8(g.codepoint);
                const float sz = p.size * c.s;
                const Vector2 origin{ g.advance * c.s * 0.5f, 0.64f * sz };
                if (pass == 0) {
                    for (const auto& dd : dirs) {
                        const Vector2 pos = at(g.x, g.y);
                        DrawTextPro(font, s.c_str(), { pos.x + (float)(dd[0] * R), pos.y + (float)(dd[1] * R) }, origin, g.angle + c.rot, sz, 0, halo);
                    }
                } else DrawTextPro(font, s.c_str(), at(g.x, g.y), origin, g.angle + c.rot, sz, 0, fill);
            }
        }
    }
    rlDrawRenderBatchActive();
}

void addLabels(World& world, g3d::Scene& scene, const Options& options) {
    std::weak_ptr<World> weak = world.shared_from_this();
    scene.depthPicture.want = options.occlusion;
    scene.overlay = [weak, options](int t, g3d::Scene& s, const Ctx& c, Rectangle vp) {
        const auto w = weak.lock();
        if (!w || !w->camera || vp.width < 8 || vp.height < 8) return;
        const Layout L = layout(w->camera(t), (int)std::lround(vp.width), (int)std::lround(vp.height), options, s.depthPicture.valid ? &s.depthPicture : nullptr);
        draw(L, c, vp, options);
    };
}

} } } // rmtn::planet::labels
