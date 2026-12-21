// rmtn/paper_world.hpp -- a papercraft world: scenery built of paper.
//
//   auto land = g3d::paperLandscape({});                     // layered-card hills
//   g3d::addPaperLandscape(*scene, land);
//   float y = land->topAt(0.3f, -0.2f);                      // where a tree on that spot stands
//
// A landscape is a stack of cut paper: the height function is sliced at `layers` evenly spaced levels
// and each slice is a sheet (g3d::Sheet) cut to the outline of the ground at least that high, with the
// ground above a lower slice's hole-free area sitting on top of it, like a contour-layer model of hills
// built from card. Layer 0 is the whole base rectangle. Each layer is coloured by its height along
// `palette` and has the paper look (matte fibre, light through the thin edges, a darker cut edge), so
// the steps catch light and cast their own shadows.
//
// x runs along `width` and z along `depth`, both centred on the object's origin; y is up, 0 the table.
// A layer's top face is at `layerTop(i)`. Everything is a pure function of the options (no state).
#pragma once
#include "paper.hpp"
#include <functional>
#include <memory>
#include <vector>

namespace rmtn {
namespace g3d {

struct PaperLandscapeOptions {
    float width = 2.0f, depth = 1.4f;               // metres
    // Height of the ground at (x, z), 0..1 (clamped). Default: a few soft hills placed from `seed`.
    std::function<float(float x, float z)> height;
    int seed = 0;                                   // places the default hills
    int layers = 8;                                 // paper layers including the base (>= 2)
    float thickness = 0.018f;                       // each card, metres (board; thin paper does not show a step)
    float gap = 0.001f;                             // clearance between layers (no z-fighting)
    int cells = 72;                                 // contour grid cells along the longer side
    int smoothing = 2;                              // Chaikin rounds on each cut: 0 = straight facets
    std::vector<Color> palette;                     // base to summit; empty = a meadow-to-snow set
    float edgeShade = 0.78f;                        // the cut edge, darker than the face
    int trees = 0;                                  // paper pines scattered on the mid layers (placed from `seed`)
    float treeHeight = 0.26f;                       // metres
    float minIslandArea = 0.0f;                     // drop cut-outs smaller than this, m^2 (0 = a few cells)
};

struct PaperLandscape {
    PaperLandscapeOptions options;                  // height filled in
    struct Piece { int layer; SheetPtr sheet; };
    std::vector<Piece> pieces;                      // every cut-out, base first
    float pitch() const { return options.thickness + options.gap; }
    // The face of layer i: its y in the object's frame.
    float layerTop(int i) const { return i * pitch() + options.thickness; }
    // The number of layers that cover (x, z): 1 = the base only. Follows the height function, not the
    // smoothed cut, so near a step's edge it may differ by one layer.
    int layersAt(float x, float z) const;
    // The y of the highest paper face under (x, z): where a prop stands.
    float topAt(float x, float z) const { return layerTop(layersAt(x, z) - 1); }
    Color layerColor(int i) const;
};
using PaperLandscapePtr = std::shared_ptr<PaperLandscape>;

// Builds the cut-outs (CPU only; throws std::invalid_argument for options it cannot use).
PaperLandscapePtr paperLandscape(const PaperLandscapeOptions& o = {});
// Adds the layers to the scene as one group at the origin and returns it.
Object3D* addPaperLandscape(Scene& scene, PaperLandscapePtr land);

// The contours of `f` at `level`, as closed loops of (x, z): the marching-squares step on its own, exposed for
// tests. Each region is an outer loop with the holes inside it.
struct PaperRegion { std::vector<Vector2> outer; std::vector<std::vector<Vector2>> holes; };
std::vector<PaperRegion> paperContours(const std::function<float(float, float)>& f, float level,
                                       float width, float depth, int cells, int smoothing, float minArea);


// ---------------------------------------------------------------- stand-up cut-outs
// Props cut from card and stood up: flat shapes (g3d::Sheet) on edge, so they read as paper cut-outs seen from
// any side. Each returns a group whose origin is at the foot (y = 0 on the ground). All are pure in their numbers.
struct PaperTreeOptions {
    float height = 0.26f;                           // metres, trunk to tip
    int seed = 0;                                   // varies the tiers a little
    Color leaf{ 74, 138, 84, 255 }, trunk{ 128, 92, 62, 255 };
    float thickness = 0.0015f;
};
// A pine of three zig-zag tiers cut twice and crossed at right angles, so it has no edge-on side.
Object3D* addPaperTree(Object3D& parent, const PaperTreeOptions& o = {});
// A puffy cloud, flat underneath, `width` wide, standing in the x-y plane.
Object3D* addPaperCloud(Object3D& parent, float width, int seed = 0, Color c = { 250, 250, 252, 255 });
// A sun: a disc with rays, the rays turning with `seconds`; `radius` to the ray tips.
Object3D* addPaperSun(Object3D& parent, float radius, float seconds, Color c = { 255, 206, 84, 255 });
// Paper sea: `rows` strips with wavy tops standing across `width` (x), the back row first, each a little nearer
// (+z) and lower than the last; the waves slide and bob with `seconds`. The group's origin is the back row's foot.
Object3D* addPaperSea(Object3D& parent, float width, float waveHeight, int rows, float seconds, int seed = 0);

// ---------------------------------------------------------------- the diorama
// A paper stage that opens like a pop-up: a floor card whose two side walls fold up, and cut-out flats (sky, far
// mountains, hills with pines, a sun and clouds each on a stem) hinged on the floor at different depths. Closed
// (`open` 0) every flat lies on the floor, folded back towards the rear and stacked; the walls come up first, then the
// flats stand one after another, front to back (a rear flat lies under the ones before it, so it cannot rise before they do).
// Every pose is solved from the hinge angles, so a glued edge cannot drift, and the angles are pure in `open`.
// Stage space: x across (centred), z depth (the rear wall at -depth/2, the open front at +depth/2), y up; the floor top is y = 0.
struct PaperDioramaOptions {
    float width = 1.2f, depth = 0.8f;               // the floor, metres
    float wallHeight = 0.62f;                       // the side walls
    float open = 1;                                 // 0 closed .. 1 open
    int seed = 0;                                   // changes the hills and where the pines stand
    int pines = 9;                                  // on the nearer hills
    Color floorColor{ 126, 172, 96, 255 };
    Color wallColor{ 250, 236, 206, 255 };
};
// Adds the stage to the scene as one group and returns it.
Object3D* addPaperDiorama(Scene& scene, const PaperDioramaOptions& o = {});

// ---------------------------------------------------------------- the city
// A building folded from ONE sheet: a strip of four walls and a glue tab, with a roof panel hinged on the top of the
// front wall (a flat roof, or a gable whose end triangles are cut into the side walls). Windows are printed (lit or dark panes); the door
// and the gable ends carry a cut hole, so the warm inside (the sheet's back colour) shows. Every angle is fixed, so a glued edge cannot
// drift. The group's origin is the centre of the footprint on the ground (y = 0); the front wall faces -z.
struct PaperBuildingOptions {
    float width = 0.14f, depth = 0.11f, height = 0.28f;     // metres (walls; the roof is on top)
    int roof = 1;                                   // 0 flat, 1 gable (ridge along x)
    float roofRise = 0.4f;                          // gable height as a share of the depth
    int seed = 0;                                   // picks the colours and the window rhythm
    Color wall{ 0, 0, 0, 0 };                       // alpha 0 = chosen from `seed`
    Color roofColor{ 0, 0, 0, 0 };
    Color trim{ 250, 246, 236, 255 };               // window frames, cornice and plinth
    Color glow{ 255, 214, 130, 255 };               // the inside, seen through the windows
    float thickness = 0.0012f;
};
Object3D* addPaperBuilding(Object3D& parent, const PaperBuildingOptions& o = {});

// A paper doll in profile (facing +x): a head with hair, a torso, two arms and two legs, each a cut-out joined at the
// shoulder and hip. `seconds` times the stride (`stride` 0 = standing, 1 = walking); `wave` 0..1 raises the near arm.
// The group's origin is between the feet on the ground; turn the group by 180 about y to face -x.
struct PaperPersonOptions {
    float height = 0.12f;                           // metres, head to foot
    int seed = 0;                                   // clothes, hair, skirt or trousers
    float seconds = 0;
    float stride = 1;
    float wave = 0;
    float thickness = 0.0008f;
};
Object3D* addPaperPerson(Object3D& parent, const PaperPersonOptions& o = {});

// A town on a board: streets between blocks, paper buildings (taller towards the middle), pines in the empty lots and
// paper people walking the pavements (their places follow `seconds`). Ground at y = 0 (the board's top), centred on the origin.
struct PaperCityOptions {
    float width = 1.6f, depth = 1.2f;               // the board, metres
    int blocksX = 3, blocksZ = 2;
    float street = 0.15f;                           // street width, metres
    int seed = 0;
    int people = 6;
    float seconds = 0;                              // moves the people
    float buildingHeight = 1;                       // scales the heights
};
Object3D* addPaperCity(Scene& scene, const PaperCityOptions& o = {});

}  // namespace g3d
}  // namespace rmtn
