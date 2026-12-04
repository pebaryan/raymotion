// spritestack_render_tests.cpp -- g3d::SpriteStack, the GL half. A sprite stack must draw as a
// solid: no background showing inside a tower's side-on silhouette (and the old arrangement,
// a few horizontal slices far apart, shown to fail the same check), a stepped tower's side
// silhouette follows its slices' outline, the rim texels of each slice show as the wall (red
// ring slices make a red side, a stripe pattern shows as stripes), the roof is the top slice,
// the stack casts a shadow on the ground, a rotated tower is still solid, and the pop-in is a
// pure function of t. Needs an OpenGL 3.3 context; skips with 77 when there is none (label "gl").
#include "rmtn/raymotion.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

using namespace rmtn;
using namespace rmtn::g3d;
using g3d::Camera;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

static const int W = 480, H = 270;

static Image frame(Comp& c, int t) {
    Canvas canvas;
    canvas.load(c.w, c.h, 1);
    presentFrame(c, t, canvas);
    Image image = LoadImageFromTexture(canvas.output().texture);
    ImageFlipVertical(&image);
    canvas.unload();
    return image;
}

// A stage: orthographic camera at `pos` looking at `target`, `orthoHeight` metres tall, one sun,
// the stack added with `obj` returned so a test can move it.
struct Stage {
    Comp comp;
    std::shared_ptr<Scene> scene = std::make_shared<Scene>();
    Object3D* obj = nullptr;
    Stage(SpriteStackPtr st, Vector3 pos, Vector3 target, float orthoHeight, Vector3 sunFrom = { 2, 5, 3 }, float sunPower = 1.2f, Vector3 up = { 0, 1, 0 }) {
        comp.w = W; comp.h = H; comp.fps = 30; comp.duration = 400; comp.background = mkColor(0x101820);
        scene->camera.orthographic = true;
        scene->camera.orthoHeight = orthoHeight;
        scene->camera.position = pos;
        scene->camera.target = target;
        scene->camera.upVector = up;
        auto sun = Light::directional(sunFrom, WHITE, sunPower, true);
        sun.shadowExtent = 14;
        scene->lights.push_back(sun);
        scene->ambient = 0.35f;
        if (st) obj = scene->add(st);
        addRoot(comp.roots, 0, 400)->fn = draw(scene);
    }
    Image at(int t) { return frame(comp, t); }
};

static bool isBg(Color c) { return std::abs(c.r - 16) < 14 && std::abs(c.g - 24) < 14 && std::abs(c.b - 32) < 14; }
static float luma(Color c) { return 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b; }

static SpriteStackPtr tower(int slices, int tw, int td, Vector3 size, std::function<void(int, int, SpriteSlice&)> paint) {
    auto st = std::make_shared<SpriteStack>();
    st->slices = slices; st->texW = tw; st->texD = td; st->size = size;
    st->paint = std::move(paint);
    return st;
}
static Color grey() { return mkColor(0xc8c8c8); }

// Background pixels inside the middle of a tower's silhouette: columns [cx - halfW, cx + halfW],
// rows [y0, y1]. A solid tower has none.
static int holes(const Image& img, int cx, int halfW, int y0, int y1) {
    int n = 0;
    for (int y = y0; y <= y1; y++)
        for (int x = cx - halfW; x <= cx + halfW; x++) n += isBg(GetImageColor(img, x, y));
    return n;
}

