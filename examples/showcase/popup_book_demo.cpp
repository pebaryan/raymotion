// popup_book_demo.cpp -- "popup-book-demo": the engine showcase for g3d::PopupBook. One pop-up book on a
// wooden desk under a lamp, three spreads, each a different mechanism: a house that is a parallel fold (a
// four-bar linkage), firs that are v-folds under a floating cloud, and a pull tab that swings a sun over the
// sea. Every pose comes from one number, `turn` (and the pull stroke); nothing is placed by hand. The amber
// traces lie on the folds and links doing the work, projected each frame from the book's own geometry, and the
// gauges are read from the book at draw time: spreadOpen, the worst glue error in millimetres, the stroke and the
// flap angle (docs/popup-book-demo-brief.md).
//   raymotion render popup-book-demo
#include "rmtn/raymotion.hpp"
#include "procgen.hpp"

#include <raymath.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace rmtn {
namespace {

constexpr int W = 1920, H = 1080, FPS = 30, TOTAL = 900;          // 30 s
constexpr double END_S = TOTAL / 30.0;

// Film times (seconds). Picture, sound and labels all read these.
constexpr double LIFT0 = 1.0, LIFT1 = 3.0;                        // the cover lifts: turn 0 -> 0.5
constexpr double LEAF1_0 = 9.0, LEAF1_1 = 10.8;                   // leaf 1 turns: turn 0.5 -> HOLD1
constexpr double LEAF2_0 = 16.5, LEAF2_1 = 18.3;                  // leaf 2 turns: turn HOLD1 -> 2.5
constexpr double STROKE0 = 19.0, STROKE1 = 22.0;                  // the pull stroke
constexpr double END_CARD_S = 24.0;
constexpr float HOLD0 = 0.5f, HOLD1 = 1.7f, HOLD2 = 2.5f;         // the turn each spread is shown at
constexpr float STROKE_MAX = 0.038f;                              // metres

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
float lerpf(float a, float b, float k) { return a + (b - a) * k; }

// Deterministic value noise.
float vnoise(float x, uint64_t seed) {
    const int xi = (int)std::floor(x);
    const float f = x - xi;
    auto h = [&](int i) { return rnd01(seed, (uint64_t)(i & 0xffffff)); };
    const float u = f * f * (3 - 2 * f);
    return (float)(h(xi) + (h(xi + 1) - h(xi)) * u);
}

// ---------------------------------------------------------------- the clock: turn and stroke from t
// The turn is pure in t. Between holds it eases; during a hold it breathes by a few degrees so the gauges move.
float turnAt(double s) {
    float turn = 0;
    turn += HOLD0 * sm(s, LIFT0, LIFT1);
    turn += (HOLD1 - HOLD0) * sm(s, LEAF1_0, LEAF1_1);
    turn += (HOLD2 - HOLD1) * sm(s, LEAF2_0, LEAF2_1);
    auto breathe = [&](double a, double b, double phase) {
        const float win = sm(s, a + 0.6, a + 1.6) * (1 - sm(s, b - 1.4, b - 0.4));
        return 0.022f * win * (float)std::sin((s - a) * 2 * 3.14159265 / 4.2 + phase);
    };
    turn += breathe(LIFT1, LEAF1_0, 0.0) + breathe(LEAF1_1, LEAF2_0, 0.0) + breathe(LEAF2_1, END_CARD_S, 0.0);
    return turn;
}
float strokeAt(double s) { return STROKE_MAX * sm(s, STROKE0, STROKE1); }

// ---------------------------------------------------------------- the prints (page frame: x to the reader's right, y down the page, metres)
constexpr float PW = 0.20f, PD = 0.14f;
const Color GILT = mkColor(0xe2bd6a);

void printCover(const Ctx& c, int) {                                // spine at the top
    dr::rect(c, 0, 0, PW, PD, mkColor(0x1c4d52));
    dr::rect(c, 0.010f, 0.010f, PW - 0.020f, PD - 0.020f, GILT);
    dr::rect(c, 0.0125f, 0.0125f, PW - 0.025f, PD - 0.025f, mkColor(0x1c4d52));
    dr::rect(c, 0.017f, 0.017f, PW - 0.034f, PD - 0.034f, withAlpha(GILT, 0.55f));
    dr::rect(c, 0.0185f, 0.0185f, PW - 0.037f, PD - 0.037f, mkColor(0x1c4d52));
    dr::circle(c, { 0.100f, 0.044f }, 0.0085f, GILT);                // a small sun and a house
    const Vector2 roof[3] = { { 0.0805f, 0.1015f }, { 0.100f, 0.0825f }, { 0.1195f, 0.1015f } };
    dr::fillPoly(c, roof, 3, GILT);
    dr::rect(c, 0.0855f, 0.1015f, 0.029f, 0.014f, GILT);
    dr::rect(c, 0.0975f, 0.1075f, 0.005f, 0.0085f, mkColor(0x1c4d52));
    dr::text(bold(), c, "A DAY OUT", { 0.100f, 0.056f }, 0.0235f, 0.0012f, mkColor(0xf3e6bf), 0.5, 0);
}

void gradV(const Ctx& c, float x, float y, float w, float h, Color top, Color bottom, int bands = 160) {
    for (int i = 0; i < bands; i++) {
        const float a = (float)i / bands;
        dr::rect(c, x, y + h * a, w, h / bands + 0.0004f, mixC(top, bottom, a + 0.5f / bands));
    }
}
void hillBand(const Ctx& c, float yBase, float amp, float freq, uint64_t seed, float yBottom, Color col) {
    std::vector<Vector2> p;
    for (int i = 0; i <= 40; i++) {
        const float x = PW * (float)i / 40;
        p.push_back({ x, yBase - amp * vnoise(x * freq, seed) });
    }
    p.push_back({ PW, yBottom }); p.push_back({ 0, yBottom });
    dr::fillPoly(c, p.data(), (int)p.size(), col);
}
void puffs(const Ctx& c, float x, float y, float r, Color col) {
    dr::circle(c, { x - r * 0.9f, y + r * 0.2f }, r * 0.7f, col);
    dr::circle(c, { x, y }, r, col);
    dr::circle(c, { x + r * 1.0f, y + r * 0.25f }, r * 0.75f, col);
    dr::rect(c, x - r * 1.5f, y + r * 0.2f, r * 3.1f, r * 0.8f, col);
}

void printSky0(const Ctx& c, int) {                                  // spread 0, standing page: top is the free edge
    gradV(c, 0, 0, PW, PD, mkColor(0x78bde6), mkColor(0xd6ecf2));
    dr::circle(c, { 0.162f, 0.030f }, 0.013f, mkColor(0xfff0a8));
    puffs(c, 0.050f, 0.034f, 0.0085f, mkColor(0xffffff));
    puffs(c, 0.118f, 0.050f, 0.0065f, withAlpha(mkColor(0xffffff), 0.9f));
    hillBand(c, 0.100f, 0.030f, 3.0f, 11, PD, mkColor(0x8fbf93));
    hillBand(c, 0.112f, 0.024f, 4.5f, 12, PD, mkColor(0x72a875));
}
void printLawn(const Ctx& c, int) {                                  // spread 0, right page: the spine is the top
    dr::rect(c, 0, 0, PW, PD, mkColor(0x88b968));
    for (int i = 0; i < 7; i++) dr::rect(c, 0, 0.012f + 0.019f * i, PW, 0.0085f, withAlpha(mkColor(0x74a85a), 0.55f));
    dr::rect(c, 0, 0, PW, 0.008f, mkColor(0x6c9f52));
    const Vector2 path[4] = { { 0.0905f, 0.034f }, { 0.1095f, 0.034f }, { 0.128f, PD }, { 0.072f, PD } };
    dr::fillPoly(c, path, 4, mkColor(0xddcb9b));
    for (int k = 0; k < 2; k++) {                                    // hedges either side of the path
        const float x = k ? 0.138f : 0.026f;
        dr::roundRect(c, x, 0.092f, 0.036f, 0.012f, 0.006f, mkColor(0x4f8a4a));
        dr::roundRect(c, x + 0.004f, 0.086f, 0.028f, 0.010f, 0.005f, mkColor(0x5f9a56));
    }
    for (int i = 0; i < 18; i++) {                                   // flowers: deterministic scatter off the path
        const float x = 0.012f + 0.176f * (float)rnd01(31, i), y = 0.052f + 0.082f * (float)rnd01(32, i);
        const float pathHalf = 0.0095f + 0.0095f * std::clamp((y - 0.034f) / 0.106f, 0.f, 1.f) * 2.0f;
        if (std::fabs(x - 0.10f) < pathHalf + 0.004f) continue;
        dr::circle(c, { x, y }, 0.0026f, i % 2 ? mkColor(0xf6e27a) : mkColor(0xf0a3b8));
    }
}

void printSky1(const Ctx& c, int) {                                  // spread 1, standing page: a warm morning
    gradV(c, 0, 0, PW, PD, mkColor(0xb8c9ea), mkColor(0xf8dcc2));
    dr::circle(c, { 0.040f, 0.052f }, 0.011f, mkColor(0xfff3dc));
    hillBand(c, 0.104f, 0.022f, 2.2f, 21, PD, mkColor(0xa9b8cf));
    hillBand(c, 0.117f, 0.017f, 3.0f, 22, PD, mkColor(0x8fae9c));
    hillBand(c, 0.129f, 0.011f, 4.0f, 23, PD, mkColor(0x7d9f84));
}
void printHill(const Ctx& c, int) {                                  // spread 1, right page: rolling meadow under the trees
    dr::rect(c, 0, 0, PW, PD, mkColor(0x7fae62));
    for (int k = 0; k < 4; k++) {
        std::vector<Vector2> p;
        const float y0 = 0.020f + 0.034f * k;
        for (int i = 0; i <= 30; i++) { const float x = PW * i / 30.f; p.push_back({ x, y0 + 0.016f * vnoise(x * 5 + k * 3, 41 + k) }); }
        p.push_back({ PW, PD }); p.push_back({ 0, PD });
        dr::fillPoly(c, p.data(), (int)p.size(), mixC(mkColor(0x7fae62), mkColor(0x9cc470), 0.25f + 0.2f * k));
    }
    dr::rect(c, 0, 0, PW, 0.008f, mkColor(0x6c9f52));
    for (int i = 0; i < 22; i++)
        dr::circle(c, { 0.010f + 0.18f * (float)rnd01(51, i), 0.040f + 0.09f * (float)rnd01(52, i) }, 0.0022f, i % 3 ? mkColor(0xf6e27a) : mkColor(0xffffff));
}

constexpr float HORIZON = 0.052f;                                    // spread 2: the horizon on the right page
void printSky2(const Ctx& c, int) {                                  // spread 2, standing page: the sky over the sea
    gradV(c, 0, 0, PW, PD, mkColor(0x34508f), mkColor(0xf6d8a0), 220);
    for (int i = 0; i < 9; i++) dr::circle(c, { 0.010f + 0.022f * (float)i + 0.010f * (float)rnd01(61, i), 0.008f + 0.040f * (float)rnd01(62, i) }, 0.0014f, withAlpha(mkColor(0xfff3c8), 0.7f));
    puffs(c, 0.052f, 0.078f, 0.0075f, withAlpha(mkColor(0xffe9cc), 0.85f));
    puffs(c, 0.150f, 0.062f, 0.0090f, withAlpha(mkColor(0xffe9cc), 0.8f));
}
void printSea(const Ctx& c, int) {                                   // spread 2, right page (the back cover's inside): the spine is the top
    gradV(c, 0, 0, PW, HORIZON, mkColor(0xf6d8a0), mkColor(0xf6d8a0), 2);
    dr::rect(c, 0, HORIZON - 0.0015f, PW, 0.0015f, mkColor(0xf3b97a));
    for (int i = 0; i < 4; i++) {                                    // far islands on the horizon
        const float x = 0.020f + 0.050f * i + 0.018f * (float)rnd01(71, i);
        dr::fillPoly(c, std::array<Vector2, 3>{ Vector2{ x, HORIZON }, Vector2{ x + 0.009f, HORIZON - 0.005f - 0.003f * i }, Vector2{ x + 0.022f, HORIZON } }.data(), 3, mkColor(0xa6805f));
    }
    gradV(c, 0, HORIZON, PW, PD - HORIZON, mkColor(0x3d86ad), mkColor(0x1f5c88), 90);
    for (int i = 0; i < 46; i++) {                                   // wave dashes, longer towards the viewer
        const float y = HORIZON + 0.006f + (PD - HORIZON - 0.020f) * (float)rnd01(81, i);
        const float len = 0.004f + 0.012f * (y - HORIZON) / (PD - HORIZON);
        dr::rect(c, 0.006f + 0.188f * (float)rnd01(82, i), y, len, 0.0012f, withAlpha(mkColor(0xe9f6ff), 0.75f));
    }
    dr::rect(c, 0, PD - 0.012f, PW, 0.012f, mkColor(0xe6d3a3));      // sand at the near edge
}

// The house strip (sheet coordinates: u across 0..0.10, v along from the first tab's free edge): tab, wall, roof, tab.
constexpr float HS_X0 = 0.05f, HS_X1 = 0.15f, HS_DA = 0.035f, HS_DB = 0.065f, HS_TAB = 0.012f;
constexpr float HS_V1 = HS_TAB, HS_V2 = HS_TAB + HS_DB, HS_V3 = HS_V2 + HS_DA;      // fold lines along the strip
struct Win { float x0, x1, s0, s1; };                               // a window cut in the wall: x from the span's start, s from the wall's top (negative = down)
constexpr Win HOUSE_WIN[2] = { { 0.013f, 0.033f, -0.047f, -0.027f }, { 0.067f, 0.087f, -0.047f, -0.027f } };

void printHouse(const Ctx& c, int) {
    const float Wd = HS_X1 - HS_X0;
    dr::rect(c, -0.01f, -0.01f, Wd + 0.02f, 0.2f, mkColor(0xf2e3c0));                 // wall
    dr::rect(c, -0.01f, HS_V1, Wd + 0.02f, 0.0035f, mkColor(0xb9a77f));               // plinth
    dr::rect(c, -0.01f, HS_V2, Wd + 0.02f, HS_DA + HS_TAB + 0.02f, mkColor(0xb4443a));  // roof
    for (int r = 0; r < 5; r++) dr::rect(c, -0.01f, HS_V2 + 0.0035f + 0.0068f * r, Wd + 0.02f, 0.0018f, mkColor(0x8e2f27));
    dr::rect(c, -0.01f, HS_V2 - 0.0030f, Wd + 0.02f, 0.0030f, mkColor(0x8e2f27));       // the eave
    dr::rect(c, 0.0405f, HS_V1 + 0.0035f, 0.019f, 0.027f, mkColor(0x7a4a2a));           // door
    dr::rect(c, 0.0405f, HS_V1 + 0.0035f, 0.019f, 0.0016f, mkColor(0x5a3318));
    dr::circle(c, { 0.0562f, HS_V1 + 0.0175f }, 0.0014f, GILT);
    for (const Win& w : HOUSE_WIN) {                                                    // frames and flower boxes around the cut windows
        const float y0 = HS_V2 + w.s0, y1 = HS_V2 + w.s1, e = 0.0032f;
        dr::rect(c, w.x0 - e, y0 - e, w.x1 - w.x0 + 2 * e, y1 - y0 + 2 * e, mkColor(0x4f7fa8));
        dr::rect(c, w.x0 - 0.002f, y1 + 0.001f, w.x1 - w.x0 + 0.004f, 0.0045f, mkColor(0x6b4a30));
        for (int k = 0; k < 4; k++) dr::circle(c, { w.x0 + 0.003f + 0.0047f * k, y1 + 0.0012f }, 0.0018f, k % 2 ? mkColor(0xf0a3b8) : mkColor(0xf6e27a));
    }
}

constexpr float CL_A = 0.022f, CL_W = 0.0045f;                      // scallop reach and support width
constexpr float CL_DA = 0.045f, CL_DB = 0.07f, CL_TAB = 0.012f, CL_V2 = CL_TAB + CL_DB, CL_V3 = CL_V2 + CL_DA;   // the cloud strip's folds
void printCloud(const Ctx& c, int) {                                // the supports are muted card; the plate (v between the two upper folds) is the cloud
    // the supports wear the page behind them: meadow green at the foot, through the hazy hills, into the sky at the plate
    // Colour stops measured off the lit render (the posts face the lamp, so each is printed darker than the page it hides):
    // sky at the plate, a hazy hill band, the green hills, then the meadow at the foot. f runs from the plate (0) to the foot (1).
    struct Stop { float f; Color col; };
    const Stop stops[8] = { { 0.00f, mkColor(0xbbb0a9) }, { 0.16f, mkColor(0xbbb0a9) }, { 0.21f, mkColor(0xa3acb7) }, { 0.27f, mkColor(0xa3acb7) },
                            { 0.33f, mkColor(0x8ba38c) }, { 0.70f, mkColor(0x8ba38c) }, { 0.78f, mkColor(0x71954d) }, { 1.00f, mkColor(0x71954d) } };
    const int n = 80;
    for (int i = 0; i < n; i++) {
        const float v = CL_V2 * (float)i / n;
        const float f = std::clamp(1.f - (v - CL_TAB) / (CL_V2 - CL_TAB), 0.f, 1.f);
        Color col = stops[7].col;
        for (int j = 0; j < 7; j++) if (f <= stops[j + 1].f) { col = mixC(stops[j].col, stops[j + 1].col, (f - stops[j].f) / (stops[j + 1].f - stops[j].f)); break; }
        dr::rect(c, -0.05f, v, 0.3f, CL_V2 / n + 0.0004f, col);
    }
    dr::rect(c, -0.05f, CL_V2, 0.3f, CL_DA + 0.02f, mkColor(0xf8faff));
    const float m = CL_V2 + CL_DA * 0.5f;
    dr::circle(c, { 0.023f, m + 0.004f }, 0.010f, mkColor(0xdfe8f6));
    dr::circle(c, { 0.043f, m - 0.002f }, 0.013f, mkColor(0xdfe8f6));
    dr::circle(c, { 0.063f, m + 0.004f }, 0.010f, mkColor(0xdfe8f6));
}

void printSlider(const Ctx& c, int) {
    dr::rect(c, -0.05f, -0.05f, 0.2f, 0.3f, mkColor(0xd9483b));
    for (int k = 0; k < 6; k++) dr::rect(c, -0.05f, 0.003f + 0.012f * k, 0.2f, 0.0035f, mkColor(0xf4c2b8));
    dr::text(bold(), c, "PULL", { 0.007f, 0.012f }, 0.0075f, 0.0003f, mkColor(0xffffff), 0.5, 0);
}
void printSun(const Ctx& c, int) {                                  // the flap: arm and a sun disc (flap coordinates, the pivot at the origin)
    dr::rect(c, -0.08f, -0.08f, 0.16f, 0.16f, mkColor(0xe9a92f));
    dr::circle(c, { -0.040f, 0.0f }, 0.0125f, mkColor(0xffd84a));
    dr::circle(c, { -0.040f, 0.0f }, 0.0075f, mkColor(0xffeb8a));
}

// ---------------------------------------------------------------- the book
struct Parts { int house = -1, tree[3] = { -1, -1, -1 }, cloud = -1, pull = -1; };

// The cloud strip: supports at both ends and a plate between, whose two ends are scalloped. u across, v along (see Step::outline).
std::vector<Vector2> cloudOutline(float Wd, float v1, float v2, float v3, float vend) {
    const float a = CL_A, w = CL_W, e = 3e-4f;
    auto bump = [](float s) { return std::sqrt(std::max(0.f, std::sin(3.14159265f * s))) * (0.7f + 0.3f * std::sin(3.f * 3.14159265f * s + 0.7f)); };
    (void)v1;
    std::vector<Vector2> p = { { a, 0 }, { a + w, 0 }, { a + w, v2 + e }, { Wd - a - w, v2 + e }, { Wd - a - w, 0 }, { Wd - a, 0 }, { Wd - a, v2 + e } };
    const int n = 12;
    for (int k = 1; k < n; k++) { const float s = (float)k / n; p.push_back({ Wd - a + a * bump(s), v2 + e + s * (v3 - e - v2 - e) }); }
    p.push_back({ Wd - a, v3 - e }); p.push_back({ Wd - a, vend }); p.push_back({ Wd - a - w, vend }); p.push_back({ Wd - a - w, v3 - e });
    p.push_back({ a + w, v3 - e }); p.push_back({ a + w, vend }); p.push_back({ a, vend }); p.push_back({ a, v3 - e });
    for (int k = n - 1; k >= 1; k--) { const float s = (float)k / n; p.push_back({ a - a * bump(s), v2 + e + s * (v3 - e - v2 - e) }); }
    p.push_back({ a, v2 + e });
    return p;
}

// The sun's flap: an arm from the crank pin to a disc, in flap coordinates (the pivot at the origin).
std::vector<Vector2> sunFlap() {
    const float cx = -0.040f, R = 0.0185f, r = 0.0135f, a = 0.0055f;
    std::vector<Vector2> p = { { 0.030f, -a }, { 0.030f, a } };
    const float a0 = std::asin(a / r) * 0.9f;                                    // where the arm leaves the disc
    p.push_back({ cx + std::sqrt(r * r - a * a), a });
    const int rays = 12;
    const float from = std::asin(a / R) + 0.05f, to = 2 * 3.14159265f - from;
    for (int i = 0; i <= rays * 2; i++) {
        const float th = from + (to - from) * (float)i / (rays * 2);
        const float rr = (i % 2 == 0) ? R : r;
        p.push_back({ cx + rr * std::cos(th), rr * std::sin(th) });
    }
    p.push_back({ cx + std::sqrt(r * r - a * a), -a });
    (void)a0;
    return p;
}

struct BookP {
    std::shared_ptr<g3d::Scene> scene;
    g3d::PopupBookPtr book;
    Parts parts;
};
using BookPtr = std::shared_ptr<BookP>;

g3d::PopupCard::VFold treeFold(float x, float alpha, float phi, float L, float G, float tw, int tiers, bool light) {
    g3d::PopupCard::VFold v;
    v.x = x; v.alphaA = v.alphaB = alpha; v.phiA = v.phiB = phi;
    v.foldLength = L; v.glueLength = G; v.tabWidth = 0.010f;
    for (int k = 0; k < tiers; k++) {                                          // fir tiers: (s along the centre fold, w across it)
        const float a = 0.26f + (0.74f / tiers) * k, b = a + (0.74f / tiers) * 0.78f;
        const float w = tw * (1.0f - 0.8f * (float)k / tiers);
        v.profile.push_back({ L * a, w });
        v.profile.push_back({ L * b, w * 0.5f });
    }
    const Color c = light ? mkColor(0x59b05f) : mkColor(0x2f7d49);
    v.dress = [c](g3d::Sheet& s) { s.front.color = c; s.back.color = mixC(c, mkColor(0x1c3a26), 0.2f); s.edgeColor = mixC(c, mkColor(0x1c3a26), 0.3f); };
    return v;
}

BookPtr makeBook() {
    auto p = std::make_shared<BookP>();
    p->scene = std::make_shared<g3d::Scene>();
    g3d::Scene& scene = *p->scene;
    scene.camera.fov = 30;
    scene.background = mkColor(0x14100d);
    scene.skyColor = mkColor(0xa89883); scene.groundColor = mkColor(0x3a2c22);
    scene.ambient = 0.30f;
    scene.fogColor = mkColor(0x14100d); scene.fogNear = 0.75f; scene.fogFar = 1.55f;
    // the desk lamp: a warm key from the upper left with a tight shadow map (the leaves of a pile are millimetres apart),
    // and a faint cool fill from the right
    g3d::Light lamp = g3d::Light::directional({ -0.34f, 0.72f, 0.52f }, mkColor(0xffe0b4), 1.35f, true);
    lamp.target = { 0.10f, 0.0f, 0.03f };
    lamp.shadowExtent = 0.45f; lamp.shadowBias = 0.0015f;
    scene.lights.push_back(lamp);
    g3d::Light fill = g3d::Light::directional({ 0.6f, 0.5f, 0.8f }, mkColor(0xd6e2ff), 0.38f, false);
    fill.target = lamp.target;
    scene.lights.push_back(fill);
    g3d::Light bounce = g3d::Light::directional({ 0.1f, -0.8f, 0.45f }, mkColor(0xffd9b0), 0.55f, false);    // the desk's bounce: lights the undersides of turning leaves
    bounce.target = lamp.target;
    scene.lights.push_back(bounce);

    {   // the desk: planks along x, a plain procedural grain, drawn once
        auto tex = std::make_shared<g3d::DynamicTexture>();
        tex->width = tex->height = 1024; tex->supersample = 1; tex->every = 100000; tex->mipmaps = true;
        tex->draw = [](const Ctx& c, int) {
            for (int row = 0; row < 1024; row++) {
                const int plank = row / 128;
                const float base = 0.45f + 0.20f * (float)rnd01(91, plank);
                const float ripple = 0.5f * vnoise(row * 0.55f, 92 + plank) + 0.5f * vnoise(row * 0.09f, 97 + plank);
                for (int x = 0; x < 1024; x += 16) {
                    const float along = vnoise(x * 0.012f + row * 0.03f, 93 + plank);
                    float k = base + 0.18f * (ripple - 0.5f) + 0.12f * (along - 0.5f);
                    if (row % 128 < 2) k *= 0.55f;                                                     // the gap between planks
                    dr::rect(c, (float)x, (float)row, 16.5f, 1.2f, mixC(mkColor(0x2c1d12), mkColor(0x8b6240), std::clamp(k, 0.f, 1.f)));
                }
            }
        };
        auto* desk = scene.add(g3d::Geometry::plane(2.4f, 2.4f));
        desk->name = "desk";
        desk->position = { 0.10f, -0.0016f - 0.0001f, 0.0f };
        desk->material.dynamicMap = tex;
        desk->material.roughness = 0.78f;
        desk->material.castShadow = false;
    }

    auto book = std::make_shared<g3d::PopupBook>();
    p->book = book;
    book->width = PW; book->depth = PD; book->fan = 3.5f;
    book->pageColor = Color{ 246, 241, 228, 255 };
    book->coverColor = WHITE;
    Parts& pt = p->parts;
    {   // spread 0: a house, a box glued to both pages (windows are cut in its wall)
        auto s0 = book->addSpread();
        g3d::PopupCard::Step house;
        house.x0 = HS_X0; house.x1 = HS_X1; house.dA = HS_DA; house.dB = HS_DB; house.tabA = HS_TAB;
        for (const Win& w : HOUSE_WIN) house.windows.push_back({ { w.x0, w.s0 }, { w.x1, w.s0 }, { w.x1, w.s1 }, { w.x0, w.s1 } });
        house.dress = [](g3d::Sheet& s) { s.drawFront = printHouse; s.front.color = WHITE; s.back.color = mkColor(0xcdbf9c); s.edgeColor = mkColor(0xd8c9a4); };
        pt.house = s0->addStep(house);
    }
    {   // spread 1: three firs (v-folds across the spine) and a floating cloud
        auto s1 = book->addSpread();
        pt.tree[0] = s1->addVFold(treeFold(0.056f, 60, 60, 0.110f, 0.070f, 0.028f, 5, false));
        pt.tree[1] = s1->addVFold(treeFold(0.084f, 60, 60, 0.075f, 0.048f, 0.020f, 4, true));
        pt.tree[2] = s1->addVFold(treeFold(0.110f, 60, 60, 0.095f, 0.050f, 0.024f, 4, false));
        g3d::PopupCard::Step cloud;
        cloud.x0 = 0.134f; cloud.x1 = 0.200f; cloud.dA = CL_DA; cloud.dB = CL_DB; cloud.tabA = cloud.tabB = CL_TAB;
        const float Wd = cloud.x1 - cloud.x0, v1 = cloud.tabA, v2 = v1 + cloud.dB, v3 = v2 + cloud.dA, vend = v3 + cloud.tabB;
        cloud.supportWidth = CL_W;
        cloud.outline = cloudOutline(Wd, v1, v2, v3, vend);
        cloud.tabAU = cloud.tabBU = CL_A + CL_W / 2;
        cloud.dress = [](g3d::Sheet& s) { s.drawFront = printCloud; s.front.color = WHITE; s.back.color = mkColor(0xdfe8f2); s.edgeColor = mkColor(0xe4ebf5); };
        pt.cloud = s1->addLayer(cloud);
    }
    {   // spread 2: a pull tab; the flap is a sun on an arm
        auto s2 = book->addSpread();
        g3d::PopupCard::Pull pull;
        pull.sliderX = 0.10f; pull.pivot = { 0.10f, 0.065f };
        pull.flap = sunFlap();
        pull.stroke = STROKE_MAX;
        pull.dress = [](g3d::Sheet& s, int which) {
            if (which == 0) { s.drawFront = printSlider; s.front.color = WHITE; }
            else if (which == 1) { s.front.color = s.back.color = mkColor(0xd9b13a); }
            else { s.drawFront = printSun; s.front.color = WHITE; s.back.color = mkColor(0xd09a28); }
        };
        pt.pull = s2->addPull(pull);
    }
    book->frontCover = printCover;
    book->leftPage[0] = printSky0;  book->rightPage[0] = printLawn;
    book->leftPage[1] = printSky1;  book->rightPage[1] = printHill;
    book->leftPage[2] = printSky2;  book->rightPage[2] = printSea;
    book->up = [](int t, g3d::PopupBook& b) {
        const double s = t / 30.0;
        b.turn = turnAt(s);
        if (b.cards.size() > 2 && !b.cards[2]->pulls.empty()) b.cards[2]->pulls[0] = strokeAt(s);
    };
    g3d::addPopupBook(scene, book);
    return p;
}

// ---------------------------------------------------------------- the camera: one eased move through four framings
g3d::Camera shotCamera(double s) {
    struct K { Vector3 pos, tgt; float fov; };
    const K closed = { { 0.120f, 0.44f, 0.46f }, { 0.100f, 0.0f, 0.065f }, 30.f };
    const K house  = { { 0.165f, 0.220f, 0.560f }, { 0.100f, 0.040f, 0.085f }, 30.f };
    const K trees  = { { 0.200f, 0.270f, 0.660f }, { 0.108f, 0.040f, 0.070f }, 24.f };
    const K sea    = { { 0.140f, 0.250f, 0.640f }, { 0.100f, 0.055f, 0.085f }, 30.f };
    const K out    = { { 0.130f, 0.240f, 0.580f }, { 0.100f, 0.020f, 0.060f }, 30.f };
    auto mix = [](const K& a, const K& b, float k) { return K{ Vector3Lerp(a.pos, b.pos, k), Vector3Lerp(a.tgt, b.tgt, k), lerpf(a.fov, b.fov, k) }; };
    K k = mix(closed, house, sm(s, LIFT0 - 0.2, LIFT1 + 1.0));
    k = mix(k, trees, sm(s, LEAF1_0 - 0.3, LEAF1_1 + 1.2));
    k = mix(k, sea, sm(s, LEAF2_0 - 0.3, LEAF2_1 + 2.0));
    k = mix(k, out, sm(s, 23.0, 30.0));
    // a slow, small orbit during each hold so the frame breathes (it returns to zero at both ends, with zero speed)
    const struct { double a, b, deg; } drift[3] = { { 4.3, 8.6, 4.5 }, { 11.4, 16.2, -4.0 }, { 19.6, 23.4, 4.0 } };
    for (const auto& d : drift) {
        const float u = sm(s, d.a, d.b), bump = std::sin(3.14159265f * u);
        if (bump <= 0) continue;
        const float ang = (float)d.deg * bump * 3.14159265f / 180.f;
        Vector3 rel = Vector3Subtract(k.pos, k.tgt);
        rel = Vector3RotateByAxisAngle(rel, { 0, 1, 0 }, ang);
        rel.y *= 1.f + 0.035f * bump;
        k.pos = Vector3Add(k.tgt, rel);
    }
    g3d::Camera cam;
    cam.position = k.pos; cam.target = k.tgt; cam.upVector = { 0, 1, 0 }; cam.fov = k.fov;
    return cam;
}

// ---------------------------------------------------------------- labels (the house style of spritestack-demo)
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

const Chapter CHS[4] = {
    { "A book", "closed: the flattened pop-ups wait inside", "PopupBook  \xC2\xB7  fan  \xC2\xB7  turn" },
    { "Parallel fold", "the house is a box glued to both pages: a four-bar linkage", "addStep(Step{dA, dB})  \xC2\xB7  windows" },
    { "V-fold", "trees glued across the spine at two angles; the cloud floats on two supports", "addVFold  \xC2\xB7  addLayer" },
    { "Pull tab", "a slider and a link turn the sun on its pivot", "addPull  \xC2\xB7  flapAngle(part, stroke)" },
};

// A label's opacity: it starts to appear at `start`, has landed at `land`, and leaves over 0.4 s from `out`.
float vis(double s, double start, double land, double out) { return rampS(s, start, land) * (1 - rampS(s, out, out + 0.4)); }

// ---------------------------------------------------------------- the proof objects: amber traces from the book's own geometry
// A point in card space of spread i, to the screen through the scene camera.
bool toScreen(BookP& p, int spread, Vector3 cardPoint, const g3d::Camera& cam, Vector2& out) {
    const Vector3 w = Vector3Transform(cardPoint, p.book->spreadFrame(spread));
    return g3d::project(cam, w, { 0, 0, (float)W, (float)H }, out);
}
// A screen-space line as a quad wound the way dr::rect winds its triangles (the 3D pass leaves face culling on).
void thickLine(const Ctx& cx, Vector2 a, Vector2 b, float w, Color col) {
    const float dx = b.x - a.x, dy = b.y - a.y, len = std::max(1e-4f, std::sqrt(dx * dx + dy * dy));
    const Vector2 n{ -dy / len * w * 0.5f, dx / len * w * 0.5f };
    Vector2 q[4] = { { a.x + n.x, a.y + n.y }, { b.x + n.x, b.y + n.y }, { b.x - n.x, b.y - n.y }, { a.x - n.x, a.y - n.y } };
    const float cross = (q[1].x - q[0].x) * (q[2].y - q[0].y) - (q[1].y - q[0].y) * (q[2].x - q[0].x);
    if (cross < 0) { std::swap(q[0], q[3]); std::swap(q[1], q[2]); }
    dr::quad(cx, q[0], q[1], q[2], q[3], col);
}
// A segment between two card-space points, drawn on from `a` by `k` (0..1), amber with a soft halo.
void trace(const Ctx& cx, BookP& p, int spread, const g3d::Camera& cam, Vector3 a, Vector3 b, float k, float width = 7.f, float alpha = 1.f) {
    if (k <= 0) return;
    Vector2 sa, sb;
    if (!toScreen(p, spread, a, cam, sa) || !toScreen(p, spread, b, cam, sb)) return;
    const Vector2 e{ sa.x + (sb.x - sa.x) * k, sa.y + (sb.y - sa.y) * k };
    thickLine(cx, sa, e, width * 2.4f, withAlpha(mkColor(0x1a1208), 0.55f * alpha));       // a dark rim so the amber reads on cream and on sky
    thickLine(cx, sa, e, width, withAlpha(AMBER, alpha));
}
void traceDot(const Ctx& cx, BookP& p, int spread, const g3d::Camera& cam, Vector3 a, float k) {
    if (k <= 0) return;
    Vector2 sa;
    if (!toScreen(p, spread, a, cam, sa)) return;
    dr::circle(cx, sa, 12.f, withAlpha(AMBER, 0.2f * k));
    dr::circle(cx, sa, 6.5f, withAlpha(AMBER, k));
}
Vector3 foldEnd(g3d::PopupCard& card, int part, int fold, float s) {
    return Vector3Transform(card.sheet(part, 0).foldPoint(fold, s), card.sheetMatrix(part, 0));
}

// The worst distance, in millimetres, between a glue line as built and as wanted, over a spread's parts.
float worstGlueMm(g3d::PopupCard& card) {
    float worst = 0;
    for (int part = 0; part < card.partCount(); part++) {
        if (card.kind(part) == g3d::PopupCard::Kind::Pull) continue;
        for (const auto& e : card.glueEdges(part))
            worst = std::max(worst, std::max(Vector3Distance(e.a, e.wantA), Vector3Distance(e.b, e.wantB)));
    }
    return worst * 1000.f;
}

void overlay(const Ctx& cx, int t, BookP& p) {
    const double s = t / 30.0;
    // the book as it is at frame t, from the same functions the scene's `up` uses
    g3d::PopupBook& book = *p.book;
    book.turn = turnAt(s);
    const float stroke = strokeAt(s);
    book.cards[2]->pulls[0] = stroke;
    book.pose();
    const g3d::Camera cam = shotCamera(s);

    captionCard(cx, CHS[0], vis(s, 0.7, 1.0, 2.4));
    captionCard(cx, CHS[1], vis(s, 2.9, 3.2, 8.6));
    captionCard(cx, CHS[2], vis(s, 8.7, 9.0, 16.1));
    captionCard(cx, CHS[3], vis(s, 16.2, 16.5, 23.6));
    char num[32];

    {   // chapter 1: the house. Open angle and glue error of spread 0; the step's fold lines in amber.
        const float g = vis(s, 3.8, 4.1, 8.6);
        if (g > 0) {
            std::snprintf(num, sizeof num, "%.0f", book.spreadOpen(0));
            gauge(cx, g, 0, "open angle, spread 0", num, "\xC2\xB0", book.spreadOpen(0) / 180.f);
            const float err = worstGlueMm(*book.cards[0]);
            std::snprintf(num, sizeof num, "%.2f", err);
            gauge(cx, g, 1, "worst glue error, spread 0", num, "mm", 1.f - err / 0.1f);
        }
        const float k = vis(s, 4.6, 4.9, 8.6);
        if (k > 0) {
            g3d::PopupCard& card = *book.cards[0];
            const float draw = sm(s, 4.6, 5.0);
            for (int f = 0; f < 3; f++) {
                const Vector3 a = foldEnd(card, p.parts.house, f, 0), b = foldEnd(card, p.parts.house, f, 1);
                trace(faded(cx, k), p, 0, cam, a, b, draw);
                traceDot(faded(cx, k), p, 0, cam, a, draw);                 // the hinge pins at the ends of each fold
                traceDot(faded(cx, k), p, 0, cam, b, draw > 0.99f ? 1.f : 0.f);
            }
        }
    }
    {   // chapter 2: the trees. One tree's centre fold (the two cones meet there) and its two glue lines.
        const float g = vis(s, 10.2, 10.5, 16.1);
        if (g > 0) {
            std::snprintf(num, sizeof num, "%.0f", book.spreadOpen(1));
            gauge(cx, g, 0, "open angle, spread 1", num, "\xC2\xB0", book.spreadOpen(1) / 180.f);
            const float err = worstGlueMm(*book.cards[1]);
            std::snprintf(num, sizeof num, "%.2f", err);
            gauge(cx, g, 1, "worst glue error, spread 1", num, "mm", 1.f - err / 0.1f);
        }
        const float k = vis(s, 11.2, 11.5, 16.1);
        if (k > 0) {
            g3d::PopupCard& card = *book.cards[1];
            const float draw = sm(s, 11.2, 11.6);
            const int tr = p.parts.tree[0];
            trace(faded(cx, k), p, 1, cam, foldEnd(card, tr, 1, 1), foldEnd(card, tr, 1, 0), draw, 8.f);        // from the tip down to the apex
            trace(faded(cx, k), p, 1, cam, foldEnd(card, tr, 0, 0), foldEnd(card, tr, 0, 1), draw, 3.f, 0.7f);
            trace(faded(cx, k), p, 1, cam, foldEnd(card, tr, 2, 0), foldEnd(card, tr, 2, 1), draw, 3.f, 0.7f);
        }
    }
    {   // chapter 3: the pull tab. Stroke and the sun's swing; the link in amber with a dot on each pin.
        g3d::PopupCard& card = *book.cards[2];
        const float g = vis(s, 18.7, 19.0, 23.6);
        if (g > 0) {
            std::snprintf(num, sizeof num, "%.1f", stroke * 1000.f);
            gauge(cx, g, 0, "stroke", num, "mm", stroke / STROKE_MAX);
            const float swing = card.flapAngle(p.parts.pull, 0) - card.flapAngle(p.parts.pull, stroke);
            const float swingMax = card.flapAngle(p.parts.pull, 0) - card.flapAngle(p.parts.pull, STROKE_MAX);
            std::snprintf(num, sizeof num, "%.0f", swing);
            gauge(cx, g, 1, "sun, swung by the link", num, "\xC2\xB0", swing / swingMax);
        }
        const float k = vis(s, 19.3, 19.6, 23.6);
        if (k > 0) {
            const float draw = sm(s, 19.3, 19.7);
            const float L = card.pull(p.parts.pull).link;
            const Vector3 a = card.point(p.parts.pull, 1, 0, { 0, 0 }, 0), b = card.point(p.parts.pull, 1, 0, { 0, L }, 0);
            trace(faded(cx, k), p, 2, cam, a, b, draw, 6.f);
            traceDot(faded(cx, k), p, 2, cam, a, draw);
            traceDot(faded(cx, k), p, 2, cam, b, draw > 0.99f ? 1.f : 0.f);
        }
    }
}

// ---------------------------------------------------------------- the end card
const struct { const char* call; const char* what; } API[5] = {
    { "PopupBook::addSpread()", "one PopupCard per spread, on one spine" },
    { "addStep  addVFold  addLayer", "a box, a tree and a floating cloud" },
    { "addPull  flapAngle(part, stroke)", "a slider and a link turn the sun" },
    { "book->turn", "one number opens, turns and closes every leaf" },
    { "glueEdges(part)", "the glue holds because the poses are solved" },
};

void endCard(const Ctx& cx, int t) {
    const double s = t / 30.0;
    const float scrim = sm(s, 0, 0.6);
    dr::rect(cx, 0, 0, W, H, withAlpha(mkColor(0x0c1016), 0.86f * scrim));
    const float k = rampS(s, 0.4, 0.8);
    const Ctx c = faded(cx, k);
    const char* title = "ONE SPINE. EVERY FOLD SOLVED.";
    const float w = MeasureTextEx(bold(), title, 84, 0).x;
    dr::text(bold(), c, title, { 960 - w / 2, 150 + 14 * (1 - k) }, 84, 0, INK, 0, 0);
    for (int i = 0; i < 5; i++) {
        const float a = rampS(s, 0.8 + i * 0.4, 1.1 + i * 0.4);
        if (a <= 0) continue;
        const Ctx l = faded(cx, a);
        const float y = 340 + i * 74 + 10 * (1 - a);
        dr::text(code::font(false), l, API[i].call, { 300, y }, 36, 0, AMBER, 0, 0);
        dr::text(regular(), l, API[i].what, { 1110, y + 4 }, 32, 0, SUB, 0, 0);
    }
}

// ---------------------------------------------------------------- the sound (same timing constants as the picture)
const std::string SOUND = "out/popup-book-demo-assets/book.wav";

void swish(procgen::Score& s, double t0, float amp) {                  // paper turning: a band of noise sweeping up and away
    procgen::Svf f;
    const int a = (int)(t0 * procgen::Score::RATE), len = (int)(0.45 * procgen::Score::RATE);
    for (int k = 0; k < len; k++) {
        const double u = (double)k / len;
        const float env = (float)std::pow(std::sin(3.14159265 * u), 1.6);
        s.put(a + k, f.bp(s.noise(), (float)(500 + 2600 * u), 0.35f, procgen::Score::RATE) * env * amp, 0.35f + 0.3f * (float)u, 0.18f, 0.0f);
    }
}
void slide(procgen::Score& s, double t0, double t1, float amp) {         // the tab sliding: noise following the stroke's speed
    procgen::Svf f, g;
    const int a = (int)(t0 * procgen::Score::RATE), len = (int)((t1 - t0) * procgen::Score::RATE);
    for (int k = 0; k < len; k++) {
        const double u = (double)k / len;
        const float speed = (float)(6 * u * (1 - u));
        const float n = s.noise();
        const float v = f.bp(n, 1400.f + 900.f * speed, 0.5f, procgen::Score::RATE) * 0.7f + g.lp(n, 260.f, 0.7f, procgen::Score::RATE) * 0.5f;
        s.put(a + k, v * speed * amp, 0.65f, 0.1f, 0.0f);
    }
}

void genSound(const std::string& path) {
    using procgen::Score;
    Score s(END_S + 0.5);
    const int n = (int)(END_S * Score::RATE);
    procgen::Svf air;                                                    // a room tone: the lamp, the desk
    for (int k = 0; k < n; k++) {
        const double t = (double)k / Score::RATE;
        const float fade = (float)std::min({ 1.0, t / 1.0, (END_S - t) / 2.0 });
        s.put(k, air.lp(s.noise(), 700, 0.6f, Score::RATE) * 0.035f * fade, 0.5f, 0.3f, 0.1f);
    }
    for (int q : { 55, 59, 62, 66 }) s.pad(0.0, 9.0, q, 0.030f, 700, 0.5f);           // chapters 0-1: G major seventh
    for (int q : { 57, 60, 64, 67 }) s.pad(9.0, 7.5, q, 0.028f, 800, 0.5f);           // chapter 2: up a step, A minor seventh
    for (int q : { 59, 62, 66, 69 }) s.pad(16.5, 7.5, q, 0.028f, 900, 0.5f);          // chapter 3: B minor seventh
    for (int q : { 55, 62, 67, 71 }) s.pad(END_CARD_S, 5.0, q, 0.032f, 800, 0.5f);    // the end card: the pad resolves home
    swish(s, LIFT0, 0.16f);
    swish(s, LEAF1_0, 0.17f);
    swish(s, LEAF2_0, 0.17f);
    s.tick(LIFT1 + 0.2, 0.09f);                                          // the house is up
    s.tick(LEAF1_1 + 0.1, 0.09f);                                        // the trees are up
    s.tick(LEAF2_1 + 0.1, 0.09f);                                        // the sea is up
    slide(s, STROKE0, STROKE1, 0.20f);
    s.bell(STROKE1, 84, 0.12f, 0.62f);                                   // the sun is up
    std::vector<float> mixed = s.mix();
    for (float& v : mixed) v = 0.7f * std::tanh(v * 1.3f / 0.7f);
    media::writeWav(path, mixed, Score::RATE);
}

}  // namespace

