// rmtn/paper.hpp -- papercraft: folding sheets (g3d::Sheet).
//
//   auto sheet = std::make_shared<g3d::Sheet>();
//   sheet->rect(0, 0, 0.4f, 0.3f);                    // the outline, in metres: u across, v down the page
//   sheet->addFold({ 0.2f, -1 }, { 0.2f, 1 }, 0);     // a fold line across it; its angle is set per frame
//   sheet->front.map = "art/front.png";               // the print, mapped in sheet coordinates
//   sheet->up = [](int t, g3d::Sheet& s) { s.fold(0).angle = 90.0f * smooth(t / 60.0f); };
//   g3d::addSheet(*scene, sheet);
//
// A sheet is a flat outline (with optional holes and slits) cut by fold lines into rigid
// panels. The panels hang off one root panel in a tree of hinges, so a fold angle is all it
// takes to pose them: every panel's transform is solved from the hinge lines and the angles,
// never placed by hand. Paper is folded, not bent.
//
// Sheet coordinates. The sheet lies flat in the object's x-z plane with its FRONT facing +y:
// sheet (u, v) is object (x = u, z = v), and v runs towards the viewer when the sheet is
// seen from the front with u to the right (the way pixels of a picture run, v down). So a
// picture mapped u -> x and v -> row reads upright and unmirrored from the front.
//
// Fold angles, in degrees, 0 = flat. POSITIVE is a VALLEY fold: the panel on the far side of
// the hinge (the child, away from the root) swings towards the front, so the two FRONT faces
// come together (+90 lifts the child up off a sheet lying front-up, +180 lays it face to face
// over its parent). NEGATIVE is a MOUNTAIN fold: the child swings behind, towards the back
// (-90 sends it down, -180 puts its back against the parent's back). The angle is always
// measured from the parent's flat state, so it does not depend on which side of the fold the
// root is on.
//
// Thickness. Each panel is a slab `thickness` thick (front face at +t/2, back at -t/2 of its
// own mid-plane) with a thin edge strip all round. A fold hinges about a line offset
// (thickness + gap) / 2 towards the side it folds to (above for a valley, below for a
// mountain), so a panel folded 180 degrees rests `gap` above (or below) its parent and layers
// stack at thickness + gap apart, never overlapping and never z-fighting. The angle-0 sheet is
// exactly flat.
//
// The back print. The back picture is what you see after turning the sheet over like a page
// of a book, about its vertical (v) axis: the back's image x runs towards -u, its y down with
// v. A back picture drawn the right way round for its reader is never mirrored.
//
// Frames are pure functions of `t`: set every fold angle absolutely in `up` (or from a script
// each frame); the posed mesh is derived from the angles alone.
#pragma once
#include "scene3d.hpp"
#include <functional>
#include <memory>
#include <vector>

namespace rmtn {
namespace g3d {

struct SheetLayout;     // the flat topology (panels and hinges); private to paper.cpp

class Sheet {
public:
    // ------------------------------------------------------------ definition (metres)
    std::vector<Vector2> outline;                       // the outline polygon, any winding, simple
    std::vector<std::vector<Vector2>> holes;            // holes cut out of it (each a simple polygon)
    struct Cut { Vector2 a, b; };
    // A slit: a straight cut through the sheet, `cutWidth` wide, so the paper on either side is
    // separate. Both ends must lie inside the outline (a cut through the edge belongs in the
    // outline itself, as a notch).
    std::vector<Cut> cuts;
    struct Fold {
        Vector2 a, b;                                   // the fold line, a segment that crosses the sheet
        float angle = 0;                                // degrees, + valley, - mountain, 0 flat; set per frame
    };
    // Fold lines. A line splits the panels it crosses; it must run from edge to edge (the outline,
    // a hole or a cut): ends hidden inside a panel are an error, and so are folds that join the
    // same panels twice (a loop). Ends may overshoot the sheet.
    std::vector<Fold> folds;

    float thickness = 0.0003f;      // paper, metres: 0.3 mm suits a scene in metres seen within ~10 m
                                    // (0 = a single face, no edges)
    float gap = -1;                 // clearance between folded layers; < 0 = `thickness`
    float lift = 0.0004f;           // the root's back face floats this far above the object's y = 0 plane, so
                                    // a sheet lying on the ground never z-fights with it. The depth buffer's
                                    // resolution grows with distance: for cameras beyond ~15 m raise it (or
                                    // raise the camera's nearPlane)
    float cutWidth = 0.0002f;       // slit width, metres
    Vector2 printMin{ 0, 0 }, printMax{ 0, 0 };         // the rectangle the pictures cover; both 0 = the outline's bounds
    int root = -1;                  // the root panel; -1 = the panel under the sheet's centre (the first found)

    // The look. `front` and `back` take their own colour, `map` or `dynamicMap`: the picture
    // is mapped over the print rectangle (front: x = (u - u0) / w; back: x = (u1 - u) / w; y = (v - v0) / h).
    Material front, back;
    Color edgeColor{ 236, 231, 219, 255 };              // the cut edge of the paper

