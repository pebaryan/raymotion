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
    // How a fold's ink line is drawn (see `ink`). Auto follows the angle's sign, valley at 0.
    enum class Crease { Auto, Valley, Mountain, Solid, None };
    struct Fold {
        Vector2 a, b;                                   // the fold line, a segment that crosses the sheet
        float angle = 0;                                // degrees, + valley, - mountain, 0 flat; set per frame
        Crease crease = Crease::Auto;                   // the ink line's style: origami convention, valley dashed, mountain dash-dot
        float give[6] = { 0, 0, 0, 0, 0, 0 };           // the hinge gives a little: a shift (u, h, v metres) and a turn (rotation vector, radians, about the fold line start) of the child, applied before the fold. Pop-up cards use it so a glued tab sits exactly on its page; the bridge strip stretches to match
    };
    // Fold lines. A line splits the panels it crosses; it must run from edge to edge (the outline,
    // a hole or a cut) or end where other folds meet it (a vertex of a crease pattern); a fold that
    // dead-ends inside a panel is an error. Ends may overshoot the sheet. Folds that join the same panels
    // twice make a LOOP: see "Loops" below.
    std::vector<Fold> folds;

    // ------------------------------------------------------------ loops (rigid origami)
    // A crease pattern with loops (an interior vertex where four or more creases meet, a sheet
    // folded in quarters, a Miura-ori patch, a waterbomb base) cannot be posed by walking a tree of
    // hinges: the angles of the creases round a vertex depend on each other. Such a sheet lists its
    // DRIVING folds in `drive` and sets their `angle` per frame like any fold; the angles of every other
    // fold that lies on a loop are SOLVED so that every loop closes (the rotations about the creases of
    // each vertex compose to the identity) and written back into `fold(i).angle`. Folds that lie on no loop
    // (a tab, a neck) keep the angle you give them.
    //   * One driving fold per degree of freedom: a single flat-foldable degree-4 vertex, a Miura-ori patch and
    //     a waterbomb base have one. With fewer drivers than the pattern has degrees of freedom the solve takes
    //     the smallest change; with more drivers than it has, the pattern is refused ("does not close").
    //   * The creases need a mountain / valley assignment in `Fold::crease` (Valley or Mountain; not Auto) so
    //     the solve starts on the right branch; the driving folds take their sign from their angle.
    //   * Each crease between two vertices is one fold: a fold that passes through a vertex joins several pairs of
    //     panels with one angle, which no loop can have. splitAtVertices() cuts such a fold apart.
    //   * The solve is a pure function of the driving angles: it starts every frame from the flat sheet and follows the
    //     drivers up to their value in steps of a few degrees (Gauss-Newton with damping on the loop closures), with no
    //     memory of the previous frame.
    //   * Hinges are thin (their offset from the mid-plane is 0) so that loops close exactly; the layers of a sheet folded
    //     (nearly) flat therefore touch. Keep the driving angles below about 170 degrees.
    // An inconsistent pattern (one whose loops cannot close at the driving angles, such as a degree-3 vertex, or a
    // vertex whose sectors are not flat-foldable driven to flat) is refused with std::invalid_argument naming the loop.
    std::vector<int> drive;
    std::vector<int> driveStage;                        // optional, parallel to `drive`: drivers with the same stage move together, stages one after another (default all 0). A square folded in half and then in half again drives line 1 in stage 0 and line 2 in stage 1
    bool hasLoops();                                    // the crease pattern has a loop
    // Cuts every fold at the points where other folds cross it or end on it (inside the sheet), so each crease between
    // two vertices is its own fold. New pieces follow their original in the list, with its angle and crease; returns how
    // many folds were added. Call it before setting angles, `drive` or `crease` (indices change).
    int splitAtVertices();
    // How far the loops are from closing at the current angles, metres: the largest distance between where a hinge that
    // closes a loop puts a panel and where the rest of the loop puts it (0 for a sheet with no loops). Solves first.
    float closureError();
    int hingeCount();                                   // hinges: one per pair of panels a fold separates
    int hingeFold(int hinge);                           // the fold of a hinge
    int hingeLeft(int hinge);                           // the panels either side (left = the +normal side of a -> b)
    int hingeRight(int hinge);
    bool hingeOnLoop(int hinge);                        // lies on a loop (its angle is solved unless its fold is driven)

    float thickness = 0.0003f;      // paper, metres: 0.3 mm suits a scene in metres seen within ~10 m
                                    // (0 = a single face, no edges)
    float gap = -1;                 // clearance between folded layers; < 0 = `thickness`
    float lift = 0.0004f;           // the root's back face floats this far above the object's y = 0 plane, so
                                    // a sheet lying on the ground never z-fights with it. The depth buffer's
                                    // resolution grows with distance: for cameras beyond ~15 m raise it (or
                                    // raise the camera's nearPlane)
    float cutWidth = 0.0002f;       // slit width, metres
    bool closeFolds = true;         // bridge each fold's hinge gap with a thin strip on both faces, so a crease is one continuous surface
                                    // (off: the gap of P1, which shows the edge strips and what is behind as a speckled light line)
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

    // ------------------------------------------------------------ the paper look
    // `paper()` sets all of this up in one call; every part can also be used alone.
    //
    // Light through the paper. With `lightLayers` each vertex carries the share of back light that
    // gets through the stack of layers it sits in (1 for a lone layer, paperTransmission(thickness)
    // per extra layer: a sheet folded flat lets less light through where it is doubled). Needs
    // the material's `translucency` (paperMaterial sets it) and `vertexTranslucency`. Computed per
    // vertex from the panels' positions, so overlaps blur over one mesh cell (see `tessellation`).
    bool lightLayers = false;
    // Edge length, metres, the panels' faces are cut up to when the look needs vertices inside a
    // panel (lightLayers, curl). 0 = about 1/28 of the sheet's longer side, at least 3 mm. A
    // sheet that curls or uses lightLayers is tessellated when it is added; declare its `curl`
    // entries before addSheet (their angles may change per frame).
    float tessellation = 0;
    // Ink: a fine pen line along the folds and the cut edges, drawn with g3d::Lines (a screen-px
    // width at any distance), pure in t, riding on the folding panels. Fold lines are drawn on
    // the hinge (so on the front face when flat), in `Fold::crease`'s style. Cut edges are the
    // outline, holes and slits, drawn along the front face's border (`back`: and the back's).
    struct Ink {
        bool folds = false, edges = false, back = false;
        Color color{ 38, 36, 46, 255 };
        float width = 1.5f;                             // composition px
        float unit = 0;                                 // metres of one dash; 0 = 1/40 of the longer side, at least 2 mm
    } ink;
    // Curl: a gentle cylindrical bend of one panel, set per frame. `angle` is the degrees the
    // surface turns from its start to its far end (a few degrees to ~40), + towards the front,
    // - towards the back. A panel that hangs from a fold curls about an axis PARALLEL to that
    // fold, from the fold outwards, so the hinge line stays straight and the panel stays glued to
    // it (the hinge points still coincide at every angle). Only a panel nothing else hangs from may
    // curl (a leaf), or the whole sheet if it has a single panel: a panel with children has hinges
    // at other angles, which a bend would tear (an error is thrown naming the panel). A lone panel
    // bends about the line through its centre at `axis` degrees from the u axis, both halves up.
    struct Curl { int panel = 0; float angle = 0; float axis = 0; };
    std::vector<Curl> curls;
    Curl& curl(int panel);                              // the entry for a panel, made if absent
    // Contact darkening on the object's y = 0 plane (the ground a sheet lies on): a soft dark
    // skirt `contactWidth` wide round each panel's footprint, strongest where the paper touches
    // (its height above `lift`) and gone by about 3 cm. 0 = off, else the darkest it gets, 0..1. The
    // engine's shadow maps cannot show a 0.3 mm gap (their bias is millimetres), so this is a cheap
    // stand-in for contact ambient occlusion. Not drawn between paper layers.
    float contactShadow = 0;
    float contactWidth = 0.006f;
    // Makes both faces paper (paperMaterial at this sheet's thickness) in the given colours, sets the
    // edge colour to the front colour scaled by `edgeShade` (< 1 darker, > 1 lighter: the cut core
    // of a coloured card is not the printed colour), and turns lightLayers and contactShadow on.
    // The print goes on afterwards (`front.map`, drawFront, ...). back = BLANK: same as front.
    void paper(Color frontColor, Color backColor = BLANK, float edgeShade = 0.9f);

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
    // along its front normal. `point` follows a curled panel's bend (see `curl`); panelMatrix does not.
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
    std::vector<int> parent_, parentFold_, parentHinge_, order_;
    std::vector<char> childIsLeft_;
    std::vector<double> loopKey_, loopRad_;             // the last loop solve: its driving angles and every hinge's angle (radians)
    void ensureTree();
    const std::vector<double>* loopAngles();            // null when the sheet has no loops
};
using SheetPtr = std::shared_ptr<Sheet>;

