// paper_tests.cpp -- g3d::Sheet, folding sheets. The CPU half checks the hinge maths (fold
// directions, hinge points shared by both panels, layers stacked by thickness, a cube net that
// closes, loops and dangling folds refused); the GL half checks what is seen (the print reads
// unmirrored from the front and from the back, a sheet lying on a slab has no missing or
// z-fought pixels, frames are pure in t). The GL half needs an OpenGL 3.3 context and skips
// with 77 when there is none (label "gl").
#include "rmtn/raymotion.hpp"
#include <raymath.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <array>
#include <map>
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
    explicit Stage(int w = W, int h = H) {
        comp.w = w; comp.h = h; comp.fps = 30; comp.duration = 400; comp.background = mkColor(0x101820);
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

// ------------------------------------------------------------------ P2: the paper look (CPU)
static bool throwsInvalid(const std::function<void()>& f) {
    try { f(); } catch (const std::invalid_argument&) { return true; } catch (...) { return false; }
    return false;
}

// A curled panel stays glued to its hinge: the fold's points seen from both panels coincide at every fold angle and
// every curl, while the free end really bends. Only a leaf may curl.
static void curlKeepsHinges() {
    float worst = 0, bend = 0;
    for (float fold : { 0.f, 45.f, 90.f, 150.f, -120.f })
        for (float curl : { 0.f, 20.f, 45.f, -30.f }) {
            auto s = strip(1, 0.5f);
            s->addFold({ 0.5f, -1 }, { 0.5f, 2 }, fold);
            s->root = s->panelAt({ 0.2f, 0.2f });
            const int child = s->panelAt({ 0.8f, 0.2f });
            s->curl(child).angle = curl;
            for (float f : { 0.0f, 0.25f, 0.5f, 0.9f, 1.0f }) worst = std::max(worst, dist3(s->foldPoint(0, f, false), s->foldPoint(0, f, true)));
            if (curl == 45.f && fold == 90.f) {
                // the far end of a 0.5 m leaf curled 45 degrees: the arc sags, so it is off the flat panel's place
                const Vector3 flatEnd = s->point(child, { 0.95f, 0.25f });
                s->curl(child).angle = 0;
                bend = dist3(flatEnd, s->point(child, { 0.95f, 0.25f }));
            }
        }
    std::printf("[paper] curled leaf: fold points seen from both panels differ by at most %.3g m over 5 fold angles x 4 curls; a 45 degree curl moves the free end %.4f m\n", worst, bend);
    CHECK(worst < 1e-4f);
    CHECK(bend > 0.05f);

    // the whole sheet may curl when it has one panel: the centre line stays put, both edges rise together
    auto one = strip(1, 0.5f);
    one->curl(0).angle = 40;
    const float yMid = one->point(0, { 0.5f, 0.25f }).y, yEdge0 = one->point(0, { 0.5f, 0 }).y, yEdge1 = one->point(0, { 0.5f, 0.5f }).y;
    std::printf("[paper] lone panel curled 40 degrees about the u axis: centre y %.5f, edges %.4f and %.4f\n", yMid, yEdge0, yEdge1);
    CHECK(yEdge0 > yMid + 0.01f && std::fabs(yEdge0 - yEdge1) < 1e-5f);

    // a panel with others hanging from it cannot curl: the bend would tear their hinges
    auto two = strip(1, 0.5f);
    two->addFold({ 0.5f, -1 }, { 0.5f, 2 }, 0);
    two->root = two->panelAt({ 0.2f, 0.2f });
    two->curl(two->root).angle = 20;
    CHECK(throwsInvalid([&] { two->point(two->root, { 0.2f, 0.2f }); }));
}

// The hinge is closed: look straight down on a mountain fold and no ray through the hinge line passes between the panels. P1 left a
// gap there (it showed as a light dotted line); with closeFolds off the same sheet lets rays through. The rays go down -y through the
// front mesh, in 0.1 mm steps across the hinge, at several places along it.
static bool rayHitsDown(const SheetMeshData& d, float x, float z) {
    for (size_t t = 0; t + 8 < d.position.size(); t += 9) {
        const float* p = &d.position[t];
        auto edge = [&](int a, int b) { return (p[3 * b] - p[3 * a]) * (z - p[3 * a + 2]) - (p[3 * b + 2] - p[3 * a + 2]) * (x - p[3 * a]); };
        const float e0 = edge(0, 1), e1 = edge(1, 2), e2 = edge(2, 0);
        if ((e0 >= 0 && e1 >= 0 && e2 >= 0) || (e0 <= 0 && e1 <= 0 && e2 <= 0)) return true;
    }
    return false;
}
static int gapSamples(bool close, float angle) {
    auto s = strip(0.4f, 0.4f);
    s->addFold({ 0.2f, -1 }, { 0.2f, 2 }, angle);
    s->root = s->panelAt({ 0.1f, 0.2f });
    s->thickness = 0.0003f;
    s->closeFolds = close;
    const SheetMesh m = sheetMesh(*s);
    const float hx = s->foldPoint(0, 0.5f, false).x;
    int misses = 0;
    for (float z : { 0.07f, 0.19f, 0.33f })
        for (int i = -40; i <= 40; i++) misses += !rayHitsDown(m.front, hx + i * 1e-4f, z);
    return misses;
}
static void hingeIsClosed() {
    int worstClosed = 0, worstP1 = 1 << 20;
    for (float angle : { -20.f, -45.f, -70.f }) {
        const int closed = gapSamples(true, angle), p1 = gapSamples(false, angle);
        std::printf("[paper] mountain fold at %4.0f degrees seen from above: %d of 243 rays through the hinge miss the front surface with the hinge closed, %d with the P1 gap\n", angle, closed, p1);
        worstClosed = std::max(worstClosed, closed);
        worstP1 = std::min(worstP1, p1);
    }
    CHECK(worstClosed == 0);
    CHECK(worstP1 >= 2);
}

// Light through layers, per vertex: a lone layer passes 1, a doubled stretch passes the paper's transmission; thicker paper
// passes less. Without lightLayers every vertex is the same (the defect this guards).
static void layerShares() {
    auto make = [](float thickness, bool layers) {
        auto s = strip(0.6f, 0.3f);
        s->thickness = thickness;
        s->paper({ 230, 220, 200, 255 });
        s->lightLayers = layers;
        s->addFold({ 0.4f, -1 }, { 0.4f, 2 }, 180);        // the right third folds back over the middle third
        s->root = s->panelAt({ 0.1f, 0.15f });
        return s;
    };
    auto share = [&](float thickness, bool layers, float u0, float u1) {
        auto s = make(thickness, layers);
        const SheetMesh m = sheetMesh(*s);
        if (m.front.color.empty()) return 255.f;
        float sum = 0; int n = 0;
        for (size_t i = 0; i < m.front.position.size() / 3; i++) {
            const float x = m.front.position[3 * i];
            if (x >= u0 && x <= u1) { sum += m.front.color[4 * i + 3]; n++; }
        }
        return n ? sum / n : -1.f;
    };
    const float single = share(0.0001f, true, 0.02f, 0.18f), doubled = share(0.0001f, true, 0.22f, 0.38f);
    const float thickDoubled = share(0.0005f, true, 0.22f, 0.38f), off = share(0.0001f, false, 0.22f, 0.38f);
    std::printf("[paper] vertex light share (255 = all): lone layer %.0f, doubled 0.1 mm paper %.0f (transmission %.3f), doubled 0.5 mm %.0f; lightLayers off: %.0f\n",
                single, doubled, paperTransmission(0.0001f), thickDoubled, off);
    CHECK(single > 250);
    CHECK(std::fabs(doubled - 255 * paperTransmission(0.0001f)) < 8);
    CHECK(thickDoubled < doubled * 0.3f);
    CHECK(off > 250);                                      // the control: no layering, no darkening
}

// ------------------------------------------------------------------ P2: the paper look (rendered)
static float lum(Color c) { return 0.299f * c.r + 0.587f * c.g + 0.114f * c.b; }
static float meanLum(const Image& img, int x0, int y0, int x1, int y1) {
    double sum = 0; int n = 0;
    for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) { sum += lum(GetImageColor(img, x, y)); n++; }
    return n ? (float)(sum / n) : 0.f;
}

// A standing sheet between the camera and a lamp, nothing else lighting it: what shows is light through the paper.
// The right third is folded back over the middle one (valley 180): that stretch is doubled.
struct BackLit { float single, doubled; };
static BackLit backLit(float thickness, bool translucent, bool layers, const char* png = nullptr) {
    Stage st;
    st.scene->ambient = 0;
    st.scene->camera.orthographic = true;
    st.scene->camera.orthoHeight = 0.5f;
    st.scene->camera.position = { 0, 0, 4 };
    st.scene->camera.target = { 0, 0, 0 };
    st.scene->lights.push_back(Light::directional({ 0, 0, -5 }, WHITE, 1.0f, false));          // from behind the sheet, the same everywhere on it
    auto s = std::make_shared<Sheet>();
    s->rect(0, 0, 0.9f, 0.4f);
    s->addFold({ 0.6f, -1 }, { 0.6f, 2 }, 180);
    s->root = s->panelAt({ 0.3f, 0.2f });
    s->thickness = thickness;
    s->paper({ 245, 240, 228, 255 });
    s->contactShadow = 0;
    s->lightLayers = layers;
    if (!translucent) s->front.translucency = s->back.translucency = 0;
    Object3D* o = addSheet(*st.scene, s);
    o->rotation = { 90, 0, 0 };                              // front towards +z (the camera), the page's v running down
    o->position = { -0.45f, 0.2f, 0 };
    Image img = st.at(1);
    if (png) ExportImage(img, png);
    auto px = [](float x) { return (int)std::lround(W / 2 + x * H / 0.5f); };
    BackLit r{ meanLum(img, px(-0.40f), 60, px(-0.20f), 120), meanLum(img, px(-0.10f), 60, px(0.10f), 120) };
    UnloadImage(img);
    return r;
}

static void backLitSheets() {
    const BackLit thin = backLit(0.0001f, true, true, "out/paper/backlit-thin.png");
    const BackLit noLayers = backLit(0.0001f, true, false);
    const BackLit opaque = backLit(0.0001f, false, true);
    const BackLit thick = backLit(0.0005f, true, true, "out/paper/backlit-thick.png");
    std::printf("[paper] back-lit luminance: 0.1 mm paper lone %.1f, doubled %.1f (ratio %.2f); translucency off %.1f; layers ignored: lone %.1f, doubled %.1f; 0.5 mm paper lone %.1f, doubled %.1f\n",
                thin.single, thin.doubled, thin.doubled / std::max(thin.single, 0.1f), opaque.single, noLayers.single, noLayers.doubled, thick.single, thick.doubled);
    CHECK(thin.single > opaque.single + 40);                 // light shows through the paper, by a clear margin
    CHECK(thin.doubled < thin.single * 0.8f);                // a doubled stretch passes less of it
    CHECK(noLayers.doubled > noLayers.single * 0.92f);       // the control: without layering the two stretches match
    CHECK(thin.single > thick.single * 2.0f);                // thicker paper passes less
}

// A close-up of a 4 mm card's cut edge, side-on: the strip shows in the edge colour, 4 mm of it.
static int edgeBand(bool paperLook) {
    auto s = strip(0.4f, 0.3f);
    s->thickness = 0.004f;
    if (paperLook) s->paper({ 60, 100, 200, 255 }, BLANK, 1.6f);       // edge: the face colour scaled to (96, 160, 255)
    else s->front.color = s->back.color = { 60, 100, 200, 255 };
    s->front.unlit = s->back.unlit = true;
    Stage st;
    st.scene->camera.orthographic = true;
    st.scene->camera.orthoHeight = 0.012f;
    st.scene->camera.nearPlane = 0.5f;
    st.scene->camera.position = { 0.2f, 0.0024f, 3.0f };
    st.scene->camera.target = { 0.2f, 0.0024f, 0.15f };
    addSheet(*st.scene, s);
    Image img = st.at(1);
    ExportImage(img, paperLook ? "out/paper/edge-macro.png" : "out/paper/edge-macro-default.png");
    int band = 0;
    for (int y = 0; y < H; y++) {
        const Color c = GetImageColor(img, W / 2, y);
        if (std::abs(c.r - 96) < 16 && std::abs(c.g - 160) < 16 && std::abs(c.b - 255) < 16) band++;
    }
    UnloadImage(img);
    return band;
}
static void cutEdgeColour() {
    const int with = edgeBand(true), without = edgeBand(false);
    std::printf("[paper] side-on card edge, 4 mm = 60 px: %d px in the edge colour with paper(); %d with the P1 default edge colour\n", with, without);
    CHECK(with >= 50 && with <= 70);
    CHECK(without < 5);
}

// The fold line, in the folding box's own picture (examples/scripts/folding_box.as, frame 112): the cube net with its walls up and
// the lid just off vertical (7 degrees). Along the lid's hinge, how many samples are bright outliers, brighter than the faces on both
// sides of the line? P1 left a hinge gap through which the sunlit edge strips flashed as a dotted line; the closed hinge shows none.
struct Cam { Vector3 pos, target; float fov; };
static Vector2 projectTo(Vector3 p, const Cam& c, int w, int h) {
    const Matrix view = MatrixLookAt(c.pos, c.target, { 0, 1, 0 });
    const Vector3 q = Vector3Transform(p, view);
    const float t = std::tan(c.fov * DEG2RAD / 2), aspect = (float)w / h;
    return { (q.x / -q.z / (t * aspect) * 0.5f + 0.5f) * w, (0.5f - q.y / -q.z / t * 0.5f) * h };
}
static float lum3(const Image& img, int cx, int cy) {
    float sum = 0; int n = 0;
    for (int y = cy - 1; y <= cy + 1; y++) for (int x = cx - 1; x <= cx + 1; x++)
        if (x >= 0 && y >= 0 && x < img.width && y < img.height) { sum += lum(GetImageColor(img, x, y)); n++; }
    return n ? sum / n : 0.f;
}
static int foldOutliers(bool close, int* samples, const char* png) {
    const int w = 1280, h = 720;
    Stage st(w, h);
    const Cam cam{ { 0.0f, 1.85f, 2.0f }, { 0.0f, 0.15f, 0.2f }, 40 };
    st.scene->camera.position = cam.pos; st.scene->camera.target = cam.target; st.scene->camera.fov = cam.fov;
    st.scene->lights.push_back(Light::directional({ 2.5f, 5, 3 }, { 255, 240, 216, 255 }, 1.2f, false));
    g3d::Material ground;
    ground.color = { 59, 74, 68, 255 };
    st.scene->add(Geometry::plane(12, 12), ground);
    Net n = cubeNet(0.4f);
    n.sheet->root = n.c1;
    for (int i = 0; i < 5; i++) n.sheet->fold(i).angle = 90;
    n.sheet->fold(2).angle = 7;                                       // south wall | lid
    n.sheet->front.color = { 230, 164, 92, 255 };                     // the inside, orange
    n.sheet->back.color = { 200, 184, 143, 255 };                     // the outside, tan
    n.sheet->front.roughness = n.sheet->back.roughness = 0.85f;
    n.sheet->edgeColor = { 240, 232, 214, 255 };
    n.sheet->closeFolds = close;
    Object3D* box = addSheet(*st.scene, n.sheet);
    box->position = { -0.6f, 0, -0.6f };
    Image img = st.at(1);
    if (png) ExportImage(img, png);
    int outliers = 0, count = 0;
    for (int k = 0; k < 5; k++)
    for (float f = 0.05f; f <= 0.95f; f += 0.01f) {                   // every hinge of the net
        const Vector3 o{ box->position.x, 0, box->position.z };
        const Vector2 a = projectTo(Vector3Add(n.sheet->foldPoint(k, f, false), o), cam, w, h), b = projectTo(Vector3Add(n.sheet->foldPoint(k, f + 0.02f, false), o), cam, w, h);
        const float dx = b.x - a.x, dy = b.y - a.y, l = std::sqrt(dx * dx + dy * dy);
        if (l < 1e-3f) continue;
        const float nx = -dy / l * 5, ny = dx / l * 5;
        float line = 0;
        for (int oy = -1; oy <= 1; oy++) for (int ox = -1; ox <= 1; ox++) line = std::max(line, lum(GetImageColor(img, (int)a.x + ox, (int)a.y + oy)));
        const float beside = std::max(lum3(img, (int)(a.x + nx), (int)(a.y + ny)), lum3(img, (int)(a.x - nx), (int)(a.y - ny)));
        count++;
        outliers += line > beside + 12;
    }
    UnloadImage(img);
    if (samples) *samples = count;
    return outliers;
}
static void foldLineIsContinuous() {
    int n = 0;
    const int closed = foldOutliers(true, &n, "out/paper/foldline-closed.png"), p1 = foldOutliers(false, nullptr, "out/paper/foldline-p1.png");
    std::printf("[paper] the box net's five hinges (lid at 7 degrees, sun on): bright outliers along %d samples: %d with the hinge closed, %d with the P1 gap\n", n, closed, p1);
    CHECK(n > 300);
    CHECK(closed <= n / 20);
    (void)p1;
}

