// paper.cpp -- g3d::Sheet: a flat sheet of paper folded along lines.
//
// Topology (paper.hpp's "SheetLayout") is built on the CPU from the flat definition:
//   1. the outline, its holes and its slits (thin holes) are triangulated (holes bridged to
//      the outline, then ear clipping);
//   2. every fold line splits the triangles it crosses along the fold, so each triangle lies
//      on one side of every fold;
//   3. triangles that share an edge are joined into one panel, unless the edge lies on a fold
//      line (that edge is a hinge between two panels);
//   4. hinges must form a tree: a fold that ends inside a panel, a loop and a panel left
//      unjoined are errors with a message.
// Pose: panel transforms follow the hinge tree from the root. A hinge turns its child about
// the fold line, offset (thickness + gap) / 2 towards the side it folds to, so folded layers
// keep a clearance. Meshes are then the flat triangles of each panel (front, back, edge
// strip) moved by the panel's transform.
#include "rmtn/paper.hpp"
#include <raymath.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <map>
#include <mutex>
#include <numeric>
#include <stdexcept>
#include <string>

namespace rmtn {
namespace g3d {

// ------------------------------------------------------------------ flat geometry
namespace {

struct P2 { double u = 0, v = 0; };
bool same(P2 a, P2 b) { return a.u == b.u && a.v == b.v; }
bool lessP(P2 a, P2 b) { return a.u < b.u || (a.u == b.u && a.v < b.v); }
using Tri = std::array<P2, 3>;
double area2(P2 a, P2 b, P2 c) { return (b.u - a.u) * (c.v - a.v) - (b.v - a.v) * (c.u - a.u); }
P2 toP2(Vector2 p) { return { p.x, p.y }; }

std::string fmt(const char* f, double a = 0, double b = 0, double c = 0, double d = 0) {
    char buf[320];
    std::snprintf(buf, sizeof buf, f, a, b, c, d);
    return buf;
}
[[noreturn]] void fail(const std::string& what) { throw std::invalid_argument("Sheet: " + what); }

double polyArea(const std::vector<P2>& p) {
    double a = 0;
    for (size_t i = 0; i < p.size(); i++) { const P2 &x = p[i], &y = p[(i + 1) % p.size()]; a += x.u * y.v - y.u * x.v; }
    return a / 2;
}
bool inPoly(P2 p, const std::vector<P2>& poly) {
    bool in = false;
    for (size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++) {
        const P2 &a = poly[i], &b = poly[j];
        if ((a.v > p.v) != (b.v > p.v) && p.u < (b.u - a.u) * (p.v - a.v) / (b.v - a.v) + a.u) in = !in;
    }
    return in;
}
bool properCross(P2 a, P2 b, P2 c, P2 d) {
    const double d1 = area2(a, b, c), d2 = area2(a, b, d), d3 = area2(c, d, a), d4 = area2(c, d, b);
    return ((d1 > 0) != (d2 > 0)) && ((d3 > 0) != (d4 > 0)) && d1 != 0 && d2 != 0 && d3 != 0 && d4 != 0;
}
bool onSegment(P2 p, P2 a, P2 b, double eps) {
    const double l2 = (b.u - a.u) * (b.u - a.u) + (b.v - a.v) * (b.v - a.v);
    if (l2 <= 0) return false;
    const double t = ((p.u - a.u) * (b.u - a.u) + (p.v - a.v) * (b.v - a.v)) / l2;
    if (t <= 1e-9 || t >= 1 - 1e-9) return false;
    const double x = a.u + (b.u - a.u) * t - p.u, y = a.v + (b.v - a.v) * t - p.v;
    return x * x + y * y <= eps * eps;
}

// Joins each hole to the outline by a bridge (the shortest one that crosses nothing), giving one
// polygon (with the bridge walked twice) that ear clipping can take.
std::vector<P2> bridgeHoles(std::vector<P2> poly, std::vector<std::vector<P2>> holes, double eps) {
    const std::vector<P2> outer = poly;
    const std::vector<std::vector<P2>> originals = holes;
    std::vector<std::pair<P2, P2>> edges;
    auto addEdges = [&](const std::vector<P2>& p) {
        for (size_t i = 0; i < p.size(); i++) edges.push_back({ p[i], p[(i + 1) % p.size()] });
    };
    addEdges(outer);
    for (const auto& h : holes) addEdges(h);
    auto maxU = [](const std::vector<P2>& h) { double m = -1e300; for (P2 p : h) m = std::max(m, p.u); return m; };
    std::stable_sort(holes.begin(), holes.end(), [&](const auto& a, const auto& b) { return maxU(a) > maxU(b); });

    auto visible = [&](P2 a, P2 b) {
        for (const auto& e : edges) {
            if (same(e.first, a) || same(e.first, b) || same(e.second, a) || same(e.second, b)) continue;
            if (properCross(a, b, e.first, e.second)) return false;
            if (onSegment(e.first, a, b, eps) || onSegment(e.second, a, b, eps)) return false;
        }
        const P2 mid{ (a.u + b.u) / 2, (a.v + b.v) / 2 };
        if (!inPoly(mid, outer)) return false;
        for (const auto& h : originals) if (inPoly(mid, h)) return false;
        return true;
    };
    for (const auto& h : holes) {
        double best = 1e300;
        size_t bi = 0, bj = 0;
        bool found = false;
        for (size_t i = 0; i < h.size(); i++)
            for (size_t j = 0; j < poly.size(); j++) {
                const double du = h[i].u - poly[j].u, dv = h[i].v - poly[j].v, d2 = du * du + dv * dv;
                if (d2 >= best || !visible(h[i], poly[j])) continue;
                best = d2; bi = i; bj = j; found = true;
            }
        if (!found) fail("a hole (or a cut) cannot be joined to the outline: it lies outside it, or it touches or crosses the outline or another hole");
        std::vector<P2> next(poly.begin(), poly.begin() + (long)bj + 1);
        for (size_t k = 0; k <= h.size(); k++) next.push_back(h[(bi + k) % h.size()]);
        next.insert(next.end(), poly.begin() + (long)bj, poly.end());
        edges.push_back({ poly[bj], h[bi] });
        poly = std::move(next);
    }
    return poly;
}

bool inTri(P2 p, P2 a, P2 b, P2 c) { return area2(a, b, p) >= 0 && area2(b, c, p) >= 0 && area2(c, a, p) >= 0; }

// Ear clipping of a counter-clockwise polygon (it may touch itself along bridges).
std::vector<Tri> earClip(const std::vector<P2>& poly, double scale) {
    const double tiny = 1e-12 * scale * scale, flat = 1e-9 * scale * scale;
    std::vector<int> idx(poly.size());
    std::iota(idx.begin(), idx.end(), 0);
    std::vector<Tri> out;
    while (idx.size() > 3) {
        const size_t m = idx.size();
        bool found = false;
        for (size_t k = 0; k < m && !found; k++) {
            const int ia = idx[(k + m - 1) % m], ib = idx[k], ic = idx[(k + 1) % m];
            const P2 a = poly[(size_t)ia], b = poly[(size_t)ib], c = poly[(size_t)ic];
            if (area2(a, b, c) <= tiny) continue;
            bool ok = true;
            for (size_t q = 0; q < m && ok; q++) {
                const int ip = idx[q];
                if (ip == ia || ip == ib || ip == ic) continue;
                const P2 p = poly[(size_t)ip];
                if (same(p, a) || same(p, b) || same(p, c)) continue;
                if (inTri(p, a, b, c)) ok = false;
            }
            if (!ok) continue;
            out.push_back({ a, b, c });
            idx.erase(idx.begin() + (long)k);
            found = true;
        }
        if (found) continue;
        // No ear: drop the flattest vertex (a collinear point or a spike) if it really is flat.
        size_t flattest = 0;
        double fv = 1e300;
        for (size_t k = 0; k < m; k++) {
            const double v = std::fabs(area2(poly[(size_t)idx[(k + m - 1) % m]], poly[(size_t)idx[k]], poly[(size_t)idx[(k + 1) % m]]));
            if (v < fv) { fv = v; flattest = k; }
        }
        if (fv > flat) fail("the outline cannot be triangulated (does it cross itself?)");
        idx.erase(idx.begin() + (long)flattest);
    }
    if (idx.size() == 3) {
        const P2 a = poly[(size_t)idx[0]], b = poly[(size_t)idx[1]], c = poly[(size_t)idx[2]];
        if (area2(a, b, c) > tiny) out.push_back({ a, b, c });
    }
    return out;
}

// ------------------------------------------------------------------ fold lines
struct FoldGeom {
    P2 a{}, dir{}, n{};         // start, unit direction, unit left normal
    double len = 0;
    double dist(P2 p) const { return (p.u - a.u) * n.u + (p.v - a.v) * n.v; }
    double along(P2 p) const { return (p.u - a.u) * dir.u + (p.v - a.v) * dir.v; }
    // The point where edge p-q meets the line; the same answer whichever triangle asks.
    P2 cross(P2 p, P2 q) const {
        if (lessP(q, p)) std::swap(p, q);
        const double dp = dist(p), dq = dist(q), t = dp / (dp - dq);
        return { p.u + (q.u - p.u) * t, p.v + (q.v - p.v) * t };
    }
};

int sgn(double d, double eps) { return d > eps ? 1 : d < -eps ? -1 : 0; }

void pushFan(std::vector<Tri>& out, const std::vector<P2>& poly, double tiny) {
    for (size_t i = 1; i + 1 < poly.size(); i++)
        if (area2(poly[0], poly[i], poly[i + 1]) > tiny) out.push_back({ poly[0], poly[i], poly[i + 1] });
}

// Splits every triangle that the fold segment crosses along the segment.
std::vector<Tri> splitByFold(const std::vector<Tri>& tris, const FoldGeom& f, int index, double eps, double scale) {
    const double tol = eps, tiny = 1e-12 * scale * scale;
    std::vector<Tri> out;
    for (const Tri& t : tris) {
        int s[3];
        bool pos = false, neg = false;
        for (int i = 0; i < 3; i++) { s[i] = sgn(f.dist(t[(size_t)i]), eps); pos |= s[i] > 0; neg |= s[i] < 0; }
        if (!(pos && neg)) { out.push_back(t); continue; }
        std::vector<P2> chord;
        for (int i = 0; i < 3; i++) {
            const int j = (i + 1) % 3;
            if (s[i] * s[j] == -1) chord.push_back(f.cross(t[(size_t)i], t[(size_t)j]));
            else if (s[i] == 0) chord.push_back(t[(size_t)i]);
        }
        if (chord.size() != 2) fail(fmt("fold %g could not be intersected with the sheet", index));
        const double s0 = f.along(chord[0]), s1 = f.along(chord[1]);
        const bool in0 = s0 >= -tol && s0 <= f.len + tol, in1 = s1 >= -tol && s1 <= f.len + tol;
        if (!in0 && !in1) {
            if ((s0 < -tol && s1 > f.len + tol) || (s1 < -tol && s0 > f.len + tol))
                fail(fmt("fold %g ends inside the sheet (a fold line must run from edge to edge: the outline, a hole or a cut)", index));
            out.push_back(t);
            continue;
        }
        if (in0 != in1)
            fail(fmt("fold %g ends inside the sheet (a fold line must run from edge to edge: the outline, a hole or a cut)", index));
        std::vector<P2> up, down;
        for (int i = 0; i < 3; i++) {
            const int j = (i + 1) % 3;
            if (s[i] >= 0) up.push_back(t[(size_t)i]);
            if (s[i] <= 0) down.push_back(t[(size_t)i]);
            if (s[i] * s[j] == -1) { const P2 x = f.cross(t[(size_t)i], t[(size_t)j]); up.push_back(x); down.push_back(x); }
        }
        pushFan(out, up, tiny);
        pushFan(out, down, tiny);
    }
    return out;
}

}  // namespace

// ------------------------------------------------------------------ the topology
struct SheetLayout {
    struct Hinge { int fold, left, right; };        // `left` is on the +normal side of the fold's a -> b
    std::vector<std::vector<Tri>> panels;
    std::vector<double> area;
    std::vector<Hinge> hinges;
    std::vector<FoldGeom> folds;
    double u0 = 0, v0 = 0, u1 = 0, v1 = 0;          // the outline's bounds
};

namespace {

struct UnionFind {
    std::vector<int> p;
    explicit UnionFind(size_t n) : p(n) { std::iota(p.begin(), p.end(), 0); }
    int find(int x) { while (p[(size_t)x] != x) { p[(size_t)x] = p[(size_t)p[(size_t)x]]; x = p[(size_t)x]; } return x; }
    bool join(int a, int b) { a = find(a); b = find(b); if (a == b) return false; p[(size_t)b] = a; return true; }
};

using EKey = std::array<double, 4>;
EKey ekey(P2 p, P2 q) { if (lessP(q, p)) std::swap(p, q); return { p.u, p.v, q.u, q.v }; }

// The slit as a thin rectangle (a clockwise hole).
std::vector<P2> slitHole(P2 a, P2 b, double width) {
    double du = b.u - a.u, dv = b.v - a.v;
    const double l = std::sqrt(du * du + dv * dv);
    if (l <= 0) fail("a cut has no length");
    du /= l; dv /= l;
    const double nu = -dv * width / 2, nv = du * width / 2;
    return { { a.u + nu, a.v + nv }, { b.u + nu, b.v + nv }, { b.u - nu, b.v - nv }, { a.u - nu, a.v - nv } };
}

std::shared_ptr<const SheetLayout> buildLayout(const Sheet& s) {
    auto L = std::make_shared<SheetLayout>();
    std::vector<P2> outer;
    for (Vector2 p : s.outline) outer.push_back(toP2(p));
    if (outer.size() >= 2 && same(outer.front(), outer.back())) outer.pop_back();
    if (outer.size() < 3) fail("the outline needs at least 3 points");
    double u0 = 1e300, v0 = 1e300, u1 = -1e300, v1 = -1e300;
    for (P2 p : outer) { u0 = std::min(u0, p.u); u1 = std::max(u1, p.u); v0 = std::min(v0, p.v); v1 = std::max(v1, p.v); }
    L->u0 = u0; L->v0 = v0; L->u1 = u1; L->v1 = v1;
    const double scale = std::max({ u1 - u0, v1 - v0, 1e-6 });
    const double eps = std::max(2e-6, 1e-6 * scale);
    if (polyArea(outer) < 0) std::reverse(outer.begin(), outer.end());
    if (polyArea(outer) <= 0) fail("the outline has no area");

    std::vector<std::vector<P2>> holes;
    double holeArea = 0;
    auto addHole = [&](std::vector<P2> h) {
        if (h.size() >= 2 && same(h.front(), h.back())) h.pop_back();
        if (h.size() < 3) fail("a hole needs at least 3 points");
        if (polyArea(h) > 0) std::reverse(h.begin(), h.end());      // holes run clockwise
        holeArea += -polyArea(h);
        holes.push_back(std::move(h));
    };
    for (const auto& h : s.holes) { std::vector<P2> p; for (Vector2 q : h) p.push_back(toP2(q)); addHole(std::move(p)); }
    for (const Sheet::Cut& c : s.cuts) addHole(slitHole(toP2(c.a), toP2(c.b), std::max(1e-6f, s.cutWidth)));

    std::vector<Tri> tris = earClip(bridgeHoles(outer, holes, eps), scale);
    double sum = 0;
    for (const Tri& t : tris) sum += area2(t[0], t[1], t[2]) / 2;
    const double want = polyArea(outer) - holeArea;
    if (std::fabs(sum - want) > 1e-6 * polyArea(outer) + 1e-12)
        fail("the outline cannot be triangulated (does it cross itself, or do holes and cuts overlap each other or leave the outline?)");

    for (size_t i = 0; i < s.folds.size(); i++) {
        const Sheet::Fold& fo = s.folds[i];
        FoldGeom f;
        f.a = toP2(fo.a);
        const double du = fo.b.x - fo.a.x, dv = fo.b.y - fo.a.y;
        f.len = std::sqrt(du * du + dv * dv);
        if (f.len <= 0) fail(fmt("fold %g has no length", (double)i));
        f.dir = { du / f.len, dv / f.len };
        f.n = { -f.dir.v, f.dir.u };
        L->folds.push_back(f);
        tris = splitByFold(tris, f, (int)i, eps, scale);
    }

    // Panels: triangles joined across every shared edge that is not a fold edge.
    std::map<EKey, std::vector<int>> edgeTris;
    for (size_t t = 0; t < tris.size(); t++)
        for (int e = 0; e < 3; e++) edgeTris[ekey(tris[t][(size_t)e], tris[t][(size_t)(e + 1) % 3])].push_back((int)t);
    struct Fe { int tri[2]; int fold; };
    std::vector<Fe> foldEdges;
    UnionFind uf(tris.size());
    for (const auto& kv : edgeTris) {
        if (kv.second.size() != 2) continue;
        const P2 p{ kv.first[0], kv.first[1] }, q{ kv.first[2], kv.first[3] };
        int onFold = -1;
        for (size_t i = 0; i < L->folds.size() && onFold < 0; i++) {
            const FoldGeom& f = L->folds[i];
            const double m = f.along({ (p.u + q.u) / 2, (p.v + q.v) / 2 });
            if (std::fabs(f.dist(p)) <= eps && std::fabs(f.dist(q)) <= eps && m >= -eps && m <= f.len + eps) onFold = (int)i;
        }
        if (onFold < 0) uf.join(kv.second[0], kv.second[1]);
        else foldEdges.push_back({ { kv.second[0], kv.second[1] }, onFold });
    }
    std::map<int, int> panelOf;
    std::vector<int> triPanel(tris.size());
    for (size_t t = 0; t < tris.size(); t++) {
        const int r = uf.find((int)t);
        auto it = panelOf.find(r);
        if (it == panelOf.end()) { it = panelOf.emplace(r, (int)panelOf.size()).first; L->panels.emplace_back(); L->area.push_back(0); }
        triPanel[t] = it->second;
        L->panels[(size_t)it->second].push_back(tris[t]);
        L->area[(size_t)it->second] += area2(tris[t][0], tris[t][1], tris[t][2]) / 2;
    }

    // Hinges, one per (fold, left panel, right panel), checked to form a tree.
    const int n = (int)L->panels.size();
    UnionFind tree((size_t)n);
    std::vector<int> foldHinges(L->folds.size(), 0);
    for (const Fe& e : foldEdges) {
        const FoldGeom& f = L->folds[(size_t)e.fold];
        int left = -1, right = -1;
        for (int k = 0; k < 2; k++) {
            const Tri& t = tris[(size_t)e.tri[k]];
            double d = 0;
            for (int i = 0; i < 3; i++) if (std::fabs(f.dist(t[(size_t)i])) > std::fabs(d)) d = f.dist(t[(size_t)i]);
            (d > 0 ? left : right) = triPanel[(size_t)e.tri[k]];
        }
        if (left < 0 || right < 0) fail(fmt("fold %g could not tell its two sides apart", e.fold));
        bool dup = false;
        for (const auto& h : L->hinges) dup |= h.fold == e.fold && h.left == left && h.right == right;
        if (dup) continue;
        if (left == right)
            fail(fmt("fold %g does not separate the sheet: its panels are joined round the end of the fold (it must run from edge to edge: the outline, a hole or a cut)", e.fold));
        if (!tree.join(left, right))
            fail(fmt("fold %g closes a loop: panels %g and %g are already joined by other folds (folds must form a tree; a crease pattern with a loop cannot fold in P1)", e.fold, left, right));
        L->hinges.push_back({ e.fold, left, right });
        foldHinges[(size_t)e.fold]++;
    }
    for (size_t i = 0; i < foldHinges.size(); i++)
        if (!foldHinges[i]) fail(fmt("fold %g does not cross the sheet (no panels on its two sides meet along it)", (double)i));
    for (int i = 1; i < n; i++)
        if (tree.find(i) != tree.find(0))
            fail(fmt("panel %g is not joined to panel 0 by any fold: cuts or holes split the sheet into pieces (make the pieces separate sheets)", i));
    return L;
}

// One layout per distinct definition: scripts rebuild their scene every frame.
std::shared_ptr<const SheetLayout> cachedLayout(const Sheet& s) {
    std::vector<double> key;
    auto push = [&](Vector2 p) { key.push_back(p.x); key.push_back(p.y); };
    key.push_back(s.cutWidth);
    key.push_back((double)s.outline.size());
    for (Vector2 p : s.outline) push(p);
    key.push_back((double)s.holes.size());
    for (const auto& h : s.holes) { key.push_back((double)h.size()); for (Vector2 p : h) push(p); }
    key.push_back((double)s.cuts.size());
    for (const auto& c : s.cuts) { push(c.a); push(c.b); }
    key.push_back((double)s.folds.size());
    for (const auto& f : s.folds) { push(f.a); push(f.b); }
    static std::mutex lock;
    static std::map<std::vector<double>, std::shared_ptr<const SheetLayout>> cache;
    {
        std::lock_guard<std::mutex> g(lock);
        auto it = cache.find(key);
        if (it != cache.end()) return it->second;
    }
    auto built = buildLayout(s);
    std::lock_guard<std::mutex> g(lock);
    if (cache.size() > 64) cache.clear();
    cache[key] = built;
    return built;
}

// ------------------------------------------------------------------ rigid transforms
struct Rig {
    double m[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };    // row-major rotation
    double t[3] = { 0, 0, 0 };
    void apply(const double in[3], double out[3]) const {
        for (int i = 0; i < 3; i++) out[i] = m[3 * i] * in[0] + m[3 * i + 1] * in[1] + m[3 * i + 2] * in[2] + t[i];
    }
};
Rig mul(const Rig& A, const Rig& B) {      // A after B
    Rig r;
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) r.m[3 * i + j] = A.m[3 * i] * B.m[j] + A.m[3 * i + 1] * B.m[3 + j] + A.m[3 * i + 2] * B.m[6 + j];
        r.t[i] = A.m[3 * i] * B.t[0] + A.m[3 * i + 1] * B.t[1] + A.m[3 * i + 2] * B.t[2] + A.t[i];
    }
    return r;
}
// Turn about the axis `k` (unit) through `pivot` by `angle` radians.
Rig turnAbout(const double k[3], const double pivot[3], double angle) {
    const double c = std::cos(angle), s = std::sin(angle), o = 1 - c;
    Rig r;
    const double kx = k[0], ky = k[1], kz = k[2];
    const double R[9] = { c + kx * kx * o, kx * ky * o - kz * s, kx * kz * o + ky * s,
                          ky * kx * o + kz * s, c + ky * ky * o, ky * kz * o - kx * s,
                          kz * kx * o - ky * s, kz * ky * o + kx * s, c + kz * kz * o };
    std::copy(R, R + 9, r.m);
    for (int i = 0; i < 3; i++) r.t[i] = pivot[i] - (R[3 * i] * pivot[0] + R[3 * i + 1] * pivot[1] + R[3 * i + 2] * pivot[2]);
    return r;
}
Matrix toMatrix(const Rig& r) {
    Matrix m{};
    m.m0 = (float)r.m[0]; m.m4 = (float)r.m[1]; m.m8 = (float)r.m[2];  m.m12 = (float)r.t[0];
    m.m1 = (float)r.m[3]; m.m5 = (float)r.m[4]; m.m9 = (float)r.m[5];  m.m13 = (float)r.t[1];
    m.m2 = (float)r.m[6]; m.m6 = (float)r.m[7]; m.m10 = (float)r.m[8]; m.m14 = (float)r.t[2];
    m.m15 = 1;
    return m;
}

}  // namespace