// The sheet's mesh as plain arrays (three floats per vertex position and normal, two per uv,
// three vertices per triangle, no index): what addSheet uploads, with no GL context, posed at
// the sheet's current fold angles. `edge` is the strip round every panel's border.
// `color` is RGBA bytes per vertex (empty unless the sheet needs them): the alpha is the share of
// back light that passes (Sheet::lightLayers), or the contact shadow's opacity for `contact`.
// `front` and `back` also hold the thin bridges that close each fold's hinge gap, so a crease
// is one continuous surface (no light shows through the gap between two panels).
struct SheetMeshData {
    std::vector<float> position, normal, uv;
    std::vector<unsigned char> color;
};
struct SheetMesh {
    SheetMeshData front, back, edge, contact;
};
SheetMesh sheetMesh(Sheet& s);

// ------------------------------------------------------------------ the paper material
// Paper as a Material: matte, a fibre normal map made in code (fine, slightly directional, tileable,
// deterministic; repeated every 10 cm so each fibre is a fraction of a millimetre and the surface
// is a subtle tooth, fading to smooth with distance), and light through it, stronger for thinner
// paper (`thickness`, metres: 0.1 mm printer paper glows, 0.3 mm card barely). Used by
// Sheet::paper(); any mesh can use it (set `normalTile` for the uv it has).
Material paperMaterial(Color color = { 245, 242, 235, 255 }, float thickness = 0.0003f, bool fibre = true);
// The share of light a single layer of paper this thick lets through, 0..1 (exp(-thickness / 0.15 mm)):
// 0.51 at 0.1 mm, 0.14 at 0.3 mm, 0.03 at 0.5 mm. A doubled layer passes this share of a single one.
float paperTransmission(float thickness);
// The shared fibre normal map (a 512 x 512 tangent-space map, one tile = 10 cm of paper), made at
// first use, at draw time.
DynamicTexturePtr paperFibreMap();

