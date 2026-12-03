// paper_tests.cpp -- g3d::Sheet, folding sheets. The CPU half checks the hinge maths (fold
// directions, hinge points shared by both panels, layers stacked by thickness, a cube net that
// closes, loops and dangling folds refused); the GL half checks what is seen (the print reads
// unmirrored from the front and from the back, a sheet lying on a slab has no missing or
// z-fought pixels, frames are pure in t). The GL half needs an OpenGL 3.3 context and skips
// with 77 when there is none (label "gl").
#include "rmtn/raymotion.hpp"
#include <raymath.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>

using namespace rmtn;
using namespace rmtn::g3d;
using g3d::Camera;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

static float dist3(Vector3 a, Vector3 b) { return Vector3Distance(a, b); }

// ------------------------------------------------------------------ CPU checks
static SheetPtr strip(float w, float h) {                     // a w x h rectangle, no folds yet
    auto s = std::make_shared<Sheet>();
    s->rect(0, 0, w, h);
    return s;
}

static void foldDirections() {
    float worst = 0;
    for (int flip = 0; flip < 2; flip++) {
        auto s = strip(1, 0.5f);
        // the fold's own direction must not matter (flip = line drawn the other way)
        s->addFold(flip ? Vector2{ 0.5f, 2 } : Vector2{ 0.5f, -1 }, flip ? Vector2{ 0.5f, -1 } : Vector2{ 0.5f, 2 }, 0);
        for (int rootSide = 0; rootSide < 2; rootSide++) {
            s->root = s->panelAt(rootSide ? Vector2{ 0.75f, 0.25f } : Vector2{ 0.25f, 0.25f });
            const Vector2 far = rootSide ? Vector2{ 0.0f, 0.25f } : Vector2{ 1.0f, 0.25f };   // on the child
            s->fold(0).angle = 0;
            const float flat = s->point(far).y;
            s->fold(0).angle = 90;
            const Vector3 valley = s->point(far);
            s->fold(0).angle = -90;
            const Vector3 mountain = s->point(far);
            std::printf("[paper] flip %d root %s: flat y %.5f, valley +90 -> y %.4f (x %.4f), mountain -90 -> y %.4f\n",
                        flip, rootSide ? "right" : "left", flat, valley.y, valley.x, mountain.y);
            CHECK(valley.y > flat + 0.45f);                   // +90 lifts the outer panel up, 0.5 m of it
            CHECK(mountain.y < flat - 0.45f);                 // -90 sends it down
            CHECK(std::fabs(valley.x - 0.5f) < 0.002f);       // and stands it on the fold line
            // the front normal of the child turns towards the root: a valley brings the fronts together
            s->fold(0).angle = 90;
            const Vector3 n = s->normal(s->panelAt(far));
            const float towardsRoot = rootSide ? n.x : -n.x;  // the root is at -x for rootSide 0 ... front faces it
            worst = std::max(worst, towardsRoot);
            CHECK(towardsRoot > 0.99f);
        }
    }
    std::printf("[paper] valley +90: the child's front normal points at the root's side, dot %.4f\n", worst);
}

static void hingePoints() {
    float worstHinge = 0, worstMid = 0;
    for (int tilt = 0; tilt < 2; tilt++) {
        auto s = strip(1, 0.6f);
        // tilt 1: a slanted fold, so the hinge is not axis-aligned
        s->addFold(tilt ? Vector2{ 0.2f, -0.5f } : Vector2{ 0.5f, -1 }, tilt ? Vector2{ 0.8f, 1.2f } : Vector2{ 0.5f, 2 }, 0);
        s->root = s->panelAt({ 0.05f, 0.3f });
        for (float a = -180; a <= 180; a += 15) {
            s->fold(0).angle = a;
            for (float f : { 0.0f, 0.3f, 0.77f, 1.0f }) {
                const Vector3 p = s->foldPoint(0, f, false), q = s->foldPoint(0, f, true);
                worstHinge = std::max(worstHinge, dist3(p, q));
            }
            // on the mid-plane the two sides differ by at most the hinge's offset from the paper
            const int child = s->panelAt({ 0.95f, 0.3f });
            const Vector3 m0 = s->point(s->root, { 0.5f, 0.3f }, 0), m1 = s->point(child, { 0.5f, 0.3f }, 0);
            if (!tilt) worstMid = std::max(worstMid, dist3(m0, m1));
        }
    }
    const float T = Sheet().thickness;
    std::printf("[paper] fold point seen from both panels, 0..180 deg both ways, 2 folds: worst distance %.3g m; mid-plane points differ by at most %.3g m (thickness %.3g)\n",
                worstHinge, worstMid, T);
    CHECK(worstHinge < 1e-6f);
    CHECK(worstMid <= 2 * T + 1e-6f);
}