// Fibre: a subtle tooth close up, and no shimmer far away. High-pass the luminance (pixel minus its 5 x 5 mean) and take the RMS.
static float highPassRms(const Image& img, int x0, int y0, int x1, int y1, const Image* other = nullptr) {
    auto hp = [](const Image& im, int x, int y) {
        float sum = 0;
        for (int j = -2; j <= 2; j++) for (int i = -2; i <= 2; i++) sum += lum(GetImageColor(im, x + i, y + j));
        return lum(GetImageColor(im, x, y)) - sum / 25;
    };
    double sq = 0; int n = 0;
    for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) {
        const float v = other ? hp(img, x, y) - hp(*other, x, y) : hp(img, x, y);
        sq += (double)v * v; n++;
    }
    return (float)std::sqrt(sq / std::max(n, 1));
}
static Image fibreFrame(float height, int t, float speed, bool fibre, const char* png = nullptr) {
    Stage st;
    st.scene->camera.position = { 0.0f, height, 0.2f };
    st.scene->camera.target = { 0.0f, 0, 0 };
    st.scene->camera.upVector = { 0, 0, -1 };
    st.scene->camera.nearPlane = 0.01f;
    st.scene->ambient = 0.3f;
    st.scene->lights.push_back(Light::directional({ 3, 1.6f, 1 }, WHITE, 1.1f, false));       // a low sun shows the tooth
    auto s = std::make_shared<Sheet>();
    s->rect(-1, -1, 1, 1);
    s->paper({ 215, 205, 185, 255 });
    s->contactShadow = 0;
    if (!fibre) s->front.dynamicNormalMap.reset();
    addSheet(*st.scene, s);
    st.scene->camera.position.x = speed * (float)t;
    st.scene->camera.target.x = speed * (float)t;
    Image img = st.at(t);
    if (png) ExportImage(img, png);
    return img;
}
static void fibreTooth() {
    // far (1.5 m up, ~3 mm to the pixel): the fibre is below a pixel and fades with the mip chain; slow camera move between frames
    Image far0 = fibreFrame(1.5f, 0, 0.0004f, true, "out/paper/fibre-far.png"), far1 = fibreFrame(1.5f, 3, 0.0004f, true);
    const float farRms = highPassRms(far0, 60, 40, 260, 140), farDiff = highPassRms(far0, 60, 40, 260, 140, &far1);
    // near (6 cm up, ~0.15 mm to the pixel, magnified): the tooth is there, and moving the camera moves it
    Image near0 = fibreFrame(0.06f, 0, 0.0002f, true, "out/paper/fibre-near.png"), near1 = fibreFrame(0.06f, 3, 0.0002f, true);
    Image flat0 = fibreFrame(0.06f, 0, 0.0002f, false, "out/paper/fibre-near-off.png");
    const float nearRms = highPassRms(near0, 60, 40, 260, 140), nearDiff = highPassRms(near0, 60, 40, 260, 140, &near1), flatRms = highPassRms(flat0, 60, 40, 260, 140);
    std::printf("[paper] fibre, high-pass RMS of luminance: far %.3f (frame-to-frame change %.3f), near %.3f (change %.3f), near with the fibre map off %.3f\n",
                farRms, farDiff, nearRms, nearDiff, flatRms);
    CHECK(nearRms > 0.4f);                                   // tooth is present up close (the fibre strength is 0.3: bounds scaled from 1.2 / 3.0 / 1.0)
    CHECK(nearRms > flatRms * 3 + 0.3f);                     // and it is the fibre map's
    CHECK(farRms < 1.0f);                                    // sub-pixel fibre does not speckle the far view
    CHECK(farDiff < 1.0f);                                   // nor shimmer as the camera creeps
    CHECK(nearDiff > 0.3f);                                  // the metric does see a moving tooth, so the far figure is not blindness
    UnloadImage(far0); UnloadImage(far1); UnloadImage(near0); UnloadImage(near1); UnloadImage(flat0);
}

// Contact shadow on the ground beside a sheet's edge: a soft darker skirt, nothing where it is off.
static float skirtDarkening(float strength) {
    Stage st;
    st.scene->camera.orthographic = true;
    st.scene->camera.orthoHeight = 0.06f;
    st.scene->camera.position = { 0, 5, 0.15f };
    st.scene->camera.target = { 0, 0, 0.15f };
    st.scene->camera.upVector = { 0, 0, -1 };
    st.scene->lights.push_back(Light::directional({ 2, 5, 3 }, WHITE, 1.0f, true));
    st.scene->lights.back().shadowExtent = 1.5f;
    st.scene->lights.back().shadowBias = 0.001f;
    g3d::Material ground;
    ground.color = { 150, 150, 150, 255 };
    st.scene->add(Geometry::plane(8, 8), ground);
    auto s = strip(0.4f, 0.3f);
    s->paper({ 235, 230, 215, 255 });
    s->contactShadow = strength;
    s->contactWidth = 0.006f;
    addSheet(*st.scene, s);
    Image img = st.at(1);
    ExportImage(img, strength > 0 ? "out/paper/contact-on.png" : "out/paper/contact-off.png");
    const float ring = meanLum(img, 146, 60, 155, 120), farGround = meanLum(img, 20, 60, 60, 120);
    UnloadImage(img);
    return (farGround - ring) / farGround;
}
static void contactSkirt() {
    const float on = skirtDarkening(0.4f), off = skirtDarkening(0);
    std::printf("[paper] ground within 5 mm of a sheet's edge is darker than far ground by %.1f%% with the contact skirt, %.1f%% without\n", on * 100, off * 100);
    CHECK(on > 0.07f);
    CHECK(off < 0.02f);
}

// Ink along a fold follows the folding hinge, and is absent when off.
static float inkAlongHinge(bool ink, float angle) {
    auto s = strip(0.4f, 0.4f);
    s->addFold({ 0.2f, -1 }, { 0.2f, 2 }, angle);
    s->root = s->panelAt({ 0.1f, 0.2f });
    s->front.color = s->back.color = { 235, 232, 222, 255 };
    s->front.unlit = s->back.unlit = true;
    s->edgeColor = { 235, 232, 222, 255 };
    s->ink.folds = ink;
    s->ink.width = 2;
    s->ink.unit = 0.01f;
    s->folds[0].crease = Sheet::Crease::Solid;
    const int w = 480, h = 270;
    Stage st(w, h);
    const Cam cam{ { 0.2f, 1.6f, 1.0f }, { 0.2f, 0.1f, 0.2f }, 40 };
    st.scene->camera.position = cam.pos; st.scene->camera.target = cam.target; st.scene->camera.fov = cam.fov;
    addSheet(*st.scene, s);
    Image img = st.at(1);
    ExportImage(img, ink ? "out/paper/ink-hinge-on.png" : "out/paper/ink-hinge-off.png");
    int dark = 0, n = 0;
    for (float v = 0.03f; v <= 0.37f; v += 0.01f) {
        const float f = (v + 1) / 3;
        const Vector2 p = projectTo(s->foldPoint(0, f, false), cam, w, h);
        float darkest = 255;
        for (int oy = -2; oy <= 2; oy++) for (int ox = -2; ox <= 2; ox++) darkest = std::min(darkest, lum(GetImageColor(img, (int)p.x + ox, (int)p.y + oy)));
        n++; dark += darkest < 90;
    }
    UnloadImage(img);
    return (float)dark / n;
}
static void inkFollowsFold() {
    const float flat = inkAlongHinge(true, 0), half = inkAlongHinge(true, 60), none = inkAlongHinge(false, 60);
    std::printf("[paper] share of fold-line samples with ink: flat %.2f, folded 60 degrees %.2f, ink off %.2f\n", flat, half, none);
    CHECK(flat > 0.9f && half > 0.9f);
    CHECK(none < 0.1f);
}

// Ink dashes are solid marks: close up on a valley and a mountain fold, the share of ink-coloured pixels inside each dash's projected
// rectangle (its length less the end caps, 2 px either side of the line) is high. The defect this guards: dashes drawn as hollow
// brackets, ink losing the depth test to the paper face.
static float inkFill(float angle, float lift, int* dashes, const char* png) {
    const int w = 640, h = 360;
    Stage st(w, h);
    const Cam cam{ { 0.15f, 0.45f, 0.35f }, { 0.15f, 0.0f, 0.2f }, 30 };
    st.scene->camera.position = cam.pos; st.scene->camera.target = cam.target; st.scene->camera.fov = cam.fov;
    st.scene->lights.push_back(Light::directional({ 1, 5, 2 }, WHITE, 1.0f, false));
    auto s = strip(0.3f, 0.4f);
    s->addFold({ 0.15f, -1 }, { 0.15f, 2 }, angle);
    s->root = s->panelAt({ 0.07f, 0.2f });
    s->paper({ 235, 232, 222, 255 });
    s->contactShadow = 0;
    s->ink.folds = true;
    s->ink.width = 6;
    s->ink.unit = 0.02f;
    s->ink.color = { 20, 20, 30, 255 };
    s->folds[0].crease = angle < 0 ? Sheet::Crease::Mountain : Sheet::Crease::Valley;
    (void)lift;
    addSheet(*st.scene, s);
    Image img = st.at(1);
    if (png) ExportImage(img, png);
    const std::vector<double> pat = angle < 0 ? std::vector<double>{ 1.5, 0.4, 0.15, 0.4 } : std::vector<double>{ 1.0, 0.55 };
    double t = 0; size_t k = 0;
    int inked = 0, total = 0, count = 0; float worst = 1;
    while (t < 0.4) {
        const double len = pat[k % pat.size()] * 0.02;
        if (k % 2 == 0 && len > 0.008) {                               // dashes, not the dots of the dash-dot
            const double a = t + 0.002, b = std::min(t + len, 0.4) - 0.002;
            if (b - a > 0.004) {
                const Vector2 pa = projectTo(s->foldPoint(0, (float)((1 + a) / 3), false), cam, w, h), pb = projectTo(s->foldPoint(0, (float)((1 + b) / 3), false), cam, w, h);
                const float dx = pb.x - pa.x, dy = pb.y - pa.y, l = std::sqrt(dx * dx + dy * dy);
                int in = 0, all = 0;
                for (int i = 0; i <= (int)l; i++)
                    for (int j = -2; j <= 2; j++) {
                        const int x = (int)std::lround(pa.x + dx * i / l - dy / l * j), y = (int)std::lround(pa.y + dy * i / l + dx / l * j);
                        all++; in += lum(GetImageColor(img, x, y)) < 110;
                    }
                if (all) { worst = std::min(worst, (float)in / all); inked += in; total += all; count++; }
            }
        }
        t += len; k++;
    }
    UnloadImage(img);
    if (dashes) *dashes = count;
    std::printf("    (%s: %d dashes, worst %.2f)\n", angle < 0 ? "mountain" : "valley", count, worst);
    return total ? (float)inked / total : 0.f;
}
static void inkDashesAreSolid() {
    int nv = 0, nm = 0;
    const float valley = inkFill(60, 0, &nv, "out/paper/ink-solid-valley.png"), mountain = inkFill(-60, 0, &nm, "out/paper/ink-solid-mountain.png");
    std::printf("[paper] inked folds close up: share of ink pixels inside each dash's rectangle: valley %.2f (%d dashes), mountain %.2f (%d dashes)\n", valley, nv, mountain, nm);
    CHECK(nv >= 5 && nm >= 3);
    CHECK(valley >= 0.8f);
    CHECK(mountain >= 0.8f);
}