// ------------------------------------------------------------------ the paper look for a whole scene
// Makes every ordinary mesh in a scene look like cut card: matte (roughness up, metal and reflections down), flat lighting steps
// like layered card (Toon shading with a few soft bands, no hard highlight), a faint paper tooth, and a hand-cut ink
// outline round the shapes (Scene::lines, with a little wobble). Meant for scenes not built of Sheets: the planet, the city, the
// vegetation. Call it AFTER the scene is built (a script rebuilds its scene every frame, so it calls this every frame).
// Left alone: unlit and see-through materials, the planet's earth surface, shadow stand-ins, model files (their own materials),
// grass fields and instances (their own shaders), objects that are already paper (Sheets), and materials with a
// shading of their own (toon, gooch, hatch). A scene with grass fields or instanced trees gets no ink outlines (they would cover every blade). Returns how many materials it changed. Throws std::invalid_argument for a negative number.
struct ScenePaperLook {
    int bands = 3;                  // lighting steps (0 = keep the materials' own shading)
    float softness = 0.12f;         // each step's edge, as a share of the light range (0.03 = crisp)
    float fibre = 0.25f;            // normal-map strength of the paper tooth (0 = none)
    float tile = 6;                 // repeats of the tooth across a mesh's uv
    float matte = 0.9f;             // roughness at least this (0..1)
    bool lines = true;              // ink outlines
    Color lineColor{ 58, 46, 48, 255 };
    float lineWidth = 1.6f;         // composition px
    float wobble = 0.8f;            // composition px of hand-cut waver
    bool cut = true;                // Scene::cutPaper: the picture re-cut as layers (flat patches, tones, shadows, grain; planet contours)
};
int applyScenePaperLook(Scene& scene, const ScenePaperLook& look = {});

// Makes `o` a sheet: three children (front face, back face, edge strips) that follow the fold
// angles each frame (running s->up first). Throws std::invalid_argument for a sheet that
// cannot be built. addSheet adds a new group to the scene (or to `parent`) and returns it.
void expandSheet(Object3D& o, SheetPtr s);
Object3D* addSheet(Scene& scene, SheetPtr s);
Object3D* addSheet(Object3D& parent, SheetPtr s);

}  // namespace g3d
}  // namespace rmtn