// ------------------------------------------------------------------ Sheet
Sheet::Sheet() {
    front.color = { 245, 242, 235, 255 };
    front.roughness = 0.85f;
    back = front;
}

void Sheet::rect(float u0, float v0, float u1, float v1) {
    outline = { { u0, v0 }, { u1, v0 }, { u1, v1 }, { u0, v1 } };
    invalidate();
}
int Sheet::addHole(std::vector<Vector2> polygon) { holes.push_back(std::move(polygon)); invalidate(); return (int)holes.size() - 1; }
int Sheet::addCut(Vector2 a, Vector2 b) { cuts.push_back({ a, b }); invalidate(); return (int)cuts.size() - 1; }
int Sheet::addFold(Vector2 a, Vector2 b, float angleDegrees) {
    folds.push_back({ a, b, angleDegrees });
    invalidate();
    return (int)folds.size() - 1;
}
Sheet::Fold& Sheet::fold(int i) {
    if (i < 0 || i >= (int)folds.size()) throw std::out_of_range("Sheet: no fold " + std::to_string(i));
    return folds[(size_t)i];
}
void Sheet::invalidate() { layout_.reset(); treeRoot_ = -2; }

std::shared_ptr<const SheetLayout> Sheet::layout() {
    if (!layout_) { layout_ = cachedLayout(*this); treeRoot_ = -2; }
    return layout_;
}
int Sheet::panelCount() { return (int)layout()->panels.size(); }
float Sheet::panelArea(int panel) {
    const auto L = layout();
    if (panel < 0 || panel >= (int)L->panels.size()) throw std::out_of_range("Sheet: no panel " + std::to_string(panel));
    return (float)L->area[(size_t)panel];
}
std::vector<Vector2> Sheet::panelTriangles(int panel) {
    const auto L = layout();
    if (panel < 0 || panel >= (int)L->panels.size()) throw std::out_of_range("Sheet: no panel " + std::to_string(panel));
    std::vector<Vector2> out;
    for (const Tri& t : L->panels[(size_t)panel]) for (const P2& p : t) out.push_back({ (float)p.u, (float)p.v });
    return out;
}
int Sheet::panelAt(Vector2 uv) {
    const auto L = layout();
    const P2 p = toP2(uv);
    const double eps = 1e-9;
    for (size_t k = 0; k < L->panels.size(); k++)
        for (const Tri& t : L->panels[k])
            if (area2(t[0], t[1], p) >= -eps && area2(t[1], t[2], p) >= -eps && area2(t[2], t[0], p) >= -eps) return (int)k;
    return -1;
}
int Sheet::rootPanel() {
    const auto L = layout();
    if (root >= 0) {
        if (root >= (int)L->panels.size()) throw std::out_of_range("Sheet: root panel " + std::to_string(root) + " does not exist");
        return root;
    }
    const int c = panelAt({ (float)((L->u0 + L->u1) / 2), (float)((L->v0 + L->v1) / 2) });
    return c >= 0 ? c : 0;
}

