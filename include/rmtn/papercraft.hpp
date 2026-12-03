// rmtn/papercraft.hpp -- papercraft models: unfold a mesh into a paper net, fold it back up, or give any mesh the paper look.
//
//   auto mesh = g3d::PaperMesh::house();                       // or PaperMesh::fromMesh(raylibMesh), box, icosphere, ...
//   auto net  = g3d::unfold(mesh, opts);                       // faces, seams, pieces, tabs: a plain CPU job, no GL
//   net->up = [](int t, g3d::PaperNet& n) { n.assemble = smooth(t / 180.0f); };
//   g3d::addPaperNet(*scene, net);                             // one Sheet per piece, posed from `assemble`
//
//   g3d::addPapercraftMesh(*scene, mesh, look);                // the paper-model look on any mesh, no unfolding animation
//
// What unfolding does.
//   1. Weld vertices by position; refuse a non-manifold mesh (an edge shared by more than two triangles) and one
//      with more than `maxTriangles` triangles. An open mesh is fine: its free edges stay free edges (no seam, no tab). Windings
//      are made consistent (outward = counter-clockwise).
//   2. Merge adjacent triangles whose planes agree within `coplanarDegrees` into one polygon face, so a box face is one panel.
//   3. Faces meet at SEAMS (a straight run of mesh edges between two faces). A spanning tree of the faces keeps flat, short
//      seams and cuts sharp, long ones: the kept seams are folds, the rest are CUT seams.
//   4. The tree is laid flat face by face across its seams. A face that would overlap what is already laid (or touch it at a
//      corner so the outline pinches) starts a NEW PIECE instead: that seam becomes a cut. Pieces are packed side by side.
//   5. Every cut seam gets exactly one glue tab on one of its two faces: a trapezoid flap, shrunk (and made less steep) where it would
//      touch its piece or its neighbours. The tab folds to lie on the inside of the face it is glued to.
//   6. Each piece is a g3d::Sheet (paper.hpp): outline = faces and tabs, folds = tree seams and tab folds. Fold angle =
//      180 - dihedral, a mountain fold (negative) where the model is convex seen from outside, so the print is the model's outside.
//
// Frames are pure functions of `assemble`: it goes 0 (the flat net on the desk) to 1 (the model). Every fold angle is set from it
// absolutely, and each piece's root face is carried from the desk to its place on the model by a turn about its own origin. All of it
// is solved from geometry; nothing is placed by hand.
//
// Thickness. Paper is rigid between folds and hinges about a line offset (thickness + gap) / 2 from the mid-plane (see paper.hpp),
// so thick paper does not close exactly: the glued edges of the model meet within about (hinges on the path) x thickness. With
// thickness 0 every vertex lands within 0.1 mm of the mesh (to float precision). A tab is folded a little past the face it is glued
// to, by an angle that puts its far end `thickness` behind that face's back, so the two papers lie against each other without sharing a
// plane.
//
// Closed solids and the Sheet's extras. `contactShadow` (the skirt on the object's own y = 0 plane) and `lightLayers`
// are off for a net's sheets: the skirt belongs to a sheet lying on the ground, and a solid would show it as a halo round itself.
#pragma once
#include "paper.hpp"
#include <array>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace rmtn {
namespace g3d {

// ------------------------------------------------------------------ a mesh as plain arrays (no GL)
struct PaperMesh {
    std::vector<Vector3> position;
    std::vector<int> index;                 // three per triangle, counter-clockwise seen from outside (made consistent when unfolding)
    std::vector<Vector2> uv;                // optional, one per vertex
    std::vector<Color> color;               // optional vertex colours
    std::vector<Color> triColor;            // optional flat colour per triangle (wins over vertex colours)
    std::string texture;                    // optional picture file `uv` indexes (loaded when the print is made: CPU only)
    Color baseColor{ 236, 230, 214, 255 };  // where nothing else says
    // Optional print by position: the colour of the surface point `p` on a face with outward normal `n` (the house's windows). Wins over the others
    // when set. Must be a pure function.
    std::function<Color(Vector3 p, Vector3 n)> shader;

