// rmtn/planet_tiles.hpp -- planet:: S3 of 0.16: the planet's surface as a cube-sphere quadtree of tiles, with
// terrain heights and imagery (docs/planet.md, "S3").
//
//     auto world = planet::World::create();
//     world->camera = ...;  world->attach(*scene);
//     planet::tiles::TileOptions o;
//     o.terrain = std::make_shared<planet::tiles::Terrain>();          // procedural heights, or add DEM sources
//     planet::tiles::addTiles(*world, *scene, o);                      // instead of World::addGround
//
// The model:
//   - The sphere is six cube faces (equal-angle mapping), each a quadtree. A tile (face, level, x, y) is a 32 x 32
//     grid with its own origin (a double, ECEF): its vertices are small floats relative to it.
//   - Which tiles draw is a pure function of the camera: a tile splits while its geometric error, projected to the
//     screen, is more than `pixelError` pixels. The distance used never shrinks from parent to child, so the set
//     changes smoothly and the morph below is exact.
//   - Geomorphing: each tile blends from its own grid to the grid of its parent (the odd vertices move to the
//     average of their even neighbours) as the camera moves away, so a split or a merge changes nothing on screen.
//   - Skirts: every tile hangs a wall below its edges, as deep as the largest mismatch with a coarser neighbour,
//     so no crack shows where two levels meet.
//   - Heights come from DEM sources (Terrarium or Mapbox-RGB PNG tiles in an XYZ folder, ESRI ASCII grids) and,
//     where none covers, from a coarse procedural relief over the land mask. Imagery is the S2 earth material plus
//     detail (biome by height and slope, snow, fine noise), or the user's XYZ PNG raster tiles.
#pragma once
#include <memory>
#include <string>
#include <vector>
#include <functional>
#include "geo_vt.hpp"
#include "planet.hpp"