void Sheet::ensureTree() {
    const auto L = layout();
    const int r = rootPanel();
    if (treeRoot_ == r) return;
    const size_t n = L->panels.size();
    parent_.assign(n, -1);
    parentFold_.assign(n, -1);
    childIsLeft_.assign(n, 0);
    order_.clear();
    std::vector<char> seen(n, 0);
    order_.push_back(r);
    seen[(size_t)r] = 1;
    for (size_t head = 0; head < order_.size(); head++) {
        const int p = order_[head];
        for (size_t h = 0; h < L->hinges.size(); h++) {
            const SheetLayout::Hinge& hg = L->hinges[h];
            const int other = hg.left == p ? hg.right : hg.right == p ? hg.left : -1;
            if (other < 0 || seen[(size_t)other]) continue;
            seen[(size_t)other] = 1;
            parent_[(size_t)other] = p;
            parentFold_[(size_t)other] = hg.fold;
            childIsLeft_[(size_t)other] = other == hg.left;
            order_.push_back(other);
        }
    }
    treeRoot_ = r;
}
int Sheet::panelParent(int panel) { ensureTree(); return parent_.at((size_t)panel); }
int Sheet::panelFold(int panel) { ensureTree(); return parentFold_.at((size_t)panel); }

float Sheet::hingeHeight(int i) {
    const float a = fold(i).angle;
    const float g = gap < 0 ? thickness : gap;
    return std::fabs(a) < 1e-6f ? 0.f : (a > 0 ? 1.f : -1.f) * (thickness + g) / 2;
}

