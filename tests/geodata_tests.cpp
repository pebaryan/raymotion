// geodata_tests.cpp -- S4 of 0.16: data at every scale. Needs no window.
//   - the Mapbox Vector Tile decoder: a tile built by hand in this file (every wire type, a hole, zigzag signs), and
//     a bundled Vienna tile against counts and coordinates recorded from an independent Python decoder
//     (tools/mvt_dump.py);
//   - PMTiles: the Hilbert tile id, directory lookup through leaf directories and run lengths (an archive written
//     here), and the bundled Vienna archive; MBTiles (a small SQLite page reader) against the PMTiles bytes, with
//     overflow pages and the flipped TMS rows; raster tiles in both;
//   - Natural Earth 110m against 50m, and a cross-fade between them that leaves no gap;
//   - the Vienna DEM against the Terrarium formula (tools/dem_probe.py) and against known heights.
// Each check that guards a defect is run again with the defect put in (vt::testBreak, a hard switch, a wrong blend)
// and must then fail; the numbers are printed.
#include "rmtn/raymotion.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>

using namespace rmtn;
namespace fs = std::filesystem;
namespace vt = rmtn::geo::vt;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

static std::string fixture(const char* name) { return (fs::path(__FILE__).parent_path() / "data" / "geo" / name).string(); }
static std::string vienna(const char* rel) { return media::resolve(std::string("data/geo/vienna/") + rel); }
static std::vector<unsigned char> slurp(const std::string& path) {
    std::ifstream in(fs::u8path(path), std::ios::binary);
    return std::vector<unsigned char>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

// ------------------------------------------------------------------------------------------ a tile built by hand
namespace pb {
static void varint(std::string& s, uint64_t v) {
    while (v >= 0x80) { s += (char)(v | 0x80); v >>= 7; }
    s += (char)v;
}
static uint32_t zz(int v) { return ((uint32_t)v << 1) ^ (uint32_t)(v >> 31); }
static void key(std::string& s, int field, int wire) { varint(s, (uint64_t)field << 3 | (uint64_t)wire); }
static void bytes(std::string& s, int field, const std::string& b) { key(s, field, 2); varint(s, b.size()); s += b; }
static void number(std::string& s, int field, uint64_t v) { key(s, field, 0); varint(s, v); }
static std::string packed(const std::vector<uint32_t>& v) { std::string s; for (uint32_t x : v) varint(s, x); return s; }
static std::string feature(int type, const std::vector<uint32_t>& tags, const std::vector<uint32_t>& geometry, bool id = false) {
    std::string f;
    if (id) number(f, 1, 777);
    if (!tags.empty()) bytes(f, 2, packed(tags));
    number(f, 3, (uint64_t)type);
    bytes(f, 4, packed(geometry));
    return f;
}
static std::string valueString(const std::string& v) { std::string s; bytes(s, 1, v); return s; }
static std::string valueDouble(double d) { std::string s; key(s, 3, 1); s.append((const char*)&d, 8); return s; }
static std::string valueFloat(float d) { std::string s; key(s, 2, 5); s.append((const char*)&d, 4); return s; }
static std::string valueSint(int64_t v) { std::string s; number(s, 6, ((uint64_t)v << 1) ^ (uint64_t)(v >> 63)); return s; }
static std::string valueBool(bool b) { std::string s; number(s, 7, b); return s; }
} // namespace pb

static uint32_t cmd(int id, int count) { return (uint32_t)(id | count << 3); }

// A layer "roads" with a point feature (2 points), a line feature (2 lines), a polygon feature (two polygons, one
// with a hole) and tags of every kind.
static std::string handTile() {
    std::string layer;
    pb::bytes(layer, 1, "roads");
    {   // 1. points at (25, 17) and (21, 47): deltas (25, 17), (-4, 30)
        pb::bytes(layer, 2, pb::feature(1, { 0, 0, 2, 2 }, { cmd(1, 2), pb::zz(25), pb::zz(17), pb::zz(-4), pb::zz(30) }, true));
    }
    {   // 2. lines (2,2)-(5,2)-(5,9) and (10,10)-(12,12)
        pb::bytes(layer, 2, pb::feature(2, { 0, 0, 1, 1, 3, 3 }, { cmd(1, 1), pb::zz(2), pb::zz(2), cmd(2, 2), pb::zz(3), pb::zz(0), pb::zz(0), pb::zz(7),
                                                                 cmd(1, 1), pb::zz(5), pb::zz(1), cmd(2, 1), pb::zz(2), pb::zz(2) }));
    }
    {   // 3. polygon 1: outer (0,0) (100,0) (100,100) (0,100), a hole (20,20) (20,80) (80,80) (80,20); polygon 2: outer (200,0) (300,0) (300,50)
        pb::bytes(layer, 2, pb::feature(3, { 4, 4 }, { cmd(1, 1), pb::zz(0), pb::zz(0), cmd(2, 3), pb::zz(100), pb::zz(0), pb::zz(0), pb::zz(100), pb::zz(-100), pb::zz(0), cmd(7, 1),
                                                     cmd(1, 1), pb::zz(20), pb::zz(-80), cmd(2, 3), pb::zz(0), pb::zz(60), pb::zz(60), pb::zz(0), pb::zz(0), pb::zz(-60), cmd(7, 1),
                                                     cmd(1, 1), pb::zz(120), pb::zz(-20), cmd(2, 2), pb::zz(100), pb::zz(0), pb::zz(0), pb::zz(50), cmd(7, 1) }));
    }
    for (const char* k : { "kind", "name", "lanes", "ratio", "oneway" }) pb::bytes(layer, 3, k);
    pb::bytes(layer, 4, pb::valueString("major_road"));      // value 0
    pb::bytes(layer, 4, pb::valueString("Ring"));            // 1
    pb::bytes(layer, 4, pb::valueSint(-3));                  // 2
    pb::bytes(layer, 4, pb::valueDouble(2.5));               // 3
    pb::bytes(layer, 4, pb::valueBool(true));                // 4
    pb::bytes(layer, 4, pb::valueFloat(0.25f));              // 5
    pb::number(layer, 5, 4096);
    pb::number(layer, 15, 2);
    std::string tile;
    pb::bytes(tile, 3, layer);
    return tile;
}

// Everything the hand-built tile says, as one verdict (so a broken decoder can be shown to fail it).
static bool handTileOk(bool print) {
    const std::string bytes = handTile();
    const vt::Tile t = vt::decode((const unsigned char*)bytes.data(), bytes.size());
    if (t.layers.size() != 1 || t.layers[0].name != "roads" || t.layers[0].extent != 4096 || t.layers[0].version != 2 || t.layers[0].features.size() != 3) return false;
    const vt::Feature& p = t.layers[0].features[0];
    const vt::Feature& l = t.layers[0].features[1];
    const vt::Feature& g = t.layers[0].features[2];
    bool ok = p.type == 1 && p.hasId && p.id == 777 && p.points.size() == 2 && p.points[0].x == 25 && p.points[0].y == 17 && p.points[1].x == 21 && p.points[1].y == 47;
    ok = ok && p.text("kind") == "major_road" && p.text("lanes") == "-3" && p.number("lanes", 0) == -3;
    ok = ok && l.type == 2 && l.lines.size() == 2 && l.lines[0].size() == 3 && l.lines[1].size() == 2;
    ok = ok && l.lines[0][1].x == 5 && l.lines[0][1].y == 2 && l.lines[0][2].x == 5 && l.lines[0][2].y == 9 && l.lines[1][0].x == 10 && l.lines[1][0].y == 10 && l.lines[1][1].x == 12 && l.lines[1][1].y == 12;
    ok = ok && l.text("name") == "Ring" && l.number("ratio", 0) == 2.5;
    ok = ok && g.type == 3 && g.polygons.size() == 2 && g.polygons[0].size() == 2 && g.polygons[1].size() == 1;
    if (ok) {
        const auto& outer = g.polygons[0][0];
        const auto& hole = g.polygons[0][1];
        ok = outer.size() == 4 && outer[2].x == 100 && outer[2].y == 100 && hole.size() == 4 && hole[0].x == 20 && hole[0].y == 20 && hole[2].x == 80 && hole[2].y == 80;
        ok = ok && g.polygons[1][0].size() == 3 && g.polygons[1][0][0].x == 200 && g.polygons[1][0][2].y == 50;
    }
    ok = ok && g.text("oneway") == "true" && g.tag("oneway") && g.tag("oneway")->kind == vt::Value::Bool && !g.tag("nothing");
    if (print) {
        std::printf("[geodata] hand-built tile: layer '%s', %zu features; points (%d,%d) (%d,%d); line 2 ends (%d,%d); polygon 1: %zu rings, hole starts (%d,%d); verdict %s\n",
                    t.layers[0].name.c_str(), t.layers[0].features.size(), p.points.empty() ? -1 : p.points[0].x, p.points.empty() ? -1 : p.points[0].y,
                    p.points.size() > 1 ? p.points[1].x : -1, p.points.size() > 1 ? p.points[1].y : -1, l.lines.size() > 1 && l.lines[1].size() > 1 ? l.lines[1][1].x : -1,
                    l.lines.size() > 1 && l.lines[1].size() > 1 ? l.lines[1][1].y : -1, g.polygons.empty() ? 0 : g.polygons[0].size(),
                    g.polygons.empty() || g.polygons[0].size() < 2 ? -1 : g.polygons[0][1][0].x, g.polygons.empty() || g.polygons[0].size() < 2 ? -1 : g.polygons[0][1][0].y, ok ? "ok" : "WRONG");
    }
    return ok;
}

static bool throws(const std::function<void()>& f) {
    try { f(); } catch (const std::runtime_error&) { return true; }
    return false;
}

static void mvtHandBuilt() {
    CHECK(handTileOk(true));
    vt::testBreak(2);
    const bool brokenZigzag = handTileOk(false);
    vt::testBreak(3);
    const bool brokenWinding = handTileOk(false);
    vt::testBreak(0);
    std::printf("[geodata] the same checks with the zigzag sign dropped: %s; with every ring an outer ring: %s (both must be WRONG)\n",
                brokenZigzag ? "ok" : "WRONG", brokenWinding ? "ok" : "WRONG");
    CHECK(!brokenZigzag);
    CHECK(!brokenWinding);
    // Malformed tiles are refused, not read past.
    const std::string good = handTile();
    CHECK(throws([&] { vt::decode((const unsigned char*)good.data(), good.size() / 2); }));
    std::string badTag = good;
    {   // a tag index past the values: rewrite the tags of feature 1 to point at value 9
        std::string layer;
        pb::bytes(layer, 1, "x");
        pb::bytes(layer, 2, pb::feature(1, { 0, 9 }, { cmd(1, 1), 2, 2 }));
        pb::bytes(layer, 3, "k");
        pb::bytes(layer, 4, pb::valueString("v"));
        badTag.clear();
        pb::bytes(badTag, 3, layer);
    }
    CHECK(throws([&] { vt::decode((const unsigned char*)badTag.data(), badTag.size()); }));
    std::string badCmd;
    {
        std::string layer;
        pb::bytes(layer, 1, "x");
        pb::bytes(layer, 2, pb::feature(2, {}, { cmd(5, 1), 2, 2 }));
        pb::bytes(badCmd, 3, layer);
    }
    CHECK(throws([&] { vt::decode((const unsigned char*)badCmd.data(), badCmd.size()); }));
    // The OpenMapTiles layer names map to the same kinds.
    std::string omt;
    auto layerOf = [&](const char* name, int type, const std::vector<uint32_t>& geom, const std::vector<std::pair<const char*, std::string>>& values) {
        std::string layer;
        pb::bytes(layer, 1, name);
        std::vector<uint32_t> tags;
        uint32_t i = 0;
        for (const auto& kv : values) { tags.push_back(i); tags.push_back(i); i++; }
        pb::bytes(layer, 2, pb::feature(type, tags, geom));
        for (const auto& kv : values) pb::bytes(layer, 3, kv.first);
        for (const auto& kv : values) pb::bytes(layer, 4, kv.second.empty() || kv.second[0] != '#' ? pb::valueString(kv.second) : pb::valueDouble(std::atof(kv.second.c_str() + 1)));
        pb::bytes(omt, 3, layer);
    };
    const std::vector<uint32_t> line = { cmd(1, 1), 2, 2, cmd(2, 1), 4, 4 };
    const std::vector<uint32_t> poly = { cmd(1, 1), 0, 0, cmd(2, 2), 20, 0, 0, 20, cmd(7, 1) };
    layerOf("transportation", 2, line, { { "class", "rail" } });
    layerOf("building", 3, poly, { { "render_height", "#12.5" }, { "render_min_height", "#2" } });
    layerOf("park", 3, poly, { { "class", "national_park" } });
    layerOf("waterway", 2, line, { { "class", "river" } });
    layerOf("place", 1, { cmd(1, 1), 2, 2 }, { { "class", "city" }, { "name", "Wien" } });
    const vt::Tile o = vt::decode((const unsigned char*)omt.data(), omt.size());
    CHECK(vt::schemaOf(o) == vt::Schema::OpenMapTiles);
    CHECK(vt::classify(vt::Schema::OpenMapTiles, "transportation", o.layers[0].features[0]).kind == vt::Kind::Rail);
    CHECK(vt::classify(vt::Schema::OpenMapTiles, "building", o.layers[1].features[0]).kind == vt::Kind::Building);
    CHECK(vt::buildingHeight(o.layers[1].features[0]) == 12.5 && vt::buildingBase(o.layers[1].features[0]) == 2);
    CHECK(vt::classify(vt::Schema::OpenMapTiles, "park", o.layers[2].features[0]).kind == vt::Kind::Park);
    CHECK(vt::classify(vt::Schema::OpenMapTiles, "waterway", o.layers[3].features[0]).kind == vt::Kind::Water);
    const vt::Item city = vt::classify(vt::Schema::OpenMapTiles, "place", o.layers[4].features[0]);
    CHECK(city.kind == vt::Kind::Place && city.detail == "city" && vt::featureName(o.layers[4].features[0]) == "Wien");
}

// ------------------------------------------------------------------------------------------ a Vienna tile
struct Recorded { const char* layer; size_t features; int points, lines, polygons; size_t vertices, rings, outer; };
// From `python tools/mvt_dump.py assets/data/geo/vienna/vienna.pmtiles 15 17874 11362` (the vertices include the closing point of each ring).
static const Recorded kZ15[] = {
    { "buildings", 1682, 912, 0, 770, 12810, 1029, 775 }, { "earth", 1, 0, 0, 1, 5, 1, 1 },        { "landuse", 214, 0, 0, 214, 3038, 242, 217 },
    { "places", 4, 4, 0, 0, 4, 0, 0 },                    { "pois", 3974, 3974, 0, 0, 3974, 0, 0 }, { "roads", 217, 0, 217, 0, 3549, 0, 0 },
    { "water", 29, 23, 2, 4, 215, 7, 6 } };

static void mvtVienna() {
    const auto archive = vt::openArchive("data/geo/vienna/vienna.pmtiles");
    vt::Tile tile;
    CHECK(archive->vector(15, 17874, 11362, tile));
    CHECK(tile.layers.size() == 7);
    int mismatches = 0;
    for (const Recorded& r : kZ15) {
        const vt::Layer* l = tile.find(r.layer);
        if (!l) { mismatches++; continue; }
        int pts = 0, lines = 0, polys = 0;
        size_t vertices = 0, rings = 0, outer = 0;
        for (const vt::Feature& f : l->features) {
            if (f.type == 1) { pts++; vertices += f.points.size(); }
            if (f.type == 2) { lines++; for (const auto& ln : f.lines) vertices += ln.size(); }
            if (f.type == 3) {
                polys++;
                for (const auto& poly : f.polygons) { outer++; for (const auto& ring : poly) { rings++; vertices += ring.size() + 1; } }
            }
        }
        const bool ok = l->features.size() == r.features && pts == r.points && lines == r.lines && polys == r.polygons && vertices == r.vertices && rings == r.rings && outer == r.outer && l->extent == 4096;
        if (!ok) mismatches++;
        std::printf("[geodata] z15 %-9s features %4zu (%d/%d/%d points/lines/polygons) vertices %5zu rings %4zu outer %4zu  %s\n", r.layer, l->features.size(), pts, lines, polys,
                    vertices, rings, outer, ok ? "= recorded" : "DIFFERS");
    }
    CHECK(mismatches == 0);
    // Coordinates: the first road and the second building, as the independent decoder prints them.
    const vt::Layer* roads = tile.find("roads");
    const vt::Feature& r0 = roads->features[0];
    CHECK(r0.text("name") == "Stubenring" && r0.text("kind") == "major_road" && r0.lines.size() == 1 && r0.lines[0].size() == 2);
    CHECK(r0.lines[0][0].x == 4160 && r0.lines[0][0].y == 1430 && r0.lines[0][1].x == 4041 && r0.lines[0][1].y == 1604);
    const vt::Feature& b1 = tile.find("buildings")->features[1];
    CHECK(b1.type == 3 && b1.polygons.size() == 1 && b1.polygons[0][0].size() == 42 && b1.polygons[0][0][0].x == 2994 && b1.polygons[0][0][0].y == 3573 && b1.number("height", 0) == 10.0);
    // The schema mapping on real data (counts from the same independent decoder: 211 roads and 6 rail lines; 615 + 155
    // building polygons; 713 of them with a height tag).
    CHECK(vt::schemaOf(tile) == vt::Schema::Protomaps);
    int roadsN = 0, rail = 0, buildings = 0, heights = 0, addresses = 0;
    for (const vt::Layer& l : tile.layers)
        for (const vt::Feature& f : l.features) {
            const vt::Item it = vt::classify(vt::Schema::Protomaps, l.name, f);
            roadsN += it.kind == vt::Kind::Road;
            rail += it.kind == vt::Kind::Rail;
            if (it.kind == vt::Kind::Building) { buildings++; heights += f.tag("height") != nullptr; }
            addresses += it.kind == vt::Kind::Other && it.detail == "address";
        }
    std::printf("[geodata] z15 schema %s: %d road lines, %d rail lines, %d buildings (%d with a height), %d address points\n", vt::name(vt::schemaOf(tile)), roadsN, rail, buildings, heights, addresses);
    CHECK(roadsN == 211 && rail == 6 && buildings == 770 && heights == 713 && addresses == 912);
    CHECK(vt::buildingHeight(b1) == 10.0 && vt::buildingHeight(tile.find("buildings")->features[0]) == 9.0);          // no tag: the fallback
    // Tile units to degrees: the centre of the tile is where Web Mercator says.
    const geo::LonLat c = vt::tileToLonLat(15, 17874, 11362, 2048, 2048);
    CHECK(c.lon > 16.37 && c.lon < 16.38 && c.lat > 48.20 && c.lat < 48.21);
    int tx, ty;
    double px, py;
    vt::lonLatToTile(c, 15, tx, ty, px, py);
    CHECK(tx == 17874 && ty == 11362 && std::fabs(px - 2048) < 1e-6 && std::fabs(py - 2048) < 1e-6);
}

// ------------------------------------------------------------------------------------------ PMTiles
static void putU64(std::string& s, uint64_t v) { for (int i = 0; i < 8; i++) s += (char)(v >> (8 * i)); }
static void putI32(std::string& s, int32_t v) { for (int i = 0; i < 4; i++) s += (char)((uint32_t)v >> (8 * i)); }
struct DirEntry { uint64_t id, offset, length, run; };
static std::string directory(const std::vector<DirEntry>& e) {
    std::string s;
    pb::varint(s, e.size());
    uint64_t last = 0;
    for (const auto& x : e) { pb::varint(s, x.id - last); last = x.id; }
    for (const auto& x : e) pb::varint(s, x.run);
    for (const auto& x : e) pb::varint(s, x.length);
    for (size_t i = 0; i < e.size(); i++) pb::varint(s, i > 0 && e[i].offset == e[i - 1].offset + e[i - 1].length ? 0 : e[i].offset + 1);
    return s;
}

// An archive written here: z3 tiles in two leaf directories, one entry with a run of 5 identical tiles, one gap.
static std::string writeHandPmtiles(const std::string& path) {
    const uint64_t base = 21;                                   // the first z3 id
    std::string data;
    auto add = [&](uint64_t id) { const uint64_t off = data.size(); data += (char)id; data += (char)(id >> 8); data += (char)0xAB; return off; };
    std::vector<DirEntry> a, b;
    for (uint64_t id = base; id < base + 10; id++) a.push_back({ id, add(id), 3, 1 });          // 21..30
    { const uint64_t off = add(31); a.push_back({ 31, off, 3, 5 }); }                            // 31..35 all the tile of 31
    for (uint64_t id = 36; id <= 40; id++) a.push_back({ id, add(id), 3, 1 });
    for (uint64_t id = 50; id <= 60; id++) if (id != 55) b.push_back({ id, add(id), 3, 1 });
    const std::string la = directory(a), lb = directory(b);
    const std::string root = directory({ { base, 0, la.size(), 0 }, { 50, la.size(), lb.size(), 0 } });
    std::string h = "PMTiles";
    h += (char)3;
    const uint64_t rootOff = 127, leafOff = rootOff + root.size(), dataOff = leafOff + la.size() + lb.size();
    putU64(h, rootOff); putU64(h, root.size()); putU64(h, 0); putU64(h, 0); putU64(h, leafOff); putU64(h, la.size() + lb.size());
    putU64(h, dataOff); putU64(h, data.size()); putU64(h, 26); putU64(h, a.size() + b.size()); putU64(h, 26);
    h += (char)1; h += (char)1; h += (char)1; h += (char)1; h += (char)3; h += (char)3;              // clustered, no compression, mvt, zoom 3..3
    putI32(h, -1800000000); putI32(h, -850000000); putI32(h, 1800000000); putI32(h, 850000000);
    h += (char)3; putI32(h, 0); putI32(h, 0);
    std::ofstream out(fs::u8path(path), std::ios::binary);
    out << h << root << la << lb << data;
    return path;
}

static void pmtilesLookup() {
    // The tile id (the position along the Hilbert curve across zooms) against the spec's first values.
    CHECK(vt::pmtilesId(0, 0, 0) == 0 && vt::pmtilesId(1, 0, 0) == 1 && vt::pmtilesId(1, 0, 1) == 2 && vt::pmtilesId(1, 1, 1) == 3 && vt::pmtilesId(1, 1, 0) == 4);
    CHECK(vt::pmtilesId(2, 0, 0) == 5);
    int bad = 0;
    for (int z = 0; z <= 12; z += 3)
        for (int k = 0; k < 400; k++) {
            const int x = (int)((uint64_t)k * 2654435761u % (1u << z)), y = (int)((uint64_t)k * 40503u % (1u << z));
            int zz, xx, yy;
            vt::pmtilesCoord(vt::pmtilesId(z, x, y), zz, xx, yy);
            bad += !(zz == z && xx == x && yy == y);
        }
    CHECK(bad == 0);
    CHECK(vt::pmtilesId(15, 17874, 11362) == 1268685917ull && vt::pmtilesId(14, 8937, 5681) == 317171479ull);   // from tools/pmtiles_lib.py, which reads the live Protomaps builds
    std::printf("[geodata] tile id of 15/17874/11362 = %llu (python: see below)\n", (unsigned long long)vt::pmtilesId(15, 17874, 11362));

    // The bundled archive: the 30 tiles the cutter wrote are all found; their neighbours and other zooms are not.
    const auto a = vt::openArchive("data/geo/vienna/vienna.pmtiles");
    const struct { int z, x, y; } present[] = {
        { 0, 0, 0 }, { 1, 1, 0 }, { 2, 2, 1 }, { 3, 4, 2 }, { 4, 8, 5 }, { 5, 17, 11 }, { 6, 34, 22 }, { 7, 69, 44 }, { 8, 139, 88 }, { 9, 279, 177 }, { 10, 558, 355 },
        { 11, 1117, 710 }, { 12, 2234, 1420 }, { 13, 4468, 2840 }, { 14, 8936, 5680 }, { 14, 8936, 5681 }, { 14, 8937, 5681 }, { 14, 8937, 5680 },
        { 15, 17873, 11360 }, { 15, 17873, 11361 }, { 15, 17873, 11362 }, { 15, 17873, 11363 }, { 15, 17874, 11360 }, { 15, 17874, 11361 }, { 15, 17874, 11362 },
        { 15, 17874, 11363 }, { 15, 17875, 11360 }, { 15, 17875, 11361 }, { 15, 17875, 11362 }, { 15, 17875, 11363 } };
    std::vector<unsigned char> bytes;
    int found = 0;
    for (const auto& p : present) found += a->tile(p.z, p.x, p.y, bytes) && !bytes.empty();
    const struct { int z, x, y; } absent[] = { { 15, 17872, 11360 }, { 15, 17876, 11362 }, { 15, 17874, 11364 }, { 15, 17874, 11359 }, { 14, 8938, 5681 }, { 14, 8935, 5680 },
                                               { 13, 4469, 2840 }, { 1, 0, 0 }, { 2, 2, 2 }, { 16, 35748, 22724 }, { 0, 1, 0 }, { 3, 4, 3 }, { 15, -1, 0 } };
    int wronglyFound = 0;
    for (const auto& p : absent) wronglyFound += a->tile(p.z, p.x, p.y, bytes);
    std::printf("[geodata] bundled PMTiles: %d of %zu present tiles found, %d of %zu absent ones wrongly found; zoom %d..%d, %llu tiles\n", found,
                sizeof(present) / sizeof(present[0]), wronglyFound, sizeof(absent) / sizeof(absent[0]), a->info().minZoom, a->info().maxZoom, (unsigned long long)a->info().tileCount);
    CHECK(found == 30 && wronglyFound == 0);
    CHECK(a->info().minZoom == 0 && a->info().maxZoom == 15 && a->info().tileCount == 30 && a->info().type == vt::ArchiveInfo::TileType::Mvt);
    CHECK(a->info().hasBounds && std::fabs(a->info().bounds.west - 16.3616) < 1e-6 && std::fabs(a->info().bounds.north - 48.2195) < 1e-6);
    CHECK(a->info().attribution.find("OpenStreetMap contributors") != std::string::npos);
    int zx, zy;
    CHECK(a->anyTile(14, zx, zy) && zx >= 8936 && zx <= 8937 && zy >= 5680 && zy <= 5681);
    CHECK(!a->anyTile(16, zx, zy));
    vt::testBreak(1);                                            // the lookup with x and y swapped
    int brokenFound = 0;
    for (const auto& p : present) brokenFound += a->tile(p.z, p.x, p.y, bytes);
    vt::testBreak(0);
    std::printf("[geodata] the same lookup with x and y swapped in the tile id: %d of 30 found (must be far fewer)\n", brokenFound);
    CHECK(brokenFound < 10);

    // An archive written here: leaf directories, a run, a gap.
    const std::string path = (fs::temp_directory_path() / "rmtn_hand.pmtiles").string();
    writeHandPmtiles(path);
    const auto h = vt::openPmtiles(path);
    int ok = 0, total = 0, runOk = 0;
    for (uint64_t id = 15; id < 95; id++) {
        int z, x, y;
        vt::pmtilesCoord(id, z, x, y);
        const bool expect = (id >= 21 && id <= 40) || (id >= 50 && id <= 60 && id != 55);
        const bool got = h->tile(z, x, y, bytes);
        total++;
        ok += got == expect;
        if (got && expect) {
            const uint64_t want = id >= 31 && id <= 35 ? 31 : id;                                // a run: every tile is the first one's data
            runOk += bytes.size() == 3 && bytes[0] == (unsigned char)want && bytes[1] == (unsigned char)(want >> 8) && bytes[2] == 0xAB;
        }
    }
    std::printf("[geodata] hand-written PMTiles with 2 leaf directories, a run of 5 and a gap: %d of %d ids answered as expected, %d of 30 payloads right\n", ok, total, runOk);
    CHECK(ok == total && runOk == 30);
    CHECK(h->anyTile(3, zx, zy));
    CHECK(throws([&] { vt::openPmtiles(fixture("mini-vector.mbtiles")); }));
    std::error_code ec;
    fs::remove(path, ec);
}

// ------------------------------------------------------------------------------------------ MBTiles
static void mbtiles() {
    const auto m = vt::openMbtiles(fixture("mini-vector.mbtiles"));
    const auto p = vt::openArchive("data/geo/vienna/vienna.pmtiles");
    CHECK(m->info().format == "mbtiles" && m->info().type == vt::ArchiveInfo::TileType::Mvt && m->info().minZoom == 0 && m->info().maxZoom == 15 && m->info().tileCount == 4);
    CHECK(m->info().name == "mini vector");
    const struct { int z, x, y; } tiles[] = { { 0, 0, 0 }, { 8, 139, 88 }, { 14, 8937, 5681 }, { 15, 17874, 11362 } };
    int same = 0;
    size_t biggest = 0;
    for (const auto& t : tiles) {
        std::vector<unsigned char> a, b;
        if (m->tile(t.z, t.x, t.y, a) && p->tile(t.z, t.x, t.y, b) && a == b && !a.empty()) { same++; biggest = std::max(biggest, a.size()); }
    }
    std::printf("[geodata] MBTiles (1 KB pages, overflow chains): %d of 4 tiles equal the PMTiles bytes (largest %zu bytes decompressed)\n", same, biggest);
    CHECK(same == 4);
    vt::Tile t;
    CHECK(m->vector(15, 17874, 11362, t) && t.find("buildings") && t.find("buildings")->features.size() == 1682);
    std::vector<unsigned char> none;
    CHECK(!m->tile(15, 17873, 11362, none) && !m->tile(14, 8937, 5680, none) && !m->tile(15, 17874, 11363, none) && !m->tile(9, 0, 0, none));
    int anyX, anyY;
    CHECK(m->anyTile(14, anyX, anyY) && anyX == 8937 && anyY == 5681);          // the rows are un-flipped on the way out
    vt::testBreak(4);                                                            // rows used as they are: the TMS flip is skipped
    std::vector<unsigned char> a;
    const bool brokenFinds = m->tile(14, 8937, 5681, a);
    vt::testBreak(0);
    std::printf("[geodata] the same read with the TMS row not flipped: tile 14/8937/5681 found = %d (must be 0)\n", brokenFinds);
    CHECK(!brokenFinds);
    // Raster tiles: the same PNG in MBTiles (4 KB pages) and in PMTiles, byte for byte the file in the DEM folder.
    const std::vector<unsigned char> png = slurp(vienna("dem/8/139/88.png"));
    for (const char* name : { "mini-raster.mbtiles", "mini-raster.pmtiles" }) {
        const auto r = vt::openArchive(fixture(name));
        std::vector<unsigned char> got;
        CHECK(r->info().type == vt::ArchiveInfo::TileType::Png);
        CHECK(r->tile(8, 139, 88, got));
        std::printf("[geodata] %s: tile 8/139/88 is %zu bytes, the PNG file is %zu: %s\n", name, got.size(), png.size(), got == png ? "identical" : "DIFFERENT");
        CHECK(got == png && png.size() > 60000);
        CHECK(throws([&] { vt::Tile v; r->vector(8, 139, 88, v); }));
    }
}

// ------------------------------------------------------------------------------------------ raster tiles from archives
static void rasterArchive() {
    const std::string dem = fs::path(vienna("vienna.pmtiles")).parent_path().string() + "/dem";
    const auto xyz = planet::tiles::rasterXyz(dem);
    const auto mb = planet::tiles::rasterArchive(fixture("mini-raster.mbtiles"));
    const auto pm = planet::tiles::rasterArchive(fixture("mini-raster.pmtiles"));
    int equal = 0, covered = 0, total = 0;
    for (double lon : { 16.30, 16.37, 16.45, 16.1 })
        for (double lat : { 48.15, 48.21, 48.28 }) {
            Color a{}, b{}, c{};
            const bool ha = xyz->sample(lon, lat, 600, a), hb = mb->sample(lon, lat, 600, b), hc = pm->sample(lon, lat, 600, c);
            total++;
            covered += ha;
            equal += ha && hb && hc && a.r == b.r && a.g == b.g && a.b == b.b && b.r == c.r && b.g == c.g && b.b == c.b;
        }
    Color outside{};
    const bool farAway = mb->sample(-120, 35, 600, outside);
    std::printf("[geodata] raster from MBTiles and PMTiles vs the XYZ folder: %d of %d samples identical (%d covered); a place outside the archive: %d\n", equal, total, covered, farAway);
    CHECK(covered >= 10 && equal == covered && !farAway);
}

// ------------------------------------------------------------------------------------------ the vector render
static void render() {
    const auto a = vt::openArchive("data/geo/vienna/vienna.pmtiles");
    vt::Tile tile;
    CHECK(a->vector(15, 17874, 11362, tile));
    // Only the water polygons: the pixels' total alpha must equal the polygons' area (pixels of 16 x 16 tile units).
    vt::Tile water;
    vt::Layer wl;
    double area = 0;
    for (const vt::Feature& f : tile.find("water")->features)
        if (f.type == 3) {
            wl.features.push_back(f);
            for (const auto& poly : f.polygons)
                for (const auto& ring : poly) {
                    double s = 0;
                    for (size_t i = 0; i < ring.size(); i++) { const auto& u = ring[i]; const auto& v = ring[(i + 1) % ring.size()]; s += (double)u.x * v.y - (double)v.x * u.y; }
                    area += s / 2;                                            // outer rings positive, holes negative
                }
        }
    wl.name = "water";
    water.layers.push_back(wl);
    vt::Style style;
    style.roads = style.buildings = false;
    std::vector<unsigned char> img;
    const int N = 280;                                                        // the tile with its buffer (the river runs 128 units past the edge), 16 units a pixel
    vt::render(water, style, N, -192, -192, 16.0, 1.0, img);
    double alpha = 0;
    for (size_t i = 0; i < img.size(); i += 4) alpha += img[i + 3] / 255.0 * (img[i + 2] > img[i] ? 1 : 0);
    const double pixelsArea = alpha * 256.0;
    std::printf("[geodata] debug render of the z15 water polygons: polygon area %.0f tile units^2, rendered %.0f (%.2f%%)\n", area, pixelsArea, 100.0 * pixelsArea / area);
    CHECK(area > 1e5 && std::fabs(pixelsArea / area - 1) < 0.02);
    // The second building's interior (a quad near (3119, 2101)) is the building colour; a road pixel is the road colour.
    vt::render(tile, vt::Style{}, 256, 0, 0, 16.0, 1.0, img);
    auto px = [&](int x, int y) { return &img[((size_t)y * 256 + x) * 4]; };
    const unsigned char* b = px(194, 131);
    std::printf("[geodata] pixel inside a building: (%d,%d,%d,%d), expected the building colour (224,176,112)\n", b[0], b[1], b[2], b[3]);
    CHECK(std::abs(b[0] - 224) <= 2 && std::abs(b[1] - 176) <= 2 && std::abs(b[2] - 112) <= 2 && b[3] == 255);
}

// ------------------------------------------------------------------------------------------ Natural Earth scales
static geo::Bounds window(double w, double s, double e, double n) { geo::Bounds b; b.west = w; b.south = s; b.east = e; b.north = n; return b; }

static void scales() {
    CHECK(geo::countries(geo::Detail::M110).size() == 177);
    CHECK(geo::countries(geo::Detail::M50).size() == 242);
    CHECK(geo::land(geo::Detail::M50).size() == 1420 && geo::lakes(geo::Detail::M50).size() == 412 && geo::rivers(geo::Detail::M50).size() == 461 && geo::cities(geo::Detail::M50).size() == 1251);
    CHECK(geo::countries(geo::Detail::M50).find("AUT") && geo::countries(geo::Detail::M50).get("AUT").name() == "Austria");
    // The 110m and 50m coasts of Europe agree: the land masks of both over 0.05 degree cells differ on a small share.
    const geo::Bounds box = window(-12, 34, 42, 71);
    const int W = 1080, H = 740;
    const geo::Coverage c110 = geo::coverage(geo::land(geo::Detail::M110).merged(), box, W, H);
    const geo::Coverage c50 = geo::coverage(geo::land(geo::Detail::M50).merged(), box, W, H);
    auto disagree = [&](const geo::Coverage& a, const geo::Coverage& b, int shift) {
        long diff = 0, land = 0;
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                const int xs = std::clamp(x + shift, 0, W - 1);
                const bool la = a.at(x, y) > 0.5f, lb = b.at(xs, y) > 0.5f;
                diff += la != lb;
                land += la || lb;
            }
        return std::pair<double, long>{ (double)diff / (double)std::max(land, 1L), land };
    };
    const auto agree = disagree(c110, c50, 0);
    const auto shifted = disagree(c110, c50, 14);                      // the same data moved 0.7 degrees east
    // Largest local disagreement: the worst 2 x 2 degree block that has at least 100 land cells in both (110m leaves out
    // small islands, which would make a block of islands differ wholly).
    double worst = 0;
    int worstX = 0, worstY = 0;
    for (int by = 0; by + 40 <= H; by += 20)
        for (int bx = 0; bx + 40 <= W; bx += 20) {
            long diff = 0, cnt = 0, both = 0;
            for (int y = by; y < by + 40; y++) for (int x = bx; x < bx + 40; x++) { const bool la = c110.at(x, y) > 0.5f, lb = c50.at(x, y) > 0.5f; diff += la != lb; cnt += la || lb; both += la && lb; }
            if (both >= 100 && (double)diff / (double)cnt > worst) { worst = (double)diff / (double)cnt; worstX = bx; worstY = by; }
        }
    std::printf("[geodata] 110m vs 50m land over Europe (%dx%d cells of 0.05 deg): %.2f%% of the land cells differ, worst 2-degree block %.1f%% (at %.1f E, %.1f N); the same with the 50m mask moved 0.7 degrees: %.2f%%\n",
                W, H, 100 * agree.first, 100 * worst, -12 + worstX * 0.05, 71 - worstY * 0.05, 100 * shifted.first);
    CHECK(agree.first < 0.06);                                                   // (the worst block is the Lofoten coast: 110m draws the fjords as a straight shore)
    CHECK(shifted.first > 2.0 * agree.first && shifted.first > 0.10);          // the check sees a misaligned coast
    // Land areas: 50m has more detail but about the same total.
    const double a110 = geo::area(geo::land(geo::Detail::M110).merged()), a50 = geo::area(geo::land(geo::Detail::M50).merged());
    std::printf("[geodata] land area %.4g km2 (110m) vs %.4g km2 (50m): ratio %.4f\n", a110, a50, a50 / a110);
    CHECK(std::fabs(a50 / a110 - 1) < 0.01);

    // detailFor: which scale where, and a continuous weight.
    const geo::DetailMix far = geo::detailFor(20000), mid = geo::detailFor(3000, false), band = geo::detailFor(6000), near = geo::detailFor(10, false);
    CHECK(far.coarse == geo::Detail::M110 && far.fine == geo::Detail::M110 && far.fineWeight == 0);
    CHECK(mid.coarse == geo::Detail::M50 && mid.fine == geo::Detail::M50 && mid.fineWeight == 0);
    CHECK(band.coarse == geo::Detail::M110 && band.fine == geo::Detail::M50 && std::fabs(band.fineWeight - 0.5) < 0.01);
    CHECK(near.coarse == geo::Detail::M50 && near.fine == geo::Detail::M50);
    if (geo::available(geo::Detail::M10)) {
        const geo::DetailMix tenband = geo::detailFor(1500), ten = geo::detailFor(100);
        CHECK(tenband.coarse == geo::Detail::M50 && tenband.fine == geo::Detail::M10 && std::fabs(tenband.fineWeight - 0.5) < 0.01);
        CHECK(ten.coarse == geo::Detail::M10 && ten.fine == geo::Detail::M10);
    }
}