// The old arrangement: the same stack drawn from its horizontal slices alone.
static GeometryPtr horizontalOnly(const SpriteStack& s) {
    const SpriteMeshData d = spriteStackMesh(s, {});
    auto pos = std::make_shared<std::vector<float>>(), nrm = std::make_shared<std::vector<float>>(), uv = std::make_shared<std::vector<float>>();
    for (size_t t = 0; t < d.position.size() / 9; t++) {
        if (d.normal[t * 9 + 1] < 0.5f) continue;
        pos->insert(pos->end(), d.position.begin() + t * 9, d.position.begin() + t * 9 + 9);
        nrm->insert(nrm->end(), d.normal.begin() + t * 9, d.normal.begin() + t * 9 + 9);
        uv->insert(uv->end(), d.uv.begin() + t * 6, d.uv.begin() + t * 6 + 6);
    }
    return std::make_shared<Geometry>([pos, nrm, uv] {
        Mesh m{};
        m.vertexCount = (int)(pos->size() / 3);
        m.triangleCount = m.vertexCount / 3;
        m.vertices = (float*)MemAlloc((unsigned)(pos->size() * sizeof(float)));
        m.normals = (float*)MemAlloc((unsigned)(nrm->size() * sizeof(float)));
        m.texcoords = (float*)MemAlloc((unsigned)(uv->size() * sizeof(float)));
        std::copy(pos->begin(), pos->end(), m.vertices);
        std::copy(nrm->begin(), nrm->end(), m.normals);
        std::copy(uv->begin(), uv->end(), m.texcoords);
        UploadMesh(&m, false);
        return m;
    });
}

