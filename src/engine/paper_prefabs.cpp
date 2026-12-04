// paper_prefabs.cpp -- papercraft prefabs (see rmtn/paper_prefabs.hpp).
#include "rmtn/paper_prefabs.hpp"
#include "rmtn/draw.hpp"
#include "rmtn/fonts.hpp"
#include <algorithm>
#include <cmath>

namespace rmtn {
namespace g3d {
namespace prefab {

namespace {
float clamp01(float x) { return std::max(0.f, std::min(1.f, x)); }
float smooth01(float x) { x = clamp01(x); return x * x * (3 - 2 * x); }
Color shade(Color c, float k) { return { (unsigned char)std::min(255.f, c.r * k), (unsigned char)std::min(255.f, c.g * k), (unsigned char)std::min(255.f, c.b * k), c.a }; }
void centred(const Ctx& c, const std::string& s, float x, float y, float size, Color col, bool bold = true) {
    dr::text(fonts::ui(bold), c, s.c_str(), { x, y }, size, size * 0.04f, col, 0.5, 0.5);
}
}  // namespace

// ------------------------------------------------------------------ greeting card
PopupCardPtr greetingCard(const GreetingCardOptions& o) {
    auto c = std::make_shared<PopupCard>();
    c->width = o.width;
    c->depth = o.depth;
    const float W = o.width, D = o.depth;
    const Color cover = o.cover, accent = o.accent;
    const std::string title = o.title, message = o.message;
    c->pageColor = { 246, 240, 226, 255 };
    c->pageBackColor = shade(cover, 1.0f);
    c->dressPage = [=](Sheet& page, int which) {
        if (which == 1) {
            // the turning page: its back is the cover when the card is closed (back picture: x runs from the right edge, y = v from the free edge)
            page.drawBack = [=](const Ctx& cx0, int) {
                Ctx cx = cx0; cx.rot = cx0.rot + 180; cx.o = mapP(cx0, { W, D });   // seen from the front of the closed card the spine is the far edge: draw the cover turned half a circle so it reads upright
                dr::rect(cx, 0, 0, W, D, cover);
                dr::rect(cx, 0.012f, 0.012f, W - 0.024f, D - 0.024f, shade(cover, 0.88f));
                dr::rect(cx, 0.016f, 0.016f, W - 0.032f, D - 0.032f, cover);
                for (int i = 0; i < 9; i++) dr::circle(cx, { W * (0.12f + 0.095f * i), D * 0.84f }, 0.0035f, accent);
                centred(cx, title, W * 0.5f, D * 0.42f, D * 0.30f, { 255, 244, 230, 255 });
            };
            page.drawFront = [=](const Ctx& cx, int) {          // inside, the upper (standing) page: the sky behind the pop-up
                dr::rect(cx, 0, 0, W, D, { 252, 236, 226, 255 });
                dr::rect(cx, 0, D * 0.62f, W, D * 0.38f, { 246, 214, 204, 255 });
                for (int i = 0; i < 6; i++) dr::circle(cx, { W * (0.1f + 0.16f * i), D * (0.12f + 0.06f * (i % 3)) }, 0.004f, accent);
            };
        } else {
            page.drawFront = [=](const Ctx& cx, int) {          // inside, the lower page: the message
                dr::rect(cx, 0, 0, W, D, { 250, 246, 236, 255 });
                dr::rect(cx, 0, D * 0.9f, W, D * 0.1f, shade(cover, 1.0f));
                centred(cx, message, W * 0.5f, D * 0.62f, D * 0.17f, shade(cover, 0.8f));
            };
        }
    };
    if (o.popup == GreetingCardOptions::Popup::Heart) {
        // A heart standing in the card: a parallel-fold step whose wall is cut to the classic heart curve
        // (x = 16 sin^3 t, y = 13 cos t - 5 cos 2t - 2 cos 3t - cos 4t). The wall stays parallel to the spine, so it faces straight
        // out of the card at every open angle from 90 to 120 and the heart reads from the front. The lobes' flat tops are the hinges to
        // the narrow top, which is glued to the back page in two places; the dip between the lobes is open paper.
        const float k = 3.14159265f;
        const float S = D * 0.40f / 29.0f;                              // the heart is about 40% of the page height
        auto hsF = [&](float t) { return (13 * std::cos(t) - 5 * std::cos(2 * t) - 2 * std::cos(3 * t) - std::cos(4 * t) + 17) * S; };
        auto hwF = [&](float t) { const float s = std::sin(t); return 16 * s * s * s * S; };
        const float tabHalf = 0.006f, e = 3e-4f;
        const int N = 400;
        std::vector<float> ts(N + 1);
        for (int i = 0; i <= N; i++) ts[i] = k * (1 - (float)i / N);     // tip (pi) to dip (0)
        float hs0 = 0, hsTop = 0;
        for (int i = 0; i <= N; i++) { if (hwF(ts[i]) >= tabHalf && hs0 == 0) hs0 = hsF(ts[i]); hsTop = std::max(hsTop, hsF(ts[i])); }
        const float hsClip = hsTop * 0.965f;
        const float tabA = 0.008f, tabB = 0.004f, topD = 0.006f;
        const float wall = hsClip - hs0;
        const float Wd = 2 * 16 * S + 2e-3f, cu = Wd * 0.5f;
        const float v1 = tabA, v2 = v1 + wall, v3 = v2 + topD, vend = v3 + tabB;
        std::vector<Vector2> right;                                      // the right side, tip to lobe top, and the inner side back down to the dip
        float wo = 0, wi = 0;
        int iPeak = 0;
        for (int i = 0; i <= N; i++) if (hsF(ts[i]) >= hsTop - 1e-6f) { iPeak = i; break; }
        for (int i = 0; i <= iPeak; i++) { if (hwF(ts[i]) < tabHalf || hsF(ts[i]) > hsClip - 4 * e) continue; right.push_back({ cu + hwF(ts[i]), v1 + e + hsF(ts[i]) - hs0 }); wo = hwF(ts[i]); }
        std::vector<Vector2> inner;
        for (int i = iPeak; i <= N; i++) { if (hsF(ts[i]) > hsClip - 4 * e) continue; inner.push_back({ hwF(ts[i]), v1 + e + hsF(ts[i]) - hs0 }); if (wi == 0) wi = hwF(ts[i]); }
        std::vector<Vector2> out;
        out.push_back({ cu - tabHalf, 0 }); out.push_back({ cu + tabHalf, 0 }); out.push_back({ cu + tabHalf, v1 - e });
        for (const Vector2& p : right) out.push_back(p);
        out.push_back({ cu + wo, v2 - e }); out.push_back({ cu + wo, vend }); out.push_back({ cu + wi, vend }); out.push_back({ cu + wi, v2 - e });
        for (const Vector2& p : inner) out.push_back({ cu + p.x, p.y });
        for (int i = (int)inner.size() - 1; i >= 0; i--) out.push_back({ cu - inner[i].x, inner[i].y });
        out.push_back({ cu - wi, v2 - e }); out.push_back({ cu - wi, vend }); out.push_back({ cu - wo, vend }); out.push_back({ cu - wo, v2 - e });
        for (int i = (int)right.size() - 1; i >= 0; i--) out.push_back({ cu - (right[i].x - cu), right[i].y });
        out.push_back({ cu - tabHalf, v1 - e });
        {   // drop repeated points (the dip is sampled from both sides) and the near-flat run there
            std::vector<Vector2> clean;
            for (const Vector2& p : out)
                if (clean.empty() || std::hypot(p.x - clean.back().x, p.y - clean.back().y) > 4e-5f) clean.push_back(p);
            if (std::hypot(clean.front().x - clean.back().x, clean.front().y - clean.back().y) < 4e-5f) clean.pop_back();
            out = clean;
        }
        PopupCard::Step s;
        s.x0 = W * 0.5f - cu; s.x1 = s.x0 + Wd;
        s.dA = topD; s.dB = wall; s.tabA = tabA; s.tabB = tabB;
        s.outline = out;
        s.tabAU = cu; s.tabBU = cu + (wi + wo) * 0.5f;
        const int part = c->addStep(s);
        c->paper(part, 0, { 226, 36, 66, 255 }, { 200, 28, 56, 255 });
        c->sheet(part, 0).drawFront = [=](const Ctx& cx, int) {          // bright red print with a lighter highlight on each lobe
            dr::rect(cx, -0.1f, -0.1f, Wd + 0.2f, vend + 0.2f, { 226, 36, 66, 255 });
            const float hv = v1 + 25 * S - hs0;
            dr::circle(cx, { cu + 10 * S, hv }, 3.4f * S, { 255, 140, 156, 255 });
            dr::circle(cx, { cu - 10 * S, hv }, 3.4f * S, { 255, 140, 156, 255 });
        };
    } else if (o.popup == GreetingCardOptions::Popup::Hello) {
        PopupCard::Step s;
        s.x0 = W * 0.18f; s.x1 = W * 0.82f;
        s.dA = D * 0.22f; s.dB = D * 0.42f;
        s.tabA = s.tabB = 0.010f;
        const int part = c->addStep(s);
        c->paper(part, 0, { 250, 224, 120, 255 }, { 232, 204, 100, 255 });
        const float span = s.x1 - s.x0, wall = s.dB;
        c->sheet(part, 0).drawFront = [=](const Ctx& cx, int) {   // the strip: tab, wall (the face you see), top, tab
            dr::rect(cx, -0.1f, -0.1f, span + 0.2f, 0.5f, { 250, 224, 120, 255 });
            centred(cx, "HELLO", span * 0.5f, 0.010f + wall * 0.5f, std::min(span * 0.2f, wall * 0.55f), { 200, 50, 70, 255 });
        };
    }
    c->open = o.open;
    return c;
}

// ------------------------------------------------------------------ paper house
PaperNetPtr paperHouse(const PaperHouseOptions& o) {
    PaperMesh mesh = PaperMesh::house();
    if (o.scale != 1) mesh.scale(o.scale);
    UnfoldOptions u;
    u.thickness = o.thickness;
    u.stagger = o.stagger;
    PaperNetPtr net = unfold(mesh, u);
    net->assemble = o.assemble;
    return net;
}

// ------------------------------------------------------------------ paper box
void PaperBox::pose() {
    const float walls = 90 * smooth01(close / 0.62f), lidTurn = 90 * smooth01((close - 0.5f) / 0.5f);
    for (int i = 0; i < 4; i++) sheet->fold(i).angle = walls;
    sheet->fold(4).angle = lidTurn;
}

std::shared_ptr<PaperBox> paperBox(const PaperBoxOptions& o) {
    auto b = std::make_shared<PaperBox>();
    const float w = o.width, d = o.depth, h = o.height;
    b->width = w; b->depth = d; b->height = h; b->close = o.close;
    auto s = std::make_shared<Sheet>();
    s->thickness = o.thickness;
    s->outline = { { 0, -h - d }, { w, -h - d }, { w, 0 }, { w + h, 0 }, { w + h, d }, { w, d }, { w, d + h }, { 0, d + h }, { 0, d }, { -h, d }, { -h, 0 }, { 0, 0 } };
    s->addFold({ 0, 0 }, { w, 0 }, 0);               // 0 back wall
    s->addFold({ 0, d }, { w, d }, 0);               // 1 front wall
    s->addFold({ 0, 0 }, { 0, d }, 0);               // 2 left wall
    s->addFold({ w, 0 }, { w, d }, 0);               // 3 right wall
    s->addFold({ 0, -h }, { w, -h }, 0);             // 4 the lid, hinged on the back wall's top
    s->paper(shade(o.colour, 1.12f), o.colour, 0.9f);   // front = the inside, back = the outside
    s->ink.folds = true;
    s->ink.edges = true;
    s->ink.back = true;
    s->ink.width = 1.2f;
    s->printKey = "prefab-box";
    const Color out = o.colour;
    s->drawBack = [=](const Ctx& cx, int) {          // the outside, seen from the back: a band round the lid and a label on the front wall
        dr::rect(cx, -1, -1, w + 2 * h + 2, d + 2 * h + d + 2, out);
        dr::rect(cx, 0, 0, w, h, shade(out, 0.9f));
    };
    b->sheet = s;
    b->bottom = s->panelAt({ w / 2, d / 2 });
    b->back = s->panelAt({ w / 2, -h / 2 });
    b->front = s->panelAt({ w / 2, d + h / 2 });
    b->left = s->panelAt({ -h / 2, d / 2 });
    b->right = s->panelAt({ w + h / 2, d / 2 });
    b->lid = s->panelAt({ w / 2, -h - d / 2 });
    s->root = b->bottom;
    b->pose();
    return b;
}

Object3D* addPaperBox(Scene& scene, std::shared_ptr<PaperBox> box) {
    std::weak_ptr<PaperBox> weak = box;
    box->sheet->up = [weak](int, Sheet&) { if (auto b = weak.lock()) b->pose(); };
    return addSheet(scene, box->sheet);
}

// ------------------------------------------------------------------ origami crane
namespace {
struct P { float x, y; };
}

void OrigamiCrane::pose() {
    // fold indices as built in origamiCrane(): 0 keel, 1/2 neck, 3/4 tail, 5/6 wings, 7/8 head
    sheet->fold(0).angle = keel;
    sheet->fold(1).angle = sheet->fold(2).angle = neck;
    sheet->fold(3).angle = sheet->fold(4).angle = tail;
    sheet->fold(5).angle = sheet->fold(6).angle = -flap;
    sheet->fold(7).angle = sheet->fold(8).angle = head;
}
float OrigamiCrane::closure() { return sheet->closureError(); }

std::shared_ptr<OrigamiCrane> origamiCrane(const OrigamiCraneOptions& o) {
    auto c = std::make_shared<OrigamiCrane>();
    c->size = o.size;
    c->flap = o.flap;
    const float S = o.size;
    // Flat layout in units of S (u along the keel, v across; the right half is v > 0, the left half its mirror). The body is two
    // kites (hexagons) meeting at the keel AB, narrow at the bottom and widest at C and D; the wings are triangles on their top
    // edges EF; the neck and the tail are long thin triangles on the lower slanted edges, lying along the keel axis, each a
    // right and a left layer that fold up together.
    const P A{ -0.07f, 0 }, B{ 0.07f, 0 }, C{ 0.30f, 0.16f }, E{ 0.24f, 0.52f }, F{ -0.24f, 0.52f }, D{ -0.30f, 0.16f };
    const P Wt{ 0.15f, 1.25f };                                      // wing tip
    const P D2{ A.x + 0.55f * (D.x - A.x), A.y + 0.55f * (D.y - A.y) }, C2{ B.x + 0.55f * (C.x - B.x), B.y + 0.55f * (C.y - B.y) };
    const P Tn{ -1.25f, 0.018f }, Tt{ 1.0f, 0.018f };               // the neck and tail tips (one per layer)
    const float hf = 0.15f;                                            // the head crease: a slanted line across the neck, so that a flat fold turns the beak within the neck's plane
    const P H1{ Tn.x + hf * (A.x - Tn.x), Tn.y + hf * (A.y - Tn.y) }, H2{ Tn.x + hf * (1 + o.headSkew) * (D2.x - Tn.x), Tn.y + hf * (1 + o.headSkew) * (D2.y - Tn.y) };
    auto V = [&](P p, float sy = 1) { return Vector2{ p.x * S, p.y * sy * S }; };
    auto s = std::make_shared<Sheet>();
    s->thickness = o.thickness;
    s->outline = { V(A), V(Tn), V(D2), V(D), V(F), V(Wt), V(E), V(C), V(C2), V(Tt), V(B),
                   V(Tt, -1), V(C2, -1), V(C, -1), V(E, -1), V(Wt, -1), V(F, -1), V(D, -1), V(D2, -1), V(Tn, -1) };
    s->addFold(V(A), V(B), 0);                      // 0 keel
    s->addFold(V(A), V(D2), 0);                     // 1 neck, right layer
    s->addFold(V(A, -1), V(D2, -1), 0);             // 2 neck, left layer
    s->addFold(V(B), V(C2), 0);                     // 3 tail, right
    s->addFold(V(B), V(C2, -1), 0);                 // 4 tail, left
    s->addFold(V(F), V(E), 0);                      // 5 wing, right
    s->addFold(V(F, -1), V(E, -1), 0);              // 6 wing, left
    s->addFold(V(H1), V(H2), 0);                    // 7 head, right layer
    s->addFold(V(H1, -1), V(H2, -1), 0);            // 8 head, left layer
    s->paper(o.paper, o.back, 0.95f);
    s->contactShadow = 0;
    s->lightLayers = false;
    s->ink.folds = false;
    s->ink.edges = true;
    s->ink.width = 1.1f;
    c->sheet = s;
    c->bodyPanel = s->panelAt({ 0.0f, 0.25f * S });
    s->root = c->bodyPanel;
    c->wingFold[0] = 5; c->wingFold[1] = 6;
    c->pose();
    return c;
}

Object3D* addOrigamiCrane(Scene& scene, std::shared_ptr<OrigamiCrane> crane) {
    Object3D* root = scene.add();
    Object3D* inner = addSheet(*root, crane->sheet);
    // The body is two panels on a keel along the sheet's x axis; turn the pair about the keel so that it stands in a V.
    inner->rotation = { -crane->keel * 0.5f, 0, 0 };
    inner->position = { 0, 0, 0 };
    std::weak_ptr<OrigamiCrane> weak = crane;
    crane->sheet->up = [weak, inner](int, Sheet&) {
        if (auto c = weak.lock()) { c->pose(); inner->rotation = { -c->keel * 0.5f, 0, 0 }; }
    };
    return root;
}

}  // namespace prefab
}  // namespace g3d
}  // namespace rmtn
