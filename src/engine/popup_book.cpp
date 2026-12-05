// popup_book.cpp -- a pop-up book: one PopupCard per spread, the cards sharing leaves on one spine. See include/rmtn/popup_book.hpp.
#include "rmtn/popup_book.hpp"
#include <raymath.h>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace rmtn {
namespace g3d {

int PopupBook::spreadCount() const { return (int)cards.size(); }

PopupCardPtr PopupBook::spread(int i) const { return cards.at((size_t)i); }

PopupCardPtr PopupBook::addSpread() {
    if (inScene) throw std::logic_error("PopupBook: spreads must be added before addPopupBook");
    if (!(fan > 0 && fan <= 10)) throw std::invalid_argument("PopupBook: fan must be within 0..10 degrees");
    auto c = std::make_shared<PopupCard>();
    c->width = width; c->depth = depth;
    c->pageThickness = pageThickness; c->partThickness = partThickness;
    c->closedAngle = fan;
    c->pageColor = pageColor; c->pageBackColor = pageColor;
    cards.push_back(c);
    leftPage.resize(cards.size()); rightPage.resize(cards.size());
    return c;
}

float PopupBook::leafAngle(int j) const {
    const int n = spreadCount();
    if (j < 0 || j > n) throw std::out_of_range("PopupBook: leaf index out of range");
    const float t = std::max(0.0f, std::min((float)n, turn));
    const float s = j < n ? std::max(0.0f, std::min(1.0f, t - (float)j)) : 0.0f;
    const float rightRest = (float)(n - j) * fan, leftRest = 180.0f - (float)j * fan;
    return rightRest + s * (leftRest - rightRest);
}

float PopupBook::spreadOpen(int i) const { return leafAngle(i) - leafAngle(i + 1); }

Matrix PopupBook::spreadFrame(int i) const {
    // raymath rotates +z towards -y for a positive angle about x; a leaf at theta lies along (0, sin theta, cos theta)
    return MatrixRotateX(-leafAngle(i + 1) * DEG2RAD);
}

void PopupBook::pose() {
    for (int i = 0; i < spreadCount(); i++) cards[(size_t)i]->pose(spreadOpen(i));
}

namespace {

// A page painted in the page frame, drawn on the back of a sheet whose own frame is the back's: turned half a circle about
// the print rectangle's centre (the same trick as the greeting card's cover).
PopupBook::Print turnedAround(PopupBook::Print p, float w, float d) {
    return [p, w, d](const Ctx& c, int t) {
        Ctx k = c;
        k.rot = c.rot + 180;
        k.o = mapP(c, { w, d });
        p(k, t);
    };
}

// Calls the book's print hook when the texture is drawn, so a hook set after addPopupBook still works for a face that had one.
PopupBook::Print hook(std::weak_ptr<PopupBook> book, std::function<const PopupBook::Print&(const PopupBook&)> get) {
    return [book, get](const Ctx& c, int t) {
        const auto b = book.lock();
        if (!b) return;
        const PopupBook::Print& p = get(*b);
        if (p) p(c, t);
    };
}

// Dresses the leaves' sheets once (thickness, paper, prints). Leaf j is shown as card j-1's fixed page; leaf 0 as card 0's
// turning page.
void dressLeaves(const PopupBookPtr& book) {
    const int n = book->spreadCount();
    const std::weak_ptr<PopupBook> w = book;
    const float W = book->width, D = book->depth;
    for (int i = 0; i < n; i++) {
        PopupCard& c = *book->cards[(size_t)i];
        for (int which = 0; which < 2; which++) {
            Sheet& s = c.page(which);
            const bool cover = (which == 1 && i == 0) || (which == 0 && i == n - 1);
            if (cover) { s.thickness = book->coverThickness; s.gap = book->coverThickness * 0.1f; s.lift = -book->coverThickness / 2; s.invalidate(); }
            const Color inside = book->pageColor;
            if (cover) c.paper(which - 2, 0, inside, book->coverColor);
            else c.paper(which - 2, 0, book->pageColor, book->pageColor);
        }
        // prints: only on the shown sheets (card i's fixed page = leaf i + 1; card 0's turning page = leaf 0)
        Sheet& right = c.page(0);
        if (book->rightPage[(size_t)i]) right.drawFront = hook(w, [i](const PopupBook& b) -> const PopupBook::Print& { return b.rightPage[(size_t)i]; });
        if (i + 1 < n) {
            if (book->leftPage[(size_t)i + 1]) right.drawBack = turnedAround(hook(w, [i](const PopupBook& b) -> const PopupBook::Print& { return b.leftPage[(size_t)i + 1]; }), W, D);
        } else if (book->backCover) {
            right.drawBack = hook(w, [](const PopupBook& b) -> const PopupBook::Print& { return b.backCover; });
        }
        if (i == 0) {
            Sheet& left = c.page(1);
            if (book->leftPage[0]) left.drawFront = hook(w, [](const PopupBook& b) -> const PopupBook::Print& { return b.leftPage[0]; });
            if (book->frontCover) left.drawBack = turnedAround(hook(w, [](const PopupBook& b) -> const PopupBook::Print& { return b.frontCover; }), W, D);
        }
    }
}

// Places spread i's group (after the card has posed and set its children): the frame about the spine, the leaf thicknesses, the
// hidden duplicates. The pages are children 0 (fixed) and 1 (turning) of the card's group.
void placeSpread(const PopupBookPtr& book, int i, Object3D& g) {
    const int n = book->spreadCount();
    const Matrix frame = book->spreadFrame(i);
    g.position = { 0, 0, 0 };
    g.rotation = eulerOfMatrix(frame);
    PopupCard& c = *book->cards[(size_t)i];
    const float Tp = book->pageThickness, Tc = book->coverThickness;
    // the fixed page (leaf i + 1): its body lies behind its inside face. A middle leaf is drawn centred on the plane through the
    // spine (it is also the other side's page); the back cover keeps its inside face on the plane and grows outwards.
    Object3D* fixedPage = g.children[0].get();
    const float up = i + 1 < n ? Tp / 2 : -(Tc - Tp) / 2;
    fixedPage->position.y += up;
    // the turning page (leaf i): shown for the front cover only; every other one is the fixed page of the card before
    Object3D* turning = g.children[1].get();
    turning->visible = i == 0;
    if (i == 0) {
        const float a = c.effectiveOpen() * DEG2RAD;
        const float k = -(Tc - Tp) / 2;                       // along the inside normal (0, -cos a, sin a)
        turning->position.y += k * -std::cos(a);
        turning->position.z += k * std::sin(a);
    }
}

}  // namespace

Object3D* addPopupBook(Object3D& parent, PopupBookPtr book) {
    if (!book) throw std::invalid_argument("PopupBook: addPopupBook needs a book");
    if (book->spreadCount() < 1) throw std::invalid_argument("PopupBook: a book needs at least one spread");
    if (book->inScene) throw std::logic_error("PopupBook: the book is already in a scene");
    for (auto& c : book->cards) if (c->open < 0) c->open = 0;
    book->inScene = true;
    dressLeaves(book);
    Object3D* root = parent.add();
    root->name = "popup-book";
    for (int i = 0; i < book->spreadCount(); i++) {
        PopupCardPtr card = book->cards[(size_t)i];
        const std::weak_ptr<PopupBook> w = book;
        card->up = [w, i](int t, PopupCard& cd) {
            const auto b = w.lock();
            if (!b) return;
            if (b->up) b->up(t, *b);
            cd.open = b->spreadOpen(i);
        };
        card->open = book->spreadOpen(i);
        Object3D* g = addPopupCard(*root, card);
        const auto inner = g->up;
        g->up = [book, i, inner](int t, Object3D& o) {
            if (inner) inner(t, o);                          // runs the card's up, poses it and sets its sheets' places
            placeSpread(book, i, o);
        };
        placeSpread(book, i, *g);                            // the first frame's place, before any up runs
    }
    return root;
}

Object3D* addPopupBook(Scene& scene, PopupBookPtr book) {
    Object3D* o = scene.add();
    Object3D* g = addPopupBook(*o, std::move(book));
    (void)g;
    return o;
}

}  // namespace g3d
}  // namespace rmtn