static void accordion() {
    // 1 x 0.5 m, folds at u = 1/4 (valley 180), 1/2 (mountain 180), 3/4 (valley 180): four layers a quarter wide.
    auto s = strip(1, 0.5f);
    const float T = s->thickness, G = s->gap < 0 ? T : s->gap;
    s->addFold({ 0.25f, -1 }, { 0.25f, 1 }, 180);
    s->addFold({ 0.5f, -1 }, { 0.5f, 1 }, -180);
    s->addFold({ 0.75f, -1 }, { 0.75f, 1 }, 180);
    s->root = s->panelAt({ 0.1f, 0.25f });
    const SheetMesh m = sheetMesh(*s);
    float x0 = 1e9f, x1 = -1e9f, z0 = 1e9f, z1 = -1e9f;
    for (const SheetMeshData* d : { &m.front, &m.back, &m.edge })
        for (size_t i = 0; i < d->position.size() / 3; i++) {
            x0 = std::min(x0, d->position[3 * i]); x1 = std::max(x1, d->position[3 * i]);
            z0 = std::min(z0, d->position[3 * i + 2]); z1 = std::max(z1, d->position[3 * i + 2]);
        }
    const float footprint = (x1 - x0) * (z1 - z0), full = 1 * 0.5f;
    // the four layers, left to right in the flat sheet; each panel's faces (front +T/2, back -T/2) in the world
    float minClear = 1e9f, minCentre = 1e9f, maxCentre = 0, over = 0;
    float bottom[4], top[4];
    for (int k = 0; k < 4; k++) {
        const Vector2 uv{ 0.125f + 0.25f * (float)k, 0.25f };
        const int p = s->panelAt(uv);
        const Vector3 f = s->point(p, uv, T / 2), b = s->point(p, uv, -T / 2);
        bottom[k] = std::min(f.y, b.y);
        top[k] = std::max(f.y, b.y);
        over = std::max(over, std::fabs(f.x - 0.125f) + std::fabs(f.z - 0.25f));      // every layer sits over the first quarter
    }
    for (int k = 0; k + 1 < 4; k++) {
        minClear = std::min(minClear, bottom[k + 1] - top[k]);
        const float c = (bottom[k + 1] + top[k + 1]) / 2 - (bottom[k] + top[k]) / 2;
        minCentre = std::min(minCentre, c);
        maxCentre = std::max(maxCentre, c);
    }
    std::printf("[paper] accordion of 4 layers: world footprint %.4f of %.4f m^2 (ratio %.3f); face-to-face clearance min %.3g m (thickness %.3g); layer spacing %.3g..%.3g m (thickness + gap = %.3g); off-position %.3g\n",
                footprint, full, footprint / full, minClear, T, minCentre, maxCentre, T + G, over);
    CHECK(std::fabs(footprint / full - 0.25f) < 0.01f);
    CHECK(minClear >= T / 2 - 1e-7f);                        // layers never touch faces
    CHECK(std::fabs(minCentre - (T + G)) < 1e-6f && std::fabs(maxCentre - (T + G)) < 1e-6f);   // stacked by thickness + gap
    CHECK(over < 1e-4f);
}

