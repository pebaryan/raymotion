// rmtn/popup.hpp -- papercraft: pop-up cards (g3d::PopupCard).
//
//   auto card = std::make_shared<g3d::PopupCard>();
//   g3d::PopupCard::VFold tree; tree.x = 0.10f; tree.alphaA = tree.alphaB = 35; tree.phiA = tree.phiB = 45;
//   card->addVFold(tree);
//   card->up = [](int t, g3d::PopupCard& c) { c.open = 180.0f * smooth(t / 90.0f); };
//   g3d::addPopupCard(*scene, card);                       // a group of Sheets; place it like any object
//
// A card is two pages on a spine (cards lie on a desk: the FIXED page is in front, on the desk,
// and the TURNING page is behind it; closed, the turning page lies on top of the fixed one) and parts
// glued to them. Every page and every piece is a g3d::Sheet, so pieces carry the sheet's print, paper
// look and cut edges. A part's pose is SOLVED from the open angle by closed-form geometry (rigid
// panels, hinges, glue lines on the pages); nothing is placed by hand, and a glue line cannot drift.
//
// Card space. The spine is the x axis from 0 to `width`; the fixed page lies on y = 0 towards +z
// (the viewer), its inside face up. The turning page lies in the plane through the spine with
// direction (0, sin a, cos a): flat open (a = 180) it lies towards -z, standing (90) it rises, closed (0) it lies
// on the fixed page. The inside faces carry the parts. The turning page never goes below y = 0.
//
// Kinematics and limits. The solver treats paper as thin planes meeting on the spine, and the
// card never quite closes (`closedAngle`, default 2 degrees), so the layers of a closed card have
// room: open angles below it behave as it. Parts are solved in the cross-section plane of the
// spine (step) or from two cones (v-fold), then posed on their Sheet by fold angles, so the
// hinge offsets of a thick sheet leave a residual of about the paper's own thickness at the glue
// lines. Parts nest one level (a v-fold on a step); deeper nesting is refused.
#pragma once
#include "paper.hpp"
#include <algorithm>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace rmtn {
namespace g3d {

// A glue surface (a page or the face of a part): the point o + u*x + v*y, face normal n (the side
// things are glued on). `x` runs along the hinge line the surface turns about, `y` goes into the surface.
struct PopupFrame {
    Vector3 o{ 0, 0, 0 }, x{ 1, 0, 0 }, y{ 0, 0, 1 }, n{ 0, 1, 0 };
    Vector3 at(float u, float v) const;
};

class PopupCard {
public:
    // ------------------------------------------------------------ the card (metres, degrees)
    float width = 0.20f;                    // along the spine
    float depth = 0.14f;                    // of each page, from the spine to its free edge
    float pageThickness = 0.0006f;          // card stock
    float partThickness = 0.00025f;         // card stock for the pieces (0.25 mm); hinges give a little, like real card (see docs/papercraft.md)
    float closedAngle = 2;                  // the card never closes flatter than this
    Color pageColor{ 236, 228, 210, 255 }, pageBackColor{ 226, 218, 200, 255 };
    // Called once for each page (0 fixed, 1 turning) after the paper look is set: set prints here.
    std::function<void(Sheet& page, int which)> dressPage;

    float open = 180;                       // the open angle at this frame, degrees (set it per frame, in `up`)
    std::vector<float> pulls;               // each pull tab's stroke at this frame, metres (index = pull number)
    std::function<void(int t, PopupCard& self)> up;