namespace {
// Every panel's transform at the current angles, in tree order.
std::vector<Rig> solveRigs(Sheet& s, const std::vector<int>& order, const std::vector<int>& parent,
                           const std::vector<int>& parentFold, const std::vector<char>& childLeft,
                           const SheetLayout& L) {
    std::vector<Rig> rig(L.panels.size());
    const float g = s.gap < 0 ? s.thickness : s.gap;
    for (int p : order) {
        if (parent[(size_t)p] < 0) {
            rig[(size_t)p] = Rig{};
            rig[(size_t)p].t[1] = s.thickness / 2.0 + s.lift;
            continue;
        }
        const int fi = parentFold[(size_t)p];
        const Sheet::Fold& fo = s.folds[(size_t)fi];
        const FoldGeom& f = L.folds[(size_t)fi];
        const double ang = fo.angle * (3.14159265358979323846 / 180.0);
        const double h0 = std::fabs(fo.angle) < 1e-6f ? 0.0 : (fo.angle > 0 ? 1 : -1) * (s.thickness + g) / 2.0;
        // S points from the fold line into the child; the axis is S x N, so a positive turn lifts S towards +N.
        const double sgnSide = childLeft[(size_t)p] ? 1.0 : -1.0;
        const double S[3] = { f.n.u * sgnSide, 0, f.n.v * sgnSide };
        const double axis[3] = { -S[2], 0, S[0] };
        const double pivot[3] = { f.a.u, h0, f.a.v };
        rig[(size_t)p] = mul(rig[(size_t)parent[(size_t)p]], turnAbout(axis, pivot, ang));
    }
    return rig;
}
}  // namespace