// ---- the cube net
struct Net {
    SheetPtr sheet;
    int c0, c1, c2, c3, l, r;
};
static Net cubeNet(float side) {
    Net n;
    n.sheet = std::make_shared<Sheet>();
    const float s = side;
    n.sheet->outline = { { s, 0 }, { 2 * s, 0 }, { 2 * s, s }, { 3 * s, s }, { 3 * s, 2 * s }, { 2 * s, 2 * s }, { 2 * s, 4 * s },
                         { s, 4 * s }, { s, 2 * s }, { 0, 2 * s }, { 0, s }, { s, s } };
    n.sheet->addFold({ s, s }, { 2 * s, s }, 90);
    n.sheet->addFold({ s, 2 * s }, { 2 * s, 2 * s }, 90);
    n.sheet->addFold({ s, 3 * s }, { 2 * s, 3 * s }, 90);
    n.sheet->addFold({ s, s }, { s, 2 * s }, 90);
    n.sheet->addFold({ 2 * s, s }, { 2 * s, 2 * s }, 90);
    n.c0 = n.sheet->panelAt({ 1.5f * s, 0.5f * s });
    n.c1 = n.sheet->panelAt({ 1.5f * s, 1.5f * s });
    n.c2 = n.sheet->panelAt({ 1.5f * s, 2.5f * s });
    n.c3 = n.sheet->panelAt({ 1.5f * s, 3.5f * s });
    n.l = n.sheet->panelAt({ 0.5f * s, 1.5f * s });
    n.r = n.sheet->panelAt({ 2.5f * s, 1.5f * s });
    n.sheet->root = n.c1;
    return n;
}
// The seven glued edges of the cube as pairs of net points (panel, u, v), in units of the side.
struct Glue { int pa, pb; Vector2 a, b; };
static std::vector<Glue> cubeSeams(const Net& n) {
    std::vector<Glue> g;
    for (float d : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f }) {
        g.push_back({ n.c0, n.l, { 1, 1 - d }, { 1 - d, 1 } });
        g.push_back({ n.c0, n.r, { 2, 1 - d }, { 2 + d, 1 } });
        g.push_back({ n.c2, n.l, { 1, 2 + d }, { 1 - d, 2 } });
        g.push_back({ n.c2, n.r, { 2, 2 + d }, { 2 + d, 2 } });
        g.push_back({ n.c3, n.l, { 1, 3 + d }, { 0, 2 - d } });
        g.push_back({ n.c3, n.r, { 2, 3 + d }, { 3, 2 - d } });
        g.push_back({ n.c3, n.c0, { 1 + d, 4 }, { 1 + d, 0 } });
    }
    return g;
}
static float seamError(Net& n, float side) {
    float worst = 0;
    for (const Glue& g : cubeSeams(n))
        worst = std::max(worst, dist3(n.sheet->point(g.pa, { g.a.x * side, g.a.y * side }), n.sheet->point(g.pb, { g.b.x * side, g.b.y * side })));
    return worst;
}
static void cube() {
    const float side = 0.1f;
    {   // the folds alone: no paper thickness, so the maths must close exactly
        Net n = cubeNet(side);
        n.sheet->thickness = 0;
        n.sheet->invalidate();
        n.c0 = n.sheet->panelAt({ 1.5f * side, 0.5f * side });
        CHECK(n.sheet->panelCount() == 6);
        const float seams = seamError(n, side);
        // and the folded cube is a cube: its 8 corners are 6 faces' corners, the lid sits on the walls
        const Vector3 lidCentre = n.sheet->point(n.c3, { 1.5f * side, 3.5f * side }), floorCentre = n.sheet->point(n.c1, { 1.5f * side, 1.5f * side });
        std::printf("[paper] cube net at 90 deg, thickness 0: worst of 35 glued-edge point pairs %.3g m; lid centre %.4f above the floor centre (side %.2f)\n",
                    seams, lidCentre.y - floorCentre.y, side);
        CHECK(seams < 1e-5f);
        CHECK(std::fabs(lidCentre.y - floorCentre.y - side) < 1e-5f);
    }
    {   // with real paper the nested hinges each offset by (thickness + gap) / 2: the error stays under their sum
        Net n = cubeNet(side);
        const float T = n.sheet->thickness;
        const float seams = seamError(n, side);
        std::printf("[paper] cube net at 90 deg, paper thickness %.2g: worst glued-edge mismatch %.3g m (bound: 3 nested hinges x (T+gap)/2 = %.3g)\n",
                    T, seams, 3 * T);
        CHECK(seams <= 3 * T);
    }
}

