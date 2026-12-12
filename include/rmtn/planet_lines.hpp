// rmtn/planet_lines.hpp -- planet:: S7b of 0.16: rivers and country borders on the ground at region scale, as thin lines that keep
// their width on the screen (docs/planet.md, "S7b").
//
//     planet::lines::Options o;
//     o.avoid.push_back(dataBounds);                       // the city draws its own water there
//     planet::lines::addLines(*world, *scene, o);          // drawn over the picture after the scene, under the labels
//
// The data is Natural Earth: rivers and country borders at 1:50m, and 1:10m where `tools/fetch_geo.py ne10` has fetched it,
// the two cross-faded by the ground resolution (`geo::detailFor`). Lakes are not drawn here: the tiles already paint them as
// water (their coast picture takes lakes out of the land).
//
// A line is a 2D stroke laid over the finished picture, not geometry in the world, so it has the same width in pixels at 800 km
// and at 20 km (1.7 px for a river at 1080 lines, scaled with the viewport's height). Each vertex's opacity is a product of
// smooth windows, all functions of the camera alone (nothing carries from frame to frame): the ground resolution at the vertex
// (a long river appears first, short ones as the camera comes down; every line is gone below a few tens of metres a pixel,
// where the tiles and the city's data show the water itself), the horizon, the depth picture (a ridge hides what is behind it),
// and `avoid` (no line over a place where the city draws its own water or paint).
#pragma once
#include <memory>
#include <vector>
#include "geo.hpp"
#include "planet.hpp"

namespace rmtn {
namespace planet {
namespace lines {

enum class Kind { River, Border };

struct Options {
    bool rivers = true, borders = true;
    double riverWidth = 1.7, borderWidth = 1.25;                   // pixels at 1080 lines; they follow the viewport's height
    Color river{ 118, 164, 214, 255 }, border{ 238, 226, 196, 255 };
    // Windows on the ground resolution (metres a pixel at the vertex). A line is gone at `...Gone` and full from `...Near`; at
    // the coarse end a river is full below `min(6000, max(300, 3 * its length in km))` and gone at 1.7 times that; borders are full
    // below `borderFar` and gone at 1.7 times it.
    double riverGone = 12, riverNear = 40, borderGone = 50, borderNear = 180, borderFar = 14000;
    std::vector<geo::Bounds> avoid;                                // places where the city draws its own water: no lines inside, fading in over `avoidFade` metres outside
    double avoidFade = 400;
    std::vector<geo::Bounds> avoidRivers;                          // places where the tiles paint the rivers themselves (the coarse vector tiles): no river line there, fading in over `avoidRiversFade` metres
    double avoidRiversFade = 3000;
    bool occlusion = true;                                         // false: the horizon and the depth picture are ignored
    // Tests: use these lon/lat polylines instead of Natural Earth when `useData` is set.
    std::vector<std::vector<geo::LonLat>> riverData, borderData;
    bool useData = false;
};

// One drawn stroke: a run of consecutive segments of one kind, in viewport pixels, with an opacity for each vertex.
struct Stroke {
    Kind kind = Kind::River;
    float width = 0;                                               // pixels
    std::vector<float> x, y, alpha;                                // one per vertex
};
struct Layout {
    int width = 0, height = 0;
    std::vector<Stroke> strokes;
    int segments = 0;                                              // laid out this frame
    int buckets = 0;                                               // spatial buckets visited
};

// Lays out one frame for a camera and a viewport of width x height pixels. Pure: the same arguments give the same layout (the
// caches hold only decoded data). `depth` (optional) is the opaque depth picture of the frame.
Layout layout(const Camera& camera, int width, int height, const Options& options, const g3d::DepthPicture* depth = nullptr);

// The ground resolution (metres a pixel) at distance `distance` for a vertical field of view `fov` and `height` pixels.
double metresPerPixel(double distance, double fov, int height);

// Draws a layout (needs a window): each segment twice, a faint wide stroke under a narrow one, which softens the edge.
void draw(const Layout& layout, const Ctx& c, Rectangle viewport, const Options& options);

// Adds the lines to `scene`: its overlay draws them first and then whatever overlay the scene already had (labels, speed
// lines). Add them before the labels or the speed lines, which wrap the lines in turn. Asks for the depth picture.
void addLines(World& world, g3d::Scene& scene, const Options& options);

// The number of border segments (edges that two countries share) at a scale, and of all country edges: tests.
int borderSegments(geo::Detail scale);

// Tests only: 1 gives lines a width in metres on the ground (3 km) instead of pixels, 0 restores. Process-wide.
void testBreak(int what);

} } } // rmtn::planet::lines