    int triangleCount() const { return (int)index.size() / 3; }
    void scale(float s);                    // about the origin
    void move(Vector3 d);
    // Copies the arrays of a raylib mesh (positions, uv, vertex colours, indices). No GL calls.
    static PaperMesh fromMesh(const Mesh& m);
    // Procedural low-poly solids, all standing on y = 0 centred on x = z = 0 (units: metres at scale 1).
    static PaperMesh box(float w, float h, float d);
    static PaperMesh prism(int sides, float radius, float height);          // a regular prism (a cylinder when sides is large)
    static PaperMesh icosphere(float radius, int subdivisions = 0);         // 0: 20 faces
    static PaperMesh lExtrusion(float size, float height);                  // an L (two arms of size x size/2, a non-convex solid)
    static PaperMesh house();                                               // a 0.22 m house: gable, chimney (a second solid), a printed door and windows
    static PaperMesh rocket();                                              // a 0.30 m rocket: nose cone, body, four fins (printed stripes and portholes)
    static PaperMesh fox();                                                 // a 0.20 m low-poly fox: body, head, snout, ears, legs and tail, each its own solid
};

// ------------------------------------------------------------------ unfolding
struct UnfoldOptions {
    float scale = 1;                // metres per mesh unit
    float tabWidth = 0.012f;        // the glue tab's depth, metres; shrunk where it does not fit
    float coplanarDegrees = 1;      // faces whose planes differ by less are merged into one panel
    float thickness = 0.0003f;      // the paper, metres
    float pieceGap = 0.02f;         // between packed pieces, metres
    float deskWidth = 0;            // pieces are packed in rows no wider than this; 0 = about square
    int maxTriangles = 4000;        // more than this is refused with std::invalid_argument
    Color tabColor{ 214, 208, 192, 255 };
    Color backColor{ 232, 227, 214, 255 };      // the inside of the model
    Color edgeColor{ 222, 216, 200, 255 };
    bool ink = true;                // fold lines on the flat net (they fade out as it folds up)
    float stagger = 0;              // 0 = every fold moves together; up to 0.9: deepest folds first, then their parents
    bool floorAtZero = true;        // keep every piece's mid-plane on or above y = 0 while it folds (the desk)
    Vector3 rootUp{ 0, 1, 0 };      // each piece starts at the face whose outward normal is nearest this
    bool splitOverlaps = true;      // false: lay the tree out without cutting at clashes (a test hook: such a net cannot be built, see layoutOverlaps)
};

class PaperNet {
public:
    // A face: a planar polygon of one or more mesh triangles.
    struct Face {
        std::vector<int> corners;           // welded vertex ids round the outline, counter-clockwise from outside
        std::vector<int> triangles;         // indices into the net's triangle list (3 welded ids each, `tri`)
        Vector3 normal{ 0, 1, 0 };          // outward unit normal
        float area = 0;                     // square metres
        int piece = -1;
        int panel = -1;                     // the panel of the piece's sheet holding this face
        int parentSeam = -1;                // the tree seam that hinges it to its parent (-1 for a piece's root)
        int depth = 0;                      // seams from the piece's root
        std::vector<Vector2> flat;          // the outline's corners in the piece's sheet coordinates (metres), matching `corners`
    };
    // A seam: a straight run of mesh edges where two faces meet.
    struct Seam {
        int a = -1, b = -1;                 // faces; a is the one the run was found on (b = -1: a free edge of an open mesh)
        std::vector<int> run;               // welded vertex ids along the seam, in a's outline order
        float length = 0;                   // metres
        float angle = 0;                    // the fold angle that makes the model: degrees, negative = mountain (convex)
        bool cut = false;                   // not a fold of the tree
        int fold = -1;                      // cut == false: the fold's index in its piece's sheet
        // The glue tab of a cut seam (exactly one for every cut seam).
        int tabFace = -1;                   // the face that carries the tab (a or b)
        int tabFold = -1;                   // the tab's fold index in the sheet
        int tabPanel = -1;
        float tabDepth = 0;                 // the width the tab ended up with, metres
        std::vector<Vector2> tab;           // the tab's four corners in the piece's sheet coordinates: seam start, outer start, outer end, seam end
    };
    struct Piece {
        SheetPtr sheet;
        std::vector<int> faces;
        int root = -1;                      // root face
        Vector2 offset{ 0, 0 };             // where the sheet's origin lies in the flat layout (desk) coordinates
        Vector2 size{ 0, 0 };               // the sheet's outline bounds
    };

    // ------------------------------------------------------------ what unfold() made (read-only)
    std::vector<Vector3> vertex;            // welded vertices, metres (scaled)
    std::vector<std::array<int, 3>> tri;    // welded triangles after orienting
    std::vector<int> triSource;             // each welded triangle's index in the PaperMesh
    std::vector<Face> faces;
    std::vector<Seam> seams;
    std::vector<Piece> pieces;
    UnfoldOptions options;
    float thickness = 0.0003f;

    // ------------------------------------------------------------ the pose
    float assemble = 1;                     // 0 = flat net on the desk, 1 = the model; set it per frame (in `up`)
    std::function<void(int t, PaperNet& self)> up;

    // Sets every fold angle and every piece's transform for `s` (0..1). Pure in `s`.
    void pose(float s);
    void pose() { pose(assemble); }
    Matrix pieceMatrix(int piece) const;    // the piece's sheet space -> model space at the last pose()
    // A face corner's place at the last pose(), model space (the sheet's mid-plane point of the corner).
    Vector3 corner(int face, int k);
    // The glued tab's fold-end points at the last pose(): where the tab's seam ends are, and where the face glued to has them.
    // Returns the distance between the tab's seam ends and the other face's, the larger of the two (metres).
    float tabClosure(int seam);
    // The largest distance between a vertex's places over every face corner that shares it, at the last pose() (the seams' closing error).
    float closingError();
    // Outward normal of a face at the last pose(), model space.
    Vector3 faceNormal(int face);