static void topologyErrors() {
    auto expectError = [](SheetPtr s, const char* word) {
        try { s->panelCount(); }
        catch (const std::invalid_argument& e) {
            const bool ok = std::string(e.what()).find(word) != std::string::npos;
            std::printf("[paper] refused (\"%s\"): %s\n", word, e.what());
            CHECK(ok);
            return;
        }
        std::fprintf(stderr, "FAIL: expected an error containing \"%s\"\n", word);
        failures++;
    };
    {   // a loop: two folds crossing on a rectangle cut four panels that join in a ring
        auto s = strip(1, 1);
        s->addFold({ 0.5f, -1 }, { 0.5f, 2 }, 0);
        s->addFold({ -1, 0.5f }, { 2, 0.5f }, 0);
        expectError(s, "loop");
    }
    {   // a fold that stops inside a panel
        auto s = strip(1, 0.5f);
        s->addFold({ 0.5f, -1 }, { 0.5f, 0.25f }, 0);
        expectError(s, "ends inside");
    }
    {   // a fold that misses the sheet
        auto s = strip(1, 0.5f);
        s->addFold({ 2, -1 }, { 2, 1 }, 0);
        expectError(s, "does not cross");
    }
    {   // an outline that crosses itself
        auto s = std::make_shared<Sheet>();
        s->outline = { { 0, 0 }, { 2, 0 }, { 0.2f, 1 }, { 1.8f, 1 } };
        expectError(s, "triangulated");
    }
    {   // a cut that splits the sheet in two pieces with no fold between them
        auto s = std::make_shared<Sheet>();
        s->rect(0, 0, 1, 1);
        s->cutWidth = 0.01f;
        s->addHole({ { 0.49f, -0.1f }, { 0.51f, -0.1f }, { 0.51f, 1.1f }, { 0.49f, 1.1f } });
        expectError(s, "hole");
    }
}

static void areas() {
    {   // the cross: six squares
        Net n = cubeNet(0.1f);
        float total = 0;
        for (int p = 0; p < n.sheet->panelCount(); p++) { total += n.sheet->panelArea(p); CHECK(std::fabs(n.sheet->panelArea(p) - 0.01f) < 1e-6f); }
        std::printf("[paper] cube net: 6 panels, total area %.5f (expect 0.06)\n", total);
        CHECK(std::fabs(total - 0.06f) < 1e-5f);
    }
    {   // a window, a slit, and a fold across both
        auto s = strip(1, 1);
        s->addHole({ { 0.4f, 0.2f }, { 0.4f, 0.4f }, { 0.6f, 0.4f }, { 0.6f, 0.2f } });
        s->addCut({ 0.3f, 0.7f }, { 0.7f, 0.7f });
        s->addFold({ 0.5f, -1 }, { 0.5f, 2 }, 0);
        float total = 0;
        for (int p = 0; p < s->panelCount(); p++) total += s->panelArea(p);
        const float want = 1 - 0.04f - 0.4f * s->cutWidth;
        std::printf("[paper] square with a window and a slit, one fold across both: %d panels, area %.5f (expect %.5f)\n", s->panelCount(), total, want);
        CHECK(s->panelCount() == 2);
        CHECK(std::fabs(total - want) < 1e-5f);
        s->fold(0).angle = 120;
        const Vector3 a = s->foldPoint(0, 0.5f, false), b = s->foldPoint(0, 0.5f, true);
        CHECK(dist3(a, b) < 1e-6f);
    }
    {   // a non-convex outline folds too (an L, folded across its long arm)
        auto s = std::make_shared<Sheet>();
        s->outline = { { 0, 0 }, { 1, 0 }, { 1, 0.3f }, { 0.3f, 0.3f }, { 0.3f, 1 }, { 0, 1 } };
        s->addFold({ 0.15f, -1 }, { 0.15f, 2 }, 90);
        CHECK(s->panelCount() == 2);
        float total = 0;
        for (int p = 0; p < 2; p++) total += s->panelArea(p);
        CHECK(std::fabs(total - 0.51f) < 1e-5f);
    }
}

static void pureInAngles() {
    auto s = strip(1, 0.5f);
    s->addFold({ 0.5f, -1 }, { 0.5f, 2 }, 0);
    s->root = s->panelAt({ 0.2f, 0.2f });
    s->fold(0).angle = 70;
    const Vector3 first = s->point({ 0.9f, 0.1f });
    s->fold(0).angle = -40;
    (void)s->point({ 0.9f, 0.1f });
    s->fold(0).angle = 70;
    const Vector3 again = s->point({ 0.9f, 0.1f });
    std::printf("[paper] same angle, different history: points differ by %.3g\n", dist3(first, again));
    CHECK(dist3(first, again) == 0);
}