void registerPopupBookDemo(Registry& out) {
    Comp c;
    c.name = "popup-book-demo";
    c.w = W; c.h = H; c.fps = FPS;
    c.duration = TOTAL;
    c.background = mkColor(0x0c1016);
    auto holder = std::make_shared<BookPtr>();
    auto get = [holder]() -> BookP& { if (!*holder) *holder = makeBook(); return **holder; };    // built at the first frame that draws it

    TNode* root = addRoot(c.roots, 0, TOTAL);
    TNode* shot = root->add(0, TOTAL);
    shot->fn = [get](const Ctx& cx, int t) {
        BookP& p = get();
        p.scene->camera = shotCamera(t / 30.0);
        g3d::render(*p.scene, t, cx);
    };
    root->add(0, TOTAL)->fn = [get](const Ctx& cx, int t) { overlay(cx, t, get()); };
    const int endF = (int)(END_CARD_S * FPS), endLen = TOTAL - endF;
    root->add(endF, endLen)->fn = [](const Ctx& cx, int t) { endCard(cx, t); };
    TNode* logo = prefab::use(root, endF + 84, endLen - 84, "raymotion-logo",
                              Json::parse(R"({"size": 56, "layout": "horizontal", "tagline": "video as code", "delay": 2, "ink": "#f1ede2", "accent": "#2fc4b2"})"));
    logo->props.pos = { 960 - 150, 930 };
    root->add(endF, endLen)->fn = [](const Ctx& cx, int t) {            // t is local to the end card
        dr::text(code::font(false), faded(cx, rampS(t / 30.0, 3.2, 3.5)), "github.com/pebaryan/raymotion", { 960 - 30, 930 }, 26, 0, SUB, 0, 0.5f);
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