    // Flat layout (desk) coordinates of a face's triangles, three Vector2 per triangle, for overlap tests.
    std::vector<Vector2> flatTriangles(int face) const;
    std::vector<Vector2> flatTab(int seam) const;       // the tab polygon in desk coordinates (4 points; empty for a fold)
    int depthMax = 0;                   // the longest chain of hinges from a piece's root face to a tab (the deepest fold)
    int cutCount() const;
    int tabCount() const;

    // Internal state for the pose (private to papercraft.cpp).
    struct State;
    std::shared_ptr<State> state;
};
using PaperNetPtr = std::shared_ptr<PaperNet>;

// Unfolds a mesh. Throws std::invalid_argument naming the problem: an empty mesh, a non-manifold mesh, too many
// triangles. Deterministic: the same mesh and options give the same net. Cheap enough for a few thousand triangles.
PaperNetPtr unfold(const PaperMesh& mesh, const UnfoldOptions& options = {});
// The same without the cache of recent unfoldings (tests use it to prove the unfolding itself is deterministic).
PaperNetPtr unfoldUncached(const PaperMesh& mesh, const UnfoldOptions& options = {});

// Test hooks. paperClash classifies two flat triangles: Overlap (interiors overlap), CornerTouch (exactly one corner in common: the outline
// would pinch), CornerOnEdge (a corner on the other's edge), None (apart, or a whole edge in common). layoutOverlaps lays a mesh out (with
// options.splitOverlaps as given) and counts the face pairs that overlap inside a piece: 0 with splitting on, more when it is off.
enum class PaperClash { None, Overlap, CornerTouch, CornerOnEdge };
PaperClash paperClash(const Vector2 a[3], const Vector2 b[3]);
int layoutOverlaps(const PaperMesh& mesh, const UnfoldOptions& options);

// Adds the net as a group with one Sheet object per piece; the pieces follow `assemble` each frame (running net->up first). Add it to
// the scene once; scripts that rebuild their scene every frame get the same net back from the unfold cache.
Object3D* addPaperNet(Scene& scene, PaperNetPtr net);
Object3D* addPaperNet(Object3D& parent, PaperNetPtr net);

// ------------------------------------------------------------------ the papercraft look for any mesh
struct PaperLook {
    unsigned seed = 1;
    float coplanarDegrees = 1;      // faces are the planar polygons of the mesh, one flat colour each
    float seamWidth = 0.0012f;      // the ink along each seam, metres (varies up to +-35% along it with the seed)
    Color seamColor{ 60, 52, 58, 255 };
    float seamStrength = 0.5f;      // how dark the ink is at its strongest, 0..1 (alpha of seamColor)
    float jitter = 0.00025f;        // each face's offset along its normal, +- metres
    float tilt = 0.5f;              // each face's slight turn about an axis in its plane, up to this many degrees
    float bend = 0.00025f;          // each corner's offset along the normal, +- metres (a polygon with 4+ corners bends along a diagonal)
    float gap = 0;                  // faces are pulled in towards their centre by this much, metres: seams show the inside
    bool tabs = false;              // little tabs along some seams, lying just inside the surface (need a gap to be seen; gap < 0.4 mm is raised to it)
    float tabWidth = 0.006f;
    Color tabColor{ 238, 232, 216, 255 };
    float thickness = 0.0003f;      // the paper, for the material
    float scale = 1;                // metres per mesh unit
    bool flatShaded = true;
};
// The look's arrays, built on the CPU (no GL): three vertices per triangle, flat normals, vertex colours.
struct PaperLookData {
    std::vector<float> position, normal, uv;
    std::vector<unsigned char> color;
    int faceCount = 0;              // merged faces
    int seamSegments = 0;           // seam ribbons drawn
    int tabCount = 0;
};
PaperLookData papercraftLookData(const PaperMesh& mesh, const PaperLook& look = {});
// A geometry of the look (built at first draw). Use with papercraftMaterial().
GeometryPtr papercraftLook(const PaperMesh& mesh, const PaperLook& look = {});
// Paper for the look: matte with the fibre map, colours from the vertices, light through it for the paper's thickness.
Material papercraftMaterial(const PaperLook& look = {});
// A geometry and its material as an object.
Object3D* addPapercraftMesh(Object3D& parent, const PaperMesh& mesh, const PaperLook& look = {});
Object3D* addPapercraftMesh(Scene& scene, const PaperMesh& mesh, const PaperLook& look = {});

}  // namespace g3d
}  // namespace rmtn