    // ------------------------------------------------------------ parts
    // V-fold: a piece glued across the spine at two angles. It stands up as the card opens and
    // lies flat when it closes. Flat layout of the piece: the centre fold runs from the apex S (on
    // the spine, at x) for `foldLength`; glue line A goes from S at the paper angle phiA from the centre fold,
    // glue line B at phiB on the other side. Each glue line is `glueLength` long and carries a glue tab
    // `tabWidth` wide. On the card, glue line A lies on the fixed page at angle alphaA from the spine, line B on the
    // turning page at alphaB. The centre fold is found from the two cones (it makes phiA with glue line A and
    // phiB with line B). The piece can lie flat when closed and open flat only if phiA + phiB = alphaA + alphaB;
    // with a larger sum it stays a tent at 180.
    // Needs |phiA - phiB| <= |alphaA - alphaB| and phiA + phiB >= alphaA + alphaB at every open angle, or it is
    // refused.
    struct VFold {
        float x = 0.10f;                    // apex position along the spine (card x)
        float alphaA = 40, alphaB = 40;     // glue line angles from the spine
        float phiA = 50, phiB = 50;         // the piece's own angles at the apex (flat paper)
        float foldLength = 0.07f, glueLength = 0.06f, tabWidth = 0.012f;
        float tabStart = 0.012f;            // the glue tab starts this far along each glue line (pages meet at the spine: nothing can be glued there); at least 1 mm
        // The free edge of each panel from the glue line's end to the centre fold's end, as (s, w) points: s along the centre
        // fold from the apex, w across it (0 on the fold). Empty = a straight edge (a triangle). Every point must lie inside
        // the panel's wedge (0 <= w <= s tan(phi)). `profileA` empty = the same as `profile`.
        std::vector<Vector2> profile, profileA;
        int onPart = -1;                    // -1 = the card; else a step this one is glued on (across its top and its front wall)
        std::function<void(Sheet&)> dress;  // called when the sheet is built: set prints and colours
    };
    // Step (parallel fold): a strip glued on the fixed page at dA, its first wall (length `wall`) rises to a top (length
    // `top`) whose end is glued on the turning page at dB. All folds are parallel to the spine. With the defaults
    // (wall = dB, top = dA) it is a parallelogram: a box that stands rectangular at 90 degrees, and lies flat at 0 and 180.
    // The fold between wall and top is found as the intersection of two circles (the solved four-bar).
    struct Step {
        float x0 = 0.05f, x1 = 0.15f;       // extent along the spine
        float dA = 0.03f, dB = 0.07f;       // glue line distances from the spine, on the fixed and the turning page
        float wall = -1, top = -1;          // < 0: the parallelogram (wall = dB, top = dA)
        float tabA = 0.012f, tabB = 0.012f;
        float supportWidth = 0;             // 0: full width; > 0: a floating layer, walls and tabs only this wide at each end
        std::vector<std::vector<Vector2>> windows;   // holes in the top: (x along the span from x0, s along the top from its first fold)
        std::vector<Vector2> outline;       // optional: the whole strip's outline (u along the span from x0, v from the first tab's free edge) instead of a rectangle,
                                            // e.g. a wall cut to a silhouette; the folds still cross it at tabA, wall, top
        float tabAU = -1, tabBU = -1;       // with an outline: the u where tab A and tab B are found (< 0: the middle of the span)
        std::function<void(Sheet&)> dress;
    };
    // Pull tab: a strip that slides out of the fixed page's front edge, and through a link turns a flap on a pivot.
    // All in page coordinates (x along the spine, y from the spine towards the viewer). The slider's pin sits `pinOffset`
    // from the slider's tip; at stroke s the tip is s beyond the front edge (pinOffset is measured from the slider's back end). The flap turns about `pivot`; its crank pin
    // is at (crank, 0) in flap coordinates. The angle comes from |slider pin - crank pin| = link, closed form.
    struct Pull {
        float sliderX = 0.05f, sliderWidth = 0.014f, sliderLength = 0.08f, pinOffset = 0.03f;
        Vector2 pivot{ 0.05f, 0.065f };
        float crank = 0.025f, link = 0.045f, stroke = 0.04f;
        std::vector<Vector2> flap;          // the flap's outline in flap coordinates (origin = the pivot)
        std::function<void(Sheet&, int which)> dress;   // which: 0 slider, 1 link, 2 flap
    };

    int addVFold(const VFold& v);           // each returns the part's index; infeasible geometry throws std::invalid_argument
    int addStep(const Step& s);
    int addLayer(Step s);                   // a step with narrow side supports (supportWidth defaults to 12 mm)
    int addPull(const Pull& p);
    int partCount() const;
    enum class Kind { VFold, Step, Pull };
    Kind kind(int part) const;
    const VFold& vfold(int part) const;
    const Step& step(int part) const;
    const Pull& pull(int part) const;

    // ------------------------------------------------------------ solving and queries (card space, current angles)
    // Solves every part for an open angle (and the current `pulls`) and sets all fold angles. Pure in its arguments.
    void pose(float openDegrees);
    void pose() { pose(open); }
    float effectiveOpen() const { return std::max(std::min(open, 180.0f), closedAngle); }
    Sheet& page(int which);                 // 0 fixed, 1 turning
    Matrix pageMatrix(int which);           // the page sheet's object space -> card space
    PopupFrame pageFrame(int which) const;  // the inside face's plane at the current angle
    void paper(int part, int k, Color front, Color back);   // part -2 / -1: the pages; sets the paper look with card-safe layer settings
    int sheetCount(int part) const;
    Sheet& sheet(int part, int k = 0);      // v-fold / step: 0; pull: 0 slider, 1 link, 2 flap
    Matrix sheetMatrix(int part, int k = 0);    // the sheet's object space -> card space
    Vector3 point(int part, int k, int panel, Vector2 uv, float h = 0);   // a point of a sheet, in card space
    // Where a part is glued: the two ends of each glue line as built (the tab's back face at the fold) and as wanted (on the surface it is
    // glued to), with that surface. A v-fold has two, a step two.
    struct GlueEdge { Vector3 a, b, wantA, wantB; PopupFrame surface; int panel = 0; Vector2 uvA, uvB; };
    std::vector<GlueEdge> glueEdges(int part);
    // The glue surfaces a part offers its children (a step: its top and its first wall; outward faces).
    std::vector<PopupFrame> surfacesOf(int part) const;
    // Pull tab: the solved flap angle, degrees (closed form), for stroke s.
    float flapAngle(int part, float stroke) const;

    // The scene objects, one per sheet (pages first), after addPopupCard.
    struct Impl;
    PopupCard();
    ~PopupCard();
    PopupCard(const PopupCard&) = delete;
    PopupCard& operator=(const PopupCard&) = delete;
    std::shared_ptr<Impl> impl;
};
using PopupCardPtr = std::shared_ptr<PopupCard>;

// Adds the card as a group of sheets that follow the pose each frame (running card->up first).
Object3D* addPopupCard(Scene& scene, PopupCardPtr card);
Object3D* addPopupCard(Object3D& parent, PopupCardPtr card);

// Euler XYZ degrees (the engine's Object3D::rotation) of the rotation part of a matrix. Exposed for tests.
Vector3 eulerOfMatrix(const Matrix& m);

}  // namespace g3d
}  // namespace rmtn
