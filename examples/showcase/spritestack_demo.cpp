// spritestack_demo.cpp -- "spritestack-demo": the engine showcase for g3d::SpriteStack, a whole
// city built from stacked slices. Every building, lamp, tree and car is one SpriteStack: N
// horizontal slices of art painted by code (the rim of each slice is the wall, so windows show
// from every side), drawn as one solid that stands on the ground, casts and receives shadows
// and turns with nothing tipped over. Chapters (one continuous shot): the plan with the towers
// rising floor by floor, the city in daylight from the isometric angle, night with the windows
// lighting and the camera dropping to street level, then the API end card. Every number on
// screen is computed from the city layout at draw time (docs/sprite-stack-city-brief.md).
//   raymotion render spritestack-demo
#include "rmtn/raymotion.hpp"
#include "procgen.hpp"

#include <raymath.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

namespace rmtn {
namespace {

constexpr int W = 1920, H = 1080, FPS = 30, TOTAL = 720;          // 24 s
constexpr double END_S = TOTAL / 30.0;

// Chapter times (film seconds); picture, sound and labels all read these.
constexpr double CH[4] = { 0.0, 6.0, 13.0, 20.0 };
constexpr double DUSK_S = 14.2, NIGHT_S = 15.6;                   // windows: first lights, then the rest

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
std::string fixed(float v, int dp) { char b[32]; std::snprintf(b, sizeof b, "%.*f", dp, v); return b; }

// Deterministic value noise.
float vnoise(float x, uint64_t seed) {
    const int xi = (int)std::floor(x);
    const float f = x - xi;
    auto h = [&](int i) { return rnd01(seed, (uint64_t)(i & 0xffffff)); };
    const float u = f * f * (3 - 2 * f);
    return h(xi) + (h(xi + 1) - h(xi)) * u;
}

// ---------------------------------------------------------------- the city layout (the spec; every label reads this)
struct Block { float x, z, w, d, h; uint64_t seed; int lit; int kind; };   // h in metres; lit = windows lit at night; kind: 0 office, 1 brick, 2 glass, 3 stepped
const std::vector<Block> CITY = {
    { -6.0f, -4.0f, 3.2f, 3.2f,  9.0f, 11, 1, 0 }, { -2.2f, -4.4f, 2.6f, 3.0f, 14.0f, 23, 1, 2 },
    {  1.8f, -3.8f, 3.4f, 3.4f,  7.0f, 37, 0, 1 }, {  5.6f, -4.2f, 2.4f, 2.8f, 11.0f, 41, 1, 3 },
    { -6.4f,  0.2f, 2.8f, 3.4f, 16.0f, 53, 1, 1 }, { -2.4f,  0.4f, 3.0f, 2.6f,  8.0f, 67, 0, 2 },
    {  1.6f,  0.2f, 2.6f, 3.2f, 22.0f, 71, 1, 0 }, {  5.4f,  0.4f, 3.2f, 3.0f, 12.0f, 83, 1, 3 },
    { -6.2f,  4.4f, 3.0f, 2.6f, 10.0f, 97, 0, 2 }, { -2.2f,  4.2f, 2.4f, 3.4f, 18.0f, 103, 1, 1 },
    {  1.8f,  4.4f, 3.2f, 2.8f,  6.0f, 109, 0, 0 }, {  5.6f,  4.2f, 2.8f, 3.2f, 26.0f, 113, 1, 0 },
};
constexpr float SLICE_M = 0.125f;       // metres of height per slice: the texel pitch on the walls is 0.1 m
constexpr float TEXEL_M = 0.1f;
constexpr int MAX_SLICES = 256;

// Street furniture, all sprite stacks too: (plan x, plan z, yaw deg, scale, seed, kind) — kind: 0 lamp, 1 tree, 2 bus stop, 3 kiosk.
// The avenue runs along plan z at x = -0.2; the cross street along plan x at z = -0.2.
struct Prop { float x, z, yaw, s; uint64_t seed; int kind; };
const std::vector<Prop> PROPS = {
    { -4.4f, -1.9f,   0, 1.0f, 201, 0 }, {  3.9f, -1.9f, 180, 1.0f, 202, 0 },
    { -4.4f,  2.3f,   0, 1.0f, 203, 0 }, {  3.9f,  2.3f, 180, 1.0f, 204, 0 },
    { -1.9f, -5.9f,  90, 1.0f, 205, 0 }, {  2.3f, -5.9f,  90, 1.0f, 206, 0 },
    { -1.9f,  6.1f,  90, 1.0f, 207, 0 }, {  2.3f,  6.1f,  90, 1.0f, 208, 0 },
    { -5.6f, -3.0f,  45, 1.2f, 211, 1 }, {  4.9f, -3.2f, -30, 1.1f, 212, 1 },
    { -5.7f,  3.2f,  20, 1.3f, 213, 1 }, {  4.8f,  3.0f, -60, 1.0f, 214, 1 },
    { -3.3f,  0.0f,   0, 1.0f, 221, 2 }, {  3.3f,  0.0f, 180, 1.0f, 222, 2 },
    {  0.0f, -5.9f,  90, 1.0f, 231, 3 }, {  0.0f,  6.1f, 270, 1.0f, 232, 3 },
};
struct Car { int lane; float off, speed, len, wid; uint64_t seed; Color body; };  // drives the avenue
// The avenue runs along plan z in [-14, 14]; a car's plan pos = (AVENUE_X + (lane ? +0.9 : -0.9), z).
const std::vector<Car> CARS = {
    { 0,  0.0f, 0.55f, 2.6f, 1.0f, 301, mkColor(0xc0452f) },
    { 1,  9.0f, 0.55f, 2.6f, 1.0f, 302, mkColor(0x3f6fb5) },
    { 0, 17.0f, 0.40f, 3.4f, 1.1f, 303, mkColor(0xd8a13a) },   // a longer van
    { 1, 24.0f, 0.62f, 2.4f, 0.9f, 304, mkColor(0x7fae6a) },
    { 0, 31.0f, 0.50f, 2.6f, 1.0f, 305, mkColor(0x9a86c8) },
};
constexpr float AVENUE_X = -0.2f, AVENUE_FAR = -14.0f, AVENUE_NEAR = 5.0f;

int slicesFor(float hM) { return std::clamp((int)std::lround(hM / SLICE_M), 4, MAX_SLICES); }
int texelsFor(float m) { return std::clamp((int)std::lround(m / TEXEL_M), 4, 64); }
int citySlices() { int n = 0; for (const Block& b : CITY) n += slicesFor(b.h); return n; }
float cityTallestM() { float m = 0; for (const Block& b : CITY) m = std::max(m, b.h); return m; }
int cityBlocks() { return (int)CITY.size(); }
int cityLit() { int n = 0; for (const Block& b : CITY) n += b.lit; return n; }

// ---------------------------------------------------------------- slice art
// A slice is the building cut at one height, seen from above. Its rim is the wall, so the
// windows are painted on the rim texels; the inside is never seen from outside except on the
// top slice of a tier (the roof). Variant 0 is day; 1 is dusk and 2 is night, with the windows of
// a lit block lit in a growing share.
using Painter = std::function<void(int, int, g3d::SpriteSlice&)>;

float litShare(int variant) { return variant == 1 ? 0.22f : variant == 2 ? 0.5f : 0.f; }
Color lit(float k) { return mixC(mkColor(0xe9a24a), mkColor(0xffe6a0), k); }

Painter towerPaint(const Block& b) {
    const Color wallA = mkColor(b.kind == 1 ? 0x93604a : 0x8d8578), wallB = mkColor(b.kind == 1 ? 0x7a4c3a : 0x6e675c);
    const Color floorC = mkColor(0x4c463e), roofC = mkColor(0x5a5048), parapet = mkColor(0x3d362f);
    const Color plinth = mkColor(0x4b453d);
    const Color glassDay = b.kind == 2 ? mkColor(0x9fc0d2) : mkColor(0x6f90a8), glassNight = mkColor(0x161f2c);
    const int pitch = b.kind == 1 ? 8 : 12, storey = b.kind == 1 ? 20 : 24;
    return [=](int i, int n, g3d::SpriteSlice& s) {
        int inset = 0;
        bool top = i == n - 1;
        if (b.kind == 3) {                                           // a stepped tower: three tiers, each smaller
            const int t1 = (int)std::ceil(0.4f * n), t2 = (int)std::ceil(0.72f * n);
            if (i < t1) { inset = 0; top = i == t1 - 1; }
            else if (i < t2) { inset = std::max(2, s.w / 8); top = i == t2 - 1; }
            else { inset = std::max(4, s.w / 4); top = i == n - 1; }
        }
        const int x0 = inset, z0 = inset, x1 = s.w - inset, z1 = s.d - inset;
        if (top) {                                                  // a roof: deck, parapet, a few vents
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
        const int floorIdx = i / storey, row = i % storey;
        const bool rowOpen = b.kind == 2 ? (row >= 2 && row < storey - 2) : b.kind == 1 ? (row >= 6 && row < 14) : (row >= 6 && row < 18);
        if (!rowOpen || i < 4) return;
        const float share = b.lit ? litShare(s.variant) : 0.f;
        auto window = [&](int face, int c, int len, int px, int pz) {
            if (c < 2 || c >= len - 2) return;
            const int m = c % pitch;
            const bool glass = b.kind == 2 ? m != 0 : (b.kind == 1 ? m >= 2 && m < 6 : m >= 2 && m < 10);
            if (!glass) return;
            const bool on = share > 0 && rnd01(b.seed * 31 + face * 977 + floorIdx * 53, (uint64_t)(c / pitch)) < share;
            s.set(px, pz, s.variant ? (on ? lit(rnd01(b.seed + c, face)) : glassNight) : glassDay);
        };
        for (int x = x0; x < x1; x++) { window(0, x - x0, x1 - x0, x, z0); window(1, x - x0, x1 - x0, x, z1 - 1); }
        for (int z = z0; z < z1; z++) { window(2, z - z0, z1 - z0, x0, z); window(3, z - z0, z1 - z0, x1 - 1, z); }
    };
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

struct CityP {
    std::shared_ptr<g3d::Scene> scene;
    g3d::Object3D* city = nullptr;                 // the city root (a group on the ground)
    std::vector<g3d::Object3D*> towers;
    std::vector<g3d::Object3D*> props;
    std::vector<g3d::Object3D*> cars;
    g3d::Light sun;
    g3d::Object3D* ground = nullptr;
    g3d::Object3D* streets = nullptr;
};
using CityPtr = std::shared_ptr<CityP>;

CityPtr makeCity() {
    auto p = std::make_shared<CityP>();
    auto& scene = p->scene;
    scene = std::make_shared<g3d::Scene>();
    scene->camera.position = { 11.5f, 9.5f, 11.5f };
    scene->camera.target = { 0, 1.6f, 0 };
    scene->camera.upVector = { 0, 1, 0 };
    scene->camera.fov = 38;
    p->sun = g3d::Light::directional({ 6, 9, 4 }, mkColor(0xfff0d8), 1.5f, true);
    p->sun.shadowExtent = 26;
    scene->lights.push_back(p->sun);
    scene->ambient = 0.5f;
    scene->background = mkColor(0x18222e);

    // ground: a big plane under the city
    {
        auto* g = scene->add(g3d::Geometry::plane(200, 200));
        g->name = "ground";
        g->material.color = mkColor(0x2c3a36);
        g->material.castShadow = false;
        p->ground = g;
    }
    // streets: a slightly lighter plane strip grid drawn as one dynamic texture on a plane
    {
        auto tex = std::make_shared<g3d::DynamicTexture>();
        tex->width = tex->height = 512;
        tex->draw = [](const Ctx& cx, int) {
            vg::fill(cx, vg::Path::rect({ 0, 0, 512, 512 }), mkColor(0x39433e));
            vg::fill(cx, vg::Path::rect({ 0, 236, 512, 40 }), mkColor(0x2e3733));
            vg::fill(cx, vg::Path::rect({ 236, 0, 40, 512 }), mkColor(0x2e3733));
            for (int i = 0; i < 40; i++)   // lane dashes
                vg::fill(cx, vg::Path::rect({ 20.f + i * 12.f, 254.f, 6.f, 4.f }), mkColor(0x8a8f7a));
        };
        auto* g = scene->add(g3d::Geometry::plane(40, 40));
        g->name = "streets";
        g->position = { 0, 0.02f, 0 };
        g->material.dynamicMap = tex;
        g->material.castShadow = false;
        g->material.receiveShadow = true;
        p->streets = g;
    }

    p->city = scene->add();
    p->city->name = "city";

    // Towers: the plan position is the stack's position; nothing is rotated or tipped.
    for (const Block& b : CITY) {
        auto st = makeStack(b.w, b.h, b.d, TEXEL_M, SLICE_M, towerPaint(b));
        const float n = (float)st->slices;
        st->popIn = true;
        st->popStart = 8.f + (float)(b.seed % 40);                  // each tower starts at its own frame...
        st->popStagger = 100.f / n;                                 // ...and rises over about 100 frames
        st->popDur = 10;
        st->popScale = 0.85f;
        st->artKey = "";
        auto* o = p->city->add();
        o->name = "tower";
        g3d::expandSpriteStack(*o, st);
        o->position = { b.x, 0, b.z };
        p->towers.push_back(o);
    }

    // Street furniture on the same terms.
    for (const Prop& pr : PROPS) {
        const float hgt = (pr.kind == 0 ? 3.4f : pr.kind == 1 ? 2.9f : pr.kind == 2 ? 1.6f : 1.5f) * pr.s;
        const float foot = (pr.kind == 0 ? 0.6f : pr.kind == 1 ? 1.6f : pr.kind == 2 ? 1.8f : 1.2f) * pr.s;
        auto st = makeStack(pr.kind == 2 ? foot : foot, hgt, pr.kind == 2 ? 0.8f * pr.s : foot, 0.1f, 0.1f, propPaint(pr));
        st->popIn = true;
        st->popStart = 20.f + (float)(pr.seed % 30);
        st->popStagger = 1.0f;
        st->popDur = 6;
        st->popScale = 0.7f;
        auto* o = p->city->add();
        o->name = "prop";
        g3d::expandSpriteStack(*o, st);
        o->position = { pr.x, 0, pr.z };
        o->rotation = { 0, pr.yaw, 0 };
        p->props.push_back(o);
    }

    // Cars: each its own stack driving the avenue. The stack's x runs along the car; a yaw of 90
    // turns that onto -z, the way they drive.
    for (const Car& c : CARS) {
        auto st = makeStack(c.len, 1.4f, c.wid, 0.1f, 0.1f, carPaint(c));
        auto* o = scene->add();
        o->name = "car";
        g3d::expandSpriteStack(*o, st);
        const float laneX = AVENUE_X + (c.lane ? 0.9f : -0.9f);
        o->position = { laneX, 0, 0 };
        o->rotation = { 0.f, 90.f, 0.f };
        o->up = [c, laneX](int t, g3d::Object3D& self) {
            const double s = t / 30.0;
            const float span = AVENUE_NEAR - AVENUE_FAR;          // loop FAR..NEAR, never into the caption card's screen area
            float z = c.off + (float)(s * c.speed);
            z = AVENUE_NEAR - std::fmod(z, span);                 // absolute from t
            self.position = { laneX, 0, z };
        };
        p->cars.push_back(o);
    }
    return p;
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

void gauge(const Ctx& cx, float k, int row, const char* label, const std::string& number, const char* unit, float fill) {
    if (k <= 0) return;
    const Ctx c = faded(cx, k);
    const float w = 380, x = W - 64 - w, y = 64 + row * 112 - 12 * (1 - k);
    dr::roundRect(c, x, y, w, 100, 16, withAlpha(SCRIM, 0.72f));
    dr::text(regular(), c, label, { x + 20, y + 10 }, 24, 0, SUB, 0, 0);
    dr::text(bold(), c, number.c_str(), { x + 20, y + 34 }, 52, 0, TEAL, 0, 0);
    const float nw = MeasureTextEx(bold(), number.c_str(), 52, 0).x;
    dr::text(regular(), c, unit, { x + 30 + nw, y + 56 }, 26, 0, INK, 0, 0);
    dr::rect(c, x + 20, y + 88, w - 40, 4, withAlpha(INK, 0.2f));
    dr::rect(c, x + 20, y + 88, (w - 40) * std::clamp(fill, 0.f, 1.f), 4, TEAL);
}

const Chapter CHS[3] = {
    { "A plan", "blocks and streets; every tower rises slice by slice, props pop in, cars roll", "SpriteStack::popIn  ·  one stack per building" },
    { "The stack", "each building is N horizontal slices of art, drawn as one solid that stands on the ground", "paint(i, n, slice)  ·  the slice rim is the wall" },
    { "Night", "the sun goes down, the windows light and the camera drops to the street", "SpriteStack::variant  ·  the layout's lit set, read at draw time" },
};
const double CARD_IN[3] = { 0.4, 6.4, 13.4 }, CARD_OUT[3] = { 5.6, 12.6, 17.0 };   // the night card leaves as the camera starts down, so the street shot is clear

void overlay(const Ctx& cx, int t, const CityP& city) {
    const double s = t / 30.0;
    auto win = [&](double in, double out) { return rampS(s, in, in + 0.4) * (1 - rampS(s, out, out + 0.5)); };
    for (int i = 0; i < 3; i++) captionCard(cx, CHS[i], win(CARD_IN[i], CARD_OUT[i]));
    // chapter 1: blocks + street furniture popping in
    gauge(cx, win(0.6, 5.6), 0, "blocks", std::to_string(cityBlocks()), "on the plan", cityBlocks() / 16.f);
    gauge(cx, win(0.6, 5.6), 1, "street props", std::to_string((int)PROPS.size()), "lamps·trees·stops", (float)PROPS.size() / 20.f);
    // chapter 2: slices per tower (avg) + tallest
    const float tall = cityTallestM();
    gauge(cx, win(6.8, 12.6), 0, "slices, avg/tower", fixed(citySlices() / (float)cityBlocks(), 1), "per tower", citySlices() / (float)(cityBlocks() * MAX_SLICES));
    gauge(cx, win(6.8, 12.6), 1, "tallest", fixed(tall, 0), ("m = " + std::to_string(slicesFor(tall)) + " slices").c_str(), slicesFor(tall) / (float)MAX_SLICES);
    // chapter 3: lit share + cars on the avenue
    gauge(cx, win(13.8, 19.2), 0, "windows lit", fixed(100.f * cityLit() / cityBlocks(), 0) + "%", "of blocks", cityLit() / (float)cityBlocks());
    gauge(cx, win(13.8, 19.6), 1, "cars on the road", std::to_string((int)CARS.size()), "stacks driving", (float)CARS.size() / 8.f);
}

// ---------------------------------------------------------------- the end card
const struct { const char* call; const char* what; } API[6] = {
    { "stack->paint = (i, n, slice)", "slice art by code, or picture files" },
    { "stack->slices, texW, texD", "the walls are the rim of each slice" },
    { "stack->popIn, stack->variant", "rise floor by floor; day, dusk, night" },
    { "car->up: pos = f(t)", "each vehicle is its own stack driving" },
    { "Scene::add(SpriteStackPtr)", "one solid: three cuts of one volume" },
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
        const float a = rampS(s, 0.8 + i * 0.25, 1.2 + i * 0.25);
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
    for (int q : { 55, 62, 67 }) s.pad(CH[0], 6.0, q, 0.030f, 700, 0.5f);          // day: major-ish bed
    for (int q : { 53, 60, 65 }) s.pad(CH[2], 7.0, q, 0.034f, 500, 0.5f);          // night: minor
    // a tick as each tower's floors rise in chapter 1 (deterministic from the layout)
    {
        for (const Block& b : CITY) {
            const int nsl = slicesFor(b.h);
            const double start = 8 + (int)(b.seed % 40), stagger = 100.0 / nsl;
            for (int k = 0; k < 8; k++) {
                const double at = (start + k * nsl / 8.0 * stagger) / 30.0;
                if (at < CH[1]) s.tick(at, 0.08f);
            }
        }
        for (const Prop& pr : PROPS) s.tick((20 + (int)(pr.seed % 30)) / 30.0, 0.05f);   // props pop
    }
    // a soft engine hum per car, staggered; rises slightly at night
    for (size_t ci = 0; ci < CARS.size(); ci++) {
        const Car& c = CARS[ci];
        for (int k = 0; k < (int)(END_S * 2); k++) {
            const double t = k / 2.0;
            const float g = 0.012f * (0.7f + 0.3f * sm(t, 13.0, 16.0));
            s.put((int)(t * Score::RATE), (float)(std::sin(2 * 3.14159 * (70.0 + ci * 13.0 + c.seed % 5) * t) * g), 0.5f, 0.25f, 0.05f);
        }
    }
    s.kick(CH[1] + 4.0, 0.5f);                                                     // chapter 2 hit: the city stands complete
    for (const Block& b : CITY) if (b.lit) s.bell(CH[2] + 1.0 + (b.seed % 30) / 30.0 * 5.0, 76 + (b.seed % 7), 0.05f, 0.3f + 0.4f * rnd01(7, b.seed));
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
    // the 3D shot, built at the first frame that draws it (list pays nothing)
    root->add(0, TOTAL)->fn = [get](const Ctx& cx, int t) {
        CityP& p = get();
        const double s = t / 30.0;
        // camera: ease from a high plan view (chapter 1) to the isometric angle (chapter 2+)
        const float iso = sm(s, 4.5, 8.0);
        g3d::Camera& cam = p.scene->camera;
        const float low = sm(s, 16.2, 19.0);                         // chapter 3 ends at street level
        const Vector3 high = Vector3Lerp({ 10.f, 52.f, 10.f }, { 33.f, 31.f, 33.f }, iso);   // plan view, then isometric
        const Vector3 street = { -0.2f, 1.8f, 20.f };               // down the avenue: the street is the leading line
        cam.position = Vector3Lerp(high, street, low);
        cam.fov = 38.f + 28.f * low;
        cam.target = Vector3Lerp({ 0, 8.5f, 0 }, { -0.2f, 11.f, 0.f }, low);
        // static city: nothing turns; the camera does the moving
        // dusk then night: the scene's own sun (a copy lives in scene->lights) goes down and blue,
        // the sky light drops, and the ground and streets darken with it
        const float night = sm(s, 13.0, 16.5);
        g3d::Light& sun = p.scene->lights[0];
        sun.position = { 6.f, 9.f - 7.5f * night, 4.f };
        sun.color = mixC(mkColor(0xfff0d8), mkColor(0x7f95cc), night);
        sun.intensity = 1.5f * (1 - 0.62f * night);
        p.scene->ambient = 0.5f - 0.15f * night;
        p.scene->background = mixC(mkColor(0x18222e), mkColor(0x101a32), night);
        p.ground->material.color = mixC(mkColor(0x2c3a36), mkColor(0x222c44), night);
        p.streets->material.color = mixC(mkColor(0xffffff), mkColor(0xa4b0cc), night);
        g3d::render(*p.scene, t, cx);
    };
    root->add(0, TOTAL)->fn = [get](const Ctx& cx, int t) { overlay(cx, t, get()); };
    root->add((int)(CH[3] * FPS), TOTAL - (int)(CH[3] * FPS))->fn = [](const Ctx& cx, int t) { endCard(cx, t); };
    TNode* logo = prefab::use(root, (int)(CH[3] * FPS) + 60, TOTAL - (int)(CH[3] * FPS) - 60, "raymotion-logo",
                              Json::parse(R"({"size": 56, "layout": "horizontal", "tagline": "video as code", "delay": 2, "ink": "#f1ede2", "accent": "#2fc4b2"})"));
    logo->props.pos = { 960 - 150, 930 };
    root->add((int)(CH[3] * FPS), TOTAL - (int)(CH[3] * FPS))->fn = [](const Ctx& cx, int t) {
        dr::text(code::font(false), faded(cx, rampS(t / 30.0, 20.2, 20.6)), "github.com/pebaryan/raymotion", { 960 - 30, 930 }, 26, 0, SUB, 0, 0.5f);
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