// ------------------------------------------------------------------ GL checks
static const int W = 320, H = 180;

static Image frame(Comp& c, int t) {
    Canvas canvas;
    canvas.load(c.w, c.h, 1);
    presentFrame(c, t, canvas);
    Image image = LoadImageFromTexture(canvas.output().texture);
    ImageFlipVertical(&image);
    canvas.unload();
    return image;
}

struct Stage {
    Comp comp;
    std::shared_ptr<Scene> scene = std::make_shared<Scene>();
    Stage() {
        comp.w = W; comp.h = H; comp.fps = 30; comp.duration = 400; comp.background = mkColor(0x101820);
        addRoot(comp.roots, 0, 400)->fn = draw(scene);
    }
    Image at(int t) { return frame(comp, t); }
};

static Image fImage() {                  // a 64 x 64 yellow picture with a black F: stem on the left, arms to the right, top-heavy
    Image img = GenImageColor(64, 64, { 250, 224, 120, 255 });
    ImageDrawRectangle(&img, 14, 8, 12, 48, BLACK);
    ImageDrawRectangle(&img, 14, 8, 38, 12, BLACK);
    ImageDrawRectangle(&img, 14, 28, 30, 10, BLACK);
    return img;
}

struct Ink { int n = 0; float dx = 0, dy = 0; };       // ink pixels, and the ink centroid's offset from the ink's bounding-box centre (as fractions of its size)
static Ink inkOf(const Image& img) {
    int x0 = 1 << 30, x1 = -1, y0 = 1 << 30, y1 = -1;
    double sx = 0, sy = 0;
    Ink k;
    for (int y = 0; y < img.height; y++)
        for (int x = 0; x < img.width; x++) {
            const Color c = GetImageColor(img, x, y);
            if (c.r > 70 || c.g > 70 || c.b > 70) continue;
            if (std::abs(c.r - 16) < 12 && std::abs(c.g - 24) < 12) continue;        // the background colour
            k.n++; sx += x; sy += y;
            x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y);
        }
    if (!k.n) return k;
    k.dx = (float)((sx / k.n - (x0 + x1) / 2.0) / (x1 - x0 + 1));
    k.dy = (float)((sy / k.n - (y0 + y1) / 2.0) / (y1 - y0 + 1));
    return k;
}

static SheetPtr printed(bool drawn = false) {
    auto s = std::make_shared<Sheet>();
    s->rect(0, 0, 0.8f, 0.8f);
    s->front.unlit = s->back.unlit = true;
    if (drawn) {                         // the same F, drawn in metres: the back draws in its own frame (x = backX(u))
        auto paint = [](const Ctx& c, int) {
            const float k = 0.8f / 64;
            dr::rect(c, 0, 0, 0.8f, 0.8f, { 250, 224, 120, 255 });
            dr::rect(c, 14 * k, 8 * k, 12 * k, 48 * k, BLACK);
            dr::rect(c, 14 * k, 8 * k, 38 * k, 12 * k, BLACK);
            dr::rect(c, 14 * k, 28 * k, 30 * k, 10 * k, BLACK);
        };
        s->drawFront = paint;
        s->drawBack = paint;
        return s;
    }
    auto tex = std::make_shared<DynamicTexture>();
    tex->make = [](int) { return fImage(); };
    tex->every = 1000000;
    tex->crisp = true;
    s->front.dynamicMap = tex;
    s->back.dynamicMap = tex;
    return s;
}

static Image lookAtSheet(SheetPtr s, bool fromBelow, const char* png) {
    Stage st;
    st.scene->camera.orthographic = true;
    st.scene->camera.orthoHeight = 1.1f;
    st.scene->camera.position = { 0.4f, fromBelow ? -5.f : 5.f, 0.4f };
    st.scene->camera.target = { 0.4f, 0, 0.4f };
    st.scene->camera.upVector = { 0, 0, -1 };
    addSheet(*st.scene, s);
    Image img = st.at(1);
    if (png) ExportImage(img, png);
    return img;
}

