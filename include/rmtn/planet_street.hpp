// rmtn/planet_street.hpp -- planet:: S5 of 0.16: the street. Buildings, roads, water, parks, trees and lamps built from
// OpenStreetMap vector tiles (Protomaps basemap v4, or OpenMapTiles) standing on the planet's terrain (docs/planet.md, "S5").
//
//     auto terrain = planet::street::streetTerrain(demOptions, {"data/geo/vienna/vienna.pmtiles"});  // DEM carved at water, tapered at the edge
//     planet::tiles::TileOptions to;  to.terrain = std::make_shared<planet::tiles::Terrain>(terrain);
//     to.raster = planet::street::groundPaint({"data/geo/vienna/vienna.pmtiles"});                 // paving, parks, feathered at the edge
//     planet::tiles::addTiles(*world, *scene, to);
//     planet::street::Options so;  so.archive = "data/geo/vienna/vienna.pmtiles";  so.terrain = to.terrain;
//     planet::street::addStreet(*world, *scene, so);                                              // the 3D city
//
// The model, in short:
//   - One data tile (zoom 15 for the Vienna sample: 800 m a side) is one unit. It is built the first time the camera
//     comes within `radius` of it, on the render thread, and kept. Nothing is built at prepare time.
//   - A tile's geometry is in its own metric frame (x east, y up, -z north from the tile centre, the earth's curvature
//     folded into y as -d^2 / 2R), placed by a World anchor like any `World::place` object, so floats stay small.
//   - Buildings: footprints extruded from the tag `height` (or `building:levels` x `floorHeight`, else an estimate that is
//     marked as estimated), `min_height` for parts. The walls reach down to the ground under every point of the base
//     line. Windows are a facade texture in the walls' uv, lit at night by an emissive overlay of the same walls.
//   - Roads and rails are ribbons draped on the terrain at a lift by class; major roads carry edge and centre lines.
//   - Water polygons are g3d::WaterBody objects, re-placed each frame camera-relative.
//   - Parks carry a lawn (g3d::Field) and trees; lamps stand along the roads; a few real lights follow the camera.
//   - At the edge of the data, buildings thin out, roads narrow and the ground paint fades into the procedural ground.
//   - The credit "(c) OpenStreetMap contributors" is drawn by the scene whenever any of it is on screen.
#pragma once
#include <memory>
#include <string>
#include <vector>
#include "planet_tiles.hpp"