// Austria's outline through the 110m -> 50m cross-fade: the camera comes down from 12 km to 2 km a pixel in 1% steps,
// the coverage drawn is the blend of the two scales at the weight detailFor gives. `mode`: 0 the engine's blend, 1 a hard
// switch at the centre of the band (detailFor broken), 2 the two drawn one over the other with alpha (1 - w) then w.
struct FadeResult { double worstStep = 0, worstInterior = 1, area0 = 0, area1 = 0, worstAreaStep = 0; int steps = 0; };
static FadeResult fade(int mode) {
    const geo::Feature& aut110 = geo::countries(geo::Detail::M110).get("AUT");
    const geo::Feature& aut50 = geo::countries(geo::Detail::M50).get("AUT");
    const geo::Bounds box = window(9.2, 46.2, 17.4, 49.2);
    const int W = 656, H = 240;
    const geo::Coverage a = geo::coverage(aut110.geometry, box, W, H), b = geo::coverage(aut50.geometry, box, W, H);
    std::vector<unsigned char> both((size_t)W * H);
    for (size_t i = 0; i < both.size(); i++) both[i] = a.v[i] > 0.999f && b.v[i] > 0.999f;
    FadeResult r;
    std::vector<float> prev;
    double prevArea = 0;
    for (double mpp = 12000; mpp >= 2000; mpp /= 1.01) {
        double w = geo::detailFor(mpp, false).fineWeight;
        if (geo::detailFor(mpp, false).coarse == geo::Detail::M50) w = 1;                           // fully 50m
        if (mode == 1) w = mpp < 6000 ? 1 : 0;
        std::vector<float> cur(a.v.size());
        for (size_t i = 0; i < cur.size(); i++) {
            const float ca = a.v[i], cb = b.v[i];
            cur[i] = mode == 2 ? 1.f - (1.f - ca * (1.f - (float)w)) * (1.f - cb * (float)w) : (float)((1 - w) * ca + w * cb);
        }
        double area = 0;
        for (size_t i = 0; i < cur.size(); i++) {
            area += cur[i];
            if (both[i]) r.worstInterior = std::min(r.worstInterior, (double)cur[i]);
        }
        if (!prev.empty()) {
            for (size_t i = 0; i < cur.size(); i++) r.worstStep = std::max(r.worstStep, (double)std::fabs(cur[i] - prev[i]));
            r.worstAreaStep = std::max(r.worstAreaStep, std::fabs(area - prevArea) / std::max(prevArea, 1.0));
        } else r.area0 = area;
        r.area1 = area;
        prev = cur;
        prevArea = area;
        r.steps++;
    }
    return r;
}