static void printOrientation() {
    for (int drawn = 0; drawn < 2; drawn++) {
        const std::string tag = drawn ? "drawn" : "image";
        const Ink f = inkOf(lookAtSheet(printed(drawn), false, ("out/paper/f-front-" + tag + ".png").c_str()));
        const Ink b = inkOf(lookAtSheet(printed(drawn), true, ("out/paper/f-back-" + tag + ".png").c_str()));
        std::printf("[paper] %s print, F from the front: %d ink px, centroid offset (%+.3f, %+.3f); from the back: %d ink px, (%+.3f, %+.3f); an upright F is about (-0.13, -0.10)\n",
                    tag.c_str(), f.n, f.dx, f.dy, b.n, b.dx, b.dy);
        CHECK(f.n > 300 && b.n > 300);
        CHECK(f.dx < -0.04f && f.dy < -0.05f);        // stem on the left, heavy at the top: not mirrored, not upside down
        CHECK(b.dx < -0.04f && b.dy < -0.05f);        // the back reads the same way for its own reader
    }
}

// A drawn disc seen from close up (a 10 cm sheet filling the frame): its edge is a vector edge, a
// couple of pixels wide, not the blocky ramp of a low-resolution picture.
static void drawnEdgeIsCrisp() {
    float mid[2] = { 0, 0 };
    for (int low = 0; low < 2; low++) {                       // 0: drawn print, 1: the same disc as a 40 px picture
        auto s = std::make_shared<Sheet>();
        s->rect(0, 0, 0.1f, 0.1f);
        s->front.unlit = true;
        if (!low) {
            s->drawFront = [](const Ctx& c, int) {
                dr::rect(c, 0, 0, 0.1f, 0.1f, WHITE);
                dr::circle(c, { 0.05f, 0.05f }, 0.03f, BLACK);
            };
        } else {
            auto tex = std::make_shared<DynamicTexture>();
            tex->make = [](int) {
                Image img = GenImageColor(40, 40, WHITE);
                ImageDrawCircle(&img, 20, 20, 12, BLACK);
                return img;
            };
            tex->every = 1000000;
            s->front.dynamicMap = tex;
        }
        Stage st;
        st.scene->camera.orthographic = true;
        st.scene->camera.orthoHeight = 0.1f;
        st.scene->camera.position = { 0.05f, 5, 0.05f };
        st.scene->camera.target = { 0.05f, 0, 0.05f };
        st.scene->camera.upVector = { 0, 0, -1 };
        addSheet(*st.scene, s);
        Image img = st.at(1);
        if (!low) ExportImage(img, "out/paper/disc-drawn.png"); else ExportImage(img, "out/paper/disc-image40.png");
        for (int x = 0; x < W; x++) {                          // mid-tone pixels along the row through the disc's centre
            const Color c = GetImageColor(img, x, H / 2);
            if (c.r > 40 && c.r < 215 && std::abs(c.r - 16) > 12) mid[low]++;
        }
        UnloadImage(img);
    }
    std::printf("[paper] mid-tone pixels across a close-up disc edge (both edges): drawn print %g, 40 px picture %g\n", mid[0], mid[1]);
    CHECK(mid[0] <= 6);
    CHECK(mid[1] >= mid[0] + 2);
}

struct Camera3 { Vector3 pos, target; float fov; };
static Vector2 project(Vector3 p, const Camera3& c) {
    const Matrix view = MatrixLookAt(c.pos, c.target, { 0, 1, 0 });
    const Vector3 q = Vector3Transform(p, view);
    const float t = std::tan(c.fov * DEG2RAD / 2), aspect = (float)W / H;
    return { (q.x / -q.z / (t * aspect) * 0.5f + 0.5f) * W, (0.5f - q.y / -q.z / t * 0.5f) * H };
}
static bool insideQuad(Vector2 p, const Vector2 q[4]) {
    float sign = 0;
    for (int i = 0; i < 4; i++) {
        const Vector2 a = q[i], b = q[(i + 1) % 4];
        const float c = (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x);
        if (c != 0 && sign != 0 && (c > 0) != (sign > 0)) return false;
        if (c != 0) sign = c;
    }
    return true;
}