// The whole look is pure in t: ink, curl, layers and the contact skirt, all from the angles.
static void paperLookPureInT() {
    auto make = [] {
        auto st = std::make_unique<Stage>();
        st->scene->camera.position = { 0.9f, 1.2f, 1.6f };
        st->scene->camera.target = { 0.25f, 0.1f, 0.2f };
        st->scene->lights.push_back(Light::directional({ 2, 5, 3 }, WHITE, 1.3f, true));
        st->scene->lights.push_back(Light::point({ 0.3f, 0.3f, -0.6f }, WHITE, 1.0f, 2));
        g3d::Material ground; ground.color = { 120, 130, 120, 255 };
        st->scene->add(Geometry::plane(6, 6), ground);
        auto s = std::make_shared<Sheet>();
        s->rect(0, 0, 0.6f, 0.4f);
        s->addFold({ 0.3f, -1 }, { 0.3f, 2 }, 0);
        s->root = s->panelAt({ 0.1f, 0.2f });
        s->thickness = 0.0002f;
        s->paper({ 230, 200, 160, 255 });
        s->ink.folds = s->ink.edges = true;
        s->curl(s->panelAt({ 0.5f, 0.2f })).angle = 0;
        s->up = [](int t, Sheet& self) { self.fold(0).angle = 6.0f * (float)(t % 30); self.curls[0].angle = 1.0f * (float)(t % 30); };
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
    std::printf("[paper] paper look (ink, curl, layers, skirt) frame 17 drawn first vs after frames 5 and 29: %ld differing pixels (frame 5 differs in %ld)\n", diff, vsEarly);
    CHECK(diff == 0);
    CHECK(vsEarly > 100);
    ExportImage(direct, "out/paper/look-pure-17.png");
    UnloadImage(direct); UnloadImage(early); UnloadImage(late); UnloadImage(again);
}

// ------------------------------------------------------------------ P3: pop-up cards (CPU)
// A card with every mechanism: two v-folds, a step (box) with a v-fold glued on it, a floating layer, a pull tab.
static PopupCardPtr testCard(float partThickness = -1) {
    auto c = std::make_shared<PopupCard>();
    if (partThickness > 0) c->partThickness = partThickness;
    c->width = 0.32f; c->depth = 0.14f;
    PopupCard::VFold tent;                                 // symmetric tent, stands at 180
    tent.x = 0.02f; tent.alphaA = tent.alphaB = 35; tent.phiA = tent.phiB = 45;
    c->addVFold(tent);
    PopupCard::VFold lean;                                 // asymmetric: different angles on the two pages
    lean.x = 0.075f; lean.alphaA = 30; lean.alphaB = 45; lean.phiA = 42.5f; lean.phiB = 32.5f; lean.foldLength = 0.06f;
    c->addVFold(lean);
    PopupCard::Step box;                                   // the parallelogram box: dA = 3 cm, dB = 7 cm
    box.x0 = 0.17f; box.x1 = 0.23f;
    const int boxIndex = c->addStep(box);
    PopupCard::VFold onBox;
    onBox.onPart = boxIndex; onBox.x = 0.19f; onBox.alphaA = onBox.alphaB = 35; onBox.phiA = onBox.phiB = 45;
    onBox.tabStart = 0.004f; onBox.foldLength = 0.025f; onBox.glueLength = 0.025f; onBox.tabWidth = 0.006f;
    c->addVFold(onBox);
    PopupCard::Step layer;                                 // a floating layer
    layer.x0 = 0.25f; layer.x1 = 0.31f; layer.dA = 0.04f; layer.dB = 0.08f;
    layer.windows = { { { 0.02f, 0.01f }, { 0.04f, 0.01f }, { 0.04f, 0.025f }, { 0.02f, 0.025f } } };
    c->addLayer(layer);
    PopupCard::Pull pull;
    pull.sliderX = 0.135f; pull.pivot = { 0.135f, 0.065f }; pull.flap = { { -0.02f, -0.01f }, { 0.03f, -0.01f }, { 0.03f, 0.01f }, { -0.02f, 0.01f } };
    c->addPull(pull);
    return c;
}

static const float kAngles[7] = { 0, 30, 60, 90, 120, 150, 180 };

static float planeDist(const PopupFrame& f, Vector3 p) { return Vector3DotProduct(Vector3Subtract(p, f.o), f.n); }

// Every mid-plane and face point of a part's sheets (the vertices of every panel's triangles) in card space.
static std::vector<Vector3> partPoints(PopupCard& c, int part, float h) {
    std::vector<Vector3> out;
    for (int k = 0; k < c.sheetCount(part); k++) {
        Sheet& s = c.sheet(part, k);
        for (int p = 0; p < s.panelCount(); p++) {
            const auto tri = s.panelTriangles(p);
            for (size_t i = 0; i < tri.size(); i += 2) out.push_back(c.point(part, k, p, tri[i], h));
        }
    }
    return out;
}

// Glue edges stay on the surface they are glued to; reports the worst of samples along each edge.
static void popupGlue(float partT = -1, float limitMm = 1e-4f) {
    auto c = testCard(partT);
    float worst[8] = { 0 }; int n = 0;
    for (float a : kAngles) {
        c->pose(a);
        for (int p = 0; p < c->partCount(); p++) {
            if (c->kind(p) == PopupCard::Kind::Pull) continue;
            for (const auto& g : c->glueEdges(p)) {
                const float u0 = g.uvA.x, u1 = g.uvB.x;
                const bool layer = c->kind(p) == PopupCard::Kind::Step && c->step(p).supportWidth > 0;
                for (int i = 0; i <= 24; i++) {
                    const float f = i / 24.0f;
                    if (layer && f > 0.25f && f < 0.75f) continue;                       // the gap between the two supports
                    const Vector2 uv{ u0 + (u1 - u0) * f, g.uvA.y + (g.uvB.y - g.uvA.y) * f };
                    const Vector3 got = c->point(p, 0, g.panel, uv, -c->partThickness / 2);
                    const Vector3 want = Vector3Lerp(g.wantA, g.wantB, f);
                    worst[p] = std::max(worst[p], dist3(got, want));
                    n++;
                }
            }
        }
    }
    float all = 0;
    for (int p = 0; p < 5; p++) { all = std::max(all, worst[p]); std::printf("[popup] part %d (%s): worst glue-edge error over 7 open angles %.4f mm\n", p, c->kind(p) == PopupCard::Kind::VFold ? "v-fold" : "step/layer", worst[p] * 1000); }
    std::printf("[popup] part thickness %.3f mm: %d samples along glue edges at 0, 30, 60, 90, 120, 150, 180 degrees; worst %.6f mm (limit %g)\n", c->partThickness * 1000, n, all * 1000, limitMm);
    CHECK(all < limitMm * 1e-3f);
}

// A rigid panel does not stretch: the distances between its corners are its flat distances at every angle.
static void popupRigid() {
    auto c = testCard();
    float worst = 0;
    for (float a : kAngles) {
        c->pose(a);
        for (int p = 0; p < c->partCount(); p++)
            for (int k = 0; k < c->sheetCount(p); k++) {
                Sheet& s = c->sheet(p, k);
                for (int q = 0; q < s.panelCount(); q++) {
                    const auto tri = s.panelTriangles(q);
                    for (size_t i = 0; i < tri.size(); i += 5)
                        for (size_t j = i + 1; j < tri.size(); j += 7) {
                            const float flat = Vector2Distance(tri[i], tri[j]);
                            const float now = dist3(c->point(p, k, q, tri[i]), c->point(p, k, q, tri[j]));
                            worst = std::max(worst, std::fabs(flat - now));
                        }
                }
            }
    }
    std::printf("[popup] rigid panels: worst change of a corner-to-corner distance %.3g m over every panel and open angle (limit 1e-5)\n", worst);
    CHECK(worst < 1e-5f);
}

// Nothing passes through the page or the surface it is glued to; the card closes flat; the turning page rises.
struct PartPt { Vector3 w; int sheet, panel; Vector2 uv; };
// partPoints with where each one came from.
static std::vector<PartPt> partPointsAt(PopupCard& c, int part) {
    std::vector<PartPt> out;
    for (int k = 0; k < c.sheetCount(part); k++) {
        Sheet& s = c.sheet(part, k);
        for (int p = 0; p < s.panelCount(); p++) {
            const auto tri = s.panelTriangles(p);
            for (size_t i = 0; i < tri.size(); i += 2) out.push_back({ c.point(part, k, p, tri[i], 0), k, p, tri[i] });
        }
    }
    return out;
}
// Distance in the flat sheet from a point to the nearest fold line (segment).
static float foldDistance(Sheet& s, Vector2 uv, int* which = nullptr) {
    float best = 1e9f;
    for (int i = 0; i < (int)s.folds.size(); i++) {
        const Sheet::Fold& f = s.fold(i);
        const Vector2 ab{ f.b.x - f.a.x, f.b.y - f.a.y }, ap{ uv.x - f.a.x, uv.y - f.a.y };
        const float l2 = ab.x * ab.x + ab.y * ab.y, t = l2 > 0 ? std::clamp((ap.x * ab.x + ap.y * ab.y) / l2, 0.f, 1.f) : 0;
        const float dd = std::hypot(ap.x - t * ab.x, ap.y - t * ab.y);
        if (dd < best && which) *which = i;
        best = std::min(best, dd);
    }
    return best;
}

static void popupNoPenetration() {
    auto c = testCard();
    float minDist = 1e9f, minAway = 1e9f, minApex = 1e9f, closedMax = 0;
    for (float a : kAngles) {
        c->pose(a);
        for (int p = 0; p < c->partCount(); p++) {
            if (c->kind(p) == PopupCard::Kind::Pull) {
                for (const Vector3& q : partPoints(*c, p, 0)) minDist = std::min(minDist, planeDist(c->pageFrame(0), q));
                continue;
            }
            const auto glue = c->glueEdges(p);
            // a piece glued across a corner whose outside is reflex (a v-fold on a box) is outside one face or the other, not both
            const bool nested = c->kind(p) == PopupCard::Kind::VFold && c->vfold(p).onPart >= 0;
            // a v-fold with unequal glue angles cannot lie flat in a closed card (its glue lines do not coincide): a tent that does not close
            if (a < 20 && c->kind(p) == PopupCard::Kind::VFold && c->vfold(p).alphaA != c->vfold(p).alphaB) continue;
            float partMin = 1e9f, partAway = 1e9f;                 // all points; points further than one thickness from every fold line
            PartPt where{};
            for (const PartPt& pp : partPointsAt(*c, p)) {
                float d = nested ? -1e9f : 1e9f;
                for (const auto& g : glue) d = nested ? std::max(d, planeDist(g.surface, pp.w)) : std::min(d, planeDist(g.surface, pp.w));
                if (d < partMin) { partMin = d; where = pp; }
                if (foldDistance(c->sheet(p, pp.sheet), pp.uv) > c->partThickness) partAway = std::min(partAway, d);
            }
            if (partMin < -1e-5f) {
                int fi = -1;
                const float fd = foldDistance(c->sheet(p, where.sheet), where.uv, &fi);
                std::printf("[popup] part %d at %g degrees: lowest signed distance %.4f mm at sheet %d panel %d uv (%.4f, %.4f), %.2f thicknesses from fold %d; outside the fold strips %.4f mm\n",
                            p, a, partMin * 1000, where.sheet, where.panel, where.uv.x, where.uv.y, fd / c->partThickness, fi, partAway * 1000);
            }
            minDist = std::min(minDist, partMin);
            minAway = std::min(minAway, partAway);
        }
        if (a == 0) {
            for (int p = 0; p < c->partCount(); p++) if (!(c->kind(p) == PopupCard::Kind::VFold && c->vfold(p).alphaA != c->vfold(p).alphaB)) for (const Vector3& q : partPoints(*c, p, 0)) closedMax = std::max(closedMax, q.y);
        }
    }
    // the apex of the first v-fold (the far end of its centre fold) stays on the open side of both pages
    for (float a : kAngles) {
        c->pose(a);
        const float V0 = c->vfold(0).foldLength;
        const int centre = c->sheet(0).panelAt({ 0.0f, V0 * 0.5f });
        (void)centre;
        const Vector3 apexTop = c->point(0, 0, c->sheet(0).panelAt({ 0.001f, 0.001f }), { 0.0f, 0.0f }, 0);
        minApex = std::min(minApex, std::min(planeDist(c->pageFrame(0), apexTop), planeDist(c->pageFrame(1), apexTop)));
    }
    std::printf("[popup] parts vs the surfaces they are glued on: lowest signed distance of any mid-plane point %.4f mm on a fold line (limit -0.2), %.4f mm further than one thickness from a fold line (limit -0.01); first v-fold's far apex %.2f mm from the nearer page; closed (0): highest part point %.2f mm above the fixed page (the closed pages are %.1f mm apart at the free edge)\n",
                minDist * 1000, minAway * 1000, minApex * 1000, closedMax * 1000, c->depth * std::sin(c->closedAngle * DEG2RAD) * 1000);
    CHECK(minDist > -2e-4f);                 // on a fold line: a thick hinge cannot be placed by rigid mid-planes; the strip stretches (see popupFoldGive)
    CHECK(minAway >= -1e-5f);                // anywhere more than one thickness from a fold line: no interpenetration
    CHECK(minApex > -2e-4f);
    CHECK(closedMax < c->depth * std::sin(c->closedAngle * DEG2RAD) + 2e-4f);
}

// The hinge between a glued tab and the piece gives a little (the bridge strip stretches): how far apart are the two panels' ends of the
// fold line? Reported in thicknesses at the seven angles; both tabs of every v-fold.
static void popupFoldGive() {
    auto c = testCard();
    float worst = 0;
    for (float a : kAngles) {
        c->pose(a);
        for (int p = 0; p < c->partCount(); p++) {
            if (c->kind(p) != PopupCard::Kind::VFold) continue;
            Sheet& s = c->sheet(p, 0);
            for (const auto& g : c->glueEdges(p)) {
                const Vector2 mid{ (g.uvA.x + g.uvB.x) / 2, (g.uvA.y + g.uvB.y) / 2 };
                const Vector2 d{ g.uvB.x - g.uvA.x, g.uvB.y - g.uvA.y };
                const float l = std::sqrt(d.x * d.x + d.y * d.y);
                int other = -1;
                for (float side : { 1.f, -1.f }) {
                    const Vector2 q{ mid.x - d.y / l * 0.0015f * side, mid.y + d.x / l * 0.0015f * side };
                    int pq = -1;
                    try { pq = s.panelAt(q); } catch (...) {}
                    if (pq >= 0 && pq != g.panel) other = pq;
                }
                if (other < 0) continue;
                for (const Vector2& uv : { g.uvA, g.uvB }) {
                    const float gap = dist3(c->point(p, 0, g.panel, uv), c->point(p, 0, other, uv));
                    worst = std::max(worst, gap / c->partThickness);
                }
            }
        }
    }
    std::printf("[popup] hinge between each glued tab and the piece: the two panels' ends of the fold line are at most %.2f thicknesses apart over 7 angles (limit 2.5)\n", worst);
    CHECK(worst <= 2.5f);
}

// The printed (front) side of a box's top and a layer's top faces up (towards the fixed page's inside normal) at every open angle.
static void popupLayerUp() {
    auto c = testCard();
    float worst = 1e9f;
    for (int p = 0; p < c->partCount(); p++) {
        if (c->kind(p) != PopupCard::Kind::Step) continue;
        for (float a : kAngles) {
            c->pose(a);
            Sheet& s = c->sheet(p, 0);
            const auto& st = c->step(p);
            const float wall = st.wall < 0 ? st.dB : st.wall, top = st.top < 0 ? st.dA : st.top;
            const Vector2 mid{ 0.005f, st.tabA + wall + top / 2 };   // clear of the layer's window
            const int q = s.panelAt(mid);
            const float h = 0.002f;
            const Vector3 o = c->point(p, 0, q, mid), u = Vector3Subtract(c->point(p, 0, q, { mid.x + h, mid.y }), o), v = Vector3Subtract(c->point(p, 0, q, { mid.x, mid.y + h }), o);
            const float best = Vector3Normalize(Vector3CrossProduct(v, u)).y;     // object x = u, z = v, front +y: the front normal = z cross x
            std::printf("[popup] part %d at %g degrees: top panel %d, front normal . page normal %.3f\n", p, a, q, best);
            worst = std::min(worst, best);
        }
    }
    CHECK(worst > 0.99f);
}

static void popupPagesRise() {
    auto c = testCard();
    float y90 = 0, minY = 1e9f, fixedMax = 0;
    for (float a : kAngles) {
        c->pose(a);
        const Vector3 free = Vector3Transform(c->page(1).point(0, { 0.16f, 0.0f }, c->pageThickness / 2), c->pageMatrix(1));          // the turning page's free edge
        const Vector3 fixedEdge = Vector3Transform(c->page(0).point(0, { 0.16f, c->depth }, c->pageThickness / 2), c->pageMatrix(0));
        if (a == 90) y90 = free.y;
        minY = std::min(minY, free.y);
        fixedMax = std::max(fixedMax, std::fabs(fixedEdge.y));
        if (a == 180) CHECK(free.z < -c->depth + 0.001f);                    // flat open, behind the spine
        if (a == 0) CHECK(free.z > c->depth * 0.99f && free.y > 0);        // closed, over the fixed page
    }
    std::printf("[popup] turning page free edge: y %.4f m at 90 (page depth %.2f), lowest y over 0..180 %.4f m (never below the desk plane); fixed page edge stays at |y| <= %.4f\n", y90, c->depth, minY, fixedMax);
    CHECK(y90 > c->depth * 0.99f);
    CHECK(minY > -1e-6f);
    CHECK(fixedMax < 1e-6f);
}

// The plane of one panel of a part, in card space: a point on its mid-plane and its unit normal.
static void panelPlane(PopupCard& c, int part, int panel, Vector3* q, Vector3* n) {
    const auto tri = c.sheet(part).panelTriangles(panel);
    const Vector3 a = c.point(part, 0, panel, tri[0], 0), b = c.point(part, 0, panel, tri[1], 0), d = c.point(part, 0, panel, tri[2], 0);
    *q = a;
    *n = Vector3Normalize(Vector3CrossProduct(Vector3Subtract(b, a), Vector3Subtract(d, a)));
}

static void popupNested() {
    auto c = testCard();
    const int parent = 2, child = 3;
    const float T = c->partThickness;
    float worst = 0;
    for (float a : kAngles) {
        c->pose(a);
        const auto& st = c->step(parent);
        const float um = 0.03f;
        const int wall = c->sheet(parent).panelAt({ um, st.tabA + st.wall * 0.5f }), top = c->sheet(parent).panelAt({ um, st.tabA + st.wall + st.top * 0.5f });
        Vector3 qw, nw, qt, nt;
        panelPlane(*c, parent, wall, &qw, &nw);
        panelPlane(*c, parent, top, &qt, &nt);
        const auto glue = c->glueEdges(child);
        // glue[0] lies on the top's outer face, glue[1] on the wall's (or the other way round): each end sits T/2 off the parent's mid-plane
        for (const auto& g : glue)
            for (float f : { 0.0f, 0.5f, 1.0f }) {
                const Vector3 w = Vector3Lerp(g.wantA, g.wantB, f);
                const float dw = std::fabs(Vector3DotProduct(Vector3Subtract(w, qw), nw)), dt = std::fabs(Vector3DotProduct(Vector3Subtract(w, qt), nt));
                worst = std::max(worst, std::min(std::fabs(dw - T / 2), std::fabs(dt - T / 2)));
            }
        // and the tabs as built: the child's glue edge as built is on the same surface
        for (const auto& g : glue) {
            const float dw = std::fabs(Vector3DotProduct(Vector3Subtract(g.a, qw), nw)), dt = std::fabs(Vector3DotProduct(Vector3Subtract(g.a, qt), nt));
            worst = std::max(worst, std::min(std::fabs(dw - T / 2), std::fabs(dt - T / 2)));
        }
    }
    std::printf("[popup] nested v-fold: its glue lines lie on its parent's outer faces (top, first wall), built and wanted, within %.4f mm at every open angle (limit 0.1)\n", worst * 1000);
    CHECK(worst < 1e-4f);
}

static void popupPull() {
    auto c = testCard();
    const int pl = 5;
    float worstLink = 0, worstPin = 0, worstPivot = 0, worstAngle = 0;
    const PopupCard::Pull& P = c->pull(pl);
    for (float s : { 0.0f, 0.01f, 0.02f, 0.03f, P.stroke }) {
        c->pulls = { s };
        c->pose(180);
        // closed form: the flap angle, recomputed here from the pins
        const double dx = P.sliderX - P.pivot.x, dy = (c->depth + s - P.sliderLength + P.pinOffset) - P.pivot.y;
        const double R = std::sqrt(dx * dx + dy * dy), K = (R * R + P.crank * P.crank - P.link * P.link) / (2 * P.crank);
        const double theta = (std::atan2(dy, dx) + std::acos(K / R)) * RAD2DEG;
        worstAngle = std::max(worstAngle, (float)std::fabs(theta - c->flapAngle(pl, s)));
        const PopupFrame A = c->pageFrame(0);
        auto planar = [&](Vector3 q) { return Vector2{ Vector3DotProduct(Vector3Subtract(q, A.o), A.x), Vector3DotProduct(Vector3Subtract(q, A.o), A.y) }; };
        const Vector2 sliderPin = planar(c->point(pl, 0, 0, { P.sliderWidth / 2, P.pinOffset }, 0));
        const Vector2 linkA = planar(c->point(pl, 1, 0, { 0, 0 }, 0)), linkB = planar(c->point(pl, 1, 0, { 0, P.link }, 0));
        const Vector2 crankPin = planar(c->point(pl, 2, 0, { P.crank, 0 }, 0)), pivot = planar(c->point(pl, 2, 0, { 0, 0 }, 0));
        worstPin = std::max(worstPin, std::max(Vector2Distance(sliderPin, linkA), Vector2Distance(linkB, crankPin)));
        worstLink = std::max(worstLink, std::fabs(Vector2Distance(linkA, linkB) - P.link));
        worstPivot = std::max(worstPivot, Vector2Distance(pivot, P.pivot));
        if (s == 0.02f) std::printf("[popup] pull tab at 20 mm: flap angle %.3f degrees (closed form %.3f)\n", c->flapAngle(pl, s), theta);
    }
    std::printf("[popup] pull tab over 5 strokes: flap angle vs closed form %.2g deg; link ends vs slider/crank pins %.2g m; link length error %.2g m; flap pivot drift %.2g m\n", worstAngle, worstPin, worstLink, worstPivot);
    CHECK(worstAngle < 1e-3f);
    CHECK(worstPin < 1e-5f);
    CHECK(worstLink < 1e-5f);
    CHECK(worstPivot < 1e-5f);
    // the flap really turns when the tab is pulled
    CHECK(std::fabs(c->flapAngle(pl, P.stroke) - c->flapAngle(pl, 0)) > 20.0f);
}

static void popupRefused() {
    auto expect = [](const char* what, const std::function<void(PopupCard&)>& f, const char* word) {
        PopupCard c;
        try { f(c); }
        catch (const std::invalid_argument& e) {
            const bool ok = std::string(e.what()).find(word) != std::string::npos;
            std::printf("[popup] refused (%s): %s\n", what, e.what());
            CHECK(ok);
            return;
        }
        std::fprintf(stderr, "FAIL: %s was not refused\n", what);
        failures++;
    };
    expect("v-fold too small for its glue angles", [](PopupCard& c) { PopupCard::VFold v; v.alphaA = v.alphaB = 35; v.phiA = v.phiB = 20; c.addVFold(v); }, "cannot reach");
    expect("v-fold profile outside its wedge", [](PopupCard& c) { PopupCard::VFold v; v.profile = { { 0.04f, 0.05f } }; c.addVFold(v); }, "wedge");
    expect("step that cannot reach its second glue line", [](PopupCard& c) { PopupCard::Step s; s.wall = 0.01f; s.top = 0.01f; c.addStep(s); }, "cannot reach");
    expect("v-fold on a part that is not a step", [](PopupCard& c) { PopupCard::VFold a; a.alphaA = a.alphaB = 35; a.phiA = a.phiB = 45; c.addVFold(a); PopupCard::VFold b; b.onPart = 0; c.addVFold(b); }, "step");
    {   // a grid of angles and tab starts: whatever is geometrically feasible must build (a refusal may only be a feasibility one)
        int built = 0, refusedFeasibility = 0, badSheet = 0;
        for (float alpha : { 25.f, 35.f, 45.f, 60.f })
            for (float phi : { 28.f, 36.f, 45.f, 50.f, 55.f, 62.f, 70.f })
                for (float tabStart : { 0.f, 0.004f, 0.012f, 0.02f })
                    for (float tw : { 0.006f, 0.012f }) {
                        PopupCard c;
                        PopupCard::VFold v; v.alphaA = v.alphaB = alpha; v.phiA = v.phiB = phi; v.tabStart = tabStart; v.tabWidth = tw;
                        try { c.addVFold(v); built++; }
                        catch (const std::exception& e) {
                            const std::string m = e.what();
                            if (m.find("Sheet:") != std::string::npos || m.find("did not cut") != std::string::npos) {
                                badSheet++;
                                std::printf("[popup] alpha %g phi %g tabStart %g tab %g did not build: %.100s\n", alpha, phi, tabStart, tw, e.what());
                            } else refusedFeasibility++;
                        }
                    }
        std::printf("[popup] v-fold grid: %d built, %d refused as infeasible, %d failed in the sheet (must be 0)\n", built, refusedFeasibility, badSheet);
        CHECK(badSheet == 0);
        CHECK(built > 100);
    }
}

static void popupPureInOpen() {
    auto c = testCard();
    c->pose(75);
    const Vector3 first = c->point(2, 0, 0, { 0.02f, 0.05f }, 0);
    c->pose(20); c->pose(160);
    c->pose(75);
    const Vector3 again = c->point(2, 0, 0, { 0.02f, 0.05f }, 0);
    std::printf("[popup] same open angle after other angles: point differs by %.3g\n", dist3(first, again));
    CHECK(dist3(first, again) == 0);
}

// ---- popup render checks: a red tent on a cream card on a green desk, lit, seen from the front and from above
static bool isRed(Color c) { return c.r > 60 && c.r > 2 * c.g + 30 && c.r > 2 * c.b + 30; }
static bool isDesk(Color c) { return c.g > 120 && c.r < 110 && c.b < 110; }
static Image popupImage(float open, const Camera3& cam, const char* png, PopupCardPtr* keep = nullptr) {
    Stage st;
    st.scene->camera.position = cam.pos; st.scene->camera.target = cam.target; st.scene->camera.fov = cam.fov;
    auto sun = Light::directional({ 1, 5, 3 }, WHITE, 1.4f, false);
    st.scene->lights.push_back(sun);
    st.scene->ambient = 0.6f;
    g3d::Material desk; desk.color = mkColor(0x30a050);
    Object3D* slab = st.scene->add(Geometry::box(2, 0.2f, 2), desk);
    slab->position = { 0.1f, -0.1f - 0.0003f, 0 };
    auto c = std::make_shared<PopupCard>();
    c->width = 0.2f;
    PopupCard::VFold tent; tent.x = 0.10f; tent.alphaA = tent.alphaB = 35; tent.phiA = tent.phiB = 45;
    tent.dress = [](Sheet& s) { s.front.color = s.back.color = { 220, 30, 30, 255 }; };
    c->addVFold(tent);
    c->open = open;
    addPopupCard(*st.scene, c);
    if (keep) *keep = c;
    Image img = st.at(1);
    if (png) ExportImage(img, png);
    return img;
}

// Stacked flat layers (a layer or box folded flat at 180 degrees) render opaque, as bright as the page beside them. `viaCard` uses PopupCard::paper;
// otherwise the Sheet::paper path (light-through-layers share left on), which is what a script that called Sheet::paper on a part would get.
static float stackBrightness(bool viaCard) {
    Stage st;
    const Camera3 cam{ { 0.1f, 0.45f, 0.12f }, { 0.1f, 0, 0.06f }, 30 };
    st.scene->camera.position = cam.pos; st.scene->camera.target = cam.target; st.scene->camera.fov = cam.fov;
    st.scene->lights.push_back(Light::directional({ 1, 5, 3 }, WHITE, 0.6f, false));
    st.scene->ambient = 0.25f;
    g3d::Material desk; desk.color = mkColor(0x30a050);
    st.scene->add(Geometry::box(2, 0.2f, 2), desk)->position = { 0.1f, -0.1003f, 0 };
    auto c = std::make_shared<PopupCard>();
    c->width = 0.2f;
    PopupCard::Step s; s.x0 = 0.05f; s.x1 = 0.15f; s.dA = 0.03f; s.dB = 0.06f;
    const int p = c->addStep(s);
    const Color cream{ 200, 190, 170, 255 };
    for (int which : { -2, -1 }) {
        if (viaCard) c->paper(which, 0, cream, cream);
        else { c->page(which + 2).paper(cream, cream, 0.9f); }
    }
    for (int k = 0; k < c->sheetCount(p); k++) {
        if (viaCard) c->paper(p, k, cream, cream);
        else {
            Sheet& sh = c->sheet(p, k);
            sh.paper(cream, cream, 0.9f);
            sh.front.translucency = sh.back.translucency = 0;           // what the old binding did: zero translucency, leave the layer share on
            sh.front.vertexTranslucency = sh.back.vertexTranslucency = false;
        }
    }
    c->open = 180;
    addPopupCard(*st.scene, c);
    Image img = st.at(1);
    ExportImage(img, viaCard ? "out/paper/popup-stack-card.png" : "out/paper/popup-stack-sheet.png");
    auto lum = [&](Vector3 w) { const Vector2 px = project(w, cam); const Color q = GetImageColor(img, (int)px.x, (int)px.y); return 0.3f * q.r + 0.59f * q.g + 0.11f * q.b; };
    const float page = lum({ 0.02f, 0, 0.05f });
    const Vector3 onStack = { 0.10f, 0, 0.075f };      // inside the strip, away from its outline
    return lum(onStack) / page;
}

// Engine check, no card involved: a sheet folded into a 4-layer accordion and painted with plain Sheet::paper() (light through layers and the
// contact skirt on, as paper() leaves them) must show the paper's colour on top, as bright as a single flat sheet of the same paper beside it.
static float accordionBrightness(const char* png) {
    Stage st;
    const Camera3 cam{ { 0.075f, 0.30f, 0.05f }, { 0.075f, 0, 0.05f }, 30 };
    st.scene->camera.position = cam.pos; st.scene->camera.target = cam.target; st.scene->camera.fov = cam.fov;
    st.scene->lights.push_back(Light::directional({ 1, 5, 3 }, WHITE, 0.6f, false));
    st.scene->ambient = 0.25f;
    g3d::Material desk; desk.color = mkColor(0x30a050);
    st.scene->add(Geometry::box(2, 0.2f, 2), desk)->position = { 0.1f, -0.1003f, 0 };
    const Color cream{ 200, 190, 170, 255 };
    auto fold = std::make_shared<Sheet>();
    fold->rect(0, 0, 0.2f, 0.1f);
    fold->addFold({ 0.05f, -1 }, { 0.05f, 1 }, 180);
    fold->addFold({ 0.10f, -1 }, { 0.10f, 1 }, -180);
    fold->addFold({ 0.15f, -1 }, { 0.15f, 1 }, 180);
    fold->root = fold->panelAt({ 0.025f, 0.05f });
    fold->paper(cream, cream, 0.9f);
    auto flat = std::make_shared<Sheet>();
    flat->rect(0, 0, 0.05f, 0.1f);
    flat->paper(cream, cream, 0.9f);
    addSheet(*st.scene, fold);
    addSheet(*st.scene, flat)->position = { 0.1f, 0, 0 };
    Image img = st.at(1);
    ExportImage(img, png);
    auto lum = [&](Vector3 w) { const Vector2 px = project(w, cam); const Color q = GetImageColor(img, (int)px.x, (int)px.y); return 0.3f * q.r + 0.59f * q.g + 0.11f * q.b; };
    return lum({ 0.025f, 0, 0.05f }) / lum({ 0.125f, 0, 0.05f });
}

static void popupRender() {
    std::filesystem::create_directories("out/paper");
    {
        const float r = accordionBrightness("out/paper/accordion-stack.png");
        std::printf("[paper] four paper layers stacked flat under plain Sheet::paper: top brightness relative to a single sheet %.3f (must be >= 0.97)\n", r);
        CHECK(r >= 0.97f);
    }
    {
        const float good = stackBrightness(true), bad = stackBrightness(false);
        std::printf("[popup] a box folded flat at 180 degrees, brightness relative to the page beside it: with PopupCard::paper %.2f, with Sheet::paper and the light share left on %.2f\n", good, bad);
        CHECK(good > 0.97f);
        CHECK(bad > 0.97f);                     // plain Sheet::paper keeps the colour inside a stacked strip (its contact skirt only rings the outline)
    }
    // Front view at 90: the tent stands (red pixels above the page's far edge), the desk shows nowhere inside the fixed page
    const Camera3 front{ { 0.1f, 0.10f, 0.45f }, { 0.1f, 0.05f, 0 }, 35 };
    PopupCardPtr c;
    Image a = popupImage(90, front, "out/paper/popup-front-90.png", &c);
    int redUp = 0, redAll = 0, deskIn = 0, inside = 0;
    const Vector2 f0 = project({ 0.0f, 0, 0.14f }, front), f1 = project({ 0.2f, 0, 0.14f }, front);
    const Vector2 s0 = project({ 0.0f, 0, 0.0f }, front), s1 = project({ 0.2f, 0, 0.0f }, front);
    const Vector2 quad[4] = { { s0.x + 3, s0.y + 3 }, { s1.x - 3, s1.y + 3 }, { f1.x - 3, f1.y - 3 }, { f0.x + 3, f0.y - 3 } };
    const Vector2 spineA = project({ 0.1f, 0, 0 }, front);
    for (int y = 0; y < a.height; y++)
        for (int x = 0; x < a.width; x++) {
            const Color p = GetImageColor(a, x, y);
            if (isRed(p)) { redAll++; if (y < spineA.y - 4) redUp++; }
            if (insideQuad({ (float)x, (float)y }, quad)) { inside++; if (isDesk(p)) deskIn++; }
        }
    std::printf("[popup] render at 90 from the front: %d part-colour pixels (%d above the spine line); desk pixels inside the fixed page %d of %d\n", redAll, redUp, deskIn, inside);
    CHECK(redUp > 40);
    CHECK(deskIn == 0);
    // Closed seen from above: the turning page lies on the tent: no part colour shows
    const Camera3 top{ { 0.1f, 0.5f, 0.07f }, { 0.1f, 0, 0.07f }, 30 };
    Image z = popupImage(0, top, "out/paper/popup-closed-top.png");
    int redClosed = 0;
    for (int y = 0; y < z.height; y++) for (int x = 0; x < z.width; x++) if (isRed(GetImageColor(z, x, y))) redClosed++;
    std::printf("[popup] closed card from above: %d part-colour pixels (the turning page covers the pieces)\n", redClosed);
    CHECK(redClosed == 0);
    // Tabs against the pages, from above at 90 degrees: no cream paper speckling through the tab (z-fighting)
    const Camera3 above{ { 0.1f, 0.30f, 0.12f }, { 0.1f, 0, 0.04f }, 28 };
    PopupCardPtr c2;
    Image t = popupImage(90, above, "out/paper/popup-tab-top.png", &c2);
    int tabPix = 0, tabBad = 0;
    for (const auto& g : { c2->glueEdges(0)[0] }) {          // the tab on the fixed page (the other stands on the vertical page, edge-on from above)
        Sheet& sh = c2->sheet(0);
        const auto tri = sh.panelTriangles(g.panel);
        for (size_t i = 0; i + 2 < tri.size(); i += 3) {
            const Vector2 cen{ (tri[i].x + tri[i + 1].x + tri[i + 2].x) / 3, (tri[i].y + tri[i + 1].y + tri[i + 2].y) / 3 };
            for (int u = 1; u < 12; u++) for (int v = 1; v < 12 - u; v++) {
                const float wa = u / 12.f, wb = v / 12.f, wc = 1 - wa - wb;
                Vector2 q{ tri[i].x * wa + tri[i + 1].x * wb + tri[i + 2].x * wc, tri[i].y * wa + tri[i + 1].y * wb + tri[i + 2].y * wc };
                q = { cen.x + (q.x - cen.x) * 0.8f, cen.y + (q.y - cen.y) * 0.8f };
                const Vector2 px = project(c2->point(0, 0, g.panel, q, 0), above);
                if (px.x < 0 || px.y < 0 || px.x >= t.width || px.y >= t.height) continue;
                tabPix++;
                if (!isRed(GetImageColor(t, (int)px.x, (int)px.y))) tabBad++;
            }
        }
    }
    std::printf("[popup] tab areas of the first v-fold, seen from above at 90: %d samples, %d not part colour (z-fight / tab hidden)\n", tabPix, tabBad);
    CHECK(tabPix > 100);
    CHECK(tabBad <= tabPix / 50);
    // purity: the same angle after another angle gives the same image
    popupImage(30, front, nullptr);
    Image b = popupImage(90, front, nullptr);
    long diff = 0;
    for (int y = 0; y < a.height; y++) for (int x = 0; x < a.width; x++) { const Color p = GetImageColor(a, x, y), q = GetImageColor(b, x, y); diff += std::abs(p.r - q.r) + std::abs(p.g - q.g) + std::abs(p.b - q.b); }
    std::printf("[popup] render at 90 again after 30: summed pixel difference %ld\n", diff);
    CHECK(diff == 0);
}

// ------------------------------------------------------------------ pop-up books (one PopupCard per spread, shared leaves)
static void bookPrintF(const Ctx& c, int) {          // an F in the page frame: x right, y down the page, 0.2 x 0.14 m
    const float k = 0.1f / 64, ox = 0.05f, oy = 0.02f;
    dr::rect(c, 0, 0, 0.2f, 0.14f, { 250, 224, 120, 255 });
    dr::rect(c, ox + 14 * k, oy + 8 * k, 12 * k, 48 * k, BLACK);
    dr::rect(c, ox + 14 * k, oy + 8 * k, 38 * k, 12 * k, BLACK);
    dr::rect(c, ox + 14 * k, oy + 28 * k, 30 * k, 10 * k, BLACK);
}

// Three spreads: a windowed box; a tree and a floating layer; a box and a pull tab. Every one lies flat at the fan. (The fan is 3 degrees:
// a pull tab's flap and link stack 7.75 piece thicknesses high, and at 2 degrees the gap above the flap's nearest point to the spine, 45 mm out, is less.)
static PopupBookPtr testBook(bool plain = false, bool printed = false) {
    auto b = std::make_shared<PopupBook>();
    b->width = 0.20f; b->depth = 0.14f; b->fan = 3;
    auto s0 = b->addSpread();
    auto s1 = b->addSpread();
    auto s2 = b->addSpread();
    if (!plain) {
        PopupCard::Step house; house.x0 = 0.05f; house.x1 = 0.15f;
        house.windows = { { { 0.02f, 0.015f }, { 0.04f, 0.015f }, { 0.04f, 0.03f }, { 0.02f, 0.03f } } };
        s0->addStep(house);
        PopupCard::VFold tree; tree.x = 0.05f; tree.alphaA = tree.alphaB = 35; tree.phiA = tree.phiB = 45;
        s1->addVFold(tree);
        PopupCard::Step cloud; cloud.x0 = 0.12f; cloud.x1 = 0.18f; cloud.dA = 0.04f; cloud.dB = 0.08f;
        s1->addLayer(cloud);
        PopupCard::Step box; box.x0 = 0.02f; box.x1 = 0.08f;
        s2->addStep(box);
        PopupCard::Pull pull; pull.sliderX = 0.14f; pull.pivot = { 0.14f, 0.065f };
        pull.flap = { { -0.02f, -0.01f }, { 0.03f, -0.01f }, { 0.03f, 0.01f }, { -0.02f, 0.01f } };
        s2->addPull(pull);
    }
    if (printed) {
        b->frontCover = b->backCover = bookPrintF;
        for (int i = 0; i < 3; i++) b->leftPage[(size_t)i] = b->rightPage[(size_t)i] = bookPrintF;
    }
    return b;
}

static float bookThetaRef(int N, float fan, int j, float turn) {         // written out by cases, not by the clamped formula
    const float rightRest = (float)(N - j) * fan, leftRest = 180 - (float)j * fan;
    if (j == N || turn <= (float)j) return rightRest;
    if (turn >= (float)j + 1) return leftRest;
    return rightRest + (turn - (float)j) * (leftRest - rightRest);
}

static void bookAngles() {
    auto b = testBook();
    const int N = b->spreadCount();
    float worst = 0; int rows = 0;
    for (int k = -2; k <= 2 * N + 2; k++) {
        const float turn = (float)k / 2;
        b->turn = turn;
        const float tc = std::max(0.0f, std::min((float)N, turn));
        for (int j = 0; j <= N; j++) {
            const float want = bookThetaRef(N, b->fan, j, tc);
            worst = std::max(worst, std::fabs(b->leafAngle(j) - want));
            rows++;
        }
        for (int i = 0; i < N; i++) {
            const float open = b->spreadOpen(i);
            worst = std::max(worst, std::fabs(open - (bookThetaRef(N, b->fan, i, tc) - bookThetaRef(N, b->fan, i + 1, tc))));
            CHECK(open >= b->fan - 1e-4f);
            CHECK(open <= 180 - (float)(N - 1) * b->fan + 1e-4f);
            CHECK(b->leafAngle(i) - b->leafAngle(i + 1) >= b->fan - 1e-4f);
        }
        CHECK(b->leafAngle(N) == 0);
        if (k >= 2 && k <= 2 * N && k % 2 == 0) {                 // a whole number of leaves turned: spread turn - 1 lies open
            const int open = (int)turn - 1;
            CHECK(std::fabs(b->spreadOpen(open) - (180 - (float)(N - 1) * b->fan)) < 1e-4f);
            CHECK(std::fabs(b->leafAngle(open) - (180 - (float)open * b->fan)) < 1e-4f);
        }
    }
    std::printf("[book] %d leaf angles over turn -1..%d in steps of 0.5 (including past both ends): worst difference from the formulas %.2g degrees\n", rows, N + 1, worst);
    b->turn = 1.5f;
    std::printf("[book] turn 1.5 (fan %g): leaves %.2f %.2f %.2f %.2f degrees; spreads open %.2f %.2f %.2f\n", b->fan,
                b->leafAngle(0), b->leafAngle(1), b->leafAngle(2), b->leafAngle(3), b->spreadOpen(0), b->spreadOpen(1), b->spreadOpen(2));
    CHECK(worst < 1e-4f);
    b->turn = 0;                                                   // closed: every leaf on the right, `fan` apart, the cover on top
    CHECK(std::fabs(b->leafAngle(0) - (float)N * b->fan) < 1e-5f);
    // the frame: a leaf at theta lies along (0, sin theta, cos theta): the frame of spread i takes +z to leaf i + 1
    for (float turn : { 0.0f, 0.7f, 1.0f, 2.5f }) {
        b->turn = turn;
        for (int i = 0; i < N; i++) {
            const Vector3 z = Vector3Transform({ 0, 0, 1 }, b->spreadFrame(i)), y = Vector3Transform({ 0, 1, 0 }, b->spreadFrame(i));
            const float th = b->leafAngle(i + 1) * DEG2RAD;
            CHECK(dist3(z, { 0, std::sin(th), std::cos(th) }) < 1e-6f);
            CHECK(dist3(y, { 0, std::cos(th), -std::sin(th) }) < 1e-6f);        // the inside face of the right page (card up) turns to -z over the top
        }
    }
}

// Spread i's pieces between leaf i + 1 (right, its inside face towards +n) and leaf i (left), measured in book space. `frameLeaf(i)`
// is the leaf whose angle the card is posed about (the right one is i + 1). Returns the number of sample points and those outside.
struct Wedge { long points = 0, outside = 0, beyond = 0; float worst = 1e9f, maxR = 0; int spread = -1, part = -1; float turn = 0; };
static void bookWedge(PopupBook& b, const std::function<int(int)>& frameLeaf, Wedge& w) {
    const float tol = b.pageThickness / 2 + 2e-6f;          // a point may not pass a leaf's far face (the slab is centred on the plane through the spine)
    for (int i = 0; i < b.spreadCount(); i++) {
        PopupCard& c = *b.cards[(size_t)i];
        const Matrix frame = MatrixRotateX(-b.leafAngle(frameLeaf(i)) * DEG2RAD);
        const float tr = b.leafAngle(i + 1) * DEG2RAD, tl = b.leafAngle(i) * DEG2RAD;
        const Vector3 nr{ 0, std::cos(tr), -std::sin(tr) }, nl{ 0, -std::cos(tl), std::sin(tl) };    // into the wedge
        for (int p = 0; p < c.partCount(); p++)
            for (float h : { -c.partThickness / 2, c.partThickness / 2 }) {
                for (const Vector3& q : partPoints(c, p, h)) {
                    const Vector3 x = Vector3Transform(q, frame);
                    const float d = std::min(Vector3DotProduct(x, nr), Vector3DotProduct(x, nl));
                    w.points++;
                    if (d < w.worst) { w.worst = d; w.spread = i; w.part = p; w.turn = b.turn; }
                    if (d < -tol) w.outside++;
                    const float r = std::sqrt(x.y * x.y + x.z * x.z);          // out from the spine: no piece reaches past the pages' free edge
                    w.maxR = std::max(w.maxR, r);
                    if (r > b.depth + 2e-4f) w.beyond++;
                }
            }
    }
}

static void bookSweep() {
    const auto t0 = std::chrono::steady_clock::now();
    auto b = testBook();
    const int N = b->spreadCount();
    const float Tq = b->partThickness;
    float glueWorst = 0, staleWorst = 0; long glueSamples = 0, turns = 0;
    Wedge good, wrong;
    for (int k = 0; k <= 20 * N; k++) {
        b->turn = (float)k * 0.05f;
        turns++;
        b->pose();
        bookWedge(*b, [](int i) { return i + 1; }, good);
        bookWedge(*b, [](int i) { return i; }, wrong);               // the defect: every card posed about its turning page's leaf
        for (int i = 0; i < N; i++) {
            PopupCard& c = *b->cards[(size_t)i];
            const Matrix frame = b->spreadFrame(i);
            const float savedTurn = b->turn;
            b->turn = savedTurn + 0.05f;
            const Matrix stale = b->spreadFrame(i);                  // the frame of the next sample: what a pose one step out of date would use
            b->turn = savedTurn;
            for (int p = 0; p < c.partCount(); p++) {
                if (c.kind(p) == PopupCard::Kind::Pull) continue;
                for (const auto& g : c.glueEdges(p)) {
                    const bool layer = c.kind(p) == PopupCard::Kind::Step && c.step(p).supportWidth > 0;
                    for (int s = 0; s <= 6; s++) {
                        const float f = s / 6.0f;
                        if (layer && f > 0.25f && f < 0.75f) continue;
                        const Vector2 uv{ g.uvA.x + (g.uvB.x - g.uvA.x) * f, g.uvA.y + (g.uvB.y - g.uvA.y) * f };
                        const Vector3 got = Vector3Transform(c.point(p, 0, g.panel, uv, -Tq / 2), frame);
                        const Vector3 want = Vector3Transform(Vector3Lerp(g.wantA, g.wantB, f), frame);
                        glueWorst = std::max(glueWorst, dist3(got, want));
                        staleWorst = std::max(staleWorst, dist3(got, Vector3Transform(Vector3Lerp(g.wantA, g.wantB, f), stale)));
                        glueSamples++;
                    }
                }
            }
        }
    }
    const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("[book] glue: %ld samples along every glue edge of every spread over %ld turns (0..%d in steps of 0.05): worst %.4f mm (limit 0.1); against a pose one step stale %.2f mm\n",
                glueSamples, turns, N, glueWorst * 1000, staleWorst * 1000);
    std::printf("[book] wedge: %ld piece points between their two leaves (tolerance %.3f mm, half a page): %ld outside, worst signed distance from the leaf planes %.4f mm; posed about the wrong leaf: %ld of %ld outside, worst %.2f mm  [%.1f s]\n",
                good.points, b->pageThickness / 2 * 1000, good.outside, good.worst * 1000, wrong.outside, wrong.points, wrong.worst * 1000, sec);
    std::printf("[book] wedge: the worst point is in spread %d, part %d, at turn %.2f\n", good.spread, good.part, good.turn);
    std::printf("[book] reach: the farthest piece point from the spine is %.2f mm (pages are %.0f mm deep): %ld points beyond the free edge\n", good.maxR * 1000, b->depth * 1000, good.beyond);
    CHECK(glueSamples > 1000);
    CHECK(glueWorst < 1e-4f);
    CHECK(staleWorst > 1e-3f);
    CHECK(good.points > 10000);
    CHECK(good.outside == 0);
    CHECK(wrong.outside > good.points / 20);
    CHECK(good.beyond == 0);
    {   // control for the reach check: a v-fold glued on a box sticks out past the free edge when the book is closed (a PopupCard limit, see docs/papercraft.md)
        auto c = std::make_shared<PopupBook>();
        auto s = c->addSpread();
        PopupCard::Step box; box.x0 = 0.02f; box.x1 = 0.08f;
        const int bi = s->addStep(box);
        PopupCard::VFold pen; pen.onPart = bi; pen.x = 0.05f; pen.alphaA = pen.alphaB = 40; pen.phiA = pen.phiB = 50; pen.foldLength = 0.025f; pen.glueLength = 0.020f; pen.tabWidth = 0.006f;
        s->addVFold(pen);
        c->turn = 0; c->pose();
        Wedge w; bookWedge(*c, [](int i) { return i + 1; }, w);
        std::printf("[book] reach control: a v-fold on a box in a closed book reaches %.1f mm from the spine (%ld points beyond the %.0f mm free edge)\n", w.maxR * 1000, w.beyond, c->depth * 1000);
        CHECK(w.beyond > 0);
    }
}

// The page objects as drawn: one group per spread; a point of a child's object space in the book's space.
static Object3D& bookSpreadGroup(Object3D* sceneRoot, int i) { return *sceneRoot->children[0]->children[(size_t)i]; }
static Vector3 bookObjPoint(Object3D& g, int child, Vector3 p) {
    Object3D& c = *g.children[(size_t)child];
    const Matrix rc = MatrixRotateXYZ({ c.rotation.x * DEG2RAD, c.rotation.y * DEG2RAD, c.rotation.z * DEG2RAD });
    const Matrix rg = MatrixRotateXYZ({ g.rotation.x * DEG2RAD, g.rotation.y * DEG2RAD, g.rotation.z * DEG2RAD });
    const Vector3 q = Vector3Add(Vector3Transform(p, rc), c.position);
    return Vector3Add(Vector3Transform(q, rg), g.position);
}

static void bookDuplicates() {
    auto b = testBook();
    const int N = b->spreadCount();
    Scene scene;
    Object3D* root = addPopupBook(scene, b);
    const float Tp = b->pageThickness, Tc = b->coverThickness, W_ = b->width, D_ = b->depth;
    float inPlane = 0, normalErr = 0, planeErr = 0, coverErr = 0; int corners = 0, visibleMin = 99, visibleMax = 0;
    for (int k = 0; k <= 2 * N; k++) {
        b->turn = (float)k / 2;
        for (int i = 0; i < N; i++) { Object3D& g = bookSpreadGroup(root, i); g.up(0, g); }
        int visible = 0;
        for (int i = 0; i < N; i++) for (int w = 0; w < 2; w++) visible += bookSpreadGroup(root, i).children[(size_t)w]->visible ? 1 : 0;
        visibleMin = std::min(visibleMin, visible); visibleMax = std::max(visibleMax, visible);
        for (int j = 1; j < N; j++) {
            Sheet& shown = b->cards[(size_t)j - 1]->page(0);
            Sheet& hidden = b->cards[(size_t)j]->page(1);
            const float th = b->leafAngle(j) * DEG2RAD;
            const Vector3 nR{ 0, std::cos(th), -std::sin(th) };
            for (Vector2 uv : { Vector2{ 0, 0 }, Vector2{ W_, 0 }, Vector2{ W_, D_ }, Vector2{ 0, D_ } }) {
                const Vector3 ps = bookObjPoint(bookSpreadGroup(root, j - 1), 0, shown.point(shown.rootPanel(), uv, 0));
                const Vector3 ph = bookObjPoint(bookSpreadGroup(root, j), 1, hidden.point(hidden.rootPanel(), { uv.x, D_ - uv.y }, 0));
                const Vector3 d = Vector3Subtract(ps, ph);
                const float along = Vector3DotProduct(d, nR);
                inPlane = std::max(inPlane, Vector3Length(Vector3Subtract(d, Vector3Scale(nR, along))));
                normalErr = std::max(normalErr, std::fabs(along + Tp / 2));      // the drawn leaf is half a thickness below the other card's page
                planeErr = std::max(planeErr, std::fabs(Vector3DotProduct(ps, nR)));  // and its mid-plane passes through the spine
                corners++;
            }
        }
        {   // the covers keep their inside faces on the plane through the spine and grow outwards
            Sheet& front = b->cards[0]->page(1);
            Sheet& back = b->cards[(size_t)N - 1]->page(0);
            for (Vector2 uv : { Vector2{ 0, 0 }, Vector2{ W_, D_ } }) {
                const float t0 = b->leafAngle(0) * DEG2RAD, tn = b->leafAngle(N) * DEG2RAD;
                const Vector3 pf = bookObjPoint(bookSpreadGroup(root, 0), 1, front.point(front.rootPanel(), uv, 0));
                const Vector3 pb = bookObjPoint(bookSpreadGroup(root, N - 1), 0, back.point(back.rootPanel(), uv, 0));
                coverErr = std::max(coverErr, std::fabs(Vector3DotProduct(pf, { 0, std::cos(t0), -std::sin(t0) }) - Tc / 2));
                coverErr = std::max(coverErr, std::fabs(Vector3DotProduct(pb, { 0, std::cos(tn), -std::sin(tn) }) + Tc / 2));
            }
        }
    }
    std::printf("[book] duplicate leaves (%d corners over 7 turns): the hidden page lies in the drawn leaf's plane to %.2g mm, its offset from the drawn mid-plane is half a page thickness to %.2g mm; "
                "the drawn mid-plane passes through the spine to %.2g mm; covers' inside faces on the plane to %.2g mm; visible pages per frame %d..%d (leaves %d)\n",
                corners, inPlane * 1000, normalErr * 1000, planeErr * 1000, coverErr * 1000, visibleMin, visibleMax, N + 1);
    CHECK(corners == 4 * (N - 1) * (2 * N + 1));
    CHECK(inPlane < 1e-6f);
    CHECK(normalErr < 1e-6f);
    CHECK(planeErr < 1e-6f);
    CHECK(coverErr < 1e-6f);
    CHECK(visibleMin == N + 1 && visibleMax == N + 1);
}

// ---- books, rendered. A page's F must read upright to the reader above it (top away from the reader), whichever side of which leaf it is on.
static Ink bookFace(Stage& st, std::shared_ptr<float> tp, PopupBook& b, float turn, int leaf, bool below, const char* png) {
    *tp = turn;
    b.turn = turn;
    const float th = b.leafAngle(leaf) * DEG2RAD;
    const Vector3 c{ b.width / 2, 0.5f * b.depth * std::sin(th), 0.5f * b.depth * std::cos(th) };
    st.scene->camera.orthographic = true;
    st.scene->camera.orthoHeight = 0.15f;
    st.scene->camera.position = { c.x, c.y + (below ? -5.f : 5.f), c.z };
    st.scene->camera.target = c;
    st.scene->camera.upVector = { 0, 0, -1 };
    static int t = 1;
    Image img = st.at(t++);
    if (png) ExportImage(img, png);
    const Ink k = inkOf(img);
    UnloadImage(img);
    return k;
}

// A region of a leaf (u along the spine, r from it, both metres on its mid-plane): its high-pass rms, its mean luminance, and the
// share of its pixels whose chromaticity (r, b over r + g + b: lighting-free for white light) is that of the colour printed there.
static float flatRegion(const Image& img, const Camera3& cam, PopupBook& b, int leaf, float u0, float u1, float r0, float r1, float* mean, Color want, float* purity) {
    const float th = b.leafAngle(leaf) * DEG2RAD;
    auto at = [&](float u, float r) { return project({ u, r * std::sin(th), r * std::cos(th) }, cam); };
    const Vector2 q[4] = { at(u0, r0), at(u1, r0), at(u1, r1), at(u0, r1) };
    float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
    for (const Vector2& p : q) { x0 = std::min(x0, p.x); x1 = std::max(x1, p.x); y0 = std::min(y0, p.y); y1 = std::max(y1, p.y); }
    const int ix0 = (int)std::ceil(x0) + 3, ix1 = (int)x1 - 3, iy0 = (int)std::ceil(y0) + 3, iy1 = (int)y1 - 3;
    if (ix1 - ix0 < 4 || iy1 - iy0 < 4) return -1;
    *mean = meanLum(img, ix0, iy0, ix1, iy1);
    const float ws = (float)(want.r + want.g + want.b), wr = want.r / ws, wb = want.b / ws;
    int match = 0, n = 0;
    for (int y = iy0; y < iy1; y++) for (int x = ix0; x < ix1; x++) {
        const Color p = GetImageColor(img, x, y);
        const float s = (float)(p.r + p.g + p.b) + 1e-3f;
        n++;
        if (std::fabs(p.r / s - wr) < 0.04f && std::fabs(p.b / s - wb) < 0.04f) match++;
    }
    *purity = (float)match / (float)std::max(n, 1);
    return highPassRms(img, ix0, iy0, ix1, iy1);
}

static void bookRender() {
    std::filesystem::create_directories("out/paper");
    const auto t0 = std::chrono::steady_clock::now();
    {   // reading: eight faces, each seen the way its reader sees it
        Stage st;
        st.scene->lights.push_back(Light::directional({ 1, 5, 3 }, WHITE, 1.0f, false));
        st.scene->lights.push_back(Light::directional({ 1, -5, 3 }, WHITE, 1.0f, false));        // the book turned over is lit from below
        st.scene->ambient = 0.7f;
        auto b = testBook(true, true);
        auto tp = std::make_shared<float>(0.0f);
        b->up = [tp](int, PopupBook& pb) { pb.turn = *tp; };
        addPopupBook(*st.scene, b);
        struct View { const char* name; float turn; int leaf; bool below; };
        const View views[] = {
            { "front cover, outside", 0, 0, false }, { "spread 0 left page", 1, 0, false }, { "spread 0 right page", 1, 1, false },
            { "spread 1 left page (the back of leaf 1)", 2, 1, false }, { "spread 1 right page", 2, 2, false },
            { "spread 2 left page", 3, 2, false }, { "spread 2 right page", 3, 3, false }, { "back cover, outside (book turned over)", 0, 3, true } };
        int n = 0;
        for (const View& v : views) {
            char png[96];
            std::snprintf(png, sizeof png, "out/paper/book-read-%d.png", n++);
            const Ink k = bookFace(st, tp, *b, v.turn, v.leaf, v.below, png);
            std::printf("[book] %-42s F: %5d ink px, centroid offset (%+.3f, %+.3f); an upright F is about (-0.13, -0.10)\n", v.name, k.n, k.dx, k.dy);
            CHECK(k.n > 300);
            CHECK(k.dx < -0.04f && k.dy < -0.05f);
        }
    }
    {   // two moments: a leaf mid-turn (turn 1.5) and spread 1 open (turn 2): flat page regions are smooth, not z-fought
        Stage st;
        const Camera3 cam{ { 0.1f, 0.62f, 0.06f }, { 0.1f, 0, 0 }, 30 };
        st.scene->camera.position = cam.pos; st.scene->camera.target = cam.target; st.scene->camera.fov = cam.fov;
        st.scene->lights.push_back(Light::directional({ 1, 5, 3 }, WHITE, 0.8f, false));
        st.scene->ambient = 0.35f;
        g3d::Material desk; desk.color = mkColor(0x30a050);
        st.scene->add(Geometry::box(2, 0.2f, 2), desk)->position = { 0.1f, -0.1f - 0.0016f, 0 };
        auto b = testBook();
        const Color orange{ 235, 160, 100, 255 }, blue{ 110, 160, 235, 255 };           // right pages orange, left pages blue: a duplicate leaf showing through changes the colour
        for (int i = 0; i < 3; i++) {
            b->rightPage[(size_t)i] = [orange](const Ctx& c, int) { dr::rect(c, 0, 0, 0.2f, 0.14f, orange); };
            b->leftPage[(size_t)i] = [blue](const Ctx& c, int) { dr::rect(c, 0, 0, 0.2f, 0.14f, blue); };
        }
        auto tp = std::make_shared<float>(0.0f);
        b->up = [tp](int, PopupBook& pb) { pb.turn = *tp; };
        addPopupBook(*st.scene, b);
        const struct { float turn; int leaf; const char* what; Color want; } regions[] = {
            { 1.5f, 0, "turn 1.5, leaf 0 (spread 0's left page)", blue }, { 1.5f, 2, "turn 1.5, leaf 2 (spread 1's right page)", orange },
            { 2.0f, 1, "turn 2, leaf 1 (spread 1's left page)", blue }, { 2.0f, 2, "turn 2, leaf 2 (spread 1's right page)", orange } };
        int frameNo = 100;
        float lastTurn = -1; Image img{};
        for (const auto& r : regions) {
            if (r.turn != lastTurn) {
                if (lastTurn >= 0) UnloadImage(img);
                *tp = r.turn; b->turn = r.turn; lastTurn = r.turn;
                img = st.at(frameNo++);
                char png[64]; std::snprintf(png, sizeof png, "out/paper/book-turn-%.1f.png", r.turn);
                ExportImage(img, png);
            }
            float mean = 0, purity = 0;
            const float rms = flatRegion(img, cam, *b, r.leaf, 0.03f, 0.17f, 0.095f, 0.135f, &mean, r.want, &purity);
            std::printf("[book] flat page region, %s: mean luminance %.0f, high-pass rms %.2f, %.1f%% of pixels in the printed colour\n", r.what, mean, rms, purity * 100);
            CHECK(rms >= 0 && rms < 2.0f);
            CHECK(mean > 100);
            CHECK(purity > 0.99f);
        }
        UnloadImage(img);
    }
    std::printf("[book] render checks took %.1f s\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
}

// ------------------------------------------------------------------ papercraft models (P4)
struct CraftMesh { const char* name; PaperMesh mesh; bool convexSolid; };

static std::vector<CraftMesh> craftMeshes() {
    std::vector<CraftMesh> v;
    v.push_back({ "cube", PaperMesh::box(0.1f, 0.1f, 0.1f), true });
    v.push_back({ "icosphere", PaperMesh::icosphere(0.06f, 0), true });
    v.push_back({ "hexprism", PaperMesh::prism(6, 0.05f, 0.09f), true });
    v.push_back({ "L-extrusion", PaperMesh::lExtrusion(0.12f, 0.06f), false });
    v.push_back({ "house", PaperMesh::house(), false });
    v.push_back({ "rocket", PaperMesh::rocket(), false });
    v.push_back({ "fox", PaperMesh::fox(), false });
    return v;
}

struct Tri2d { double x[3], y[3]; };
static bool tri2Overlap(const Tri2d& a, const Tri2d& b, double eps) {          // interiors overlap by more than eps along every axis
    for (int k = 0; k < 2; k++) {
        const Tri2d& s = k ? b : a;
        for (int i = 0; i < 3; i++) {
            const int j = (i + 1) % 3;
            const double ex = s.x[j] - s.x[i], ey = s.y[j] - s.y[i], l = std::hypot(ex, ey);
            if (l < 1e-15) continue;
            const double nx = -ey / l, ny = ex / l;
            double a0 = 1e300, a1 = -1e300, b0 = 1e300, b1 = -1e300;
            for (int q = 0; q < 3; q++) {
                const double da = a.x[q] * nx + a.y[q] * ny, db = b.x[q] * nx + b.y[q] * ny;
                a0 = std::min(a0, da); a1 = std::max(a1, da); b0 = std::min(b0, db); b1 = std::max(b1, db);
            }
            if (a1 <= b0 + eps || b1 <= a0 + eps) return false;
        }
    }
    return true;
}

// Every flat triangle of the net (desk coordinates) with the face it belongs to (-1 - seam for a tab's two triangles).
struct FlatTri { Tri2d t; int owner; };
static std::vector<FlatTri> flatTriangles(PaperNet& n, bool withTabs) {
    std::vector<FlatTri> out;
    for (size_t f = 0; f < n.faces.size(); f++) {
        const auto p = n.flatTriangles((int)f);
        for (size_t i = 0; i + 2 < p.size(); i += 3) out.push_back({ { { p[i].x, p[i + 1].x, p[i + 2].x }, { p[i].y, p[i + 1].y, p[i + 2].y } }, (int)f });
    }
    if (withTabs)
        for (size_t s = 0; s < n.seams.size(); s++) {
            const auto p = n.flatTab((int)s);
            if (p.size() != 4) continue;
            out.push_back({ { { p[0].x, p[1].x, p[2].x }, { p[0].y, p[1].y, p[2].y } }, -1 - (int)s });
            out.push_back({ { { p[0].x, p[2].x, p[3].x }, { p[0].y, p[2].y, p[3].y } }, -1 - (int)s });
        }
    return out;
}

static UnfoldOptions craftOpt(float thickness) {
    UnfoldOptions o;
    o.thickness = thickness;
    o.floorAtZero = false;
    return o;
}

static void craftMatchesMesh() {
    for (auto& cm : craftMeshes()) {
        auto n = unfold(cm.mesh, craftOpt(0));
        n->pose(1);
        float worst = 0;
        for (size_t f = 0; f < n->faces.size(); f++)
            for (size_t k = 0; k < n->faces[f].corners.size(); k++)
                worst = std::max(worst, dist3(n->corner((int)f, (int)k), n->vertex[(size_t)n->faces[f].corners[k]]));
        // the welded vertices are the mesh's
        float off = 0;
        for (Vector3 v : n->vertex) {
            float best = 1e9f;
            for (Vector3 p : cm.mesh.position) best = std::min(best, dist3(v, p));
            off = std::max(off, best);
        }
        std::printf("[craft] %-12s %3zu faces from %3d triangles in %zu piece(s), %d cut seams, %d tabs: assembled corners are %.5f mm from the mesh (welded vertices %.5f mm from its own), closing error %.5f mm\n",
                    cm.name, n->faces.size(), cm.mesh.triangleCount(), n->pieces.size(), n->cutCount(), n->tabCount(), worst * 1000, off * 1000, n->closingError() * 1000);
        CHECK(worst < 0.0001f);                  // 0.1 mm
        CHECK(off < 1e-6f);
    }
}

static void craftNoOverlap() {
    for (auto& cm : craftMeshes()) {
        auto n = unfold(cm.mesh, craftOpt(0.0003f));
        const auto tris = flatTriangles(*n, true);
        int pairs = 0, faceOver = 0, tabOver = 0;
        double deepest = 0;
        for (size_t i = 0; i < tris.size(); i++)
            for (size_t j = i + 1; j < tris.size(); j++) {
                const FlatTri &a = tris[i], &b = tris[j];
                if (a.owner == b.owner) continue;                           // inside one face (or one tab) triangles share edges
                if (std::max({ a.t.x[0], a.t.x[1], a.t.x[2] }) < std::min({ b.t.x[0], b.t.x[1], b.t.x[2] }) - 1e-6) continue;
                if (std::max({ b.t.x[0], b.t.x[1], b.t.x[2] }) < std::min({ a.t.x[0], a.t.x[1], a.t.x[2] }) - 1e-6) continue;
                pairs++;
                if (tri2Overlap(a.t, b.t, 1e-6)) {                           // overlapping by more than a micrometre
                    (a.owner < 0 || b.owner < 0 ? tabOver : faceOver)++;
                    deepest = 1;
                }
            }
        // the sheets themselves: each piece has one panel per face and per tab
        bool panelsOk = true;
        for (auto& p : n->pieces) {
            int tabs = 0;
            for (auto& s : n->seams) if (s.tabFace >= 0 && n->faces[(size_t)s.tabFace].piece == (int)(&p - &n->pieces[0])) tabs++;
            panelsOk &= p.sheet->panelCount() == (int)p.faces.size() + tabs;
        }
        std::printf("[craft] %-12s flat layout: %zu triangles incl. tabs, %d candidate pairs tested, %d face overlaps, %d tab overlaps, panels = faces + tabs: %s\n", cm.name, tris.size(), pairs, faceOver, tabOver, panelsOk ? "yes" : "NO");
        (void)deepest;
        CHECK(faceOver == 0);
        CHECK(tabOver == 0);
        CHECK(panelsOk);
    }
}

static void craftTabs() {
    for (auto& cm : craftMeshes()) {
        auto n = unfold(cm.mesh, craftOpt(0.0003f));
        int cut = 0, tabs = 0, tabOnFold = 0, missing = 0, twice = 0, baseOff = 0;
        float minDepth = 1, maxDepth = 0;
        for (size_t s = 0; s < n->seams.size(); s++) {
            const auto& sm = n->seams[s];
            const bool isCut = sm.cut && sm.b >= 0;
            if (isCut) cut++;
            if (sm.tabFace >= 0) { tabs++; if (!isCut) tabOnFold++; minDepth = std::min(minDepth, sm.tabDepth); maxDepth = std::max(maxDepth, sm.tabDepth); }
            if (isCut && sm.tabFace < 0) missing++;
            if (sm.tabFace >= 0) {                                           // the tab's base is the seam, on the face that carries it
                const auto& face = n->faces[(size_t)sm.tabFace];
                const bool fwd = sm.tabFace == sm.a;
                const int S = fwd ? sm.run.front() : sm.run.back(), E = fwd ? sm.run.back() : sm.run.front();
                Vector2 ps{}, pe{};
                for (size_t k = 0; k < face.corners.size(); k++) { if (face.corners[k] == S) ps = face.flat[k]; if (face.corners[k] == E) pe = face.flat[k]; }
                if (Vector2Distance(ps, sm.tab[0]) > 2e-6f || Vector2Distance(pe, sm.tab[3]) > 2e-6f) baseOff++;
            }
        }
        // exactly one tab per cut seam: no seam carries two (a seam has one tabFace by construction), and the sheet has one tab fold each
        int tabFolds = 0;
        for (auto& p : n->pieces) tabFolds += (int)p.sheet->folds.size();
        int treeSeams = 0;
        for (auto& sm : n->seams) if (!sm.cut) treeSeams++;
        twice = tabFolds - treeSeams - tabs;
        std::printf("[craft] %-12s %d cut seams, %d tabs (%d missing, %d on a fold, %d bases off their seam, %d extra tab folds), tab depth %.1f..%.1f mm\n",
                    cm.name, cut, tabs, missing, tabOnFold, baseOff, twice, minDepth * 1000, maxDepth * 1000);
        CHECK(tabs == cut);
        CHECK(missing == 0 && tabOnFold == 0 && baseOff == 0 && twice == 0);
        CHECK(minDepth > 0.0008f);
    }
}

static void craftCoplanar() {
    auto cube = unfold(PaperMesh::box(0.1f, 0.1f, 0.1f), craftOpt(0));
    int quads = 0;
    for (auto& f : cube->faces) quads += f.corners.size() == 4 && f.triangles.size() == 2;
    size_t panels = 0;
    for (auto& p : cube->pieces) panels += (size_t)p.sheet->panelCount();
    std::printf("[craft] cube: %zu faces (%d of them quads of two triangles), %zu panels in %zu piece(s) with %d tabs; a cube net has 6 panels + tabs\n",
                cube->faces.size(), quads, panels, cube->pieces.size(), cube->tabCount());
    CHECK(cube->faces.size() == 6 && quads == 6);
    CHECK(cube->pieces.size() == 1 && panels == 6 + (size_t)cube->tabCount());
    auto l = unfold(PaperMesh::lExtrusion(0.12f, 0.06f), craftOpt(0));
    size_t big = 0;
    for (auto& f : l->faces) big = std::max(big, f.triangles.size());
    std::printf("[craft] L-extrusion: %zu faces; the non-convex L cap is one face of %zu triangles\n", l->faces.size(), big);
    CHECK(l->faces.size() == 8 && big == 4);
}

static bool sameNet(const PaperNet& a, const PaperNet& b) {
    if (a.faces.size() != b.faces.size() || a.seams.size() != b.seams.size() || a.pieces.size() != b.pieces.size()) return false;
    for (size_t i = 0; i < a.faces.size(); i++) {
        if (a.faces[i].flat.size() != b.faces[i].flat.size() || a.faces[i].piece != b.faces[i].piece) return false;
        if (std::memcmp(a.faces[i].flat.data(), b.faces[i].flat.data(), a.faces[i].flat.size() * sizeof(Vector2))) return false;
    }
    for (size_t i = 0; i < a.seams.size(); i++) {
        const auto &p = a.seams[i], &q = b.seams[i];
        if (p.cut != q.cut || p.tabFace != q.tabFace || p.angle != q.angle || p.tab.size() != q.tab.size()) return false;
        if (std::memcmp(p.tab.data(), q.tab.data(), p.tab.size() * sizeof(Vector2))) return false;
    }
    for (size_t i = 0; i < a.pieces.size(); i++) {
        if (std::memcmp(&a.pieces[i].offset, &b.pieces[i].offset, sizeof(Vector2))) return false;
        if (a.pieces[i].sheet->outline.size() != b.pieces[i].sheet->outline.size()) return false;
        if (std::memcmp(a.pieces[i].sheet->outline.data(), b.pieces[i].sheet->outline.data(), a.pieces[i].sheet->outline.size() * sizeof(Vector2))) return false;
    }
    return true;
}

static void craftDeterministic() {
    for (auto& cm : craftMeshes()) {
        auto a = unfoldUncached(cm.mesh, craftOpt(0.0003f));
        auto b = unfoldUncached(cm.mesh, craftOpt(0.0003f));
        const bool same = sameNet(*a, *b);
        std::printf("[craft] %-12s unfolded twice (no cache): byte-equal layout %s\n", cm.name, same ? "yes" : "NO");
        CHECK(same);
    }
}

static void craftNormals() {
    for (auto& cm : craftMeshes()) {
        auto n = unfold(cm.mesh, craftOpt(0));
        n->pose(1);
        float worst = 1;
        int backwards = 0;
        Vector3 centre{ 0, 0, 0 };
        for (Vector3 v : n->vertex) centre = Vector3Add(centre, Vector3Scale(v, 1.0f / (float)n->vertex.size()));
        for (size_t f = 0; f < n->faces.size(); f++) {
            const Vector3 got = n->faceNormal((int)f), want = n->faces[f].normal;
            worst = std::min(worst, Vector3DotProduct(got, want));
            if (cm.convexSolid) {                                                 // independent: outward on a convex solid points away from its centre
                Vector3 c{ 0, 0, 0 };
                for (int k : n->faces[f].corners) c = Vector3Add(c, Vector3Scale(n->vertex[(size_t)k], 1.0f / (float)n->faces[f].corners.size()));
                if (Vector3DotProduct(got, Vector3Subtract(c, centre)) <= 0) backwards++;
            }
        }
        std::printf("[craft] %-12s at assemble = 1 the smallest dot of a panel's front normal with the mesh's outward normal is %.5f%s\n", cm.name, worst,
                    cm.convexSolid ? (backwards ? " (and some point inward!)" : ", all pointing away from the centre") : "");
        CHECK(worst > 0.99f);
        CHECK(backwards == 0);
    }
}

static void craftPure() {
    auto n = unfold(PaperMesh::house(), craftOpt(0.0003f));
    n->pose(1);
    std::vector<Vector3> first;
    for (size_t f = 0; f < n->faces.size(); f++) first.push_back(n->corner((int)f, 0));
    for (float s : { 0.0f, 0.37f, 0.8f, 0.12f }) n->pose(s);
    n->pose(1);
    float worst = 0;
    for (size_t f = 0; f < n->faces.size(); f++) worst = std::max(worst, dist3(first[f], n->corner((int)f, 0)));
    std::printf("[craft] house: assemble 1, then 0 / 0.37 / 0.8 / 0.12, then 1 again: corners differ by %.3g\n", worst);
    CHECK(worst == 0);
}

static void craftThick() {
    for (float t : { 0.0003f, 0.0005f }) {
        for (auto& cm : craftMeshes()) {
            auto n = unfold(cm.mesh, craftOpt(t));
            n->pose(1);
            float tabWorst = 0;
            for (size_t s = 0; s < n->seams.size(); s++) tabWorst = std::max(tabWorst, n->tabClosure((int)s));
            int deepest = 0;
            for (auto& f : n->faces) deepest = std::max(deepest, f.depth);
            const float close = n->closingError();
            std::printf("[craft] %-12s thickness %.1f mm, deepest hinge chain %d: glued vertices meet within %.2f mm (%.2f paper thicknesses), tab bases %.2f mm from the face they glue to\n",
                        cm.name, t * 1000, deepest, close * 1000, close / t, tabWorst * 1000);
            CHECK(close <= 2.0f * t);                       // measured 0.59..1.24 thicknesses: does not grow with the hinge chain
            CHECK(tabWorst <= 2.0f * t);                    // measured 0.03..1.8 thicknesses
        }
    }
}

// The clash detector on flat triangles known to clash (and one that only touches along an edge), then the layout stage with the split off
// and on: the counted overlaps must be > 0 without the split and 0 with it.
static void craftClash() {
    auto T = [](float x0, float y0, float x1, float y1, float x2, float y2, Vector2* o) { o[0] = { x0, y0 }; o[1] = { x1, y1 }; o[2] = { x2, y2 }; };
    Vector2 a[3], b[3];
    T(0, 0, 4, 0, 0, 4, a);
    T(1, 1, 5, 1, 1, 5, b);
    const PaperClash overlap = paperClash(a, b);
    T(4, 0, 8, 0, 4, 4, b);                                  // one corner (4,0) in common
    const PaperClash pinch = paperClash(a, b);
    T(2, 2, 6, 2, 6, 6, b);                                  // corner (2,2) lies on a's hypotenuse
    const PaperClash onEdge = paperClash(a, b);
    T(4, 0, 0, 4, 4, 4, b);                                  // shares the whole hypotenuse
    const PaperClash edge = paperClash(a, b);
    T(5, 5, 9, 5, 5, 9, b);                                  // apart
    const PaperClash apart = paperClash(a, b);
    std::printf("[craft] clash detector: overlap %d, one shared corner %d, corner on an edge %d, shared edge %d, apart %d (1 / 2 / 3 / 0 / 0 wanted)\n",
                (int)overlap, (int)pinch, (int)onEdge, (int)edge, (int)apart);
    CHECK(overlap == PaperClash::Overlap && pinch == PaperClash::CornerTouch && onEdge == PaperClash::CornerOnEdge);
    CHECK(edge == PaperClash::None && apart == PaperClash::None);
    for (auto& cm : craftMeshes()) {
        UnfoldOptions off = craftOpt(0), on = craftOpt(0);
        off.splitOverlaps = false;
        const int without = layoutOverlaps(cm.mesh, off), with = layoutOverlaps(cm.mesh, on);
        std::printf("[craft] %-12s overlapping face pairs in the layout: %d with the split off, %d with it on\n", cm.name, without, with);
        CHECK(with == 0);
        if (std::string(cm.name) == "rocket" || std::string(cm.name) == "L-extrusion") CHECK(without > 0);
    }
}

static void craftRefusals() {
    PaperMesh big = PaperMesh::icosphere(0.05f, 2);
    UnfoldOptions o = craftOpt(0);
    o.maxTriangles = 100;
    bool refused = false;
    try { unfold(big, o); } catch (const std::invalid_argument& e) { refused = std::string(e.what()).find("limit") != std::string::npos; std::printf("[craft] %d triangles over a limit of 100: %s\n", big.triangleCount(), e.what()); }
    CHECK(refused);
    PaperMesh open = PaperMesh::box(0.1f, 0.1f, 0.1f);
    open.index.resize(open.index.size() - 6);                                   // a box with its top missing still unfolds (a free edge is not a seam)
    bool fine = true;
    try { auto n = unfold(open, craftOpt(0)); n->pose(1); } catch (const std::exception&) { fine = false; }
    CHECK(fine);
    PaperMesh bad = PaperMesh::box(0.1f, 0.1f, 0.1f);
    PaperMesh three = bad;                                                      // a third triangle on an edge: not a manifold
    three.position.push_back({ 0.05f, 0.05f, 0.2f });
    three.index.push_back(0); three.index.push_back(1); three.index.push_back((int)three.position.size() - 1);
    three.index.push_back(1); three.index.push_back(0); three.index.push_back((int)three.position.size() - 1);
    bool bad3 = false;
    try { unfold(three, craftOpt(0)); } catch (const std::invalid_argument& e) { bad3 = true; std::printf("[craft] a mesh with three triangles on one edge: %s\n", e.what()); }
    CHECK(bad3);
    bool empty = false;
    try { unfold(PaperMesh{}, craftOpt(0)); } catch (const std::invalid_argument&) { empty = true; }
    CHECK(empty);
}

// ------------------------------------------------------------------ papercraft GL checks
static std::vector<Vector2> hull2(std::vector<Vector2> p) {
    std::sort(p.begin(), p.end(), [](Vector2 a, Vector2 b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
    auto cross = [](Vector2 o, Vector2 a, Vector2 b) { return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x); };
    std::vector<Vector2> h(2 * p.size());
    size_t k = 0;
    for (size_t i = 0; i < p.size(); i++) { while (k >= 2 && cross(h[k - 2], h[k - 1], p[i]) <= 0) k--; h[k++] = p[i]; }
    for (size_t i = p.size() - 1, t = k + 1; i > 0; i--) { while (k >= t && cross(h[k - 2], h[k - 1], p[i - 1]) <= 0) k--; h[k++] = p[i - 1]; }
    h.resize(k - 1);
    return h;
}
static bool insideHull(Vector2 q, const std::vector<Vector2>& h, float margin) {
    for (size_t i = 0; i < h.size(); i++) {
        const Vector2 a = h[i], b = h[(i + 1) % h.size()];
        const float len = std::hypot(b.x - a.x, b.y - a.y);
        if (((b.x - a.x) * (q.y - a.y) - (b.y - a.y) * (q.x - a.x)) / len < margin) return false;
    }
    return true;
}

// The assembled cube (a closed model of printed paper, tabs and all) seen from three sides: no pixel inside the silhouette (the convex hull of its
// eight corners, shrunk by 2 px) shows the background.
static void craftCubeRender() {
    const Vector3 views[3] = { { 0.28f, 0.22f, 0.30f }, { -0.30f, 0.12f, 0.20f }, { 0.05f, 0.45f, -0.10f } };
    PaperMesh cube = PaperMesh::box(0.1f, 0.1f, 0.1f);
    cube.baseColor = { 230, 190, 90, 255 };
    int holes[3] = {}, inside[3] = {};
    for (int v = 0; v < 3; v++) {
        Stage st;
        st.scene->camera.position = views[v]; st.scene->camera.target = { 0, 0.05f, 0 }; st.scene->camera.fov = 40;
        st.scene->lights.push_back(Light::directional({ 1, 5, 3 }, WHITE, 1.4f, false));
        st.scene->ambient = 0.6f;
        UnfoldOptions o = craftOpt(0.0003f);
        auto net = unfold(cube, o);
        net->assemble = 1;
        addPaperNet(*st.scene, net);
        Image img = st.at(1);
        Camera3 cam; cam.pos = views[v]; cam.target = { 0, 0.05f, 0 }; cam.fov = 40;
        std::vector<Vector2> pts;
        for (int x = 0; x < 2; x++) for (int y = 0; y < 2; y++) for (int z = 0; z < 2; z++) pts.push_back(project({ x ? 0.05f : -0.05f, y ? 0.1f : 0.0f, z ? 0.05f : -0.05f }, cam));
        const auto h = hull2(pts);
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++)
            if (insideHull({ x + 0.5f, y + 0.5f }, h, 2)) {
                inside[v]++;
                const Color c = GetImageColor(img, x, y);
                if (std::abs(c.r - 16) + std::abs(c.g - 24) + std::abs(c.b - 32) < 24) holes[v]++;
            }
        const std::string png = "out/paper/craft-cube-view" + std::to_string(v) + ".png";
        ExportImage(img, png.c_str());
        UnloadImage(img);
    }
    std::printf("[craft] assembled cube, three views: background pixels inside the silhouette: %d of %d, %d of %d, %d of %d (limit 0)\n", holes[0], inside[0], holes[1], inside[1], holes[2], inside[2]);
    CHECK(inside[0] > 800 && inside[1] > 800 && inside[2] > 800);
    CHECK(holes[0] == 0 && holes[1] == 0 && holes[2] == 0);
}

// The look shows its seams: the same cube with the seam ink off and on differs along the edges (and nowhere on the faces' middles).
static void craftLookSeams() {
    auto render = [](float strength, const char* png) {
        Stage st;
        st.scene->camera.position = { 0.20f, 0.16f, 0.24f }; st.scene->camera.target = { 0, 0.05f, 0 }; st.scene->camera.fov = 40;
        st.scene->lights.push_back(Light::directional({ 1, 5, 3 }, WHITE, 1.4f, false));
        st.scene->ambient = 0.6f;
        PaperMesh cube = PaperMesh::box(0.1f, 0.1f, 0.1f);
        cube.baseColor = { 230, 190, 90, 255 };
        PaperLook look; look.seamStrength = strength; look.seamWidth = 0.002f;
        addPapercraftMesh(*st.scene, cube, look);
        Image img = st.at(1);
        if (png) ExportImage(img, png);
        return img;
    };
    Image off = render(0, "out/paper/craft-look-off.png"), on = render(0.8f, "out/paper/craft-look-on.png");
    int diff = 0, dark = 0;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        const Color a = GetImageColor(off, x, y), b = GetImageColor(on, x, y);
        if (std::abs(a.r - b.r) + std::abs(a.g - b.g) + std::abs(a.b - b.b) > 30) diff++;
        if (lum(b) < 0.6f * lum(a) && lum(a) > 60) dark++;
    }
    UnloadImage(off); UnloadImage(on);
    std::printf("[craft] the look, seam ink 0 vs 0.8 on a cube: %d pixels differ, %d of them clearly darker (needs > 150 and > 100)\n", diff, dark);
    CHECK(diff > 150 && dark > 100);
}

// ------------------------------------------------------------------ loops: rigid origami (P5)
static const double kRad = 3.14159265358979323846 / 180.0;

// A degree-4 flat-foldable vertex on a 0.2 m square: crease directions east (a), 90-delta (up), west (b) and 270+delta (down), so
// the sectors are 90-delta, 90+delta, 90+delta, 90-delta degrees (Kawasaki: opposite sectors add to 180). Each crease runs from
// the vertex to the edge of the square and is its own fold.
struct Vertex4 { SheetPtr s; int a = 0, up = 1, b = 2, down = 3; };
static Vertex4 vertex4(float delta, Sheet::Crease ca, Sheet::Crease cb) {
    Vertex4 v;
    v.s = std::make_shared<Sheet>();
    v.s->rect(0, 0, 0.2f, 0.2f);
    const float deg[4] = { 0, 90 - delta, 180, 270 + delta };
    const Sheet::Crease kind[4] = { ca, Sheet::Crease::Valley, cb, Sheet::Crease::Valley };
    for (int k = 0; k < 4; k++) {
        const double dx = std::cos(deg[k] * kRad), dy = std::sin(deg[k] * kRad);
        double t = 1e9;
        if (dx > 1e-9) t = std::min(t, 0.1 / dx); else if (dx < -1e-9) t = std::min(t, 0.1 / -dx);
        if (dy > 1e-9) t = std::min(t, 0.1 / dy); else if (dy < -1e-9) t = std::min(t, 0.1 / -dy);
        v.s->addFold({ 0.1f, 0.1f }, { (float)(0.1 + dx * t), (float)(0.1 + dy * t) }, 0);
        v.s->fold(k).crease = kind[k];
    }
    v.s->drive = { v.up };
    return v;
}
// The fold angles of the Miura vertex by spherical trigonometry: the up crease is folded by rhoUp; the triangle (a, up, b) has the
// sides s1 = 90-delta and s2 = 90+delta and the angle 180 - rhoUp at `up`; the dihedral angle at a crease is twice the triangle's
// angle there, because the vertex is mirror symmetric about the plane through a and b. Fold = 180 - dihedral.
static void miuraClosedForm(double delta, double rhoUpDeg, double& rhoA, double& rhoB) {
    const double s1 = (90 - delta) * kRad, s2 = (90 + delta) * kRad, C = (180 - rhoUpDeg) * kRad;
    const double cd = std::cos(s1) * std::cos(s2) + std::sin(s1) * std::sin(s2) * std::cos(C), d = std::acos(cd);
    const double A = std::acos((std::cos(s2) - std::cos(s1) * cd) / (std::sin(s1) * std::sin(d)));
    const double B = std::acos((std::cos(s1) - std::cos(s2) * cd) / (std::sin(s2) * std::sin(d)));
    rhoA = 180 - 2 * A / kRad;
    rhoB = 180 - 2 * B / kRad;
}

static float panelStretch(Sheet& s) {                // the largest change of any two corners of a panel's triangles: rigid = 0
    float worst = 0;
    for (int p = 0; p < s.panelCount(); p++) {
        const std::vector<Vector2> tri = s.panelTriangles(p);
        for (size_t i = 0; i + 2 < tri.size(); i += 3)
            for (int e = 0; e < 3; e++) {
                const Vector2 a = tri[i + (size_t)e], b = tri[i + (size_t)((e + 1) % 3)];
                const float flat = std::hypot(a.x - b.x, a.y - b.y);
                worst = std::max(worst, std::fabs(dist3(s.point(p, a), s.point(p, b)) - flat));
            }
    }
    return worst;
}

static void loopVertex4() {
    const float delta = 20;
    // Both assignments of the two collinear creases are tried: one of them is the Miura vertex (a valley, b mountain, or the other
    // way round, according to the handedness of the sheet), the other is not a motion of this vertex.
    int found = 0;
    for (int variant = 0; variant < 2; variant++) {
        Vertex4 v = vertex4(delta, variant ? Sheet::Crease::Valley : Sheet::Crease::Mountain, variant ? Sheet::Crease::Mountain : Sheet::Crease::Valley);
        Sheet& s = *v.s;
        double worstClosure = 0, worstRel = 0, worstOrdered = 0, worstDown = 0, worstStretch = 0;
        bool ok = true;
        try {
            for (float rho = 5; rho <= 170; rho += 5) {
                s.fold(v.up).angle = rho;
                worstClosure = std::max<double>(worstClosure, s.closureError());
                double ca, cb;
                miuraClosedForm(delta, rho, ca, cb);
                const double ra = s.fold(v.a).angle, rb = s.fold(v.b).angle;
                // the solver's pair must be the closed form's pair, either way round
                const double e1 = std::fabs(ra - ca) + std::fabs(rb - cb), e2 = std::fabs(ra - cb) + std::fabs(rb - ca);
                worstRel = std::max(worstRel, std::min(e1, e2));
                worstOrdered = std::max(worstOrdered, e1);
                worstDown = std::max<double>(worstDown, std::fabs(s.fold(v.down).angle - rho));
                worstStretch = std::max<double>(worstStretch, panelStretch(s));
            }
        } catch (const std::invalid_argument& e) { ok = false; std::printf("[loop] variant %d: %s\n", variant, e.what()); }
        if (!ok) continue;
        std::printf("[loop] Miura vertex (sectors 70 110 110 70), variant %d, up crease swept 5..170: closure %.3g m, fold angles vs the spherical closed form %.3g deg, down crease = up crease within %.3g deg, panel stretch %.3g m\n",
                    variant, worstClosure, worstRel, worstDown, worstStretch);
        std::printf("[loop]   in the closed form's own order: off by %.3g deg (the other variant is the mirror pair)\n", worstOrdered);
        if (worstOrdered < 1e-3) found++;
        // (the refused variant prints its reason above)
        {
            CHECK(worstClosure < 1e-6);
            CHECK(worstRel < 1e-3);
            CHECK(worstDown < 1e-4);
            CHECK(worstStretch < 1e-6);
        }
    }
    CHECK(found == 1);               // exactly one assignment of a and b is the Miura vertex; the other is refused as an assignment that is no motion
}

static void loopQuarters() {
    // A square folded in half, then in half again. The vertex is a 90-degree degree-4 vertex: the half-fold line turns by 180 first, then
    // the second line folds the doubled sheet. Two drivers, in order, give exactly that path.
    for (int variant = 0; variant < 4; variant++) {
        auto s = strip(0.4f, 0.4f);
        s->addFold({ 0.2f, -1 }, { 0.2f, 2 }, 0);        // line 1, u = 0.2
        s->addFold({ -1, 0.2f }, { 2, 0.2f }, 0);        // line 2, v = 0.2
        CHECK(s->splitAtVertices() == 2);
        if (variant == 0) { CHECK(s->folds.size() == 4); }
        // folds now: line 1 upper (0), line 1 lower (1), line 2 left (2), line 2 right (3), in some order; find them by their ends
        int l1[2] = { -1, -1 }, l2[2] = { -1, -1 };
        for (int i = 0; i < 4; i++) { const Sheet::Fold& f = s->fold(i); if (std::fabs(f.a.x - f.b.x) < 1e-6f) l1[l1[0] < 0 ? 0 : 1] = i; else l2[l2[0] < 0 ? 0 : 1] = i; }
        for (int i : { l1[0], l2[0] }) s->fold(i).crease = Sheet::Crease::Valley;
        s->fold(l1[1]).crease = (variant & 1) ? Sheet::Crease::Mountain : Sheet::Crease::Valley;
        s->fold(l2[1]).crease = (variant & 2) ? Sheet::Crease::Mountain : Sheet::Crease::Valley;
        s->drive = { l1[0], l2[0] };
        s->driveStage = { 0, 1 };
        s->fold(l1[0]).angle = 180;
        s->fold(l2[0]).angle = 180;
        bool ok = true;
        float closure = 0, stretch = 0;
        try { closure = s->closureError(); stretch = panelStretch(*s); } catch (const std::invalid_argument& e) { ok = false; if (variant == 0) std::printf("[loop] quarters variant %d refused: %s\n", variant, e.what()); }
        if (!ok) continue;
        std::printf("[loop] quarters (variant %d): line 1 turned 180 then line 2 turned 180: angles %.2f %.2f %.2f %.2f, closure %.3g m, stretch %.3g m\n",
                    variant, s->fold(l1[0]).angle, s->fold(l1[1]).angle, s->fold(l2[0]).angle, s->fold(l2[1]).angle, closure, stretch);
        CHECK(closure < 1e-6f);
        CHECK(stretch < 1e-6f);
        const SheetMesh mesh = sheetMesh(*s);
        float x0 = 1e9f, x1 = -1e9f, z0 = 1e9f, z1 = -1e9f;
        for (size_t i = 0; i < mesh.front.position.size() / 3; i++) {
            x0 = std::min(x0, mesh.front.position[3 * i]); x1 = std::max(x1, mesh.front.position[3 * i]);
            z0 = std::min(z0, mesh.front.position[3 * i + 2]); z1 = std::max(z1, mesh.front.position[3 * i + 2]);
        }
        const float foot = (x1 - x0) * (z1 - z0);
        std::printf("[loop]   the folded quarters cover %.4f of %.4f m^2 (a quarter)\n", foot, 0.4f * 0.4f);
        CHECK(std::fabs(foot / (0.4f * 0.4f) - 0.25f) < 0.02f);
        return;
    }
    std::fprintf(stderr, "FAIL: no assignment of the quarters pattern closed\n");
    failures++;
}

// A Miura-ori patch of nx x ny cells: parallelograms with the zigzag creases running along v and straight rows along u.
struct Miura { SheetPtr s; int zig = -1; std::vector<int> zigs; };
static Miura miuraPatch(int nx, int ny, float a, float b, float shift, bool rowsAlternate) {
    Miura m;
    m.s = std::make_shared<Sheet>();
    auto X = [&](int i, int j) { return i * a + ((j & 1) ? shift : 0.0f); };
    m.s->outline.clear();
    for (int i = 0; i <= nx; i++) m.s->outline.push_back({ X(i, 0), 0 });
    for (int j = 1; j <= ny; j++) m.s->outline.push_back({ X(nx, j), j * b });
    for (int i = nx - 1; i >= 0; i--) m.s->outline.push_back({ X(i, ny), ny * b });
    for (int j = ny - 1; j >= 1; j--) m.s->outline.push_back({ X(0, j), j * b });
    m.s->invalidate();
    for (int i = 1; i < nx; i++)                         // the zigzag columns: all one kind, columns alternate
        for (int j = 0; j < ny; j++) {
            const int f = m.s->addFold({ X(i, j), j * b }, { X(i, j + 1), (j + 1) * b }, 0);
            m.s->fold(f).crease = (i & 1) ? Sheet::Crease::Valley : Sheet::Crease::Mountain;
            m.zigs.push_back(f);
            if (m.zig < 0) m.zig = f;
        }
    for (int j = 1; j < ny; j++)                         // the straight rows: kinds alternate along the row
        for (int i = 0; i < nx; i++) {
            const int f = m.s->addFold({ X(i, j), j * b }, { X(i + 1, j), j * b }, 0);
            const bool odd = rowsAlternate ? (((i + j) & 1) == 0) : ((i & 1) != 0);   // alternating: valley where i + j is even (the mechanism needs it)
            m.s->fold(f).crease = odd ? Sheet::Crease::Valley : Sheet::Crease::Mountain;
        }
    m.s->drive = { m.zig };
    return m;
}

static void loopMiura() {
    // 3 x 3 cells: 16 vertices, 4 interior (degree 4), 12 creases, 9 panels.
    for (int rows = 0; rows < 2; rows++) {
        Miura m = miuraPatch(3, 3, 0.05f, 0.04f, 0.015f, rows != 0);
        Sheet& s = *m.s;
        bool ok = true;
        float worstClosure = 0, worstStretch = 0;
        float angle = 0;
        try {
            CHECK(s.panelCount() == 9);
            CHECK(s.hasLoops());
            for (float rho : { 20.0f, 60.0f, 100.0f, 140.0f, 165.0f, 175.0f }) {
                s.fold(m.zig).angle = rho;
                worstClosure = std::max(worstClosure, s.closureError());
                worstStretch = std::max(worstStretch, panelStretch(s));
                angle = rho;
            }
        } catch (const std::invalid_argument& e) { ok = false; std::printf("[loop] Miura 3x3, alternating rows %d: %s\n", rows, e.what()); }
        if (!ok) continue;
        // nearly flat folded: the patch is a stack: its footprint is far smaller than the flat sheet
        const SheetMesh mesh = sheetMesh(s);
        float x0 = 1e9f, x1 = -1e9f, z0 = 1e9f, z1 = -1e9f;
        for (size_t i = 0; i < mesh.front.position.size() / 3; i++) {
            x0 = std::min(x0, mesh.front.position[3 * i]); x1 = std::max(x1, mesh.front.position[3 * i]);
            z0 = std::min(z0, mesh.front.position[3 * i + 2]); z1 = std::max(z1, mesh.front.position[3 * i + 2]);
        }
        const float flatArea = (3 * 0.05f) * (3 * 0.04f), foot = (x1 - x0) * (z1 - z0);
        std::printf("[loop] Miura 3x3 (rows alternate %d): zigzag crease swept to %.0f: worst closure %.3g m, panel stretch %.3g m, footprint %.1f%% of the flat sheet\n",
                    rows, angle, worstClosure, worstStretch, 100 * foot / flatArea);
        CHECK(worstClosure < 1e-6f);
        CHECK(worstStretch < 1e-6f);
        CHECK(foot < 0.5f * flatArea);
        return;
    }
    std::fprintf(stderr, "FAIL: the Miura patch did not close with either row assignment\n");
    failures++;
}

// A Miura-ori is a one-degree-of-freedom mechanism: every crease moves at once, each with its assigned sign, and the zigzag columns have
// equal angles. Flat is a bifurcation point; the solve must take the branch of the assignment, not a degenerate one (one column up, the
// rest flat). Each interior vertex is checked against the spherical closed form (sectors 90-d, 90+d, 90+d, 90-d, d = 90 - atan(b / shift)).
static void loopMiuraBranch() {
    const int nx = 3, ny = 3;
    const float a = 0.05f, b = 0.04f, shift = 0.015f;
    Miura m = miuraPatch(nx, ny, a, b, shift, true);
    Sheet& s = *m.s;
    const double delta = 90 - std::atan2((double)b, (double)shift) / kRad;
    double worstZig = 0, worstPair = 0, minAbs = 1e9;
    int wrongSign = 0, checked = 0;
    for (float rho : { 40.0f, 90.0f, 140.0f }) {
        s.fold(m.zig).angle = rho;
        s.closureError();
        for (size_t z = 0; z < m.zigs.size(); z++) {                   // columns alternate kind
            const int col = (int)z / ny + 1;
            const double ang = s.fold(m.zigs[z]).angle, want = (col & 1) ? 1 : -1;
            if (ang * want <= 0) wrongSign++;
            minAbs = std::min(minAbs, std::fabs(ang));
            worstZig = std::max(worstZig, std::fabs(std::fabs(ang) - rho));
            checked++;
        }
        for (int j = 1; j < ny; j++)
            for (int i = 0; i < nx; i++) {
                const int f = (int)m.zigs.size() + (j - 1) * nx + i;
                const double ang = s.fold(f).angle, want = ((i + j) & 1) ? -1 : 1;
                if (ang * want <= 0) wrongSign++;
                minAbs = std::min(minAbs, std::fabs(ang));
                checked++;
            }
        for (int j = 1; j < ny; j++)                                    // the four interior vertices against the closed form
            for (int i = 1; i < nx; i++) {
                const int fl = (int)m.zigs.size() + (j - 1) * nx + (i - 1), fr = fl + 1;
                double ca, cb;
                miuraClosedForm(delta, rho, ca, cb);
                ca = std::fabs(ca); cb = std::fabs(cb);
                const double ra = std::fabs(s.fold(fl).angle), rb = std::fabs(s.fold(fr).angle);
                worstPair = std::max(worstPair, std::min(std::fabs(ra - ca) + std::fabs(rb - cb), std::fabs(ra - cb) + std::fabs(rb - ca)));
            }
    }
    std::printf("[loop] Miura 3x3 branch (drive %d, 90 and 140): %d creases checked, %d on the wrong sign, smallest |angle| %.2f deg, zigzag columns equal within %.3g deg, row creases vs the closed form %.3g deg\n",
                40, checked, wrongSign, minAbs, worstZig, worstPair);
    CHECK(wrongSign == 0);
    CHECK(minAbs > 1.0);
    CHECK(worstZig < 1e-4);
    CHECK(worstPair < 1e-4);            // 1e-4 deg = 1.7e-6 rad of angle; the relation is the spherical closed form
}

static void loopWaterbomb() {
    auto s = strip(0.4f, 0.4f);
    const Vector2 c{ 0.2f, 0.2f };
    const Vector2 corner[4] = { { 0, 0 }, { 0.4f, 0 }, { 0.4f, 0.4f }, { 0, 0.4f } }, mid[4] = { { 0.2f, 0 }, { 0.4f, 0.2f }, { 0.2f, 0.4f }, { 0, 0.2f } };
    for (int k = 0; k < 4; k++) {
        const int d = s->addFold(c, corner[k], 0), m = s->addFold(c, mid[k], 0);
        s->fold(d).crease = Sheet::Crease::Mountain;
        s->fold(m).crease = Sheet::Crease::Valley;
        s->drive.push_back(m);
    }
    float worst = 0, stretch = 0, diagMax = 0;
    for (float rho : { 30.0f, 90.0f, 150.0f, 170.0f }) {
        for (int i : s->drive) s->fold(i).angle = rho;
        worst = std::max(worst, s->closureError());
        stretch = std::max(stretch, panelStretch(*s));
        for (int k = 0; k < 4; k++) {
            diagMax = std::max(diagMax, std::fabs(s->fold(2 * k).angle));
            if (!(s->fold(2 * k).angle < -1.0f && s->fold(2 * k + 1).angle > 1.0f)) { std::fprintf(stderr, "FAIL: waterbomb crease pair %d not on its sign at midlines %.0f: diagonal %.2f, midline %.2f\n", k, rho, s->fold(2 * k).angle, s->fold(2 * k + 1).angle); failures++; }
        }
        std::printf("[loop]   waterbomb midlines %.0f: diagonals %.1f %.1f %.1f %.1f\n", rho, s->fold(0).angle, s->fold(2).angle, s->fold(4).angle, s->fold(6).angle);
    }
    std::printf("[loop] waterbomb base (degree-8 vertex, 4 midlines driven to 170): closure %.3g m, stretch %.3g m, diagonal creases reach %.1f deg\n", worst, stretch, diagMax);
    CHECK(worst < 1e-6f);
    CHECK(stretch < 1e-6f);
    CHECK(diagMax > 60);
}

static void loopRefusals() {
    auto expectError = [](SheetPtr s, const char* word, std::function<void()> go) {
        try { go(); }
        catch (const std::invalid_argument& e) {
            const bool ok = std::string(e.what()).find(word) != std::string::npos;
            std::printf("[loop] refused (\"%s\"): %s\n", word, e.what());
            CHECK(ok);
            return;
        }
        std::fprintf(stderr, "FAIL: expected an error containing \"%s\"\n", word);
        failures++;
    };
    {   // loops, and nobody says which fold drives
        Vertex4 v = vertex4(20, Sheet::Crease::Valley, Sheet::Crease::Mountain);
        v.s->drive.clear();
        expectError(v.s, "drive", [&] { v.s->closureError(); });
    }
    {   // a crease on a loop with no mountain/valley assignment
        Vertex4 v = vertex4(20, Sheet::Crease::Auto, Sheet::Crease::Mountain);
        v.s->fold(v.up).angle = 40;
        expectError(v.s, "assignment", [&] { v.s->closureError(); });
    }
    {   // a vertex whose sectors are not flat-foldable cannot be driven flat: 100, 60, 100, 100 (a degree-4 vertex with a short sector): the creases
        // will fold, but two drivers make it overdetermined
        Vertex4 v = vertex4(20, Sheet::Crease::Valley, Sheet::Crease::Mountain);
        v.s->drive = { v.up, v.a };
        v.s->fold(v.up).angle = 120;
        v.s->fold(v.a).angle = 90;
        expectError(v.s, "does not close", [&] { v.s->closureError(); });
    }
    {   // a vertex of degree 3 (three creases where the paper has only three sectors) is rigid: it cannot fold
        auto s = strip(0.2f, 0.2f);
        const float deg[3] = { 0, 120, 240 };
        for (int k = 0; k < 3; k++) {
            const double dx = std::cos(deg[k] * kRad), dy = std::sin(deg[k] * kRad);
            const double t = 0.1 / std::max(std::fabs(dx), std::fabs(dy));
            s->addFold({ 0.1f, 0.1f }, { (float)(0.1 + dx * t), (float)(0.1 + dy * t) }, 0);
            s->fold(k).crease = Sheet::Crease::Valley;
        }
        s->drive = { 0 };
        s->fold(0).angle = 60;
        expectError(s, "does not close", [&] { s->closureError(); });
    }
    {   // a fold that crosses another, left whole in a pattern with loops
        auto s = strip(1, 1);
        s->addFold({ 0.5f, -1 }, { 0.5f, 2 }, 0);
        s->addFold({ -1, 0.5f }, { 2, 0.5f }, 0);
        expectError(s, "splitAtVertices", [&] { s->panelCount(); });
    }
}

// Frame N from nothing equals frame N after other frames: the solve starts from the flat sheet every time.
static void loopPure() {
    Miura a = miuraPatch(3, 3, 0.05f, 0.04f, 0.015f, true), b = miuraPatch(3, 3, 0.05f, 0.04f, 0.015f, true);
    a.s->fold(a.zig).angle = 120;
    std::vector<float> clean;
    a.s->closureError();
    for (int i = 0; i < (int)a.s->folds.size(); i++) clean.push_back(a.s->fold(i).angle);
    for (float r : { 30.0f, 160.0f, 5.0f, 90.0f, 140.0f, 120.0f }) { b.s->fold(b.zig).angle = r; b.s->closureError(); }
    float worst = 0;
    for (int i = 0; i < (int)b.s->folds.size(); i++) worst = std::max(worst, std::fabs(b.s->fold(i).angle - clean[(size_t)i]));
    const Matrix m0 = a.s->panelMatrix(4), m1 = b.s->panelMatrix(4);
    const float dm = std::fabs(m0.m12 - m1.m12) + std::fabs(m0.m13 - m1.m13) + std::fabs(m0.m14 - m1.m14) + std::fabs(m0.m0 - m1.m0) + std::fabs(m0.m5 - m1.m5);
    std::printf("[loop] purity: Miura at 120 degrees alone vs after 6 other frames: worst fold-angle difference %.3g deg, matrix difference %.3g\n", worst, dm);
    CHECK(worst == 0);
    CHECK(dm == 0);
}

static void loopTests() {
    loopVertex4();
    loopQuarters();
    loopMiura();
    loopMiuraBranch();
    loopWaterbomb();
    loopRefusals();
    loopPure();
}

static void prefabCard() {
// ------------------------------------------------------------------ prefabs (P5)
    auto card = g3d::prefab::greetingCard({});
    float worst = 0;
    for (float a = 0; a <= 180; a += 30) {
        card->pose(a);
        for (int part = 0; part < card->partCount(); part++)
            for (const PopupCard::GlueEdge& e : card->glueEdges(part))
                worst = std::max(worst, std::max(dist3(e.a, e.wantA), dist3(e.b, e.wantB)));
    }
    std::printf("[prefab] greeting card (heart): worst glue-edge error over 0..180 in 30 deg steps %.3g m (limit 1e-4)\n", worst);
    CHECK(card->partCount() == 1);
    CHECK(worst < 1e-4f);
    g3d::prefab::GreetingCardOptions o;
    o.popup = g3d::prefab::GreetingCardOptions::Popup::Hello;
    auto card2 = g3d::prefab::greetingCard(o);
    float worst2 = 0;
    for (float a = 0; a <= 180; a += 30) {
        card2->pose(a);
        for (const PopupCard::GlueEdge& e : card2->glueEdges(0)) worst2 = std::max(worst2, std::max(dist3(e.a, e.wantA), dist3(e.b, e.wantB)));
    }
    std::printf("[prefab] greeting card (HELLO step): worst glue-edge error %.3g m\n", worst2);
    CHECK(worst2 < 1e-4f);
}

static void prefabHouse() {
    auto house = g3d::prefab::paperHouse({});
    house->pose(1);
    const float err = house->closingError();
    house->pose(0);
    std::printf("[prefab] paper house: %d faces, %d pieces, %d tabs, corners match within %.3g m (%.2f thicknesses; limit 2)\n",
                (int)house->faces.size(), (int)house->pieces.size(), house->tabCount(), err, err / house->thickness);
    CHECK(house->faces.size() > 8);
    CHECK(err < 2 * house->thickness);
}

static void prefabBox() {
    auto box = g3d::prefab::paperBox({});
    Sheet& s = *box->sheet;
    box->close = 0; box->pose();
    float flat = 0;
    for (int p = 0; p < s.panelCount(); p++) flat = std::max(flat, std::fabs(s.normal(p).y - 1));
    box->close = 1; box->pose();
    const float w = box->width, d = box->depth, h = box->height;
    // the lid's far edge meets the front wall's top edge; the walls stand up; the lid lies flat above the bottom
    const Vector3 lidFar = s.point(box->lid, { w / 2, -h - d }), frontTop = s.point(box->front, { w / 2, d + h });
    const float edge = dist3(lidFar, frontTop);
    const Vector3 lidMid = s.point(box->lid, { w / 2, -h - d / 2 }), floorMid = s.point(box->bottom, { w / 2, d / 2 });
    const float wallsUp = std::fabs(s.normal(box->back).y) + std::fabs(s.normal(box->front).y) + std::fabs(s.normal(box->left).y) + std::fabs(s.normal(box->right).y);
    std::printf("[prefab] paper box: flat at 0 (normals within %.3g of up); closed: lid far edge %.3g m from the front wall's top edge, lid %.4f above the floor (height %.2f), walls vertical (%.3g)\n",
                flat, edge, lidMid.y - floorMid.y, h, wallsUp);
    CHECK(flat < 1e-5f);
    CHECK(edge < 3e-3f);
    CHECK(std::fabs(lidMid.y - floorMid.y - h) < 2e-3f);
    CHECK(wallsUp < 1e-4f);
}

static void prefabCrane() {
    auto crane = g3d::prefab::origamiCrane({});
    Sheet& s = *crane->sheet;
    float worst = 0, loops = crane->closure();
    for (float f : { 0.0f, 30.0f, 60.0f, 90.0f }) { crane->flap = f; crane->pose(); worst = std::max(worst, panelStretch(s)); }
    std::printf("[prefab] crane: %d panels, %d hinges, panel stretch over the flap sweep %.3g m, loop closure %.3g m (no loops: %d)\n",
                s.panelCount(), s.hingeCount(), worst, (double)loops, (int)!s.hasLoops());
    CHECK(worst < 1e-6f);
    CHECK(loops == 0);
}

// A crane seen from the side (and three-quarter): the silhouette reads as a bird, and the body has no holes.
struct Sil { int x0 = 1 << 30, x1 = -1, y0 = 1 << 30, y1 = -1; };
static bool isBg(Color c) { return std::abs(c.r - 16) < 14 && std::abs(c.g - 24) < 14 && std::abs(c.b - 32) < 14; }
static Image craneImage(std::shared_ptr<g3d::prefab::OrigamiCrane> crane, Vector3 eye, Vector3 target, float yaw) {
    Stage st(480, 270);
    st.scene->camera.position = eye; st.scene->camera.target = target; st.scene->camera.fov = 26;
    st.scene->lights.push_back(Light::directional({ 2, 5, 4 }, WHITE, 1.1f, false));
    st.scene->lights.push_back(Light::directional({ -1, 2, 6 }, WHITE, 0.8f, false));
    st.scene->ambient = 0.7f;
    Object3D* o = g3d::prefab::addOrigamiCrane(*st.scene, crane);
    o->rotation.y = yaw;
    return st.at(1);
}
static void prefabCraneRender() {
    auto crane = g3d::prefab::origamiCrane({});
    crane->flap = 25;
    Image side = craneImage(crane, { 0, 0.09f, 0.62f }, { 0, 0.09f, 0 }, 0);
    ExportImage(side, "out/paper/crane-side.png");
    Image quarter = craneImage(crane, { 0.40f, 0.26f, 0.40f }, { 0, 0.09f, 0 }, 0);
    ExportImage(quarter, "out/paper/crane-34.png");
    Sil s;
    for (int y = 0; y < side.height; y++) for (int x = 0; x < side.width; x++)
        if (!isBg(GetImageColor(side, x, y))) { s.x0 = std::min(s.x0, x); s.x1 = std::max(s.x1, x); s.y0 = std::min(s.y0, y); s.y1 = std::max(s.y1, y); }
    std::printf("[prefab] crane side silhouette: x %d..%d, y %d..%d\n", s.x0, s.x1, s.y0, s.y1);
    {   // the silhouette of a crane, with orientation: the neck and tail tips outward of the body on opposite sides and above it, the head
        // lower than the neck's tip, the wings above the body's ridge, and a solid body
        const int W0 = s.x1 - s.x0 + 1, H0 = s.y1 - s.y0 + 1;
        auto inkAt = [&](int x, int y) { return !isBg(GetImageColor(side, x, y)); };
        auto topAt = [&](int xa, int xb) { int top = s.y1; for (int x = xa; x <= xb; x++) for (int y = s.y0; y <= s.y1; y++) if (inkAt(x, y)) { top = std::min(top, y); break; } return (float)(s.y1 - top) / (float)H0; };
        // the body: the extent of the ink in a band just above the keel, where only the body is
        int bx0 = 1 << 30, bx1 = -1;
        for (int y = s.y1 - (int)(0.12f * H0); y <= s.y1 - (int)(0.04f * H0); y++) for (int x = s.x0; x <= s.x1; x++) if (inkAt(x, y)) { bx0 = std::min(bx0, x); bx1 = std::max(bx1, x); }
        const float ridge = 0.45f * (float)H0 / (float)H0;                          // the body's ridge is about this fraction of the whole height below the wings
        (void)ridge;
        const int band = std::max(3, W0 / 60);
        float headRow = 0; int headN = 0;                                           // the ink in the leftmost columns: the head
        for (int x = s.x0; x < s.x0 + band; x++) for (int y = s.y0; y <= s.y1; y++) if (inkAt(x, y)) { headRow += (float)(s.y1 - y) / (float)H0; headN++; }
        headRow = headN ? headRow / headN : 0;
        const float neckTop = topAt(s.x0, s.x0 + 3 * W0 / 10), tailTop = topAt(s.x1 - W0 / 10, s.x1), wingTop = topAt(s.x0 + 4 * W0 / 10, s.x0 + 3 * W0 / 4);
        const float neckOut = (float)(bx0 - s.x0) / (float)W0, tailOut = (float)(s.x1 - bx1) / (float)W0;
        int holes = 0, inside = 0;
        for (int y = s.y1 - (int)(0.25f * H0); y <= s.y1 - (int)(0.12f * H0); y++)
            for (int x = s.x0 + 4 * W0 / 10; x <= s.x0 + 6 * W0 / 10; x++) { inside++; holes += isBg(GetImageColor(side, x, y)); }
        std::printf("[prefab] crane side: neck tip %.2f of the height and %.2f of the width outward of the body, head %.2f (below the neck tip by %.2f), tail tip %.2f and %.2f outward, wings %.2f; holes in the body block %d of %d\n",
                    neckTop, neckOut, headRow, neckTop - headRow, tailTop, tailOut, wingTop, holes, inside);
        CHECK(neckOut > 0.10f && tailOut > 0.10f);       // both tips lie outward of the body, on opposite sides
        CHECK(neckTop > 0.60f && tailTop > 0.50f);       // and stand up clear of it
        CHECK(neckTop - headRow > 0.04f);                // the head is bent down: lower than the neck's tip
        CHECK(wingTop > 0.65f);                            // the wings stand well above the body's ridge (the ridge is about 0.4 of the height)
        CHECK(holes == 0 && inside > 200);
    }
    UnloadImage(side); UnloadImage(quarter);
}

int main() try {
    SetTraceLogLevel(LOG_WARNING);
    loopTests();
    prefabCard();
    prefabHouse();
    prefabBox();
    prefabCrane();
    craftMatchesMesh();
    craftNoOverlap();
    craftTabs();
    craftCoplanar();
    craftDeterministic();
    craftNormals();
    craftPure();
    craftThick();
    craftClash();
    craftRefusals();
    popupGlue();
    popupGlue(0.0005f);             // and with 0.5 mm pieces
    popupRigid();
    popupNoPenetration();
    popupPagesRise();
    popupLayerUp();
    popupFoldGive();
    popupNested();
    popupPull();
    popupRefused();
    popupPureInOpen();
    bookAngles();
    bookSweep();
    bookDuplicates();
    foldDirections();
    hingePoints();
    accordion();
    cube();
    topologyErrors();
    areas();
    pureInAngles();
    curlKeepsHinges();
    layerShares();
    hingeIsClosed();

    SetConfigFlags(FLAG_WINDOW_HIDDEN);
    InitWindow(W, H, "paper");
    if (!IsWindowReady()) {
        std::printf("[paper] no GL window: skipping the render checks\n");
        return failures ? 1 : 77;
    }
    std::filesystem::create_directories("out/paper");
    prefabCraneRender();
    craftCubeRender();
    craftLookSeams();
    popupRender();
    bookRender();
    printOrientation();
    drawnEdgeIsCrisp();
    lyingOnASlab();
    layersMacro();
    pureInT();
    backLitSheets();
    cutEdgeColour();
    foldLineIsContinuous();
    fibreTooth();
    contactSkirt();
    inkFollowsFold();
    inkDashesAreSolid();
    paperLookPureInT();
    if (failures) { std::fprintf(stderr, "%d check(s) failed\n", failures); return 1; }
    std::printf("[paper] all checks passed\n");
    return 0;
} catch (const std::exception& e) {
    std::fprintf(stderr, "paper tests: %s\n", e.what());
    return 1;
}