    // Drawn print. Instead of (or over) a picture file, a print can be DRAWN with the 2D drawing
    // (dr::, vg::, text) by a callback, rendered once, lazily at draw time, into a texture with a mip
    // chain and 16x anisotropic filtering, so it stays crisp up close, at a slant and far away.
    // The Ctx maps metres to texture pixels: draw in sheet metres. drawFront draws in sheet
    // coordinates (u, v). drawBack draws in the back picture's own frame, x = backX(u) (metres
    // from the print rectangle's right edge, running left) and y = v: the sheet as seen from the back.
    // A drawn print wins over `front.map` / `back.map`.
    std::function<void(const Ctx& c, int t)> drawFront, drawBack;
    float printPixelsPerMetre = 0;  // 0 = the longer side of the print rectangle gets 2048 px (>= 1024 across a card)
    std::string printKey;           // non-empty: sheets with the same key and size share the drawn textures
                                    // (scripts rebuild their scene every frame: give drawn prints a key)
    float backX(float u);           // the back print's x for sheet position u

    std::function<void(int t, Sheet& self)> up;         // set the fold angles from the frame

    Sheet();

    // ------------------------------------------------------------ building
    void rect(float u0, float v0, float u1, float v1);  // outline = this rectangle
    int addHole(std::vector<Vector2> polygon);          // returns its index
    int addCut(Vector2 a, Vector2 b);
    int addFold(Vector2 a, Vector2 b, float angleDegrees = 0);   // returns the fold's index
    Fold& fold(int i);                                  // throws std::out_of_range
    // The topology (panels and hinges) is built on first use from outline, holes, cuts and the
    // fold lines' ends, then kept. Call invalidate() after changing any of those directly;
    // the builders above do it for you. Fold angles never need it.
    void invalidate();

    // ------------------------------------------------------------ topology
    // Each throws std::invalid_argument with a message that names the problem (an outline that
    // cannot be triangulated, a fold that ends inside a panel, a loop of folds, panels left
    // joined to nothing).
    int panelCount();
    int rootPanel();                                    // `root`, or the default choice
    int panelAt(Vector2 uv);                            // the panel holding sheet point (u, v), -1 if none
    int panelParent(int panel);                         // the panel a panel hangs from, -1 for the root
    int panelFold(int panel);                           // the fold that hinges it to its parent, -1 for the root
    float panelArea(int panel);                         // flat area, square metres
    // The flat triangles of a panel in sheet coordinates (three points per triangle, counter-clockwise).
    std::vector<Vector2> panelTriangles(int panel);

    // ------------------------------------------------------------ queries at the current angles
    // All are pure functions of the fold angles. Object-space results (the sheet's own frame).
    // The transform takes a point of the flat panel, written (u, h, v) = (x, y, z) with h the height
    // above the panel's mid-plane along its front, to its place at the current angles.
    Matrix panelMatrix(int panel);
    std::vector<Matrix> panelMatrices();                // all panels, indexed by panel
    // The point of sheet position (u, v) on `panel`'s mid-plane (h = 0), or at height h above it
    // along its front normal.
    Vector3 point(int panel, Vector2 uv, float h = 0);
    Vector3 point(Vector2 uv, float h = 0);             // on whichever panel holds (u, v); throws if none
    Vector3 normal(int panel);                          // the front normal of a panel
    // Height above a panel's mid-plane of the line a fold turns about: the points of the fold
    // line taken at this height from the panel on either side of it coincide exactly at every
    // angle. (0 at angle 0; (thickness + gap) / 2 towards the side it folds to.)
    float hingeHeight(int fold);
    // The point at fraction s (0..1) along fold `i`'s segment, on its hinge axis, reached from the panel on one
    // side (`fromChild` false: the parent, true: the child). Both give the same point.
    Vector3 foldPoint(int fold, float s, bool fromChild = false);

    // Internal: the shared topology, for paper.cpp.
    std::shared_ptr<const SheetLayout> layout();

private:
    std::shared_ptr<const SheetLayout> layout_;
    int treeRoot_ = -2;
    std::vector<int> parent_, parentFold_, order_;
    std::vector<char> childIsLeft_;
    void ensureTree();
};
using SheetPtr = std::shared_ptr<Sheet>;

// The sheet's mesh as plain arrays (three floats per vertex position and normal, two per uv,
// three vertices per triangle, no index): what addSheet uploads, with no GL context, posed at
// the sheet's current fold angles. `edge` is the strip round every panel's border.
struct SheetMeshData {
    std::vector<float> position, normal, uv;
};
struct SheetMesh {
    SheetMeshData front, back, edge;
};
SheetMesh sheetMesh(Sheet& s);

// Makes `o` a sheet: three children (front face, back face, edge strips) that follow the fold
// angles each frame (running s->up first). Throws std::invalid_argument for a sheet that
// cannot be built. addSheet adds a new group to the scene (or to `parent`) and returns it.
void expandSheet(Object3D& o, SheetPtr s);
Object3D* addSheet(Scene& scene, SheetPtr s);
Object3D* addSheet(Object3D& parent, SheetPtr s);

}  // namespace g3d
}  // namespace rmtn