namespace rmtn {
namespace planet {
namespace street {

// ---------------------------------------------------------------- options

struct Options {
    std::string archive;                       // PMTiles or MBTiles with vector tiles (Protomaps basemap v4 or OpenMapTiles)
    std::shared_ptr<const tiles::Terrain> terrain;   // the ground to stand on (null: the default Terrain). Use streetTerrain() so rivers are carved
    int zoom = 0;                              // the data zoom (0: the archive's deepest)
    double radius = 6500;                      // metres: the reach. Buildings thin out by a hash over its last 40 % (Material::distFade) and are gone at it; tiles farther are not built
    double floorHeight = 3.2;                  // metres per `building:levels`
    double edge = 500;                         // metres inside the data's edge over which buildings thin out and roads narrow to nothing
    bool buildings = true, roads = true, water = true, parks = true, trees = true, lamps = true, windows = true;
    bool suburbs = true;                       // with edge > 0: continue the city past the data by rule (procedural low houses, streets and a tinted ground, thinning out irregularly)
    double suburbReach = 2600;                 // metres past the data over which that continuation fades out
    // The flat map paint of the ground (groundPaint) is drawn from this zoom of the archive down to its finest (the sample has z0 to 15): coarser
    // tiles hold only water, parks and land use, so the data area is never a bare square seen from 10 to 60 km. Zoom 13 was the old value (the paint then
    // started at a few kilometres up). Water is also painted past the data (from the same tiles) when `drapeWater` is set: the Danube is there.
    int drapeMinZoom = 7;
    bool drapeWater = true;
    bool estimatedRoofs = false;               // untagged footprints that are rectangles get a gabled or hipped roof (a guess, not data)
    double night = -1;                         // 0 day .. 1 night for lit windows and lamps; -1: from the sun's height at the camera
    float litShare = 0.45f;                    // the share of windows that are lit at full night
    int lampLights = 6;                        // real point lights that follow the camera (at most 6; the scene has 8 in all)
    double lampRange = 12;                     // metres each reaches
    bool credit = true;                        // keep Scene::credit filled in; false: the caller draws the credit
    // For tests: switch what a safeguard does off, to show what it prevents.
    bool clipTiles = true;                     // false: footprints keep the tile buffer, so a cut building is drawn twice
    int baseMode = 0;                          // 0: walls reach down to the ground at every point; 1: the footprint's centre height only
    bool roadLift = true;                      // false: ribbons lie flat on the ground
};

// ---------------------------------------------------------------- the CPU model of one data tile

struct MeshData {
    std::vector<float> position, normal, uv;   // 3, 3 and 2 floats a vertex; triangles, no index
    std::vector<unsigned char> colour;         // 4 a vertex
    size_t vertices() const { return position.size() / 3; }
};

struct BuildingInfo {
    int part = 0;                              // 1: a building:part
    double base = 0;                           // the lowest ground under the footprint, metres above the sphere
    double eave = 0;                           // top of the walls above `base`
    double top = 0;                            // highest point above `base` (the ridge, for a pitched roof)
    double minHeight = 0;                      // walls start this far above `base`
    bool tagged = false;                       // the height came from `height` or `building:levels` (else estimated)
    int roof = 0;                              // 0 flat, 1 gabled, 2 hipped, 3 pyramidal
    double area = 0;                           // m^2 of the clipped footprint
    std::vector<double> corner;                // x, z, ground height above sphere, in the tile frame: 3 per footprint corner
    size_t wallFirst = 0, wallCount = 0;       // its vertices in TileModel::walls
};

// What the ground under a tile is: heights above the sphere from `terrain` on a regular grid (4 m), bilinear between.
struct Ground {
    double minE = 0, minN = 0, step = 4;
    int nx = 0, ny = 0;
    std::vector<float> h;
    double at(double e, double n) const;       // above the sphere, east and north from the tile centre
};

struct LampSpot { float x = 0, z = 0, y = 0; bool osm = false; unsigned hash = 0; };
struct TreeSpot { float x = 0, z = 0, y = 0, scale = 1; unsigned hash = 0; };
struct WaterPiece {
    std::vector<float> outline;                // x, z pairs (tile frame), clipped to the tile
    double level = 0;                          // surface height above the sphere, metres
    float lift = 0;                            // y of the surface at the tile's centre in the tile frame
    bool river = false;
};

struct TileModel {
    int z = 0, x = 0, y = 0;
    double lon = 0, lat = 0;                   // the frame's origin (the tile's centre)
    double size = 0;                           // metres a side
    MeshData walls, roofs, roads, marks, rails, bridges;
    std::vector<BuildingInfo> buildings;
    std::vector<LampSpot> lamps;
    std::vector<TreeSpot> trees;
    std::vector<WaterPiece> water;
    std::vector<float> parkMask;               // 256 x 256 coverage 0..1 of park, garden and lawn polygons (the lawn's mask), row 0 north
    Ground ground;                             // the heights the model stands on
    int buildingsEstimated = 0;                // footprints whose height is a deterministic guess
    double buildSeconds = 0;
    bool procedural = false;                   // a suburb tile made by rule, not from data
    bool any() const { return walls.vertices() || roads.vertices() || !water.empty() || !trees.empty(); }
};

// Builds the model of data tile z/x/y from `archive`. `terrain` null: flat at 0. Pure: the same tile always gives the same model.
std::shared_ptr<const TileModel> buildTile(const geo::vt::Archive& archive, int z, int x, int y, const Options& options,
                                           const tiles::Terrain* terrain);
// The same from an already decoded tile (tests build their own).
std::shared_ptr<const TileModel> buildTileFrom(const geo::vt::Tile& tile, int z, int x, int y, const Options& options,
                                               const tiles::Terrain* terrain);

// The tile frame's vertical: the ground height `h` (above the sphere) at east/north (e, n) metres from the frame's origin, as
// the model's y: h - (e^2 + n^2) / 2R.
double frameY(double h, double e, double n);

// Whether the suburb has a block at (lon, lat) (for tests and tools).
bool suburbBlockOn(const Options& options, const geo::Bounds& data, int z, double lon, double lat);

// A tile outside the data made by rule (sub:: in planet_street.cpp): the same low houses, streets and trees wherever it is asked for,
// density falling with the distance from `data`. Pure. Its buildingsEstimated counts every house and `procedural` is set.
std::shared_ptr<const TileModel> buildSuburbTile(const geo::Bounds& data, int z, int x, int y, const Options& options, const tiles::Terrain* terrain);

// ---------------------------------------------------------------- the ground under the city

// The terrain with the city in it: the DEM sources of `base` are wrapped so that (1) water polygons are carved into them
// (rivers 1.5 m under the water, ponds 1 m), and (2) they taper to the procedural ground over `taper` metres outside the
// archive's data, so there is no cliff at the edge of the sample. `base` is not changed.
tiles::TerrainOptions streetTerrain(const tiles::TerrainOptions& base, const Options& options, double taper = 1400);
// The surface paint of the ground under the city: paving, parks, lawns, land use and the buildings' footprints from the
// archive, fading to the procedural ground over `feather` metres at the edge of the data. Roads are not painted (they are geometry).
tiles::RasterPtr groundPaint(const Options& options, double feather = 500);
// The data's rectangle in degrees (west, south, east, north): the union of the archive's tiles at the data zoom.
geo::Bounds dataBounds(const geo::vt::Archive& archive, int zoom);

// The top of the highest building at (lon, lat) in metres above the sphere, or below -1e20 where none stands: what the layer draws there
// (the mapped footprints in the data, the procedural houses outside it). For a flight to clear roofs (FlightOptions::obstacle). Builds
// the tile models it needs on first use (about 0.08 s each) and keeps them in the returned function.
std::function<double(double lon, double lat)> obstacleField(const Options& options, std::shared_ptr<const tiles::Terrain> terrain);

// ---------------------------------------------------------------- the layer

class Layer {
public:
    int tilesDrawn() const { return drawn_; }               // data tiles in range this frame
    int tilesBuilt() const { return built_; }               // built this frame (not found in the cache)
    double buildSeconds() const { return buildSeconds_; }   // spent building them
    bool creditShown() const { return credit_; }
    int lampLightsOn() const { return lamps_; }
    double night() const { return night_; }
    int treesDrawn() const { return trees_; }
private:
    friend struct LayerAccess;
    int drawn_ = 0, built_ = 0, lamps_ = 0, trees_ = 0;
    double buildSeconds_ = 0, night_ = 0;
    bool credit_ = false;
};

// Adds the city to `scene`, driven by `world`'s hook each frame (call after addTiles). Returns the layer's numbers.
std::shared_ptr<Layer> addStreet(World& world, g3d::Scene& scene, const Options& options);

// The facade picture and its lit-window twin, 512 x 512, 4 x 4 window cells (made on first use). `lit`: the alpha of a window is
// 1 - r, r a fixed random number, so a material alphaCutoff of (1 - share) lights that share of the windows.
Image facadeImage(bool lit);
// Tests only: 2 ignores the height tags (every height is estimated); 0 restores. Process-wide, so set it around one build.
void testBreak(int what);

} } } // rmtn::planet::street