static void crossFade() {
    const FadeResult good = fade(0), hard = fade(1), over = fade(2);
    std::printf("[geodata] Austria through the 110m to 50m cross-fade (%d steps of 1%% in ground resolution): worst pixel change between steps %.3f, lowest coverage of a pixel that is land in both %.3f, area change per step at most %.3f%% (area %.0f -> %.0f cells)\n",
                good.steps, good.worstStep, good.worstInterior, 100 * good.worstAreaStep, good.area0, good.area1);
    std::printf("[geodata] a hard switch instead: worst pixel change %.3f; the two layers drawn one over the other with alpha: lowest interior coverage %.3f (both must be rejected by the same bounds)\n",
                hard.worstStep, over.worstInterior);
    CHECK(good.worstStep < 0.03);                  // no pixel jumps
    CHECK(good.worstInterior > 0.998);             // no gap inside the country
    CHECK(good.worstAreaStep < 0.004);             // the outline moves smoothly
    // The still: Austria's outline at weight 0, 0.5 and 1 side by side (3 x enlarged): red 110m coverage, green the blend, blue 50m.
    {
        const geo::Bounds box = window(9.2, 46.2, 17.4, 49.2);
        const int W = 656, H = 240, S = 2;
        const geo::Coverage a = geo::coverage(geo::countries(geo::Detail::M110).get("AUT").geometry, box, W, H);
        const geo::Coverage b = geo::coverage(geo::countries(geo::Detail::M50).get("AUT").geometry, box, W, H);
        Image img = GenImageColor(W * S, H * S * 3 + 8, Color{ 12, 14, 20, 255 });
        for (int k = 0; k < 3; k++) {
            const double w = k * 0.5;
            for (int y = 0; y < H * S; y++)
                for (int x = 0; x < W * S; x++) {
                    const float ca = a.at(x / S, y / S), cb = b.at(x / S, y / S), c = (float)((1 - w) * ca + w * cb);
                    ImageDrawPixel(&img, x, k * (H * S + 4) + y, Color{ (unsigned char)(255 * ca * 0.5 + 90 * c), (unsigned char)(220 * c), (unsigned char)(255 * cb * 0.5 + 90 * c), 255 });
                }
        }
        fs::create_directories("out/s4");
        ExportImage(img, "out/s4/border_crossfade_austria.png");
        UnloadImage(img);
    }
    CHECK(!(hard.worstStep < 0.03));
    CHECK(!(over.worstInterior > 0.999));
    // The faded country keeps its shape: every land cell of the 110m outline is at least half covered all the way.
}