// Desk-coloured pixels inside the sheet's projected area (shrunk by 3 px), and the pixel count there.
static int deskPixels(float lift, float thickness, const Camera3& cam, const char* png, int* inside) {
    Stage st;
    st.scene->camera.position = cam.pos;
    st.scene->camera.target = cam.target;
    st.scene->camera.fov = cam.fov;
    auto sun = Light::directional({ 2, 5, 3 }, WHITE, 1.4f, true);
    sun.shadowExtent = 6;
    st.scene->lights.push_back(sun);
    st.scene->ambient = 0.4f;
    g3d::Material desk;
    desk.color = mkColor(0x7a5030);
    Object3D* slab = st.scene->add(Geometry::box(4, 0.2f, 4), desk);
    slab->position = { 0, -0.1f, 0 };                       // its top face is y = 0
    auto s = std::make_shared<Sheet>();
    s->rect(0, 0, 1, 0.7f);
    s->front.color = s->back.color = mkColor(0xc8dcff);
    s->thickness = thickness;
    s->lift = lift;
    Object3D* o = addSheet(*st.scene, s);
    o->position = { -0.5f, 0, -0.35f };
    Image img = st.at(1);
    if (png) ExportImage(img, png);
    Vector2 q[4] = { project({ -0.5f, 0, -0.35f }, cam), project({ 0.5f, 0, -0.35f }, cam), project({ 0.5f, 0, 0.35f }, cam), project({ -0.5f, 0, 0.35f }, cam) };
    Vector2 c{ 0, 0 };
    for (const Vector2& p : q) { c.x += p.x / 4; c.y += p.y / 4; }
    for (Vector2& p : q) { const float dx = c.x - p.x, dy = c.y - p.y, l = std::sqrt(dx * dx + dy * dy); p.x += dx / l * 3; p.y += dy / l * 3; }
    int bad = 0, n = 0;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            if (!insideQuad({ x + 0.5f, y + 0.5f }, q)) continue;
            n++;
            const Color p = GetImageColor(img, x, y);
            bad += p.r > p.b + 6;                           // desk brown: red above blue; the paper is blue-white
        }
    UnloadImage(img);
    if (inside) *inside = n;
    return bad;
}

static void lyingOnASlab() {
    const float T = Sheet().thickness;
    const Camera3 views[3] = { { { 0, 3.2f, 0.1f }, { 0, 0, 0 }, 40 },          // from above
                               { { 0.3f, 1.4f, 2.6f }, { 0, 0, 0 }, 40 },        // 30 degrees up
                               { { 0.6f, 0.45f, 3.4f }, { 0, 0, 0 }, 40 } };     // grazing, 8 degrees
    for (int v = 0; v < 3; v++) {
        int inside = 0, onSlab = 0, coplanar = 0;
        const std::string a = "out/paper/slab-" + std::to_string(v) + ".png", b = "out/paper/slab-" + std::to_string(v) + "-nolift.png";
        onSlab = deskPixels(Sheet().lift, T, views[v], a.c_str(), &inside);
        coplanar = deskPixels(-T, T, views[v], b.c_str(), nullptr);          // the front face exactly in the desk's plane: what no lift does
        std::printf("[paper] sheet on a slab, view %d: desk pixels inside the sheet's %d px area: %d with the lift; %d with the sheet's front in the desk's plane\n",
                    v, inside, onSlab, coplanar);
        CHECK(inside > 2000 || v == 2);
        CHECK(inside > 300);
        CHECK(onSlab == 0);
        if (v != 1) CHECK(coplanar > inside / 20);                          // and the check does see it fail (the 30 degree view happens to survive)
    }
}

