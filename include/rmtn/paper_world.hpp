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

}  // namespace g3d
}  // namespace rmtn
