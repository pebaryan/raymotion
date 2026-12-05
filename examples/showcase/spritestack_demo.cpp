// spritestack_demo.cpp -- "spritestack-demo": the engine showcase for g3d::SpriteStack, a whole
// city built from stacked slices. Every building, lamp, tree and car is one SpriteStack: N
// horizontal slices of art painted by code (the rim of each slice is the wall, so windows show
// from every side), drawn as one solid that stands on the ground, casts and receives shadows
// and turns with nothing tipped over. Chapters (one continuous shot): ONE tower rising slice by
// slice beside the very slice pictures it is made of; the camera pulling back to the whole city
// of stacks; night, with lit windows, lamps lighting the street and the camera dropping to
// street level; then the API end card. Every number on screen is computed from the city layout
// or the scene's stacks at draw time (docs/sprite-stack-city-brief.md).
//   raymotion render spritestack-demo
#include "rmtn/raymotion.hpp"
#include "procgen.hpp"

#include <raymath.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace rmtn {
namespace {

constexpr int W = 1920, H = 1080, FPS = 30, TOTAL = 720;          // 24 s
constexpr double END_S = TOTAL / 30.0;

// Film times (seconds); picture, sound and labels all read these.
constexpr double END_CARD_S = 20.5;
constexpr double DUSK_S = 14.0, NIGHT_S = 15.0;                   // variant 1 (some windows lit), then 2 (more)

const Color INK = mkColor(0xf2f4ff), SUB = mkColor(0xb4bfcc), AMBER = mkColor(0xffd27a), TEAL = mkColor(0x3ad6c5);
const Color SCRIM = Color{ 12, 16, 22, 255 };
Font bold() { return fonts::ui(true); }
Font regular() { return fonts::ui(false); }

float sm(double t, double a, double b) {
    const double u = std::clamp((t - a) / (b - a), 0.0, 1.0);
    return (float)(u * u * (3 - 2 * u));
}
float rampS(double s, double a, double b) { return (float)std::clamp((s - a) / (b - a), 0.0, 1.0); }
Ctx faded(const Ctx& cx, float a) { Ctx c = cx; c.a *= std::clamp(a, 0.f, 1.f); return c; }

// Deterministic value noise.
float vnoise(float x, uint64_t seed) {
    const int xi = (int)std::floor(x);
    const float f = x - xi;
    auto h = [&](int i) { return rnd01(seed, (uint64_t)(i & 0xffffff)); };
    const float u = f * f * (3 - 2 * f);
    return h(xi) + (h(xi + 1) - h(xi)) * u;
}

// ---------------------------------------------------------------- the city layout (the spec; every label reads this)
// h in metres; lit = windows lit at night; kind: 0 office, 1 brick, 2 glass, 3 stepped; tier: 0 the hero, 1 core, 2 ring.
struct Block { float x, z, w, d, h; uint64_t seed; int lit; int kind; int tier; };
constexpr float SLICE_M = 0.125f;       // metres of height per slice: the texel pitch on the walls is 0.1 m
constexpr float TEXEL_M = 0.1f;
constexpr int MAX_SLICES = 256;
constexpr float K_ROAD = 3.4f, RING_ROAD = 10.6f;          // road width; the ring roads sit at +-RING_ROAD
constexpr float PLAN_M = 44.f;                              // the paved plan: PLAN_M x PLAN_M metres
constexpr float CELL = 3.2f;                                // a lot's pitch

// The plan: two roads cross at the origin (the avenue along z, the cross street along x), a ring road
// circles the core at +-RING_ROAD, and a ring of low-rise stacks stands outside it. The hero is core[0].
const std::vector<Block>& city() {
    static const std::vector<Block> v = [] {
        std::vector<Block> o = {
            {  3.65f,  3.65f, 2.8f, 2.8f, 10.5f,  71, 1, 2, 0 },                                      // the hero: 84 slices
            {  6.85f,  3.65f, 2.7f, 2.9f,  7.0f,  41, 1, 1, 1 }, {  3.65f,  6.85f, 2.9f, 2.7f,  6.0f,  53, 0, 2, 1 },
            {  6.85f,  6.85f, 2.8f, 2.8f, 12.0f,  83, 1, 3, 1 },
            { -3.65f,  3.65f, 2.8f, 2.8f, 14.0f,  23, 1, 2, 1 }, { -6.85f,  3.65f, 2.7f, 2.9f,  9.0f,  11, 1, 0, 1 },
            { -3.65f,  6.85f, 2.9f, 2.7f,  8.0f,  67, 0, 1, 1 }, { -6.85f,  6.85f, 2.8f, 2.8f, 18.0f, 103, 1, 3, 1 },
            {  3.65f, -3.65f, 2.8f, 2.8f, 22.0f, 113, 1, 0, 1 }, {  6.85f, -3.65f, 2.9f, 2.7f, 16.0f,  97, 1, 2, 1 },
            {  3.65f, -6.85f, 2.7f, 2.9f, 11.0f, 109, 0, 1, 1 }, {  6.85f, -6.85f, 2.8f, 2.8f, 26.0f,  37, 1, 0, 1 },
            { -3.65f, -3.65f, 2.8f, 2.8f, 19.0f, 131, 1, 1, 1 }, { -6.85f, -3.65f, 2.7f, 2.9f, 13.0f, 139, 1, 2, 1 },
            { -3.65f, -6.85f, 2.9f, 2.7f,  9.0f, 149, 0, 0, 1 }, { -6.85f, -6.85f, 2.8f, 2.8f, 15.0f, 157, 1, 3, 1 },
        };
        const float A[8] = { -17.0f, -13.8f, -6.85f, -3.65f, 3.65f, 6.85f, 13.8f, 17.0f };
        const int kinds[4] = { 1, 2, 1, 0 };
        for (int ix = 0; ix < 8; ix++) for (int iz = 0; iz < 8; iz++) {
            if (std::fabs(A[ix]) < 7.f && std::fabs(A[iz]) < 7.f) continue;     // the core is already placed
            const uint64_t seed = 500 + ix * 8 + iz;
            o.push_back({ A[ix], A[iz], 2.5f + 0.4f * (float)rnd01(seed, 2), 2.5f + 0.4f * (float)rnd01(seed, 3), 3.6f + 2.8f * (float)rnd01(seed, 1),
                          seed, rnd01(seed, 4) < 0.7 ? 1 : 0, kinds[seed % 4], 2 });
        }
        return o;
    }();
    return v;
}

// Street furniture, all sprite stacks too: (plan x, plan z, yaw deg, scale, seed, kind) — kind: 0 lamp, 1 tree, 2 bus stop, 3 kiosk.
// The first eight are the lamps; the first seven of those carry a point light at night (the scene has eight lights, one is the sun).
struct Prop { float x, z, yaw, s; uint64_t seed; int kind; };
const std::vector<Prop>& props() {
    static const std::vector<Prop> v = {
        { -1.95f, 14.5f, 90, 1.0f, 201, 0 }, {  1.95f,  7.8f, 90, 1.0f, 202, 0 }, { -1.95f,  4.4f, 90, 1.0f, 203, 0 },
        {  1.95f, -4.4f, 90, 1.0f, 204, 0 }, { -1.95f, -7.8f, 90, 1.0f, 205, 0 }, {  1.95f, -14.5f, 90, 1.0f, 206, 0 },
        {  4.4f, -1.95f,  0, 1.0f, 207, 0 }, { -4.4f,  1.95f,  0, 1.0f, 208, 0 },
        {  8.8f, -5.2f,  45, 1.2f, 211, 1 }, { -8.8f,  5.2f, -30, 1.1f, 212, 1 }, {  5.2f,  8.8f, 20, 1.3f, 213, 1 },
        { -5.2f, -8.8f, -60, 1.0f, 214, 1 }, {  8.8f,  5.5f,  0, 1.1f, 215, 1 }, { -8.8f, -5.5f, 90, 1.2f, 216, 1 },
        { -6.0f,  1.95f,  0, 1.0f, 221, 2 }, {  6.0f, -1.95f, 180, 1.0f, 222, 2 },
        {  8.8f,  2.9f, 270, 0.9f, 231, 3 }, { -8.8f, -2.9f,  90, 1.0f, 232, 3 },
    };
    return v;
}
constexpr int LAMPS = 8, LAMP_LIGHTS = 7;
struct Car { int lane; float off, speed, len, wid; uint64_t seed; Color body; };  // drives the avenue
const std::vector<Car>& cars() {
    static const std::vector<Car> v = {
        { 0,  0.0f, 0.55f, 2.6f, 1.0f, 301, mkColor(0xc0452f) },
        { 1,  9.0f, 0.55f, 2.6f, 1.0f, 302, mkColor(0x3f6fb5) },
        { 0, 17.0f, 0.40f, 3.4f, 1.1f, 303, mkColor(0xd8a13a) },   // a longer van
        { 1, 24.0f, 0.62f, 2.4f, 0.9f, 304, mkColor(0x7fae6a) },
        { 0, 31.0f, 0.50f, 2.6f, 1.0f, 305, mkColor(0x9a86c8) },
    };
    return v;
}
constexpr float AVENUE_NEAR = 18.0f, AVENUE_FAR = -20.0f, LANE_M = 0.85f;

int slicesFor(float hM) { return std::clamp((int)std::lround(hM / SLICE_M), 4, MAX_SLICES); }
int texelsFor(float m) { return std::clamp((int)std::lround(m / TEXEL_M), 4, 64); }

// ---------------------------------------------------------------- slice art
// A slice is the building cut at one height, seen from above. Its rim is the wall, so the
// windows are painted on the rim texels; the inside is never seen from outside except on the
// top slice of a tier (the roof). Variant 0 is day; 1 is dusk and 2 is night, with the windows of
// a lit block lit in a growing share.
using Painter = std::function<void(int, int, g3d::SpriteSlice&)>;

float litShare(int variant) { return variant == 1 ? 0.22f : variant == 2 ? 0.5f : 0.f; }
Color lit(float k) { return mixC(mkColor(0xe9a24a), mkColor(0xffe6a0), k); }

// The footprint of slice i of a tower (a stepped tower has three tiers) and whether it is a tier's roof.
struct Geom { int x0, z0, x1, z1; bool top; };
Geom towerGeom(const Block& b, int i, int n, int w, int d) {
    int inset = 0;
    bool top = i == n - 1;
    if (b.kind == 3) {
        const int t1 = (int)std::ceil(0.4f * n), t2 = (int)std::ceil(0.72f * n);
        if (i < t1) { inset = 0; top = i == t1 - 1; }
        else if (i < t2) { inset = std::max(2, w / 8); top = i == t2 - 1; }
        else { inset = std::max(4, w / 4); top = i == n - 1; }
    }
    return { inset, inset, w - inset, d - inset, top };
}
int pitchOf(const Block& b) { return b.kind == 1 ? 8 : 12; }
int storeyOf(const Block& b) { return b.kind == 1 ? 20 : 24; }
// One window is a (floor, face, group) of rim texels; whether it is lit is a hash of that key, so every
// slice of the window agrees. The painter and the gauge both use this.
bool windowOn(const Block& b, int face, int floorIdx, int group, float share) {
    return share > 0 && rnd01(b.seed * 31 + face * 977 + floorIdx * 53, (uint64_t)group) < share;
}
// Calls f(face, c, len, px, pz, floorIdx, inset) for every glass texel of slice i.
template <class F> void windowTexels(const Block& b, int i, int n, int w, int d, F&& f) {
    const Geom g = towerGeom(b, i, n, w, d);
    if (g.top || i < 4) return;
    const int storey = storeyOf(b), pitch = pitchOf(b), row = i % storey, floorIdx = i / storey;
    const bool rowOpen = b.kind == 2 ? (row >= 2 && row < storey - 2) : b.kind == 1 ? (row >= 6 && row < 14) : (row >= 6 && row < 18);
    if (!rowOpen) return;
    auto one = [&](int face, int c, int len, int px, int pz) {
        if (c < 2 || c >= len - 2) return;
        const int m = c % pitch;
        const bool glass = b.kind == 2 ? m != 0 : (b.kind == 1 ? m >= 2 && m < 6 : m >= 2 && m < 10);
        if (glass) f(face, c, len, px, pz, floorIdx, g.x0);
    };
    for (int x = g.x0; x < g.x1; x++) { one(0, x - g.x0, g.x1 - g.x0, x, g.z0); one(1, x - g.x0, g.x1 - g.x0, x, g.z1 - 1); }
    for (int z = g.z0; z < g.z1; z++) { one(2, z - g.z0, g.z1 - g.z0, g.x0, z); one(3, z - g.z0, g.z1 - g.z0, g.x1 - 1, z); }
}

Painter towerPaint(const Block& b) {
    const Color wallA = mkColor(b.kind == 1 ? 0x93604a : 0x8d8578), wallB = mkColor(b.kind == 1 ? 0x7a4c3a : 0x6e675c);
    const Color floorC = mkColor(0x4c463e), roofC = mkColor(0x5a5048), parapet = mkColor(0x3d362f);
    const Color plinth = mkColor(0x4b453d);
    const Color glassDay = b.kind == 2 ? mkColor(0x9fc0d2) : mkColor(0x6f90a8), glassNight = mkColor(0x161f2c);
    const int pitch = pitchOf(b);
    return [=](int i, int n, g3d::SpriteSlice& s) {
        const Geom g = towerGeom(b, i, n, s.w, s.d);
        const int x0 = g.x0, z0 = g.z0, x1 = g.x1, z1 = g.z1;
        if (g.top) {                                                // a roof: deck, parapet, a few vents
            s.rect(x0, z0, x1, z1, roofC);
            s.frame(x0, z0, x1, z1, 1, parapet);
            for (int k = 0; k < 4; k++) {
                const int vx = x0 + 2 + (int)((x1 - x0 - 6) * rnd01(b.seed + i, k)), vz = z0 + 2 + (int)((z1 - z0 - 6) * rnd01(b.seed + i + 9, k));
                s.rect(vx, vz, vx + 2, vz + 2, mkColor(0x2f2a24));
            }
            return;
        }
        s.rect(x0, z0, x1, z1, floorC);
        const float tone = vnoise(i * 0.35f, b.seed);
        const Color wall = i < 4 ? plinth : mixC(wallA, wallB, 0.25f + 0.5f * tone);
        s.frame(x0, z0, x1, z1, 1, wall);
        const float share = b.lit ? litShare(s.variant) : 0.f;
        windowTexels(b, i, n, s.w, s.d, [&](int face, int c, int, int px, int pz, int floorIdx, int) {
            const bool on = windowOn(b, face, floorIdx, c / pitch, share);
            s.set(px, pz, s.variant ? (on ? lit(rnd01(b.seed + c, face)) : glassNight) : glassDay);
        });
    };
}

// The gauge's numbers: window groups over the whole layout, and how many the art lights at each variant.
struct WindowCount { int lit[3] = { 0, 0, 0 }, total = 0; };
const WindowCount& windowCount() {
    static const WindowCount wc = [] {
        WindowCount r;
        for (const Block& b : city()) {
            const int n = slicesFor(b.h), w = texelsFor(b.w), d = texelsFor(b.d), pitch = pitchOf(b);
            std::set<long long> seen;
            for (int i = 0; i < n; i++)
                windowTexels(b, i, n, w, d, [&](int face, int c, int, int, int, int floorIdx, int inset) {
                    const long long key = (((long long)floorIdx * 4 + face) * 16 + c / pitch) * 32 + inset;
                    if (!seen.insert(key).second) return;
                    r.total++;
                    for (int v = 1; v <= 2; v++) if (b.lit && windowOn(b, face, floorIdx, c / pitch, litShare(v))) r.lit[v]++;
                });
        }
        return r;
    }();
    return wc;
}

// Props: lamp (pole and head), tree (trunk and a ball of leaves), bus stop (shelter on legs),
// kiosk (box, awning, window). Each is cut into slices by height, 0.1 m a texel.
Painter propPaint(const Prop& pr) {
    const uint64_t seed = pr.seed;
    return [=](int i, int n, g3d::SpriteSlice& s) {
        const int cx = s.w / 2, cz = s.d / 2;
        const bool night = s.variant > 0;
        if (pr.kind == 0) {                                          // lamp: pole, a head that glows at night
            const int headAt = n - 6;                                // a lantern three slices tall, bright at night
            if (i < headAt) s.rect(cx - 1, cz - 1, cx + 1, cz + 1, mkColor(0x3c4148));
            else if (i < headAt + 3) s.rect(1, 1, s.w - 1, s.d - 1, night ? mkColor(0xfff0b8) : mkColor(0x59606a));
            else s.rect(1, 1, s.w - 1, s.d - 1, mkColor(0x2c3036));
        } else if (pr.kind == 1) {                                   // tree
            const int trunkTop = n / 3;
            if (i < trunkTop) { s.rect(cx - 1, cz - 1, cx + 1, cz + 1, mkColor(0x5a4632)); return; }
            const float mid = trunkTop + (n - trunkTop) * 0.5f, half = (n - trunkTop) * 0.5f;
            const float k = std::fabs(i + 0.5f - mid) / half;
            const float r = (s.w * 0.5f - 0.5f) * std::sqrt(std::max(0.f, 1 - k * k));
            const Color leaf = mixC(mkColor(0x4d7a3f), mkColor(0x3a5f33), vnoise(i * 0.5f, seed));
            s.disc(cx, cz, r, leaf);
            for (int j = 0; j < 6; j++) s.set((int)(cx + (rnd01(seed + i, j) - 0.5f) * 2 * r), (int)(cz + (rnd01(seed + i + 50, j) - 0.5f) * 2 * r), mixC(leaf, mkColor(0x7ea05a), 0.6f));
        } else if (pr.kind == 2) {                                   // bus stop: four legs, a roof, a bench
            if (i < n - 3) {
                for (int x : { 1, s.w - 3 }) for (int z : { 1, s.d - 3 }) s.rect(x, z, x + 2, z + 2, mkColor(0x3c4148));
                if (i >= 4 && i < 7) s.rect(3, cz - 1, s.w - 3, cz + 1, mkColor(0x6e5a44));      // the bench
                if (i >= 8 && i < n - 4) s.rect(1, 1, s.w - 1, 2, night ? mkColor(0xcfe6ff) : mkColor(0x8fb0c4));   // glass back
            } else s.rect(0, 0, s.w, s.d, i == n - 1 ? mkColor(0x8a4a3a) : mkColor(0x6f3b2e));
        } else {                                                     // kiosk: box, window, striped awning
            if (i < n - 4) {
                s.rect(2, 2, s.w - 2, s.d - 2, mkColor(0x4c453d));
                s.frame(2, 2, s.w - 2, s.d - 2, 1, mkColor(0x7a6a55));
                if (i >= 5 && i < n - 8) for (int x = 4; x < s.w - 4; x++) s.set(x, s.d - 3, night ? mkColor(0xffc86e) : mkColor(0x2c3440));
            } else {
                for (int x = 0; x < s.w; x++) for (int z = 0; z < s.d; z++) s.set(x, z, ((x / 2) & 1) ? mkColor(0xc0452f) : mkColor(0xe8e2d4));
            }
        }
    };
}

// A car: wheels, body, cabin with glass, roof. Length along x (the front at +x), 0.1 m a texel.
Painter carPaint(const Car& c) {
    return [=](int i, int n, g3d::SpriteSlice& s) {
        const bool night = s.variant > 0;
        const int w = s.w, d = s.d;
        const Color dark = mkColor(0x1c1f24), glass = night ? mkColor(0x3a4a5c) : mkColor(0xbcd2de);
        const int bodyLo = 3, bodyHi = n - 6, cabinHi = n - 1;
        if (i < bodyLo) {                                            // wheels at the four corners, the chassis between
            for (int x : { 3, w - 6 }) { s.rect(x, 0, x + 3, 2, dark); s.rect(x, d - 2, x + 3, d, dark); }
            if (i == bodyLo - 1) s.rect(2, 1, w - 2, d - 1, mkColor(0x2a2d33));
        } else if (i < bodyHi) {                                     // body, corners trimmed
            s.rect(0, 0, w, d, c.body);
            for (int x : { 0, w - 1 }) for (int z : { 0, d - 1 }) s.set(x, z, BLANK);
            if (i == bodyLo + 1) {                                   // lamps: head at +x, tail at -x
                s.rect(w - 1, 1, w, 3, night ? mkColor(0xfff2b0) : mkColor(0xcfc890)); s.rect(w - 1, d - 3, w, d - 1, night ? mkColor(0xfff2b0) : mkColor(0xcfc890));
                s.rect(0, 1, 1, 3, night ? mkColor(0xff5040) : mkColor(0x7a2a24)); s.rect(0, d - 3, 1, d - 1, night ? mkColor(0xff5040) : mkColor(0x7a2a24));
            }
        } else if (i < cabinHi) {                                    // cabin: glass between pillars
            const int a = (int)(w * 0.26f), b = (int)(w * 0.80f);
            s.rect(a, 1, b, d - 1, mkColor(0x30353d));
            s.frame(a, 1, b, d - 1, 1, glass);
            for (int x : { a, b - 1 }) for (int z : { 1, d - 2 }) s.set(x, z, c.body);
        } else {                                                     // roof
            s.rect((int)(w * 0.26f), 1, (int)(w * 0.80f), d - 1, mixC(c.body, mkColor(0x222831), 0.15f));
        }
    };
}

// ---------------------------------------------------------------- the scene
// One stack: footprint w x d metres and height h standing at (x, z) on the ground.
g3d::SpriteStackPtr makeStack(float w, float h, float d, float texel, float sliceM, Painter paint) {
    auto st = std::make_shared<g3d::SpriteStack>();
    st->size = { w, h, d };
    st->texW = std::clamp((int)std::lround(w / texel), 4, 64);
    st->texD = std::clamp((int)std::lround(d / texel), 4, 64);
    st->slices = std::clamp((int)std::lround(h / sliceM), 4, MAX_SLICES);
    st->paint = std::move(paint);
    st->material.roughness = 0.85f;
    st->up = [](int t, g3d::SpriteStack& self) {                     // day, dusk, night: a pure function of t
        const double s = t / 30.0;
        self.variant = s >= NIGHT_S ? 2 : s >= DUSK_S ? 1 : 0;
    };
    return st;
}

constexpr float HERO_START = 18.f, HERO_SPAN = 132.f;               // frames: the hero rises from 0.6 s to 5.0 s
constexpr int HERO_K = 6;                                           // the sheet shows every 6th slice

struct SheetTex {                                                   // the hero's own slice pictures, on one texture
    Texture2D tex{};
    int w = 0, d = 0, n = 0, cols = 0;
    bool made = false;
};

struct CityP {
    std::shared_ptr<g3d::Scene> scene;
    g3d::Object3D* city = nullptr;                 // the city root (a group on the ground)
    g3d::Object3D* hero = nullptr;
    std::vector<g3d::Object3D*> stacks;            // every SpriteStack object of the scene (the gauges count these)
    g3d::Object3D* ground = nullptr;
    g3d::Object3D* streets = nullptr;
    std::shared_ptr<SheetTex> sheet = std::make_shared<SheetTex>();
};
using CityPtr = std::shared_ptr<CityP>;

// The paved plan as one texture: pavement, a lot under every block, asphalt roads with kerbs and lane dashes.
void drawPlan(const Ctx& cx) {
    const float k = 1024.f / PLAN_M;                 // px per metre
    auto px = [&](float m) { return (m + PLAN_M / 2) * k; };
    auto fillR = [&](float x0, float z0, float x1, float z1, Color c) {
        vg::fill(cx, vg::Path::rect({ px(x0), px(z0), (x1 - x0) * k, (z1 - z0) * k }), c);
    };
    const Color pave = mkColor(0x5b645e), lot = mkColor(0x6f776f), road = mkColor(0x2b3035), kerb = mkColor(0x9aa299);
    const float R = PLAN_M / 2, hk = K_ROAD / 2, kw = 0.16f;
    fillR(-R, -R, R, R, pave);
    const float A[8] = { -17.0f, -13.8f, -6.85f, -3.65f, 3.65f, 6.85f, 13.8f, 17.0f };
    for (float x : A) for (float z : A) fillR(x - CELL / 2 + 0.06f, z - CELL / 2 + 0.06f, x + CELL / 2 - 0.06f, z + CELL / 2 - 0.06f, lot);
    const float rc[3] = { 0.f, -RING_ROAD, RING_ROAD };
    for (float c : rc) {                              // roads along z (at x = c) and along x (at z = c)
        fillR(c - hk, -R, c + hk, R, road);
        fillR(-R, c - hk, R, c + hk, road);
    }
    for (float c : rc) for (float e : { -hk, hk - kw }) {            // kerbs on both edges of every road
        fillR(c + e, -R, c + e + kw, R, kerb);
        fillR(-R, c + e, R, c + e + kw, kerb);
    }
    for (float a : rc) for (float b : rc) fillR(a - hk, b - hk, a + hk, b + hk, road);   // junctions: asphalt over the kerbs
    for (int i = 0; i < 40; i++) {                    // lane dashes on the avenue and the cross street
        const float z = -R + 0.6f + i * 1.1f;
        if (std::fabs(std::fabs(z) - RING_ROAD) < hk || std::fabs(z) < hk) continue;
        fillR(-0.05f, z, 0.05f, z + 0.5f, mkColor(0x8a8f7a));
        fillR(z, -0.05f, z + 0.5f, 0.05f, mkColor(0x8a8f7a));
    }
}

CityPtr makeCity() {
    auto p = std::make_shared<CityP>();
    auto& scene = p->scene;
    scene = std::make_shared<g3d::Scene>();
    scene->camera.position = { 14.f, 7.6f, 14.f };
    scene->camera.target = { 0, 4.f, 0 };
    scene->camera.upVector = { 0, 1, 0 };
    scene->camera.fov = 38;
    g3d::Light sun = g3d::Light::directional({ 6, 9, 4 }, mkColor(0xfff0d8), 1.5f, true);
    sun.shadowExtent = 30;
    scene->lights.push_back(sun);
    for (int i = 0; i < LAMP_LIGHTS; i++) {         // lamp lights: off by day, switched on from t in the render fn
        const Prop& pr = props()[(size_t)i];
        scene->lights.push_back(g3d::Light::point({ pr.x, 3.0f, pr.z }, mkColor(0xffc872), 0.f, 11.f));
    }
    scene->ambient = 0.5f;
    scene->background = mkColor(0x18222e);

    {   // ground: a big plane under the plan, the colour of the verge
        auto* g = scene->add(g3d::Geometry::plane(200, 200));
        g->name = "ground";
        g->material.color = mkColor(0x3b4a40);
        g->material.castShadow = false;
        p->ground = g;
    }
    {   // the paved plan, drawn once as one dynamic texture
        auto tex = std::make_shared<g3d::DynamicTexture>();
        tex->width = tex->height = 1024;
        tex->every = 100000;
        tex->draw = [](const Ctx& cx, int) { drawPlan(cx); };
        auto* g = scene->add(g3d::Geometry::plane(PLAN_M, PLAN_M));
        g->name = "streets";
        g->position = { 0, 0.02f, 0 };
        g->material.dynamicMap = tex;
        g->material.castShadow = false;
        g->material.receiveShadow = true;
        p->streets = g;
    }

    p->city = scene->add();
    p->city->name = "city";

    // Buildings: the plan position is the stack's position; nothing is rotated or tipped. The hero rises first,
    // alone; the rest of the core rises in chapter 2 (about 100 frames each), then the ring of low-rise stacks.
    for (const Block& b : city()) {
        auto st = makeStack(b.w, b.h, b.d, TEXEL_M, SLICE_M, towerPaint(b));
        const float n = (float)st->slices;
        st->popIn = true;
        st->popDur = 10;
        st->popScale = 0.85f;
        if (b.tier == 0) { st->popStart = HERO_START; st->popStagger = HERO_SPAN / n; }
        else if (b.tier == 1) { st->popStart = 234.f + (float)(b.seed % 18); st->popStagger = 100.f / n; }
        else { st->popStart = 262.f + (float)(b.seed % 60); st->popStagger = 40.f / n; }
        auto* o = p->city->add();
        o->name = b.tier == 0 ? "hero" : "tower";
        g3d::expandSpriteStack(*o, st);
        o->position = { b.x, 0, b.z };
        p->stacks.push_back(o);
        if (b.tier == 0) p->hero = o;
    }

    // Street furniture on the same terms.
    for (const Prop& pr : props()) {
        const float hgt = (pr.kind == 0 ? 3.4f : pr.kind == 1 ? 2.9f : pr.kind == 2 ? 1.6f : 1.5f) * pr.s;
        const float foot = (pr.kind == 0 ? 0.6f : pr.kind == 1 ? 1.6f : pr.kind == 2 ? 1.8f : 1.2f) * pr.s;
        auto st = makeStack(foot, hgt, pr.kind == 2 ? 0.8f * pr.s : foot, 0.1f, 0.1f, propPaint(pr));
        st->popIn = true;
        st->popStart = 240.f + (float)(pr.seed % 50);
        st->popStagger = 1.0f;
        st->popDur = 6;
        st->popScale = 0.7f;
        auto* o = p->city->add();
        o->name = "prop";
        g3d::expandSpriteStack(*o, st);
        o->position = { pr.x, 0, pr.z };
        o->rotation = { 0, pr.yaw, 0 };
        p->stacks.push_back(o);
    }

    // Cars: each its own stack driving the avenue. The stack's x runs along the car; a yaw of 90
    // turns that onto -z, the way they drive.
    int ci = 0;
    for (const Car& c : cars()) {
        auto st = makeStack(c.len, 1.4f, c.wid, 0.1f, 0.1f, carPaint(c));
        st->popIn = true;
        st->popStart = 222.f + 8.f * (float)ci++;
        st->popStagger = 1.0f;
        st->popDur = 6;
        st->popScale = 0.6f;
        auto* o = scene->add();
        o->name = "car";
        g3d::expandSpriteStack(*o, st);
        const float laneX = c.lane ? LANE_M : -LANE_M;
        o->position = { laneX, 0, 0 };
        o->rotation = { 0.f, 90.f, 0.f };
        o->up = [c, laneX](int t, g3d::Object3D& self) {
            const double s = t / 30.0;
            const float span = AVENUE_NEAR - AVENUE_FAR;
            float z = c.off + (float)(s * c.speed);
            z = AVENUE_NEAR - std::fmod(z, span);                 // absolute from t
            self.position = { laneX, 0, z };
        };
        p->stacks.push_back(o);
    }
    return p;
}

// ---------------------------------------------------------------- the slice sheet (the hero's own art, drawn lazily)
// Bakes every slice of the hero with the stack's own paint function into one picture (cols x rows of
// texW x texD) and uploads it at the first draw. The thumbnails and the big slice are cut from it.
void makeSheet(SheetTex& sh, const g3d::SpriteStack& st) {
    sh.w = st.texW; sh.d = st.texD; sh.n = st.slices; sh.cols = 10;
    const int rows = (sh.n + sh.cols - 1) / sh.cols;
    Image img = GenImageColor(sh.cols * sh.w, rows * sh.d, BLANK);
    Color* data = (Color*)img.data;
    g3d::SpriteSlice s;
    s.w = sh.w; s.d = sh.d; s.count = sh.n; s.variant = 0;
    for (int i = 0; i < sh.n; i++) {
        s.index = i;
        s.px.assign((size_t)s.w * s.d, BLANK);
        st.paint(i, sh.n, s);
        const int ox = (i % sh.cols) * sh.w, oy = (i / sh.cols) * sh.d;
        for (int z = 0; z < s.d; z++) for (int x = 0; x < s.w; x++) data[(size_t)(oy + z) * img.width + ox + x] = s.px[(size_t)z * s.w + x];
    }
    sh.tex = LoadTextureFromImage(img);
    SetTextureFilter(sh.tex, TEXTURE_FILTER_POINT);
    UnloadImage(img);
    sh.made = true;
}

// How many slices of a stack are present at frame t (slice i exists once its pop has begun).
int slicesShown(const g3d::SpriteStack& st, int t) {
    int n = 0;
    for (int i = 0; i < st.slices; i++) if (g3d::sliceMotionAt(st, i, t).scale > 0) n++;
    return n;
}

void slicePanel(const Ctx& cx, float k, int t, CityP& city) {
    if (k <= 0) return;
    const g3d::SpriteStack& st = *city.hero->spriteStack;
    SheetTex& sh = *city.sheet;
    if (!sh.made) makeSheet(sh, st);
    const Ctx c = faded(cx, k);
    const float px0 = 64, py0 = 56 - 14 * (1 - k), pw = 504, ph = 740;
    dr::roundRect(c, px0, py0, pw, ph, 18, withAlpha(SCRIM, 0.78f));
    const int shown = slicesShown(st, t), n = st.slices, cur = std::max(0, shown - 1);
    dr::text(regular(), c, "slice sheet: the pictures the tower is made of", { px0 + 20, py0 + 12 }, 24, 0, SUB, 0, 0);
    const std::string cnt = "slice " + std::to_string(shown) + " / " + std::to_string(n);
    dr::text(bold(), c, cnt.c_str(), { px0 + 20, py0 + 42 }, 52, 0, TEAL, 0, 0);

    // thumbnails: every HERO_K-th slice and the roof, the bottom slice at the bottom
    const int cntT = (n - 1 + HERO_K - 1) / HERO_K + 1;
    const float ty0 = py0 + 116, pitch = 40, th = 36;
    int marked = 0;
    for (int j = 0; j < cntT; j++) if (std::min(j * HERO_K, n - 1) <= cur) marked = j;
    for (int j = 0; j < cntT; j++) {
        const int idx = std::min(j * HERO_K, n - 1);
        const float y = ty0 + (cntT - 1 - j) * pitch, x = px0 + 20;
        const bool added = idx < shown;
        dr::rect(c, x, y, th, th, withAlpha(mkColor(0x0c1016), 1.f));
        const Rectangle src{ (float)((idx % sh.cols) * sh.w), (float)((idx / sh.cols) * sh.d), (float)sh.w, (float)sh.d };
        media::drawTexture(c, sh.tex, src, { x, y, th, th }, added ? WHITE : withAlpha(WHITE, 0.14f));
        if (j == marked) {
            for (const Rectangle r : { Rectangle{ x - 3, y - 3, th + 6, 2 }, Rectangle{ x - 3, y + th + 1, th + 6, 2 }, Rectangle{ x - 3, y - 3, 2, th + 6 }, Rectangle{ x + th + 1, y - 3, 2, th + 6 } })
                dr::rect(c, r.x, r.y, r.width, r.height, AMBER);
            dr::rect(c, x + th + 3, y + th / 2 - 1, 118 - th - 3, 2, withAlpha(AMBER, 0.8f));      // the leader to the big slice
        }
    }
    // the slice being added, big
    const float bx = px0 + 138 + 20, by = py0 + 116, bw = 330, bh = bw * sh.d / sh.w;
    dr::rect(c, bx - 3, by - 3, bw + 6, bh + 6, AMBER);
    dr::rect(c, bx, by, bw, bh, mkColor(0x0c1016));
    const Rectangle bsrc{ (float)((cur % sh.cols) * sh.w), (float)((cur / sh.cols) * sh.d), (float)sh.w, (float)sh.d };
    media::drawTexture(c, sh.tex, bsrc, { bx, by, bw, bh }, WHITE);
    char line[96];
    std::snprintf(line, sizeof line, "paint(%d, %d, slice)", cur, n);
    dr::text(code::font(false), c, line, { bx, by + bh + 18 }, 26, 0, AMBER, 0, 0);
    std::snprintf(line, sizeof line, "%d x %d texels, seen from above", sh.w, sh.d);
    dr::text(regular(), c, line, { bx, by + bh + 56 }, 24, 0, SUB, 0, 0);
    dr::text(regular(), c, "the outer ring of texels is the wall", { bx, by + bh + 88 }, 24, 0, SUB, 0, 0);
}

// ---------------------------------------------------------------- labels (weather-day house style)
struct Chapter { std::string title, note, code; };
void captionCard(const Ctx& cx, const Chapter& ch, float k) {
    if (k <= 0) return;
    const Ctx c = faded(cx, k);
    const float w = std::max({ MeasureTextEx(regular(), ch.code.c_str(), 26, 0).x, MeasureTextEx(bold(), ch.title.c_str(), 60, 0).x,
                               MeasureTextEx(regular(), ch.note.c_str(), 28, 0).x }) + 80;
    const float y = H - 64 - 186 + 24 * (1 - k);
    dr::roundRect(c, 64, y, w, 186, 18, withAlpha(SCRIM, 0.72f));
    dr::text(bold(), c, ch.title.c_str(), { 104, y + 30 }, 60, 0, INK, 0, 0);
    dr::text(regular(), c, ch.note.c_str(), { 104, y + 100 }, 28, 0, SUB, 0, 0);
    dr::text(regular(), c, ch.code.c_str(), { 104, y + 142 }, 26, 0, AMBER, 0, 0);
}

void gauge(const Ctx& cx, float k, int row, const char* label, const std::string& number, const std::string& unit, float fill) {
    if (k <= 0) return;
    const Ctx c = faded(cx, k);
    const float w = 380, x = W - 64 - w, y = 64 + row * 112 - 12 * (1 - k);
    dr::roundRect(c, x, y, w, 100, 16, withAlpha(SCRIM, 0.72f));
    dr::text(regular(), c, label, { x + 20, y + 10 }, 24, 0, SUB, 0, 0);
    dr::text(bold(), c, number.c_str(), { x + 20, y + 34 }, 52, 0, TEAL, 0, 0);
    const float nw = MeasureTextEx(bold(), number.c_str(), 52, 0).x;
    dr::text(regular(), c, unit.c_str(), { x + 30 + nw, y + 56 }, 26, 0, INK, 0, 0);
    dr::rect(c, x + 20, y + 88, w - 40, 4, withAlpha(INK, 0.2f));
    dr::rect(c, x + 20, y + 88, (w - 40) * std::clamp(fill, 0.f, 1.f), 4, TEAL);
}

const Chapter CHS[3] = {
    { "Slices", "one building is a stack of pictures, drawn bottom to top", "stack->paint(i, n, slice)  ·  popIn" },
    { "A city", "every building, lamp, tree and car is its own stack", "one SpriteStack per object  ·  Scene::add" },
    { "Night", "a second set of pictures: the same stacks, windows lit", "stack->variant  ·  Light::point  ·  Filter::film" },
};

// A label's opacity: it starts to appear at `start`, has landed at `land`, and leaves over 0.4 s from `out`.
float vis(double s, double start, double land, double out) { return rampS(s, start, land) * (1 - rampS(s, out, out + 0.4)); }

void overlay(const Ctx& cx, int t, CityP& city) {
    const double s = t / 30.0;
    captionCard(cx, CHS[0], vis(s, 0.3, 0.6, 6.4));
    slicePanel(cx, vis(s, 1.0, 1.3, 6.4), t, city);
    captionCard(cx, CHS[1], vis(s, 6.8, 7.1, 13.3));
    captionCard(cx, CHS[2], vis(s, 13.8, 14.1, 16.4));

    // chapter 2: the scene's own stacks, counted now
    int nStacks = 0, nSlices = 0, totalSlices = 0;
    for (g3d::Object3D* o : city.stacks) {
        const int shown = slicesShown(*o->spriteStack, t);
        nStacks += shown > 0;
        nSlices += shown;
        totalSlices += o->spriteStack->slices;
    }
    const float g2 = vis(s, 7.8, 8.1, 13.3);
    gauge(cx, g2, 0, "stacks", std::to_string(nStacks), "SpriteStack objects", nStacks / (float)city.stacks.size());
    gauge(cx, g2, 1, "slices", std::to_string(nSlices), "in the scene", nSlices / (float)totalSlices);

    // chapter 3: window groups lit, over all window groups, from the layout and the art's lit rule
    const WindowCount& wc = windowCount();
    const int variant = s >= NIGHT_S ? 2 : s >= DUSK_S ? 1 : 0;
    gauge(cx, vis(s, 14.6, 14.9, 19.8), 0, "windows lit", std::to_string(wc.lit[variant]), "of " + std::to_string(wc.total), wc.lit[variant] / (float)wc.total);
}

// ---------------------------------------------------------------- the end card
const struct { const char* call; const char* what; } API[5] = {
    { "stack->paint = (i, n, slice)", "one picture per slice, painted by code" },
    { "stack->popIn, popStagger", "the tower rises one slice at a time" },
    { "Scene::add(stack)", "every building, lamp, tree and car is a stack" },
    { "stack->variant", "day, dusk, night: the same stacks, windows lit" },
    { "Light::point  Filter::film", "lamps light the street; lit windows glow" },
};

void endCard(const Ctx& cx, int t) {
    const double s = t / 30.0;
    const float scrim = sm(s, 0, 0.6);
    dr::rect(cx, 0, 0, W, H, withAlpha(mkColor(0x0c1016), 0.86f * scrim));
    const float k = rampS(s, 0.2, 0.6);
    const Ctx c = faded(cx, k);
    const float w = MeasureTextEx(bold(), "ONE CITY. EVERYTHING A STACK.", 96, 0).x;
    dr::text(bold(), c, "ONE CITY. EVERYTHING A STACK.", { 960 - w / 2, 150 + 14 * (1 - k) }, 96, 0, INK, 0, 0);
    for (int i = 0; i < 5; i++) {
        const float a = rampS(s, 0.7 + i * 0.2, 1.0 + i * 0.2);
        if (a <= 0) continue;
        const Ctx l = faded(cx, a);
        const float y = 340 + i * 74 + 10 * (1 - a);
        dr::text(code::font(false), l, API[i].call, { 330, y }, 36, 0, AMBER, 0, 0);
        dr::text(regular(), l, API[i].what, { 1080, y + 4 }, 32, 0, SUB, 0, 0);
    }
}

// ---------------------------------------------------------------- the sound
const std::string SOUND = "out/spritestack-demo-assets/city.wav";
void genSound(const std::string& path) {
    using procgen::Score;
    Score s(END_S + 0.5);
    const int n = (int)(END_S * Score::RATE);
    // airy bed: filtered noise, brighter during the day, darker at night
    procgen::Svf air;
    for (int k = 0; k < n; k++) {
        const double t = (double)k / Score::RATE;
        const float fade = (float)std::min({ 1.0, t / 1.0, (END_S - t) / 2.0 });
        const float night = sm(t, 13.0, 16.0);
        const float cut = 900 - 600 * night;
        s.put(k, air.lp(s.noise(), cut, 0.6f, Score::RATE) * 0.06f * fade, 0.5f, 0.3f, 0.1f);
    }
    for (int q : { 55, 62, 67 }) s.pad(0.0, 7.0, q, 0.030f, 700, 0.5f);            // day: major-ish bed
    for (int q : { 62, 69 }) s.pad(7.0, 7.0, q, 0.022f, 900, 0.5f);                // chapter 2: the pad swells as the camera pulls back
    for (int q : { 53, 60, 65 }) s.pad(14.0, 6.5, q, 0.034f, 500, 0.5f);           // night: minor
    for (int q : { 55, 62, 67, 74 }) s.pad(END_CARD_S, 3.8, q, 0.030f, 800, 0.5f); // the end card: the pad resolves
    {   // chapter 1: a tick as each thumbnail row's slice is added (the hero's popStart + i * popStagger)
        const int heroN = slicesFor(city()[0].h);
        const int rowsT = (heroN - 1 + HERO_K - 1) / HERO_K + 1;
        for (int j = 0; j < rowsT; j++) s.tick((HERO_START + std::min(j * HERO_K, heroN - 1) * (HERO_SPAN / heroN)) / 30.0, 0.08f);
        // chapter 2: sparse ticks as the neighbours start to rise, and as props pop
        for (const Block& b : city()) if (b.tier == 1) s.tick((234 + (int)(b.seed % 18)) / 30.0, 0.05f);
        int pi = 0;
        for (const Prop& pr : props()) if (pi++ % 3 == 0) s.tick((240 + (int)(pr.seed % 50)) / 30.0, 0.04f);
    }
    // a soft engine hum per car, staggered; rises slightly at night
    for (size_t ci = 0; ci < cars().size(); ci++) {
        const Car& c = cars()[ci];
        for (int k = 0; k < (int)(END_S * 2); k++) {
            const double t = k / 2.0;
            if (t < 7.4) continue;
            const float g = 0.012f * (0.7f + 0.3f * sm(t, 13.0, 16.0));
            s.put((int)(t * Score::RATE), (float)(std::sin(2 * 3.14159 * (70.0 + ci * 13.0 + c.seed % 5) * t) * g), 0.5f, 0.25f, 0.05f);
        }
    }
    s.kick(12.4, 0.5f);                                                             // the city stands complete (the last ring stack lands near 12.4 s)
    for (const Block& b : city()) if (b.lit && b.tier < 2) s.bell(15.0 + (b.seed % 30) / 30.0 * 4.5, 76 + (b.seed % 7), 0.05f, 0.3f + 0.4f * rnd01(7, b.seed));
    std::vector<float> mixed = s.mix();
    for (float& v : mixed) v = 0.7f * std::tanh(v * 1.3f / 0.7f);
    media::writeWav(path, mixed, Score::RATE);
}

}  // namespace