// Side-on macro of the 4-layer accordion, looking along the fold lines: four paper edges with
// three clear gaps between them, 50 px to the millimetre. Layers that overlapped or z-fought would
// merge into one band; hinge offsets of the wrong size would close or widen the gaps.
static void layersMacro() {
    auto s = std::make_shared<Sheet>();
    s->rect(0, 0, 1, 0.5f);
    s->addFold({ 0.25f, -1 }, { 0.25f, 1 }, 180);
    s->addFold({ 0.5f, -1 }, { 0.5f, 1 }, -180);
    s->addFold({ 0.75f, -1 }, { 0.75f, 1 }, 180);
    s->root = s->panelAt({ 0.1f, 0.25f });
    s->front.unlit = s->back.unlit = true;
    Stage st;
    st.scene->camera.orthographic = true;
    st.scene->camera.orthoHeight = 0.0036f;
    st.scene->camera.nearPlane = 0.5f;
    st.scene->camera.position = { 0.125f, 0.00145f, -3.0f };
    st.scene->camera.target = { 0.125f, 0.00145f, 0.25f };
    addSheet(*st.scene, s);
    Image img = st.at(1);
    ExportImage(img, "out/paper/layers-macro.png");
    int paper = 0, gaps = 0, minBand = 1 << 30, maxBand = 0, run = 0;
    bool inPaper = false;
    auto isPaper = [&](int y) { const Color c = GetImageColor(img, W / 2, y); return c.r > 120; };
    for (int y = 0; y < H; y++) {
        const bool p = isPaper(y);
        if (p == inPaper) { run++; continue; }
        if (y > 0 && inPaper) { paper++; minBand = std::min(minBand, run); maxBand = std::max(maxBand, run); }
        else if (y > 0 && paper > 0) { gaps++; minBand = std::min(minBand, run); maxBand = std::max(maxBand, run); }
        inPaper = p;
        run = 1;
    }
    std::printf("[paper] side-on macro of the 4-layer stack: %d paper bands and %d gaps, each %d..%d px (0.3 mm is 15 px)\n", paper, gaps, minBand, maxBand);
    CHECK(paper == 4 && gaps == 3);
    CHECK(minBand >= 10 && maxBand <= 20);
    UnloadImage(img);
}

static void pureInT() {
    auto make = [] {
        auto st = std::make_unique<Stage>();
        st->scene->camera.position = { 0.9f, 1.2f, 1.6f };
        st->scene->camera.target = { 0.25f, 0.1f, 0.2f };
        st->scene->lights.push_back(Light::directional({ 2, 5, 3 }, WHITE, 1.4f, true));
        auto s = std::make_shared<Sheet>();
        s->rect(0, 0, 0.6f, 0.4f);
        s->addFold({ 0.3f, -1 }, { 0.3f, 2 }, 0);
        s->root = s->panelAt({ 0.1f, 0.2f });
        s->front.color = mkColor(0xe8a070);
        s->up = [](int t, Sheet& self) { self.fold(0).angle = 6.0f * (float)(t % 30); };
        addSheet(*st->scene, s);
        return st;
    };
    auto a = make();
    Image direct = a->at(17);
    auto b = make();
    Image early = b->at(5), late = b->at(29), again = b->at(17);
    long diff = 0, vsEarly = 0;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            const Color p = GetImageColor(direct, x, y), q = GetImageColor(again, x, y), e = GetImageColor(early, x, y);
            diff += (p.r != q.r || p.g != q.g || p.b != q.b);
            vsEarly += (p.r != e.r || p.g != e.g || p.b != e.b);
        }
    std::printf("[paper] frame 17 drawn first vs after frames 5 and 29: %ld differing pixels (frame 5 differs from 17 in %ld)\n", diff, vsEarly);
    CHECK(diff == 0);
    CHECK(vsEarly > 100);                                                    // the frames do differ
    ExportImage(direct, "out/paper/pure-17.png");
    UnloadImage(direct); UnloadImage(early); UnloadImage(late); UnloadImage(again);
}

int main() try {
    SetTraceLogLevel(LOG_WARNING);
    foldDirections();
    hingePoints();
    accordion();
    cube();
    topologyErrors();
    areas();
    pureInAngles();

    SetConfigFlags(FLAG_WINDOW_HIDDEN);
    InitWindow(W, H, "paper");
    if (!IsWindowReady()) {
        std::printf("[paper] no GL window: skipping the render checks\n");
        return failures ? 1 : 77;
    }
    std::filesystem::create_directories("out/paper");
    printOrientation();
    drawnEdgeIsCrisp();
    lyingOnASlab();
    layersMacro();
    pureInT();
    if (failures) { std::fprintf(stderr, "%d check(s) failed\n", failures); return 1; }
    std::printf("[paper] all checks passed\n");
    return 0;
} catch (const std::exception& e) {
    std::fprintf(stderr, "paper tests: %s\n", e.what());
    return 1;
}