int main() try {
    SetTraceLogLevel(LOG_WARNING);
    SetConfigFlags(FLAG_WINDOW_HIDDEN);
    InitWindow(W, H, "spritestack render");
    if (!IsWindowReady()) return 77;
    const float PPM = H / 9.0f;                                  // pixels per metre at orthoHeight 9

    // --- 1. A 2 x 8 x 2 m tower, 64 slices: solid side-on, at a grazing angle, and turned.
    {
        auto fillGrey = [](int, int, SpriteSlice& s) { s.fill(grey()); };
        int holeSide = 0, holeGraze = 0, holeTurned = 0, holeOld = 0, holeOldSide = 0;
        {   // side-on, level with the tower's middle
            Stage s(tower(64, 16, 16, { 2, 8, 2 }, fillGrey), { 0, 4, 10 }, { 0, 4, 0 }, 9);
            Image img = s.at(10);
            holeSide = holes(img, W / 2, (int)(0.8f * PPM), (int)(H / 2 - 3.2f * PPM), (int)(H / 2 + 3.2f * PPM));
            const Color mid = GetImageColor(img, W / 2, H / 2);
            CHECK(!isBg(mid) && luma(mid) > 60);
            UnloadImage(img);
        }
        {   // 8 degrees above the horizon
            const float e = 8 * DEG2RAD;
            Stage s(tower(64, 16, 16, { 2, 8, 2 }, fillGrey), { 0, 4 + 10 * std::sin(e), 10 * std::cos(e) }, { 0, 4, 0 }, 9);
            Image img = s.at(10);
            holeGraze = holes(img, W / 2, (int)(0.8f * PPM), (int)(H / 2 - 3.2f * PPM), (int)(H / 2 + 3.2f * PPM));
            UnloadImage(img);
        }
        {   // turned 30 degrees about its own axis, 8 degrees up: still solid
            const float e = 8 * DEG2RAD;
            Stage s(tower(64, 16, 16, { 2, 8, 2 }, fillGrey), { 0, 4 + 10 * std::sin(e), 10 * std::cos(e) }, { 0, 4, 0 }, 9);
            s.obj->rotation = { 0, 30, 0 };
            Image img = s.at(10);
            holeTurned = holes(img, W / 2, (int)(0.7f * PPM), (int)(H / 2 - 3.2f * PPM), (int)(H / 2 + 3.2f * PPM));
            UnloadImage(img);
        }
        {   // the old arrangement: 12 horizontal slices over the height, at the grazing angle and side-on
            const float e = 8 * DEG2RAD;
            for (int pass = 0; pass < 2; pass++) {
                const float el = pass == 0 ? e : 0.f;
                auto st = tower(12, 16, 16, { 2, 8, 2 }, fillGrey);
                Stage s(st, { 0, 4 + 10 * std::sin(el), 10 * std::cos(el) }, { 0, 4, 0 }, 9);
                s.obj->children[0]->geometry = horizontalOnly(*st);
                Image img = s.at(10);
                const int n = holes(img, W / 2, (int)(0.8f * PPM), (int)(H / 2 - 3.2f * PPM), (int)(H / 2 + 3.2f * PPM));
                (pass == 0 ? holeOld : holeOldSide) = n;
                UnloadImage(img);
            }
        }
        const int area = (int)(1.6f * PPM) * (int)(6.4f * PPM);
        std::printf("[spritestack-render] background pixels inside the tower's middle (of %d): side-on %d, 8 deg %d, turned 30 deg %d; old 12 slices: 8 deg %d, side-on %d\n",
                    area, holeSide, holeGraze, holeTurned, holeOld, holeOldSide);
        CHECK(holeSide <= 12 && holeGraze <= 12 && holeTurned <= 12);
        CHECK(holeOld > area / 2 && holeOldSide > area / 2);                  // the check does fail on the old spacing
    }

    // --- 2. A stepped tower: 4 m wide for the lower half, 2 m wide above. The side silhouette is that outline.
    {
        auto step = [](int i, int, SpriteSlice& s) { if (i < 32) s.fill(grey()); else s.rect(8, 0, 24, 16, grey()); };
        Stage s(tower(64, 32, 16, { 4, 8, 2 }, step), { 0, 4, 10 }, { 0, 4, 0 }, 9);
        Image img = s.at(10);
        auto widthAt = [&](float yMetres) {                                   // leftmost to rightmost tower pixel in that row
            const int y = (int)(H / 2 - (yMetres - 4) * PPM);
            int a = -1, b = -1;
            for (int x = 0; x < W; x++) if (!isBg(GetImageColor(img, x, y))) { if (a < 0) a = x; b = x; }
            return a < 0 ? 0 : b - a + 1;
        };
        const int lower = widthAt(2.0f), upper = widthAt(6.0f);
        int stepRow = -1;                                                     // the row where the width drops
        for (int y = H - 1; y > 0 && stepRow < 0; y--) {
            int a = -1, b = -1;
            for (int x = 0; x < W; x++) if (!isBg(GetImageColor(img, x, y))) { if (a < 0) a = x; b = x; }
            if (a >= 0 && b - a + 1 < (int)(3 * PPM)) stepRow = y;
        }
        const float stepAt = 4 + (H / 2 - stepRow) / PPM;
        std::printf("[spritestack-render] stepped tower silhouette: lower %d px (expect %d), upper %d px (expect %d), step at y = %.2f m (expect 4.00)\n",
                    lower, (int)(4 * PPM), upper, (int)(2 * PPM), stepAt);
        CHECK(std::abs(lower - (int)(4 * PPM)) <= 3 && std::abs(upper - (int)(2 * PPM)) <= 3);
        CHECK(std::fabs(stepAt - 4.0f) < 0.25f);
        UnloadImage(img);
    }

    // --- 3. The wall is each slice's rim. Red ring, yellow stripes along x, blue roof.
    {
        const Color red = mkColor(0xd02020), yellow = mkColor(0xe0c020), blue = mkColor(0x2040d0);
        auto art = [=](int i, int n, SpriteSlice& s) {
            if (i == n - 1) { s.fill(blue); return; }                          // the roof
            s.fill(grey());
            s.frame(0, 0, s.w, s.d, 1, red);                                   // the wall, 1 texel thick
            for (int x = 1; x < s.w - 1; x += 2) { s.set(x, s.d - 1, yellow); } // stripes on the +z face
        };
        Stage s(tower(48, 16, 16, { 2, 6, 2 }, art), { 0, 3, 10 }, { 0, 3, 0 }, 7, { 1, 4, 6 }, 1.6f);
        Image side = s.at(10);
        const float ppm = H / 7.0f;
        int stripeFlips = 0, redPx = 0, yellowPx = 0, greyPx = 0;
        const int y = H / 2;
        Color prev = GetImageColor(side, W / 2 - (int)ppm + 3, y);
        for (int x = W / 2 - (int)ppm + 3; x < W / 2 + (int)ppm - 3; x++) {
            const Color c = GetImageColor(side, x, y);
            const bool isY = c.r > 120 && c.g > 100 && c.b < 100, isR = c.r > 90 && c.g < 70;
            yellowPx += isY; redPx += isR;
            greyPx += (std::abs(c.r - c.g) < 20 && std::abs(c.g - c.b) < 25 && luma(c) > 50);
            const bool pY = prev.r > 120 && prev.g > 100 && prev.b < 100;
            if (isY != pY) stripeFlips++;
            prev = c;
        }
        std::printf("[spritestack-render] side face row: %d yellow, %d red, %d grey pixels, %d stripe changes (16 texels across 2 m)\n",
                    yellowPx, redPx, greyPx, stripeFlips);
        CHECK(greyPx == 0);                                                   // the interior fill never shows on the wall
        CHECK(yellowPx > 20 && redPx > 20 && stripeFlips >= 12);              // alternating wall texels
        UnloadImage(side);

        Stage top(tower(48, 16, 16, { 2, 6, 2 }, art), { 0, 12, 0 }, { 0, 0, 0 }, 3.5f, { 1, 4, 6 }, 1.6f, { 0, 0, -1 });
        Image roof = top.at(10);
        const Color c = GetImageColor(roof, W / 2, H / 2);
        std::printf("[spritestack-render] roof seen from above: rgb %d %d %d (blue slice on top)\n", c.r, c.g, c.b);
        CHECK(c.b > 90 && c.b > c.r + 40 && c.b > c.g + 30);
        UnloadImage(roof);
    }

    // --- 4. It casts a shadow. A 1 x 4 x 1 tower, a low sun at +x: the ground at -x is in shade.
    {
        auto lightness = [&](bool cast) {
            auto st = tower(32, 8, 8, { 1, 4, 1 }, [](int, int, SpriteSlice& s) { s.fill(grey()); });
            st->material.castShadow = cast;
            Stage s(st, { -3, 20, 0 }, { -3, 0, 0 }, 14, { 4, 1.5f, 0 }, 2.0f, { 0, 0, -1 });
            g3d::Material ground; ground.color = grey(); ground.castShadow = false;
            s.scene->add(Geometry::plane(30, 30), ground);
            Image img = s.at(10);
            const float ppm = H / 14.0f;
            auto groundAt = [&](float x) { return luma(GetImageColor(img, W / 2 + (int)((x + 3) * ppm), H / 2)); };
            if (std::getenv("SS_DUMP")) ExportImage(img, cast ? "out/ss-shadow-on.png" : "out/ss-shadow-off.png");
            const float shaded = groundAt(-4), lit = groundAt(3);
            UnloadImage(img);
            return std::make_pair(shaded, lit);
        };
        const auto [shaded, lit] = lightness(true);
        const auto [shadedOff, litOff] = lightness(false);
        std::printf("[spritestack-render] ground luma behind the tower / in the sun: casting %.0f / %.0f, not casting %.0f / %.0f\n", shaded, lit, shadedOff, litOff);
        CHECK(lit > 90 && shaded < 0.6f * lit);
        CHECK(shadedOff > 0.85f * litOff);                                   // the check fails without the shadow
    }

    // --- 5. Pop-in is a pure function of t: frame 40 drawn first, drawn after other frames, equal pixel for pixel.
    {
        auto make = [] {
            auto st = tower(40, 8, 8, { 2, 6, 2 }, [](int i, int, SpriteSlice& s) { s.fill(i % 2 ? grey() : mkColor(0x909090)); });
            st->popIn = true; st->popStart = 10; st->popStagger = 2; st->popDur = 10; st->popScale = 0.5f;
            st->up = [](int t, SpriteStack& self) { self.slice(5).offset = { 0.2f * std::sin(t * 0.2f), 0 }; };
            return std::make_unique<Stage>(st, Vector3{ 3, 6, 9 }, Vector3{ 0, 3, 0 }, 8);
        };
        auto a = make();
        Image direct = a->at(40);
        auto b = make();
        Image early = b->at(15), late = b->at(150);
        Image again = b->at(40), back = b->at(40);
        int diff = 0, diffBack = 0, diffEarly = 0;
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                const Color p = GetImageColor(direct, x, y), q = GetImageColor(again, x, y), r = GetImageColor(back, x, y), e = GetImageColor(early, x, y);
                diff += (p.r != q.r || p.g != q.g || p.b != q.b);
                diffBack += (p.r != r.r || p.g != r.g || p.b != r.b);
                diffEarly += (p.r != e.r || p.g != e.g || p.b != e.b);
            }
        // The tower grows: its top row is higher at frame 150 than at frame 15.
        auto topRow = [&](const Image& img) { for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) if (!isBg(GetImageColor(img, x, y))) return y; return H; };
        const int t15 = topRow(early), t40 = topRow(direct), t150 = topRow(late);
        std::printf("[spritestack-render] pop-in: frame 40 direct vs after frames 15, 150: %d pixels differ (and %d on a repeat); top row at frame 15/40/150: %d/%d/%d; frame 15 vs 40 differ in %d\n",
                    diff, diffBack, t15, t40, t150, diffEarly);
        CHECK(diff == 0 && diffBack == 0);
        CHECK(t15 > t40 && t40 > t150);                                      // frame 15 shows less of the tower than 40, 40 less than 150
        CHECK(diffEarly > 200);
        UnloadImage(direct); UnloadImage(early); UnloadImage(late); UnloadImage(again); UnloadImage(back);
    }

    // --- 6. A stack that is still rising has no slits below its front. Slices that are scaled down
    // (popScale 0.55) leave ledges; seen from above, an open ledge shows a dark sliver of the inside. One
    // flat colour, so on a wall every pixel is the same lit grey: below the roof, in the middle of the
    // +z face, anything darker than 85% of the median is a slit (or background).
    {
        auto st = tower(48, 8, 8, { 2, 6, 2 }, [](int, int, SpriteSlice& s) { s.fill(grey()); });
        st->popIn = true; st->popStart = 10; st->popStagger = 2; st->popDur = 10; st->popScale = 0.55f;
        Stage stage(st, Vector3{ 4, 6, 12 }, Vector3{ 0, 3, 0 }, 8);
        const float PPM = H / 8.f;
        const int base = (int)(H / 2 + 3 * PPM) - 12;
        int worst = 0, total = 0, frames = 0;
        for (int t = 30; t <= 90; t += 4) {
            Image img = stage.at(t);
            int top = H;
            for (int y = 0; y < H && top == H; y++) for (int x = W / 2 - 4; x <= W / 2 + 4; x++) if (!isBg(GetImageColor(img, x, y))) { top = y; break; }
            const int y0 = top + (int)(0.9f * PPM), x0 = W / 2 - (int)(0.45f * PPM), x1 = W / 2 + (int)(0.45f * PPM);
            std::vector<float> l;
            for (int y = y0; y <= base; y++) for (int x = x0; x <= x1; x++) l.push_back(luma(GetImageColor(img, x, y)));
            int n = 0;
            if (!l.empty()) {
                std::vector<float> s = l; std::nth_element(s.begin(), s.begin() + s.size() / 2, s.end());
                for (float v : l) n += v < 0.85f * s[s.size() / 2];
            }
            worst = std::max(worst, n); total += n; frames++;
            UnloadImage(img);
        }
        std::printf("[spritestack-render] mid-pop (frames 30..90, popScale 0.55): slit/background pixels below the rising front: worst frame %d, total %d over %d frames\n", worst, total, frames);
        CHECK(worst == 0);
    }

    shutdownGraphics();
    CloseWindow();
    if (failures) { std::fprintf(stderr, "[spritestack-render] %d failures\n", failures); return 1; }
    std::printf("[spritestack-render] all passed\n");
    return 0;
} catch (const std::exception& e) {
    std::fprintf(stderr, "uncaught: %s\n", e.what());
    return 2;
}
