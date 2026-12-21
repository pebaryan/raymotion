// paper_world.cpp -- a papercraft world: a landscape of stacked cut paper (rmtn/paper_world.hpp).
#include "rmtn/paper_world.hpp"
#include "rmtn/draw.hpp"
#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <stdexcept>

namespace rmtn {
namespace g3d {
namespace {

float hash01(int seed, int k) {
    unsigned v = (unsigned)(seed * 7919 + k * 104729 + 977);
    v ^= v >> 15; v *= 0x2c1b3c6dU; v ^= v >> 12; v *= 0x297a2d39U; v ^= v >> 15;
    return (v & 0xffff) / 65535.f;
}

// A few soft hills, placed from `seed` over a width x depth ground; 0..1.
std::function<float(float, float)> defaultHills(int seed, float width, float depth) {
    auto h01 = [seed](int k) {
        unsigned v = (unsigned)(seed * 7919 + k * 104729 + 12345);
        v ^= v >> 15; v *= 0x2c1b3c6dU; v ^= v >> 12; v *= 0x297a2d39U; v ^= v >> 15;
        return (v & 0xffff) / 65535.f;
    };
    struct Bump { float x, z, r, h; };
    std::vector<Bump> bumps;
    for (int k = 0; k < 5; k++)
        bumps.push_back({ (h01(k * 4) - 0.5f) * 0.8f * width, (h01(k * 4 + 1) - 0.5f) * 0.8f * depth,
                          (0.09f + 0.13f * h01(k * 4 + 2)) * std::max(width, depth), 0.5f + 0.8f * h01(k * 4 + 3) });
    return [bumps, width, depth](float x, float z) {
        float v = 0.02f;
        for (const Bump& b : bumps) v += b.h * std::exp(-((x - b.x) * (x - b.x) + (z - b.z) * (z - b.z)) / (b.r * b.r));
        v += 0.03f * std::sin(x / width * 14.f + 0.7f) * std::sin(z / depth * 11.f);
        return std::min(0.995f, 1.f - std::exp(-1.2f * v));
    };
}

float polyArea(const std::vector<Vector2>& p) {         // signed
    double a = 0;
    for (size_t i = 0; i < p.size(); i++) {
        const Vector2 &u = p[i], &v = p[(i + 1) % p.size()];
        a += (double)u.x * v.y - (double)v.x * u.y;
    }
    return (float)(a / 2);
}

bool inside(const std::vector<Vector2>& p, Vector2 q) {
    bool in = false;
    for (size_t i = 0, j = p.size() - 1; i < p.size(); j = i++) {
        if (((p[i].y > q.y) != (p[j].y > q.y)) && (q.x < (p[j].x - p[i].x) * (q.y - p[i].y) / (p[j].y - p[i].y) + p[i].x)) in = !in;
    }
    return in;
}

std::vector<Vector2> chaikin(const std::vector<Vector2>& p) {
    std::vector<Vector2> o;
    o.reserve(p.size() * 2);
    for (size_t i = 0; i < p.size(); i++) {
        const Vector2 a = p[i], b = p[(i + 1) % p.size()];
        o.push_back({ 0.75f * a.x + 0.25f * b.x, 0.75f * a.y + 0.25f * b.y });
        o.push_back({ 0.25f * a.x + 0.75f * b.x, 0.25f * a.y + 0.75f * b.y });
    }
    return o;
}

// Douglas-Peucker on a closed loop: drops points within `tol` of the chord that replaces them.
void dp(const std::vector<Vector2>& p, size_t i0, size_t i1, float tol, std::vector<char>& keep) {
    float worst = 0;
    size_t at = 0;
    const Vector2 a = p[i0], b = p[i1 % p.size()];
    const float len = std::max(1e-12f, std::hypot(b.x - a.x, b.y - a.y));
    for (size_t i = i0 + 1; i < i1; i++) {
        const float d = std::fabs((b.x - a.x) * (a.y - p[i].y) - (a.x - p[i].x) * (b.y - a.y)) / len;
        if (d > worst) { worst = d; at = i; }
    }
    if (worst > tol) {
        keep[at] = 1;
        dp(p, i0, at, tol, keep);
        dp(p, at, i1, tol, keep);
    }
}
std::vector<Vector2> simplify(const std::vector<Vector2>& in, float tol) {
    std::vector<Vector2> p;
    for (const Vector2& q : in)
        if (p.empty() || std::hypot(q.x - p.back().x, q.y - p.back().y) > 1e-5f) p.push_back(q);
    while (p.size() > 1 && std::hypot(p.front().x - p.back().x, p.front().y - p.back().y) <= 1e-5f) p.pop_back();
    if (p.size() < 4) return p;
    size_t far = 0;
    float best = 0;
    for (size_t i = 1; i < p.size(); i++) {
        const float d = std::hypot(p[i].x - p[0].x, p[i].y - p[0].y);
        if (d > best) { best = d; far = i; }
    }
    std::vector<char> keep(p.size(), 0);
    keep[0] = keep[far] = 1;
    dp(p, 0, far, tol, keep);
    std::vector<Vector2> shifted(p.begin(), p.end());
    shifted.push_back(p[0]);
    std::vector<char> keep2(shifted.size(), 0);
    keep2[far] = 1;
    dp(shifted, far, shifted.size() - 1, tol, keep2);
    std::vector<Vector2> o;
    for (size_t i = 0; i < p.size(); i++)
        if (keep[i] || (i >= far && keep2[i])) o.push_back(p[i]);
    return o.size() >= 3 ? o : p;
}

}  // namespace

std::vector<PaperRegion> paperContours(const std::function<float(float, float)>& f, float level, float width, float depth,
                                       int cells, int smoothing, float minArea) {
    const float longer = std::max(width, depth);
    const int nx = std::max(2, (int)std::lround(cells * width / longer)), nz = std::max(2, (int)std::lround(cells * depth / longer));
    const float dx = width / nx, dz = depth / nz;
    // Samples on (nx + 1) x (nz + 1) points, with a ring of "far below" samples round them so every cut closes
    // and sits on the border where the ground is high there.
    const int W = nx + 3, H = nz + 3;
    std::vector<float> v((size_t)W * H);
    for (int j = 0; j < H; j++)
        for (int i = 0; i < W; i++) {
            const bool ring = i == 0 || j == 0 || i == W - 1 || j == H - 1;
            v[(size_t)j * W + i] = ring ? -1e4f : f(-width / 2 + (i - 1) * dx, -depth / 2 + (j - 1) * dz);
        }
    auto pos = [&](int i, int j) { return Vector2{ -width / 2 + (i - 1) * dx, -depth / 2 + (j - 1) * dz }; };
    // A crossing is found on a grid edge: id = 2 * (j * W + i) + (0 horizontal i->i+1, 1 vertical j->j+1).
    std::map<long long, Vector2> at;
    auto cross = [&](int i0, int j0, int i1, int j1) {
        const long long id = 2LL * ((long long)std::min(j0, j1) * W + std::min(i0, i1)) + (j0 != j1 ? 1 : 0);
        if (!at.count(id)) {
            const float a = v[(size_t)j0 * W + i0], b = v[(size_t)j1 * W + i1];
            const float t = std::clamp((level - a) / (b - a), 0.f, 1.f);
            const Vector2 p = pos(i0, j0), q = pos(i1, j1);
            at[id] = { p.x + (q.x - p.x) * t, p.y + (q.y - p.y) * t };
        }
        return id;
    };
    std::map<long long, std::vector<long long>> next;     // crossing -> its (two) neighbours along the cut
    auto link = [&](long long a, long long b) { next[a].push_back(b); next[b].push_back(a); };
    for (int j = 0; j + 1 < H; j++)
        for (int i = 0; i + 1 < W; i++) {
            const float a = v[(size_t)j * W + i], b = v[(size_t)j * W + i + 1], c = v[(size_t)(j + 1) * W + i + 1], d = v[(size_t)(j + 1) * W + i];
            const int idx = (a >= level) | ((b >= level) << 1) | ((c >= level) << 2) | ((d >= level) << 3);
            if (idx == 0 || idx == 15) continue;
            auto e = [&](int k) {   // 0 bottom (a-b), 1 right (b-c), 2 top (d-c), 3 left (a-d)
                switch (k) {
                case 0: return cross(i, j, i + 1, j);
                case 1: return cross(i + 1, j, i + 1, j + 1);
                case 2: return cross(i, j + 1, i + 1, j + 1);
                default: return cross(i, j, i, j + 1);
                }
            };
            auto seg = [&](int p, int q) { link(e(p), e(q)); };
            const bool centre = (a + b + c + d) / 4 >= level;
            switch (idx) {
            case 1: case 14: seg(3, 0); break;
            case 2: case 13: seg(0, 1); break;
            case 3: case 12: seg(3, 1); break;
            case 4: case 11: seg(1, 2); break;
            case 6: case 9: seg(0, 2); break;
            case 7: case 8: seg(3, 2); break;
            case 5: if (centre) { seg(0, 1); seg(2, 3); } else { seg(3, 0); seg(1, 2); } break;
            case 10: if (centre) { seg(3, 0); seg(1, 2); } else { seg(0, 1); seg(2, 3); } break;
            }
        }
    // Chain the segments into closed loops.
    std::vector<std::vector<Vector2>> loops;
    std::map<long long, bool> used;
    for (auto& kv : next) {
        if (used[kv.first]) continue;
        std::vector<Vector2> loop;
        long long cur = kv.first, prev = -1;
        while (!used[cur]) {
            used[cur] = true;
            loop.push_back(at[cur]);
            const auto& nb = next[cur];
            long long nxt = -1;
            for (long long q : nb) if (q != prev && !used[q]) { nxt = q; break; }
            if (nxt < 0) break;
            prev = cur; cur = nxt;
        }
        if (loop.size() >= 3) loops.push_back(loop);
    }
    for (auto& l : loops) {
        for (int s = 0; s < smoothing; s++) l = chaikin(l);
        l = simplify(l, 0.0003f * longer);
    }
    const float floorArea = minArea > 0 ? minArea : 3.f * dx * dz;
    // Nest: a loop inside an odd number of others is a hole of the smallest loop round it.
    const int n = (int)loops.size();
    std::vector<float> area(n);
    for (int i = 0; i < n; i++) area[i] = std::fabs(polyArea(loops[i]));
    std::vector<int> nest(n, 0), parent(n, -1);
    for (int i = 0; i < n; i++)
        for (int j = 0; j < n; j++) {
            if (i == j || area[j] <= area[i]) continue;
            if (inside(loops[j], loops[i][0])) {
                nest[i]++;
                if (parent[i] < 0 || area[j] < area[parent[i]]) parent[i] = j;
            }
        }
    std::vector<PaperRegion> out;
    std::map<int, int> regionOf;
    for (int i = 0; i < n; i++)
        if (nest[i] % 2 == 0 && area[i] >= floorArea) { regionOf[i] = (int)out.size(); out.push_back({ loops[i], {} }); }
    for (int i = 0; i < n; i++)
        if (nest[i] % 2 == 1 && area[i] >= 0.2f * floorArea && regionOf.count(parent[i])) out[regionOf[parent[i]]].holes.push_back(loops[i]);
    return out;
}

Color PaperLandscape::layerColor(int i) const {
    const auto& pal = options.palette;
    const float t = options.layers > 1 ? (float)i / (options.layers - 1) : 0.f;
    const float s = t * (pal.size() - 1);
    const int k = std::min((int)s, (int)pal.size() - 2);
    const float u = s - k;
    auto mix = [&](unsigned char a, unsigned char b) { return (unsigned char)std::lround(a + (b - a) * u); };
    return { mix(pal[k].r, pal[k + 1].r), mix(pal[k].g, pal[k + 1].g), mix(pal[k].b, pal[k + 1].b), 255 };
}

int PaperLandscape::layersAt(float x, float z) const {
    const float h = std::clamp(options.height(x, z), 0.f, 1.f);
    int n = 1;
    for (int i = 1; i < options.layers; i++)
        if (h >= (float)i / options.layers) n = i + 1;
    return n;
}

PaperLandscapePtr paperLandscape(const PaperLandscapeOptions& in) {
    if (in.layers < 2) throw std::invalid_argument("paperLandscape: layers must be at least 2");
    if (in.width <= 0 || in.depth <= 0) throw std::invalid_argument("paperLandscape: width and depth must be positive");
    if (in.thickness <= 0) throw std::invalid_argument("paperLandscape: thickness must be positive");
    auto land = std::make_shared<PaperLandscape>();
    land->options = in;
    PaperLandscapeOptions& o = land->options;
    if (!o.height) o.height = defaultHills(o.seed, o.width, o.depth);
    if (o.palette.size() < 2)
        o.palette = { { 112, 160, 84, 255 }, { 162, 190, 96, 255 }, { 206, 190, 112, 255 }, { 176, 136, 96, 255 }, { 232, 230, 226, 255 } };
    const auto f = [&](float x, float z) { return std::clamp(o.height(x, z), 0.f, 1.f); };
    for (int i = 0; i < o.layers; i++) {
        std::vector<PaperRegion> regions;
        if (i == 0) {
            regions.push_back({ { { -o.width / 2, -o.depth / 2 }, { o.width / 2, -o.depth / 2 }, { o.width / 2, o.depth / 2 }, { -o.width / 2, o.depth / 2 } }, {} });
        } else {
            regions = paperContours(f, (float)i / o.layers, o.width, o.depth, o.cells, o.smoothing, o.minIslandArea);
        }
        const Color face = land->layerColor(i);
        const Color under{ (unsigned char)(face.r * 0.8f), (unsigned char)(face.g * 0.8f), (unsigned char)(face.b * 0.8f), 255 };
        for (PaperRegion& r : regions) {
            auto s = std::make_shared<Sheet>();
            s->outline = r.outer;
            s->holes = r.holes;
            s->thickness = o.thickness;
            s->gap = o.gap;
            s->lift = 0.0004f;
            s->paper(face, under, o.edgeShade);
            s->contactShadow = 0;       // the contact skirt only works on the table
            s->lightLayers = false;     // thick board: no light through it, and no per-vertex tessellation
            s->tessellation = 10.f * o.width;
            s->invalidate();
            land->pieces.push_back({ i, s });
        }
    }
    return land;
}

Object3D* addPaperLandscape(Scene& scene, PaperLandscapePtr land) {
    Object3D* root = scene.add();
    for (const auto& piece : land->pieces) {
        Object3D* sheet = addSheet(*root, piece.sheet);
        sheet->position = { 0, piece.layer * land->pitch(), 0 };
    }
    const PaperLandscapeOptions& o = land->options;
    int placed = 0;
    std::vector<Vector2> spots;
    for (int attempt = 0; placed < o.trees && attempt < o.trees * 40; attempt++) {
        const float x = (hash01(o.seed, attempt * 2 + 500) - 0.5f) * 0.9f * o.width, z = (hash01(o.seed, attempt * 2 + 501) - 0.5f) * 0.9f * o.depth;
        const int n = land->layersAt(x, z);
        if (n < 2 || n > o.layers - 2) continue;                        // not on the base card or the bare summits
        bool clear = true;
        for (Vector2 q : spots) if (std::hypot(q.x - x, q.y - z) < 0.55f * o.treeHeight) { clear = false; break; }
        if (!clear) continue;
        spots.push_back({ x, z });
        PaperTreeOptions t;
        t.height = o.treeHeight * (0.8f + 0.4f * hash01(o.seed, attempt + 900));
        t.seed = attempt;
        Object3D* tree = addPaperTree(*root, t);
        tree->position = { x, land->topAt(x, z) + 0.0005f, z };
        tree->rotation = { 0, hash01(o.seed, attempt + 1300) * 90.f, 0 };
        placed++;
    }
    return root;
}


// ---------------------------------------------------------------- stand-up cut-outs
namespace {

SheetPtr cutOut(std::vector<Vector2> outline, Color c, float thickness, float shade = 0.8f, float backShade = 0.85f) {
    auto s = std::make_shared<Sheet>();
    s->outline = std::move(outline);
    s->thickness = thickness;
    s->gap = thickness;
    s->lift = 0.0003f;
    const Color back{ (unsigned char)(c.r * backShade), (unsigned char)(c.g * backShade), (unsigned char)(c.b * backShade), 255 };
    s->paper(c, back, shade);
    s->contactShadow = 0;
    s->lightLayers = false;
    s->tessellation = 100.f;
    s->invalidate();
    return s;
}

// A sheet stood up on edge (u -> x, v -> y up) in a group turned by `yaw` about y; returns the group.
Object3D* standUp(Object3D& parent, SheetPtr s, float yaw, Vector3 at) {
    Object3D* g = parent.add();
    g->position = at;
    g->rotation = { 0, yaw, 0 };
    Object3D* sheet = addSheet(*g, std::move(s));
    sheet->rotation = { -90, 0, 0 };
    return g;
}

}  // namespace

Object3D* addPaperTree(Object3D& parent, const PaperTreeOptions& o) {
    const float H = o.height, trunkH = 0.16f * H, trunkW = 0.05f * H;
    const float tw[3] = { 0.30f * H * (0.9f + 0.2f * hash01(o.seed, 1)), 0.23f * H * (0.9f + 0.2f * hash01(o.seed, 2)), 0.16f * H };
    float y[4];
    y[0] = trunkH * 0.7f;
    for (int k = 1; k < 3; k++) y[k] = y[k - 1] + 0.27f * H;
    y[3] = H;
    std::vector<Vector2> canopy;
    canopy.push_back({ -tw[0], y[0] });
    canopy.push_back({ tw[0], y[0] });
    for (int k = 0; k < 2; k++) {
        canopy.push_back({ 0.34f * tw[k], y[k + 1] });
        canopy.push_back({ tw[k + 1], y[k + 1] });
    }
    canopy.push_back({ 0, H });
    for (int k = 1; k >= 0; k--) {
        canopy.push_back({ -tw[k + 1], y[k + 1] });
        canopy.push_back({ -0.34f * tw[k], y[k + 1] });
    }
    Object3D* tree = parent.add();
    const std::vector<Vector2> trunk = { { -trunkW / 2, 0 }, { trunkW / 2, 0 }, { trunkW / 2, y[0] + 0.02f * H }, { -trunkW / 2, y[0] + 0.02f * H } };
    for (int i = 0; i < 2; i++) {
        const float yaw = i * 90.f;
        standUp(*tree, cutOut(trunk, o.trunk, o.thickness), yaw, { 0, 0, 0 });
        standUp(*tree, cutOut(canopy, o.leaf, o.thickness, 0.7f), yaw, { 0, 0.0004f * (i + 1), 0 });
    }
    return tree;
}

Object3D* addPaperCloud(Object3D& parent, float width, int seed, Color c) {
    const int N = 30;
    const float W = width / 2, Hh = width * 0.26f;
    std::vector<Vector2> o;
    for (int i = 0; i <= N; i++) {
        const float a = 3.14159265f * (1.f - (float)i / N);
        const float bump = 0.62f + 0.22f * std::sin(a * 5.f + hash01(seed, 3) * 6.f) + 0.12f * std::sin(a * 9.f + hash01(seed, 4) * 6.f);
        o.push_back({ std::cos(a) * W * (0.92f + 0.08f * std::sin(a)), std::sin(a) * Hh * bump * 1.7f });
    }
    o.back().y = 0;
    o.front().y = 0;
    Object3D* g = parent.add();
    standUp(*g, cutOut(o, c, 0.004f, 0.9f, 1.0f), 0, { 0, 0, 0 });
    return g;
}

Object3D* addPaperSun(Object3D& parent, float radius, float seconds, Color c) {
    const int N = 36;
    std::vector<Vector2> rays;
    const float spin = seconds * 0.35f;
    for (int i = 0; i < N; i++) {
        const float a = 6.2831853f * i / N + spin, r = i % 2 == 0 ? radius : radius * 0.74f;
        rays.push_back({ std::cos(a) * r, std::sin(a) * r });
    }
    std::vector<Vector2> disc;
    for (int i = 0; i < 40; i++) {
        const float a = 6.2831853f * i / 40;
        disc.push_back({ std::cos(a) * radius * 0.6f, std::sin(a) * radius * 0.6f });
    }
    Object3D* g = parent.add();
    standUp(*g, cutOut(rays, c, 0.003f), 0, { 0, 0, 0 });
    const Color core{ (unsigned char)std::min(255, c.r + 0), (unsigned char)(c.g * 0.88f), (unsigned char)(c.b * 0.6f), 255 };
    standUp(*g, cutOut(disc, core, 0.003f), 0, { 0, 0, 0.0075f });
    return g;
}

Object3D* addPaperSea(Object3D& parent, float width, float waveHeight, int rows, float seconds, int seed) {
    Object3D* g = parent.add();
    for (int r = 0; r < rows; r++) {
        const float f = rows > 1 ? (float)r / (rows - 1) : 0.f;           // 0 back .. 1 front
        const float lam = width / (5.5f + 1.5f * hash01(seed, r));
        const float amp = waveHeight * (0.30f + 0.25f * f);
        const float dir = r % 2 ? -1.f : 1.f;
        const float phase = dir * seconds * (0.9f + 0.25f * hash01(seed, r + 9)) + r * 1.7f;
        const float base = waveHeight * (1.35f - 0.75f * f);
        std::vector<Vector2> o;
        o.push_back({ -width / 2, 0 });
        o.push_back({ width / 2, 0 });
        const int N = 64;
        for (int i = N; i >= 0; i--) {
            const float u = -width / 2 + width * i / N;
            const float w = std::sin(6.2831853f * u / lam + phase) + 0.35f * std::sin(12.566f * u / lam + phase * 1.3f);
            o.push_back({ u, std::max(0.2f * waveHeight, base + amp * w + 0.015f * waveHeight * std::sin(seconds * 2.f + r)) });
        }
        const Color back{ 36, 94, 150, 255 }, front{ 98, 176, 214, 255 };
        auto mix = [&](unsigned char a, unsigned char b2) { return (unsigned char)std::lround(a + (b2 - a) * f); };
        const Color c{ mix(back.r, front.r), mix(back.g, front.g), mix(back.b, front.b), 255 };
        standUp(*g, cutOut(o, c, 0.003f, 0.75f), 0, { 0, 0, r * 0.03f });
    }
    return g;
}


// ---------------------------------------------------------------- the diorama
namespace {

float ease01(float x) { x = std::clamp(x, 0.f, 1.f); return x * x * (3.f - 2.f * x); }

struct FlatSpec {
    float z = 0;                                    // the hinge's depth from the rear, metres
    float b0 = 0, b1 = 0;                           // the panel's base, along u
    std::vector<Vector2> top;                       // right to left, (u, height above the hinge): everything above the base
    Color colour;
};

// A pine's silhouette points left to right, standing on height `base` at u.
void pineProfile(std::vector<Vector2>& out, float u, float base, float H, int seed) {
    const float tw0 = 0.30f * H * (0.9f + 0.2f * hash01(seed, 1)), tw1 = 0.23f * H, tw2 = 0.16f * H;
    const float y0 = base, y1 = base + 0.30f * H, y2 = base + 0.58f * H;
    const Vector2 pts[] = { { -tw0, y0 }, { -0.34f * tw0, y1 }, { -tw1, y1 }, { -0.34f * tw1, y2 }, { -tw2, y2 }, { 0, base + H },
                            { tw2, y2 }, { 0.34f * tw1, y2 }, { tw1, y1 }, { 0.34f * tw0, y1 }, { tw0, y0 } };
    for (const Vector2& q : pts) out.push_back({ u + q.x, q.y });
}

// A hill silhouette across [b0, b1]: heights from `ridge`, pines standing on it at `treeAt` (one that would touch the
// last pine, or the ends, is left out).
std::vector<Vector2> hillTop(float b0, float b1, const std::function<float(float)>& ridge, std::vector<float> treeAt, float treeH, int seed) {
    std::sort(treeAt.begin(), treeAt.end());
    std::vector<Vector2> left2right;
    const int N = 120;
    size_t k = 0;
    int idx = 0;
    float lastEnd = b0;
    for (int i = 0; i <= N; i++) {
        float u = b0 + (b1 - b0) * i / N;                 // exact at both ends
        if (i == N) u = b1;
        while (i < N && k < treeAt.size() && u >= treeAt[k] - 0.4f * treeH * 1.15f) {
            const float uk = treeAt[k++], H = treeH * (0.85f + 0.3f * hash01(seed, 40 + idx)), reach = 0.34f * H;
            idx++;
            if (uk - reach < lastEnd + 0.004f || uk + reach > b1 - 0.004f || uk - reach < u - 1e-6f) continue;
            pineProfile(left2right, uk, ridge(uk), H, seed + idx);
            lastEnd = uk + reach;
        }
        if (u <= lastEnd + 1e-4f && lastEnd > b0) continue;                 // inside a pine just placed
        left2right.push_back({ u, ridge(u) });
    }
    std::vector<Vector2> r(left2right.rbegin(), left2right.rend());
    return r;
}

SheetPtr flatSheet(const FlatSpec& f, float angle, float tab, float thickness) {
    auto s = std::make_shared<Sheet>();
    std::vector<Vector2> o;
    o.push_back({ f.b0, tab });
    o.push_back({ f.b1, tab });
    o.push_back({ f.b1, 0 });
    for (const Vector2& p : f.top) o.push_back({ p.x, -p.y });
    o.push_back({ f.b0, 0 });
    s->outline = std::move(o);
    s->thickness = thickness;
    s->gap = thickness * 0.5f;
    s->lift = 0.0003f;
    s->addFold({ f.b0 - 0.01f, 0 }, { f.b1 + 0.01f, 0 }, angle);
    const Color back{ (unsigned char)(f.colour.r * 0.92f), (unsigned char)(f.colour.g * 0.92f), (unsigned char)(f.colour.b * 0.92f), 255 };
    s->paper(f.colour, back, 0.8f);
    s->contactShadow = 0;
    s->lightLayers = false;
    s->tessellation = 100.f;
    s->root = s->panelAt({ 0.5f * (f.b0 + f.b1), 0.5f * tab });      // the tab stays on the floor; the flat turns
    return s;
}

}  // namespace

Object3D* addPaperDiorama(Scene& scene, const PaperDioramaOptions& o) {
    if (o.width <= 0 || o.depth <= 0) throw std::invalid_argument("addPaperDiorama: width and depth must be positive");
    const float W = o.width, D = o.depth, tab = 0.045f * D / 0.8f + 0.012f, th = 0.0015f;
    const int seed = o.seed;
    Object3D* root = scene.add();
    root->position = { -W / 2, 0, -D / 2 };

    // ---- the flats, rear to front
    std::vector<FlatSpec> flats;
    auto sine = [&](int k, float u, float f1, float f2) {
        return std::sin(u * f1 + 6.f * hash01(seed, k)) * 0.6f + std::sin(u * f2 + 6.f * hash01(seed, k + 1)) * 0.4f;
    };
    {   // the sky wall
        FlatSpec f; f.z = 0.0f; f.b0 = 0; f.b1 = W; f.colour = { 164, 206, 232, 255 };
        f.top = { { W, 0.62f }, { 0, 0.62f } };
        flats.push_back(f);
    }
    {   // the sun on its stem
        FlatSpec f; f.z = 0.045f; f.colour = { 255, 198, 72, 255 };
        const float cx = W * (0.62f + 0.12f * (hash01(seed, 70) - 0.5f)), stem = 0.012f, R = 0.085f, cy = 0.42f;
        f.b0 = cx - stem; f.b1 = cx + stem;
        const float rin = 0.72f * R, junction = cy - std::sqrt(rin * rin - stem * stem), delta = std::asin(stem / rin) + 0.05f;
        const int M = 26;
        f.top.push_back({ cx + stem, junction });
        for (int i = 0; i < M; i++) {                  // right to left over the top, the rays alternating with the rim
            const float a = -1.5707963f + delta + (6.2831853f - 2 * delta) * (i + 0.5f) / M, r = i % 2 ? R : rin;
            f.top.push_back({ cx + std::cos(a) * r, cy + std::sin(a) * r });
        }
        f.top.push_back({ cx - stem, junction });
        flats.push_back(f);
    }
    for (int i = 0; i < 2; i++) {   // clouds on stems
        FlatSpec f; f.z = 0.075f + 0.02f * i; f.colour = { 252, 252, 254, 255 };
        const float cx = W * (0.22f + 0.3f * i + 0.05f * hash01(seed, 80 + i)), stem = 0.008f, cw = 0.2f - 0.04f * i, cy = 0.40f + 0.06f * i;
        f.b0 = cx - stem; f.b1 = cx + stem;
        std::vector<Vector2> pts;
        pts.push_back({ cx + stem, cy - 0.01f });
        const int N = 22;
        for (int k = 0; k <= N; k++) {
            const float a = 3.14159265f * (float)k / N;
            const float bump = 0.62f + 0.22f * std::sin(a * 5.f + hash01(seed, 90 + i) * 6.f) + 0.12f * std::sin(a * 9.f + 1.f);
            pts.push_back({ cx + std::cos(a) * cw * 0.5f, cy + std::sin(a) * cw * 0.26f * bump * 1.7f });
        }
        pts.push_back({ cx - stem, cy - 0.01f });
        f.top.assign(pts.begin(), pts.end());
        flats.push_back(f);
    }
    {   // far mountains
        FlatSpec f; f.z = 0.16f * D / 0.8f; f.b0 = 0; f.b1 = W; f.colour = { 142, 170, 204, 255 };
        auto ridge = [&](float u) { return 0.20f + 0.10f * std::fabs(sine(1, u * 3.3f, 1.f, 2.3f)) + 0.13f * std::pow(std::fabs(std::sin(u * 4.1f + 6 * hash01(seed, 3))), 1.5f); };
        f.top = hillTop(f.b0, f.b1, ridge, {}, 0.f, seed);
        flats.push_back(f);
    }
    {   // mid hills with a few pines
        FlatSpec f; f.z = 0.34f * D / 0.8f; f.b0 = 0; f.b1 = W; f.colour = { 92, 150, 126, 255 };
        auto ridge = [&](float u) { return 0.09f + 0.06f * (sine(11, u * 4.f, 1.f, 2.1f) * 0.5f + 0.5f); };
        std::vector<float> trees;
        for (int i = 0; i < o.pines / 2; i++) trees.push_back(W * (0.08f + 0.84f * (i + hash01(seed, 120 + i)) / std::max(1, o.pines / 2)));
        f.top = hillTop(f.b0, f.b1, ridge, trees, 0.2f, seed + 5);
        flats.push_back(f);
    }
    {   // near hills with the most pines
        FlatSpec f; f.z = 0.56f * D / 0.8f; f.b0 = 0; f.b1 = W; f.colour = { 104, 168, 86, 255 };
        auto ridge = [&](float u) { return 0.035f + 0.05f * (sine(21, u * 3.4f, 1.f, 1.9f) * 0.5f + 0.5f); };
        std::vector<float> trees;
        for (int i = 0; i < o.pines; i++) trees.push_back(W * (0.06f + 0.88f * (i + hash01(seed, 140 + i)) / o.pines));
        f.top = hillTop(f.b0, f.b1, ridge, trees, 0.24f, seed + 9);
        flats.push_back(f);
    }
    const int n = (int)flats.size();

    // ---- the floor and its two walls
    {
        auto floor = std::make_shared<Sheet>();
        floor->rect(-o.wallHeight, 0, W + o.wallHeight, D);
        floor->thickness = th;
        floor->lift = 0.0003f;
        const float wallAngle = 90.f * ease01(o.open / 0.3f);         // valley folds: the walls swing up to the front
        floor->addFold({ 0, -0.01f }, { 0, D + 0.01f }, wallAngle);
        floor->addFold({ W, -0.01f }, { W, D + 0.01f }, wallAngle);
        floor->paper(o.floorColor, o.wallColor, 0.8f);
        // One sheet, one face colour: the walls are printed cream over the green floor (inside faces only).
        floor->front.color = WHITE;                                    // the print carries the colours
        const Color fc = o.floorColor, wc = o.wallColor;
        const float wh = o.wallHeight;
        floor->drawFront = [=](const Ctx& cx, int) {
            dr::rect(cx, -wh - 0.1f, -0.1f, W + 2 * wh + 0.2f, D + 0.2f, wc);
            dr::rect(cx, 0, -0.1f, W, D + 0.2f, fc);
        };
        floor->printKey = "diorama-floor-" + std::to_string(fc.r) + "-" + std::to_string(fc.g) + "-" + std::to_string(wc.r) + "-" + std::to_string(wc.g)
                          + "-" + std::to_string((int)(W * 1000)) + "-" + std::to_string((int)(D * 1000)) + "-" + std::to_string((int)(wh * 1000));
        floor->contactShadow = 0;
        floor->lightLayers = false;
        floor->tessellation = 100.f;
        floor->root = floor->panelAt({ W * 0.5f, D * 0.5f });
        Object3D* g = addSheet(*root, floor);
        g->position = { 0, 0, 0 };
    }
    // ---- the flats: front first. flat i rises over [start_i, start_i + span]
    for (int i = 0; i < n; i++) {
        const FlatSpec& f = flats[i];
        const float rank = (float)(n - 1 - i) / std::max(1, n - 1);      // 0 for the front flat .. 1 for the rear
        const float start = 0.25f + 0.5f * rank, span = 0.25f;
        const float angle = 90.f * ease01((o.open - start) / span);
        SheetPtr s;
        try { s = flatSheet(f, angle, tab, th); }
        catch (const std::exception& e) { throw std::invalid_argument("addPaperDiorama: flat " + std::to_string(i) + ": " + e.what()); }
        Object3D* g = addSheet(*root, s);
        g->position = { 0, 0.0022f * (float)i + 0.0004f, f.z };
    }
    return root;
}

}  // namespace g3d
}  // namespace rmtn
