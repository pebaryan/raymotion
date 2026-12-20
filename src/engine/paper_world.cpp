// paper_world.cpp -- a papercraft world: a landscape of stacked cut paper (rmtn/paper_world.hpp).
#include "rmtn/paper_world.hpp"
#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <stdexcept>

namespace rmtn {
namespace g3d {
namespace {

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
    return root;
}

}  // namespace g3d
}  // namespace rmtn