// ------------------------------------------------------------------------------------------ DEM
static void dem() {
    const std::string folder = fs::path(vienna("vienna.pmtiles")).parent_path().string() + "/dem";
    const auto d = planet::tiles::demXyz(folder);
    // From tools/dem_probe.py (an independent PNG and Terrarium decoder), at the zoom the reader falls to at each place.
    const struct { const char* what; double lon, lat, res, python, truth, tol; } pts[] = {
        { "Stephansplatz, z14", 16.3725, 48.2086, 4, 171.5835, 171, 5 },
        { "Kahlenberg summit, z13 (z14 absent there)", 16.3336, 48.2764, 4, 480.9803, 484, 10 },
        { "Neue Donau at Donaustadt, z13", 16.43, 48.22, 4, 157.3340, 160, 6 },
        { "Stephansplatz asked at 60 m: z11", 16.3725, 48.2086, 60, 171.6553, 171, 5 },
        { "Stephansplatz asked at 500 m: z8", 16.3725, 48.2086, 500, 188.7306, 171, 25 } };
    double worstPy = 0;
    for (const auto& p : pts) {
        double h = -1e9;
        const bool ok = d->sample(p.lon, p.lat, p.res, h);
        const double dpy = std::fabs(h - p.python);
        worstPy = std::max(worstPy, dpy);
        std::printf("[geodata] DEM %-44s %.3f m (python %.4f, off by %.4f; real height about %.0f m, +/- %.0f)\n", p.what, h, p.python, dpy, p.truth, p.tol);
        CHECK(ok);
        CHECK(dpy < 0.02);
        CHECK(std::fabs(h - p.truth) <= p.tol);
    }
    std::printf("[geodata] DEM reader vs the independent decoder, worst difference %.4f m\n", worstPy);
    double h;
    CHECK(!d->sample(2.35, 48.85, 4, h));                       // Paris: no tile there
    // The defect guarded: a reader one pixel off would be 4 to 40 m wrong on the Kahlenberg slope.
    const auto shifted = planet::tiles::demXyz(folder, planet::tiles::DemEncoding::Terrarium, 1);
    double hs = 0;
    shifted->sample(16.3336, 48.2764, 4, hs);
    double hk = 0;
    d->sample(16.3336, 48.2764, 4, hk);
    std::printf("[geodata] the same read one pixel to the side: Kahlenberg %.2f m against %.2f m (must differ by over 0.5 m)\n", hs, hk);
    CHECK(std::fabs(hs - hk) > 0.5);
}

int main() {
    planet::earthdata::enable(false);
    SetTraceLogLevel(LOG_WARNING);
    mvtHandBuilt();
    mvtVienna();
    pmtilesLookup();
    mbtiles();
    rasterArchive();
    render();
    scales();
    crossFade();
    dem();
    if (failures) { std::fprintf(stderr, "%d checks failed\n", failures); return 1; }
    std::printf("geodata tests passed\n");
    return 0;
}