namespace rmtn {
namespace planet {
namespace tiles {

// ---------------------------------------------------------------- terrain heights

// One source of heights: the metres above the planet's sphere at a place.
struct DemSource {
    virtual ~DemSource() = default;
    // `resolution` is the sample spacing the caller wants, in metres (it picks the zoom of a tile pyramid).
    // Returns false where the source has no data.
    virtual bool sample(double lon, double lat, double resolution, double& metres) const = 0;
    virtual std::string key() const = 0;       // identifies the source (and what it was told) for caches
};
using DemPtr = std::shared_ptr<const DemSource>;

enum class DemEncoding {
    Terrarium,        // metres = R * 256 + G + B / 256 - 32768
    MapboxRgb         // metres = -10000 + (R * 65536 + G * 256 + B) * 0.1
};
// A folder of Web Mercator tiles `folder/z/x/y.png` (the XYZ scheme, y down from the north; 256 or 512 pixels).
// Pixel centres hold the samples; between them the heights are bilinear. A tile that is missing falls back to a
// coarser zoom, and then to "not covered". `debugBreak` (tests only): 1 reads one pixel to the side, 2 decodes the
// other encoding.
DemPtr demXyz(const std::string& folder, DemEncoding encoding = DemEncoding::Terrarium, int debugBreak = 0);
// An ESRI ASCII grid (.asc) in degrees: ncols, nrows, xllcorner or xllcenter, yllcorner or yllcenter, cellsize,
// NODATA_value, then the rows from the north. Bilinear between cell centres; covers the whole grid.
DemPtr demAscii(const std::string& path, int debugBreak = 0);

// The global height grid of `python tools/fetch_geo.py earth` (planet.hpp, "earthdata") as a source that covers the whole
// planet; null when the file is absent or earthdata::enabled() is false.
DemPtr globalHeights();

struct TerrainOptions {
    std::vector<DemPtr> dem;                  // the first that covers a place gives its height
    // Where no `dem` covers, the ground comes from the global grid (`global`, or earthdata's when `globalHeights` is set and the
    // file is there) with the relief's fine detail added where the grid says the ground is rough; where neither exists, from the
    // procedural relief. Near the edge of a `dem` (within `seamReach` metres) its heights blend into that ground, so there is
    // no cliff where the local data ends. Order: DEM, then global grid, then procedural. `procedural = false` leaves no
    // background at all (a flat globe).
    DemPtr global;
    bool globalHeights = true;
    double seamReach = 12000;                 // metres over which a dem's edge blends into the background (0: a hard edge)
    bool procedural = true;                   // elsewhere: coarse relief over the land mask (illustrative, not data)
    double heightScale = 1;                   // multiplies every height (1 = true; 0 with no DEM: a smooth globe)
    unsigned seed = 1;
    bool clampSea = true;                     // heights below 0 are 0: the sea is flat, bathymetry is not drawn
    double maxHeight = 9000;                  // the highest ground the far plane must reach, metres
    bool cutByResolution = false;             // tests only: drop procedural octaves finer than the sample spacing (tiles of different levels then disagree, a wall at every level change)
};

// Heights of the whole planet: the DEM sources, then the procedural fallback.
class Terrain {
public:
    explicit Terrain(TerrainOptions options = {});
    // Metres above the sphere at (lon, lat). `resolution`: the sample spacing wanted (m), which cuts the procedural
    // octaves finer than it and picks the DEM zoom. Pure: the same inputs always give the same height.
    double height(double lon, double lat, double resolution = 1000) const;
    // The ground with the `dem` sources left out: the global grid with detail, else the procedural relief (metres, before
    // heightScale and the sea clamp). What a dem's edge blends into.
    double background(double lon, double lat, double resolution = 1000) const;
    bool hasGlobal() const { return global_ != nullptr; }
    // Only the procedural relief, in metres (before heightScale and the sea clamp).
    static double procedural(double lon, double lat, double resolution, unsigned seed, bool cutByResolution = false);
    const TerrainOptions& options() const { return options_; }
    std::string key() const { return key_; }
private:
    TerrainOptions options_;
    DemPtr global_;
    std::string key_;
};

// ---------------------------------------------------------------- imagery

// Colour pictures of the ground: the user's own raster tiles.
struct RasterSource {
    virtual ~RasterSource() = default;
    // The colour at a place (alpha 0: not covered); `resolution` metres per pixel wanted.
    virtual bool sample(double lon, double lat, double resolution, Color& c) const = 0;
    virtual std::string key() const = 0;
    // The credit the data needs on screen where it is drawn (empty: none). The tile layer sets Scene::credit from it.
    virtual std::string credit() const { return {}; }
};
using RasterPtr = std::shared_ptr<const RasterSource>;
// A folder of Web Mercator PNG (or JPG) tiles `folder/z/x/y.png`. Coarser zooms fill in where a finer tile is
// missing.
RasterPtr rasterXyz(const std::string& folder);
// Picture tiles (PNG or JPEG) in a PMTiles or MBTiles file (by extension), with the same fall back and the same alpha as
// rasterXyz. Throws std::runtime_error if the file holds vector tiles, or WebP or AVIF pictures.
RasterPtr rasterArchive(const std::string& path);
// Vector tiles (OpenStreetMap in the Protomaps or OpenMapTiles schema, in a PMTiles or MBTiles file) drawn flat as
// imagery: water, parks, land use, rail, roads and buildings in `style`'s colours over transparent, so the terrain's
// own colour shows where nothing is mapped. It is the ground-draped debug picture of the data (S5 builds the 3D city
// from the same tiles). Data zoomed past the archive's finest zoom is drawn larger, not blurred.
RasterPtr rasterVector(const std::string& path, const geo::vt::Style& style = {});

// ---------------------------------------------------------------- the cube sphere

// A tile: `face` 0..5 (+X, -X, +Y, -Y, +Z, -Z), `level` (0: the whole face), and x, y in 0 .. 2^level - 1.
struct TileId {
    int face = 0, level = 0, x = 0, y = 0;
    bool operator==(const TileId& o) const { return face == o.face && level == o.level && x == o.x && y == o.y; }
};
constexpr int kGrid = 32;                      // segments along a tile's side

// The unit direction (ECEF) at the face coordinates a, b in [-1, 1] (equal-angle mapping).
DVec3 faceDirection(int face, double a, double b);
// The direction at the fraction (fx, fy) of tile `id` (0..1 each, beyond them continues over the neighbour).
DVec3 tileDirection(const TileId& id, double fx, double fy);

// Where a tile's coast (the edge of land and sea) comes from.
//   Global: the 4096 x 2048 land map the atmosphere paints (Natural Earth 110m, blurred over about ten kilometres): the S3 look.
//   Auto:   Natural Earth rasterised into each tile's own picture at the scale `geo::scaleFor` picks for the tile's ground
//           resolution (110m, then 50m, then 10m when fetched), the two cross-faded over a factor of two in resolution.
//           Tiles coarser than 9 km a pixel keep the global map.
//   M110, M50, M10: that scale on every tile finer than 9 km a pixel (10m falls back to 50m when the files are absent).
enum class CoastScale { Global, Auto, M110, M50, M10 };

struct TileOptions {
    std::shared_ptr<const Terrain> terrain;    // null: Terrain with the defaults
    RasterPtr raster;                          // optional imagery; where it covers, it replaces the procedural colour
    double pixelError = 3;                     // split a tile while its error is more than this many pixels
    int maxLevel = 17;                         // the deepest level (17: a tile is 76 m wide, its grid 2.4 m)
    int viewportHeight = 1080;                 // the height in pixels the error is measured against
    double aspect = 16.0 / 9.0;                // for dropping tiles out of view
    bool earth = true;                         // the earth material when Scene::atmosphere is on; else flat vertex colours
    CoastScale coast = CoastScale::Auto;       // where the coast comes from (above)
    g3d::Material material;                    // multiplied with the colours
    // For tests: switch a safeguard off to show what it prevents.
    bool skirts = true;
    bool geomorph = true;
    TileOptions();
};

// One tile of the frame's selection.
struct Selected {
    TileId id;
    double distance = 0;                       // the distance the tile is judged by (never less than its parent's)
    double morph = 0;                          // 0: its own grid, 1: its parent's
    DVec3 centre;                              // of its bounding sphere (ECEF)
    double radius = 0;                         // of its bounding sphere, metres
};

// The tiles that draw for `camera`: a pure function of the camera and the options (no history). Drops tiles out of
// the view cone and below the horizon.
std::vector<Selected> select(const Camera& camera, const TileOptions& options);

// A tile's mesh as the GPU gets it, before the geomorph: positions relative to `origin`.
struct TileMesh {
    DVec3 origin;
    int vertices = 0;                          // the grid (kGrid + 1)^2, then the skirts (4 x (kGrid + 1))
    std::vector<float> position, parentPosition;     // 3 per vertex; the parent's grid at the same places
    std::vector<float> normal, parentNormal;
    std::vector<float> texcoord;               // 2 per vertex: metres on the face, modulo 65536 (noise coordinates)
    std::vector<double> height;                // the grid's heights (m), (kGrid + 1)^2
    double skirtDepth = 0;                     // metres
};
// Builds tile `id` (for the tests; the layer caches these). Heights from options.terrain.
TileMesh buildTile(const TileId& id, const TileOptions& options);
// The land share of tile `id`'s 256 x 256 texels (0..255, row by row, texel k at k / 255 of the tile's width) as the coast
// of `options.coast` draws it; empty when the tile keeps the global land map (Global, or a tile coarser than 9 km a pixel).
std::vector<unsigned char> coastPicture(const TileId& id, const TileOptions& options);

// ---------------------------------------------------------------- the layer

// What addTiles puts in a scene: the pool of tile objects and the numbers of the last frame.
class Layer {
public:
    int selected() const { return selected_; }             // tiles drawn in the last frame
    int built() const { return built_; }                    // tiles built (not found in the cache) in it
    const std::vector<Selected>& tiles() const { return tiles_; }
private:
    friend struct LayerAccess;
    int selected_ = 0, built_ = 0;
    std::vector<Selected> tiles_;
};

// Puts the tiles in `scene`, drawn camera-relative by `world` every frame (the same hook as the anchors). Use it
// instead of World::addGround. With Scene::atmosphere on, the tiles are the S2 earth surface with detail.
std::shared_ptr<Layer> addTiles(World& world, g3d::Scene& scene, const TileOptions& options = {});

// Writes a synthetic DEM as XYZ PNG tiles for `bounds` (west, south, east, north in degrees) at one zoom, from the
// height function `f(lon, lat)` at each pixel centre. For tests and examples that need data from a clean checkout.
void writeDemXyz(const std::string& folder, double west, double south, double east, double north, int zoom,
                 DemEncoding encoding, const std::function<double(double lon, double lat)>& f, int tileSize = 256);
// The tile that holds (lon, lat) at `zoom`, and the pixel inside it (fractions of a pixel included).
void mercatorTile(double lon, double lat, int zoom, int tileSize, int& x, int& y, double& px, double& py);

} } } // rmtn::planet::tiles