void registerSpritestackDemo(Registry& out) {
    Comp c;
    c.name = "spritestack-demo";
    c.w = W; c.h = H; c.fps = FPS;
    c.duration = TOTAL;
    c.background = mkColor(0x0c1016);
    auto city = std::make_shared<CityPtr>();
    auto get = [city]() -> CityP& { if (!*city) *city = makeCity(); return **city; };

    TNode* root = addRoot(c.roots, 0, TOTAL);
    // the 3D shot, built at the first frame that draws it (list pays nothing); a film layer lets lit windows glow
    TNode* shot = root->add(0, TOTAL);
    shot->isolate().filters = { Filter::film(0.f, 0.35f, 70.f, 0.8f) };
    shot->fn = [get](const Ctx& cx, int t) {
        CityP& p = get();
        const double s = t / 30.0;
        g3d::Camera& cam = p.scene->camera;
        // one shot: close on the hero (0-7 s), pulling back and up to the isometric view (7-11 s), then
        // down the avenue to street level (17-19.5 s)
        const float iso = sm(s, 7.0, 11.0), low = sm(s, 17.0, 19.5);
        const Vector3 close = { 17.0f, 14.5f, 17.0f }, closeT = { 1.2f, 4.6f, 6.1f };
        const Vector3 isoP = { 38.f, 34.f, 38.f }, isoT = { 0.f, 7.5f, 0.f };
        const Vector3 street = { 0.f, 2.2f, 27.f }, streetT = { 0.f, 6.5f, 0.f };
        cam.position = Vector3Lerp(Vector3Lerp(close, isoP, iso), street, low);
        cam.target = Vector3Lerp(Vector3Lerp(closeT, isoT, iso), streetT, low);
        cam.fov = 38.f + 20.f * low;
        // dusk then night: the sun goes down and blue, the sky light drops, the ground darkens with it
        const float night = sm(s, 13.8, 16.6);
        g3d::Light& sun = p.scene->lights[0];
        sun.position = { 6.f, 9.f - 7.5f * night, 4.f };
        sun.color = mixC(mkColor(0xfff0d8), mkColor(0x7f95cc), night);
        sun.intensity = 1.5f * (1 - 0.62f * night);
        const float lamps = sm(s, 14.2, 16.2);
        for (int i = 0; i < LAMP_LIGHTS; i++) p.scene->lights[(size_t)i + 1].intensity = 6.0f * lamps;
        p.scene->ambient = 0.5f - 0.15f * night;
        p.scene->background = mixC(mkColor(0x18222e), mkColor(0x101a32), night);
        p.ground->material.color = mixC(mkColor(0x3b4a40), mkColor(0x222c44), night);
        p.streets->material.color = mixC(mkColor(0xffffff), mkColor(0xa4b0cc), night);
        g3d::render(*p.scene, t, cx);
    };
    root->add(0, TOTAL)->fn = [get](const Ctx& cx, int t) { overlay(cx, t, get()); };
    const int endF = (int)(END_CARD_S * FPS), endLen = TOTAL - endF;
    root->add(endF, endLen)->fn = [](const Ctx& cx, int t) { endCard(cx, t); };
    TNode* logo = prefab::use(root, endF + 48, endLen - 48, "raymotion-logo",
                              Json::parse(R"({"size": 56, "layout": "horizontal", "tagline": "video as code", "delay": 2, "ink": "#f1ede2", "accent": "#2fc4b2"})"));
    logo->props.pos = { 960 - 150, 930 };
    root->add(endF, endLen)->fn = [](const Ctx& cx, int t) {            // t is local to the end card
        dr::text(code::font(false), faded(cx, rampS(t / 30.0, 2.0, 2.3)), "github.com/pebaryan/raymotion", { 960 - 30, 930 }, 26, 0, SUB, 0, 0.5f);
    };
    c.assets = [](const Comp&, const Json&) {
        if (std::filesystem::exists(SOUND)) return;
        std::filesystem::create_directories(std::filesystem::path(SOUND).parent_path());
        genSound(SOUND);
    };
    media::audio(addRoot(c.roots, 0, c.duration), SOUND);
    out.push_back(std::move(c));
}

} // namespace rmtn