std::vector<Matrix> Sheet::panelMatrices() {
    ensureTree();
    const auto L = layout();
    const auto rigs = solveRigs(*this, order_, parent_, parentFold_, childIsLeft_, *L);
    std::vector<Matrix> out;
    for (const Rig& r : rigs) out.push_back(toMatrix(r));
    return out;
}
Matrix Sheet::panelMatrix(int panel) {
    const auto all = panelMatrices();
    if (panel < 0 || panel >= (int)all.size()) throw std::out_of_range("Sheet: no panel " + std::to_string(panel));
    return all[(size_t)panel];
}
Vector3 Sheet::point(int panel, Vector2 uv, float h) {
    return Vector3Transform({ uv.x, h, uv.y }, panelMatrix(panel));
}
Vector3 Sheet::point(Vector2 uv, float h) {
    const int p = panelAt(uv);
    if (p < 0) throw std::invalid_argument("Sheet: no panel at (" + std::to_string(uv.x) + ", " + std::to_string(uv.y) + ")");
    return point(p, uv, h);
}
Vector3 Sheet::normal(int panel) {
    const Matrix m = panelMatrix(panel);
    return { m.m4, m.m5, m.m6 };
}
Vector3 Sheet::foldPoint(int i, float s, bool fromChild) {
    ensureTree();
    const Fold& fo = fold(i);
    int child = -1;
    for (int p = 0; p < (int)parent_.size() && child < 0; p++) if (parentFold_[(size_t)p] == i) child = p;
    if (child < 0) throw std::invalid_argument("Sheet: fold " + std::to_string(i) + " hinges no panel");
    const Vector2 uv{ fo.a.x + (fo.b.x - fo.a.x) * s, fo.a.y + (fo.b.y - fo.a.y) * s };
    return point(fromChild ? child : parent_[(size_t)child], uv, hingeHeight(i));
}

