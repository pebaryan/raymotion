// rmtn/geo_vt.hpp -- geo::vt (S4 of 0.16): offline map tiles. A reader for PMTiles v3 and MBTiles archives, a Mapbox
// Vector Tile decoder, the layer mapping of the two common schemas, and a flat renderer for debugging.
//
//     auto vienna = geo::vt::openArchive("data/geo/vienna/vienna.pmtiles");     // by extension; throws if unreadable
//     geo::vt::Tile tile;
//     if (vienna->vector(15, 17874, 11362, tile))                               // z, x, y (XYZ: y down from the north)
//         for (const geo::vt::Layer& layer : tile.layers)
//             for (const geo::vt::Feature& f : layer.features) ...              // geometry in tile units 0..extent
//
// Nothing here touches the network: it reads files. No new dependency: PMTiles directories and tiles are gzip (the
// inflate is the one inside stb_image), MBTiles is read by a small read-only SQLite page reader (the `tiles` table).
// Brotli and zstd archives are refused with a message. Schemas: docs/planet.md, "S4".
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include "geo.hpp"

namespace rmtn {
namespace geo {
namespace vt {

// ---------------------------------------------------------------- Mapbox Vector Tile

struct Pt {
    int x = 0, y = 0;      // tile units, 0..extent across the tile, y down; a tile has a buffer, so values run a little outside
};

// A property value: a string, a number (any of the numeric kinds) or a bool.
struct Value {
    enum Kind { None, String, Number, Bool } kind = None;
    std::string text;
    double number = 0;
    std::string str() const;                   // the value as text ("" for None)
    double num(double fallback = 0) const;     // a Number, or a String that parses as one, else `fallback`
};

struct Feature {
    uint64_t id = 0;
    bool hasId = false;
    int type = 0;                                              // 1 points, 2 lines, 3 polygons
    std::vector<std::pair<std::string, Value>> tags;
    std::vector<Pt> points;                                    // type 1
    std::vector<std::vector<Pt>> lines;                        // type 2
    std::vector<std::vector<std::vector<Pt>>> polygons;        // type 3: each an outer ring then its holes (rings are not closed by a repeated point)
    const Value* tag(const std::string& key) const;
    std::string text(const std::string& key) const;            // "" when absent
    double number(const std::string& key, double fallback) const;
};

struct Layer {
    std::string name;
    int extent = 4096;
    int version = 1;
    std::vector<Feature> features;
};

struct Tile {
    std::vector<Layer> layers;
    const Layer* find(const std::string& name) const;
    size_t featureCount() const;
};

// Decodes a vector tile (protobuf, as in the Mapbox Vector Tile spec 2.1); a gzip-compressed tile is inflated first.
// Throws std::runtime_error on malformed input (a truncated message, a bad geometry command, a tag out of range).
Tile decode(const unsigned char* data, size_t size);
inline Tile decode(const std::vector<unsigned char>& bytes) { return decode(bytes.data(), bytes.size()); }

// gzip (RFC 1952) or raw deflate bytes to the data; throws std::runtime_error when corrupt.
std::vector<unsigned char> gunzip(const unsigned char* data, size_t size);

// ---------------------------------------------------------------- schemas

// What a feature is, whatever the schema calls it.
enum class Kind { Other, Earth, Water, Park, LandUse, Natural, Road, Rail, Building, Place, Boundary, Poi };
enum class Schema { Unknown, Protomaps, OpenMapTiles };

struct Item {
    Kind kind = Kind::Other;
    std::string detail;          // the feature's own class: "minor_road", "park", "river", "locality", "building_part" ...
};

// The schema a tile is in: Protomaps basemap (v3, v4: earth, water, natural, landuse, roads, buildings, places, pois,
// boundaries, transit) or OpenMapTiles (water, waterway, landcover, landuse, park, transportation, building, place,
// boundary, poi). Looked at by layer names.
Schema schemaOf(const Tile& tile);
const char* name(Schema s);
// The kind of a feature of layer `layer` in `schema` (see the table in docs/planet.md).
Item classify(Schema schema, const std::string& layer, const Feature& f);
// A building's height in metres: `height`, else `render_height` (OpenMapTiles), else `building:levels` / `levels` x
// `levelHeight`, else `fallback`. `base`: min_height / render_min_height, else 0.
double buildingHeight(const Feature& f, double fallback = 9.0, double levelHeight = 3.0);
double buildingBase(const Feature& f);
// A road's width in metres from its class (highways 14, major 10, minor 6, paths 2 ...).
double roadWidth(const Item& road);
// The name of a place or road in the feature (`name`), "" when none.
std::string featureName(const Feature& f);

// ---------------------------------------------------------------- places in the tile pyramid

// Web Mercator. (tx, ty) of zoom z; (px, py) in tile units 0..extent inside it.
LonLat tileToLonLat(int z, int tx, int ty, double px, double py, int extent = 4096);
void lonLatToTile(LonLat p, int z, int& tx, int& ty, double& px, double& py, int extent = 4096);

// ---------------------------------------------------------------- archives

struct ArchiveInfo {
    enum class TileType { Unknown, Mvt, Png, Jpeg, Webp, Avif } type = TileType::Unknown;
    std::string format;          // "pmtiles" or "mbtiles"
    int minZoom = 0, maxZoom = 0;
    bool hasBounds = false;
    Bounds bounds;
    std::string name, attribution, description, json;     // from the metadata ("json": the raw metadata text)
    uint64_t tileCount = 0;      // 0 when unknown
    int tileSize = 0;            // pixels, raster archives (0: not known until one is read)
};

class Archive {
public:
    virtual ~Archive() = default;
    virtual const ArchiveInfo& info() const = 0;
    // The tile's bytes, decompressed, or false when the archive has no such tile. XYZ addressing (y down from the north)
    // for both formats (MBTiles' flipped rows are undone inside).
    virtual bool tile(int z, int x, int y, std::vector<unsigned char>& out) const = 0;
    // Any one tile of zoom `z` (false when there is none): for probing the size of raster tiles.
    virtual bool anyTile(int z, int& x, int& y) const = 0;
    // A vector tile decoded; false when absent. Throws if the archive's tiles are not vector tiles.
    bool vector(int z, int x, int y, Tile& out) const;
};

std::shared_ptr<const Archive> openPmtiles(const std::string& path);
std::shared_ptr<const Archive> openMbtiles(const std::string& path);
// By extension (.pmtiles or .mbtiles), the path resolved like media files. Archives are shared: opening the same path
// again returns the same object. Throws std::runtime_error naming the path.
std::shared_ptr<const Archive> openArchive(const std::string& path);

// The PMTiles tile id (position on the Hilbert curve across zooms) of z/x/y, and the inverse. Exposed for the tests.
uint64_t pmtilesId(int z, int x, int y);
void pmtilesCoord(uint64_t id, int& z, int& x, int& y);
// Tests only: 1 breaks the PMTiles lookup (x and y swapped in the id), 2 the MVT zigzag decoding, 3 the polygon
// winding rule (every ring an outer ring), 4 MBTiles rows left unflipped.
void testBreak(int what);

// ---------------------------------------------------------------- a flat picture of a tile (debugging, and the ground-draped layer)

// Colours of the debug render, as 0xRRGGBBAA.
struct Style {
    uint32_t earth = 0, water = 0x3f7fd0ff, park = 0x5fae5fff, landuse = 0xc9d8a6ff, natural = 0x8fc27aff;
    uint32_t building = 0xe0b070ff, road = 0xf2efe8ff, minorRoad = 0xdad6cdff, path = 0xb89878ff, rail = 0x555555ff;
    bool roads = true, buildings = true, outlines = true;
    double roadScale = 1.0;      // multiplies the road widths
    int minZoom = 14;            // the drape (planet::tiles::rasterVector) draws nothing coarser than this zoom: a map of a region at 20 m a pixel is smears of roads
};
// Paints data tile `tile` into `rgba` (size x size, straight alpha, transparent where nothing is drawn) as the part of
// it that starts at (x0, y0) tile units with `unitsPerPixel` tile units to a pixel. Anti-aliased by 2x2 sampling;
// painter's order: earth, land use, natural, parks, water, rail, roads, buildings.
void render(const Tile& tile, const Style& style, int size, double x0, double y0, double unitsPerPixel,
            double metresPerUnit, std::vector<unsigned char>& rgba);

} } } // rmtn::geo::vt
