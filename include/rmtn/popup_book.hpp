// rmtn/popup_book.hpp -- papercraft: a pop-up book of several spreads on one spine (g3d::PopupBook).
//
//   auto book = std::make_shared<g3d::PopupBook>();
//   auto s0 = book->addSpread();                           // a PopupCard sized to the book: add mechanisms to it as usual
//   g3d::PopupCard::Step house; house.x0 = 0.05f; house.x1 = 0.15f; s0->addStep(house);
//   book->addSpread();                                     // ...as many spreads as the book has
//   book->up = [](int t, g3d::PopupBook& b) { b.turn = 2.0f * smooth(t / 240.0f); };
//   g3d::addPopupBook(*scene, book);                       // a group of sheets; place it like any object
//
// N spreads are N + 1 leaves: leaf 0 is the front cover, leaf N the back cover, and spread i lies between leaf i (its LEFT
// page when it is open) and leaf i + 1 (its RIGHT page). Each spread is one PopupCard (its solver is unchanged): card i's
// fixed page is leaf i + 1 and its turning page is leaf i, so a leaf is the turning page of one card and the fixed page of
// the next. The book draws each leaf once.
//
// Book space is the PopupCard's card space: the spine is the x axis (0..width), the right side is +z (towards the
// reader), the left side is -z, up is +y. A leaf's angle theta turns about the spine: 0 lies towards +z (on the right),
// 180 lies towards -z (on the left). `turn` (0..N) is the whole book's state: 0 is a closed book, cover up, with every leaf
// on the right; turn = k has k leaves on the left and spread k - 1 open; a fractional turn is leaf floor(turn) part of the
// way over. For leaf j: s = clamp(turn - j, 0, 1); rightRest = (N - j) * fan; leftRest = 180 - j * fan;
// theta_j = rightRest + s * (leftRest - rightRest). `fan` is the small angle between neighbouring leaves of a pile, which
// makes room for the flattened pop-ups (a real book is thicker at the free edge). Leaf N never turns: the back cover lies on
// the desk at theta 0. Spread i is card i posed with open = theta_i - theta_(i+1), in a frame rotated about the spine by
// theta_(i+1), so nothing of spread i can cross leaf i or leaf i + 1.
//
// Which way pages read. The reader sits on the +z side and looks down at the book (+y). A page is painted in its own
// "page frame": x runs to the reader's right, y runs down the page as the reader sees it, in metres, 0..width by 0..depth,
// with the page's TOP the edge farthest from the reader (-z). A right page lies with its top at the spine; a left page lies
// with its top at its free edge (like the pages of a notepad bound at the top: the spread reads like a laptop). The two
// covers: the front cover's outside is seen from above with the book closed and the spine at the top; the back cover's
// outside is seen by turning the book over about its vertical axis (the spine stays at the top, x is mirrored).
//
// Limits. A leaf is a slab of `pageThickness` (covers: `coverThickness`), drawn with its mid-plane through the spine, so
// near the spine (within about pageThickness / sin(fan)) neighbouring leaves overlap, and the glued tabs of a spread sit
// half a page thickness inside the leaf they are glued to (hidden by it). The open angle of a spread is at most
// 180 - (N - 1) * fan (a book with a spread laid flat open has the other leaves fanned on both sides), and every spread
// must be a card that lies flat at `fan` degrees: a v-fold with alphaA != alphaB sticks out of a closed card and out of a
// closed book. Spreads are added before addPopupBook; the book is not resized afterwards.
#pragma once
#include "popup.hpp"
#include <functional>
#include <memory>
#include <vector>

namespace rmtn {
namespace g3d {

class PopupBook {
public:
    // ------------------------------------------------------------ the book (metres, degrees)
    float width = 0.20f;                    // along the spine
    float depth = 0.14f;                    // of each page, from the spine to its free edge
    float pageThickness = 0.0006f;          // the leaves
    float coverThickness = 0.0015f;         // the two covers
    float partThickness = 0.00025f;         // the pieces of every spread
    float fan = 2;                          // degrees between neighbouring leaves of a pile; > 0, and at most 10
    Color pageColor{ 236, 228, 210, 255 };   // both faces of every leaf (and the inside of the covers)
    Color coverColor{ 150, 58, 52, 255 };   // the outside of both covers

    float turn = 0;                         // 0 closed .. spreadCount() (every leaf turned), at this frame; set it per frame, in `up`
    std::function<void(int t, PopupBook& self)> up;

    // ------------------------------------------------------------ prints, by meaning (page frame: see the top of this file)
    // Each is called once when its leaf face is drawn (lazily, into a texture). Set them before addPopupBook; an empty one
    // leaves that face plain paper. `leftPage` and `rightPage` have one entry per spread (resized by addSpread).
    using Print = std::function<void(const Ctx& c, int t)>;
    Print frontCover, backCover;            // the outsides
    std::vector<Print> leftPage, rightPage; // spread i's two inside pages

    // ------------------------------------------------------------ spreads
    // Adds a spread: a PopupCard sized to the book (width, depth, thicknesses, pages' colours, closedAngle = fan). Add
    // mechanisms to it with addVFold / addStep / addLayer / addPull. Throws std::logic_error once the book is in a scene.
    PopupCardPtr addSpread();
    int spreadCount() const;
    int leafCount() const { return spreadCount() + 1; }
    PopupCardPtr spread(int i) const;       // throws std::out_of_range

    // ------------------------------------------------------------ the pose (pure in `turn`)
    float leafAngle(int j) const;           // theta_j, degrees, at the current `turn` (j in 0..spreadCount())
    float spreadOpen(int i) const;          // theta_i - theta_(i+1): the open angle spread i is posed with
    // The rotation about the spine that takes spread i's card space to book space: theta_(i+1) (raylib's matrices: a point
    // p goes to Vector3Transform(p, spreadFrame(i))).
    Matrix spreadFrame(int i) const;
    // Sets every card's open angle from `turn` and solves every spread.
    void pose();

    PopupBook() = default;
    PopupBook(const PopupBook&) = delete;
    PopupBook& operator=(const PopupBook&) = delete;

    std::vector<PopupCardPtr> cards;        // the spreads, in order (use addSpread)
    bool inScene = false;                   // set by addPopupBook
};
using PopupBookPtr = std::shared_ptr<PopupBook>;

// Adds the book as a group of spread groups (one PopupCard group each, rotated about the spine), running book->up and
// re-posing from `turn` every frame. The duplicate page of each leaf is hidden; covers are thicker and coloured.
Object3D* addPopupBook(Scene& scene, PopupBookPtr book);
Object3D* addPopupBook(Object3D& parent, PopupBookPtr book);

}  // namespace g3d
}  // namespace rmtn
