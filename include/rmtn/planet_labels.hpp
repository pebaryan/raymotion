// rmtn/planet_labels.hpp -- planet:: S6 of 0.16: map labels with collision and fade (docs/planet.md, "S6").
//
//     planet::labels::Options o;
//     o.archive = "data/geo/vienna/vienna.pmtiles";                 // districts, streets, water and towns come from vector tiles
//     o.terrain = terrain;                                          // street labels lie on the ground
//     planet::labels::addLabels(*world, *scene, o);                 // drawn over the picture after the scene
//
// What is labelled, and from what:
//   - countries and cities (capitals first): Natural Earth 1:50m, bundled (names are English: the files carry no other);
//   - the five oceans and a few seas: a short table in the code (approximate centre points);
//   - towns, regions, districts (macrohood, neighbourhood), lakes, seas, rivers and streets: the vector tiles of `archive`
//     (Protomaps basemap v4 or OpenMapTiles), in the language of `Options::language` where the tiles carry it.
//
// How a frame is laid out (everything is a function of the camera and the data, never of earlier frames):
//   1. each candidate is projected with the camera in double precision;
//   2. its opacity starts as a product of smooth windows of the ground resolution at the label (metres a pixel), the
//      horizon (a point behind the limb), the screen edge, and for a street the length and the curve of the road on screen;
//   3. the candidates are visited by priority (country > capital > city by population > district > water > street); each
//      one's opacity is lowered by how deep its padded box reaches into a higher one that is itself visible;
//   4. a label whose anchor lies behind something drawn (a building, a hill) is lowered by the share of its sample points
//      that the depth picture hides.
// Because every step is a continuous function of the camera, a label fades in and out instead of switching.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include "planet.hpp"
#include "planet_tiles.hpp"

namespace rmtn {
namespace planet {
namespace labels {

enum class Kind { Ocean, Sea, Country, Region, Capital, City, District, Lake, River, Street };
const char* name(Kind kind);

struct Options {
    bool countries = true, regions = true, cities = true, districts = true, streets = true, water = true;
    // Which name to show: "local" is the data's own `name` (what the place calls itself, in its own script), "en" is
    // `name:en` where the tiles carry it, any other code `name:xx`. Where a name is missing the data's `name` is used. A
    // name with a letter the bundled font (Inter: Latin, Greek, Cyrillic) cannot draw is replaced by `name:en`, then
    // `name`, and the label is left out if those cannot either. Natural Earth's names are English whatever this says.
    std::string language = "local";
    std::string archive;                                   // PMTiles or MBTiles with vector tiles; "" for the bundled Natural Earth labels only
    std::shared_ptr<const tiles::Terrain> terrain;         // heights for the anchors and the roads (null: the sphere)
    double sizeScale = 1;                                  // multiplies every text size (sizes are set at 1080 lines and follow the viewport's height)
    int maxLabels = 160;                                   // at most this many are laid out (the highest priorities)
    Color text{ 247, 246, 240, 255 }, halo{ 16, 22, 34, 255 }, waterColour{ 190, 218, 244, 255 };
    bool collision = true;                                 // false: no label is lowered by another (to show what it removes)
    bool occlusion = true;                                 // false: the horizon and the depth picture are ignored
};

// One letter of a label, centred on (x, y) in viewport pixels, turned by `angle` degrees clockwise.
struct Glyph { int codepoint = 0; float x = 0, y = 0, angle = 0, advance = 0; };

struct Placed {
    uint64_t id = 0;
    Kind kind = Kind::City;
    std::string text;                                      // as drawn (spaced capitals are the glyphs, not the text)
    float alpha = 0;                                       // 0..1, after every window, collision and occlusion
    float size = 0;                                        // the text's size in viewport pixels
    float tracking = 0;                                    // extra space after each letter, pixels
    bool bold = false;
    bool along = false;                                    // a street or river: its letters follow the road
    float priority = 0;
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;                  // the ink's bounding box, viewport pixels
    bool dot = false, ring = false;                        // a city's mark, centred at (dotX, dotY)
    float dotX = 0, dotY = 0, dotRadius = 0;
    std::vector<Glyph> glyphs;
    // the factors that made `alpha`, for tests and for tuning
    float window = 1, horizon = 1, edge = 1, shape = 1, hidden = 1, crowd = 1;
};

struct Layout {
    int width = 0, height = 0;
    std::vector<Placed> labels;                            // every label with alpha > 0.004, lowest priority first (the drawing order)
    int candidates = 0;                                    // considered after the cheap tests
    int tiles = 0;                                         // vector tiles in use this frame
    const Placed* find(uint64_t id) const;
    const Placed* find(const std::string& text) const;
    int count(Kind kind, float minAlpha = 0.35f) const;    // labels of a kind that are visible
};

// Lays out one frame for a camera and a viewport of width x height pixels. Pure: the same arguments give the same layout
// (the caches it keeps only hold decoded data). `depth` (optional) is the opaque depth picture of the frame.
Layout layout(const Camera& camera, int width, int height, const Options& options, const g3d::DepthPicture* depth = nullptr);

// The ground resolution that decides what is labelled: metres a pixel at distance `distance` for a vertical field of
// view `fov` (degrees) and a viewport `height` pixels tall.
double metresPerPixel(double distance, double fov, int height);

// Projects an ECEF point with the camera (double precision) into viewport pixels. Returns the distance along the view axis
// (<= 0: behind the camera, `out` not set).
double project(const Camera& camera, int width, int height, const DVec3& ecef, double& x, double& y);

// How wide the text is, in pixels, at `size` with `tracking` pixels after each letter; -1 when the font lacks a letter.
double textWidth(const std::string& utf8, double size, double tracking, bool bold);

// Draws a layout (needs a window). Letters are drawn one by one: the halo first, then the fill.
void draw(const Layout& layout, const Ctx& c, Rectangle viewport, const Options& options);

// Adds the labels to `scene`: the overlay lays the frame out for `world`'s camera and draws it over the picture, and asks
// the renderer for the depth picture when `options.occlusion` is set. The caches are shared by every scene.
void addLabels(World& world, g3d::Scene& scene, const Options& options);

// Tests only: 1 carries each label's opacity over from the previous frame (the history the design forbids), 2 places street
// letters on a straight line through their anchor, 3 leaves them upright-agnostic (no flip), 4 draws labels behind the
// limb. 0 restores. Process-wide.
void testBreak(int what);

} } } // rmtn::planet::labels