// ------------------------------------------------------------------ meshes
namespace {

// The flat (unposed) vertices of one face set, with the panel each belongs to.
struct Flat {
    std::vector<float> pos, nrm, uv;
    std::vector<int> panel;
    void vert(int p, double x, double y, double z, double nx, double ny, double nz, double u, double v) {
        pos.insert(pos.end(), { (float)x, (float)y, (float)z });
        nrm.insert(nrm.end(), { (float)nx, (float)ny, (float)nz });
        uv.insert(uv.end(), { (float)u, (float)v });
        panel.push_back(p);
    }
};
struct FlatSheet { Flat front, back, edge; };

FlatSheet buildFlat(Sheet& s) {
    const auto L = s.layout();
    FlatSheet out;
    const double T = s.thickness, hh = T / 2;
    double pu0 = s.printMin.x, pv0 = s.printMin.y, pu1 = s.printMax.x, pv1 = s.printMax.y;
    if (pu1 <= pu0 || pv1 <= pv0) { pu0 = L->u0; pv0 = L->v0; pu1 = L->u1; pv1 = L->v1; }
    const double pw = std::max(pu1 - pu0, 1e-9), ph = std::max(pv1 - pv0, 1e-9);
    auto fu = [&](double u) { return (u - pu0) / pw; };
    auto bu = [&](double u) { return (pu1 - u) / pw; };
    auto pv = [&](double v) { return (v - pv0) / ph; };
    for (size_t k = 0; k < L->panels.size(); k++) {
        const int p = (int)k;
        std::map<EKey, int> count;
        for (const Tri& t : L->panels[k]) for (int e = 0; e < 3; e++) count[ekey(t[(size_t)e], t[(size_t)(e + 1) % 3])]++;
        for (const Tri& t : L->panels[k]) {
            // triangles are counter-clockwise in (u, v); the front faces +y, so it winds a, c, b.
            const int fo[3] = { 0, 2, 1 };
            for (int i : fo) out.front.vert(p, t[(size_t)i].u, hh, t[(size_t)i].v, 0, 1, 0, fu(t[(size_t)i].u), pv(t[(size_t)i].v));
            for (int i = 0; i < 3; i++) out.back.vert(p, t[(size_t)i].u, -hh, t[(size_t)i].v, 0, -1, 0, bu(t[(size_t)i].u), pv(t[(size_t)i].v));
            if (T <= 0) continue;
            for (int e = 0; e < 3; e++) {
                const P2 a = t[(size_t)e], b = t[(size_t)(e + 1) % 3];
                if (count[ekey(a, b)] != 1) continue;
                double du = b.u - a.u, dv = b.v - a.v;
                const double l = std::sqrt(du * du + dv * dv);
                if (l <= 0) continue;
                const double nx = dv / l, nz = -du / l;           // outward, in the plane
                auto v = [&](P2 q, double h) { out.edge.vert(p, q.u, h, q.v, nx, 0, nz, 0, 0); };
                v(a, hh); v(b, hh); v(b, -hh);
                v(a, hh); v(b, -hh); v(a, -hh);
            }
        }
    }
    return out;
}

// Moves a flat set by the panel matrices.
SheetMeshData poseFlat(const Flat& f, const std::vector<Matrix>& m) {
    SheetMeshData d;
    d.position.resize(f.pos.size());
    d.normal.resize(f.nrm.size());
    d.uv = f.uv;
    for (size_t i = 0; i < f.panel.size(); i++) {
        const Matrix& a = m[(size_t)f.panel[i]];
        const float x = f.pos[3 * i], y = f.pos[3 * i + 1], z = f.pos[3 * i + 2];
        d.position[3 * i] = a.m0 * x + a.m4 * y + a.m8 * z + a.m12;
        d.position[3 * i + 1] = a.m1 * x + a.m5 * y + a.m9 * z + a.m13;
        d.position[3 * i + 2] = a.m2 * x + a.m6 * y + a.m10 * z + a.m14;
        const float nx = f.nrm[3 * i], ny = f.nrm[3 * i + 1], nz = f.nrm[3 * i + 2];
        d.normal[3 * i] = a.m0 * nx + a.m4 * ny + a.m8 * nz;
        d.normal[3 * i + 1] = a.m1 * nx + a.m5 * ny + a.m9 * nz;
        d.normal[3 * i + 2] = a.m2 * nx + a.m6 * ny + a.m10 * nz;
    }
    return d;
}
SheetMesh poseAll(const FlatSheet& f, const std::vector<Matrix>& m) {
    return { poseFlat(f.front, m), poseFlat(f.back, m), poseFlat(f.edge, m) };
}

}  // namespace

SheetMesh sheetMesh(Sheet& s) { return poseAll(buildFlat(s), s.panelMatrices()); }


namespace {
struct PrintRect { double u0, v0, u1, v1; };
PrintRect printRectOf(const Sheet& s, const SheetLayout& L) {
    if (s.printMax.x > s.printMin.x && s.printMax.y > s.printMin.y) return { s.printMin.x, s.printMin.y, s.printMax.x, s.printMax.y };
    return { L.u0, L.v0, L.u1, L.v1 };
}

// The drawn print of one side as a canvas texture: `ppm` pixels to the metre.
DynamicTexturePtr drawnPrint(const Sheet& s, const SheetLayout& L, bool back) {
    const PrintRect r = printRectOf(s, L);
    const double pw = std::max(r.u1 - r.u0, 1e-6), ph = std::max(r.v1 - r.v0, 1e-6);
    double ppm = s.printPixelsPerMetre > 0 ? s.printPixelsPerMetre : 2048.0 / std::max(pw, ph);
    ppm = std::min(ppm, 4096.0 / std::max(pw, ph));
    const int w = std::max(1, (int)std::ceil(pw * ppm)), h = std::max(1, (int)std::ceil(ph * ppm));
    static std::mutex lock;
    static std::map<std::string, DynamicTexturePtr> cache;
    std::string key;
    if (!s.printKey.empty()) {
        key = s.printKey + (back ? "|back|" : "|front|") + std::to_string(w) + "x" + std::to_string(h);
        std::lock_guard<std::mutex> g(lock);
        auto it = cache.find(key);
        if (it != cache.end()) return it->second;
    }
    auto tex = std::make_shared<DynamicTexture>();
    tex->width = w; tex->height = h; tex->supersample = 1;
    tex->every = 1 << 30;                      // drawn once
    tex->mipmaps = true;
    const auto cb = back ? s.drawBack : s.drawFront;
    const float scale = (float)ppm;
    const Vector2 origin = back ? Vector2{ 0, (float)(-r.v0 * ppm) } : Vector2{ (float)(-r.u0 * ppm), (float)(-r.v0 * ppm) };
    tex->draw = [cb, scale, origin](const Ctx&, int t) { cb(Ctx{ origin, scale, 0, 1 }, t); };
    if (!key.empty()) {
        std::lock_guard<std::mutex> g(lock);
        if (cache.size() > 64) cache.clear();
        cache[key] = tex;
    }
    return tex;
}
}  // namespace

float Sheet::backX(float u) {
    const auto L = layout();
    return (float)(printRectOf(*this, *L).u1 - u);
}
// ------------------------------------------------------------------ the object
namespace {

struct SheetState {
    SheetMesh posed;
    std::vector<float> angles;
    const SheetMeshData& part(int i) const { return i == 0 ? posed.front : i == 1 ? posed.back : posed.edge; }
};

std::vector<float> anglesOf(const Sheet& s) {
    std::vector<float> a;
    for (const Sheet::Fold& f : s.folds) a.push_back(f.angle);
    return a;
}

}  // namespace

void expandSheet(Object3D& o, SheetPtr s) {
    if (!s) throw std::invalid_argument("g3d: add(Sheet) needs a sheet");
    s->layout();                                     // validates the definition (throws)
    const auto flat = std::make_shared<const FlatSheet>(buildFlat(*s));
    auto state = std::make_shared<SheetState>();
    state->posed = poseAll(*flat, s->panelMatrices());
    state->angles = anglesOf(*s);

    Object3D* group = o.add();
    group->name = "sheet";
    const char* names[3] = { "sheet-front", "sheet-back", "sheet-edge" };
    Material mats[3] = { s->front, s->back, s->front };
    if (s->drawFront) mats[0].dynamicMap = drawnPrint(*s, *s->layout(), false);
    if (s->drawBack) mats[1].dynamicMap = drawnPrint(*s, *s->layout(), true);
    mats[0].doubleSided = mats[1].doubleSided = false;
    mats[2].map.clear();
    mats[2].dynamicMap.reset();
    mats[2].normalMap.clear();
    mats[2].dynamicNormalMap.reset();
    mats[2].color = s->edgeColor;
    mats[2].doubleSided = true;
    auto geoms = std::make_shared<std::vector<GeometryPtr>>();
    for (int i = 0; i < 3; i++) {
        if (state->part(i).position.empty()) { geoms->push_back(nullptr); continue; }
        auto g = std::make_shared<Geometry>([state, i] {
            const SheetMeshData& d = state->part(i);
            Mesh m{};
            m.vertexCount = (int)(d.position.size() / 3);
            m.triangleCount = m.vertexCount / 3;
            m.vertices = (float*)MemAlloc((unsigned)(d.position.size() * sizeof(float)));
            m.normals = (float*)MemAlloc((unsigned)(d.normal.size() * sizeof(float)));
            m.texcoords = (float*)MemAlloc((unsigned)(d.uv.size() * sizeof(float)));
            std::copy(d.position.begin(), d.position.end(), m.vertices);
            std::copy(d.normal.begin(), d.normal.end(), m.normals);
            std::copy(d.uv.begin(), d.uv.end(), m.texcoords);
            UploadMesh(&m, true);
            return m;
        });
        geoms->push_back(g);
        Object3D* c = group->add(g, mats[i]);
        c->name = names[i];
    }
    group->up = [s, flat, state, geoms](int t, Object3D&) {
        if (s->up) s->up(t, *s);
        const std::vector<float> now = anglesOf(*s);
        if (now == state->angles) return;
        state->angles = now;
        state->posed = poseAll(*flat, s->panelMatrices());
        for (int i = 0; i < 3; i++) {
            if (!(*geoms)[(size_t)i]) continue;
            (*geoms)[(size_t)i]->update([state, i](Mesh& m) {
                const SheetMeshData& d = state->part(i);
                if ((int)(d.position.size() / 3) != m.vertexCount) return;
                std::copy(d.position.begin(), d.position.end(), m.vertices);
                std::copy(d.normal.begin(), d.normal.end(), m.normals);
            }, Geometry::PositionBuffer | Geometry::NormalBuffer);
        }
    };
}

Object3D* addSheet(Scene& scene, SheetPtr s) {
    Object3D* o = scene.add();
    expandSheet(*o, std::move(s));
    return o;
}
Object3D* addSheet(Object3D& parent, SheetPtr s) {
    Object3D* o = parent.add();
    expandSheet(*o, std::move(s));
    return o;
}

}  // namespace g3d
}  // namespace rmtn
