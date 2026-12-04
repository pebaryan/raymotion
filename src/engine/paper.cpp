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
        // A chord that only touches the segment's end (it starts at the fold's end and runs on beyond it, as where a fold ends on
        // a vertex whose neighbour face lies across its straight continuation) is not crossed by the fold: leave the triangle whole.
        if (std::min(std::max(s0, s1), f.len) - std::max(std::min(s0, s1), 0.0) <= tol) {
            bool atVertex = false;                                    // the touching end must be a corner of the triangle, not a point on its edge
            for (const P2& c : chord) {
                const double sc = f.along(c);
                if (std::fabs(sc) > tol && std::fabs(sc - f.len) > tol) continue;
                for (int i = 0; i < 3; i++) atVertex |= std::hypot(c.u - t[(size_t)i].u, c.v - t[(size_t)i].v) <= 4 * tol;
            }
            if (atVertex || (s0 < -tol && s1 < -tol) || (s0 > f.len + tol && s1 > f.len + tol)) { out.push_back(t); continue; }
        }
        const bool in0 = s0 >= -tol && s0 <= f.len + tol, in1 = s1 >= -tol && s1 <= f.len + tol;
        if (!in0 && !in1) {
            if ((s0 < -tol && s1 > f.len + tol) || (s1 < -tol && s0 > f.len + tol)) {
                fail(fmt("fold %g ends inside the sheet (a fold line must run from edge to edge: the outline, a hole or a cut)", index));
            }
            out.push_back(t);
            continue;
        }
        if (in0 != in1) {
            fail(fmt("fold %g ends inside the sheet (a fold line must run from edge to edge: the outline, a hole or a cut)", index));
        }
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
    std::vector<char> loopHinge;                    // per hinge: it lies on a loop of panels (it is not a bridge of the hinge graph)
    bool cyclic = false;                            // some hinge lies on a loop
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

    {   // No triangle edge may run through another vertex of the outline or a hole (ear clipping drops flat vertices): a hinge
        // along such an edge would run past its fold. Split the triangles there.
        std::vector<P2> pts = outer;
        for (const auto& h : holes) pts.insert(pts.end(), h.begin(), h.end());
        size_t splits = 0;
        for (size_t i = 0; i < tris.size() && splits < 100000;) {
            bool split = false;
            for (int e = 0; e < 3 && !split; e++) {
                const P2 a = tris[i][(size_t)e], b = tris[i][(size_t)((e + 1) % 3)], c = tris[i][(size_t)((e + 2) % 3)];
                for (const P2& p : pts) {
                    if (!onSegment(p, a, b, eps)) continue;
                    const double dc = std::hypot(p.u - c.u, p.v - c.v);
                    if (dc <= eps * 4) {                        // the third corner itself lies on the edge: a sliver without area, drop it (its neighbours then meet along a-p and p-b)
                        tris.erase(tris.begin() + (long)i);
                        split = true;
                        splits++;
                        break;
                    }
                    tris[i] = { a, p, c };
                    tris.push_back({ p, b, c });
                    split = true;
                    splits++;
                    break;
                }
            }
            if (!split) i++;
        }
    }
    {   // A fold's end inside the sheet (a vertex where other folds meet it) must be a vertex of the triangulation, or
        // the fold could not stop there. Insert each such end into the triangle (or the two) that holds it.
        auto onBoundary = [&](P2 p) {
            auto closeTo = [&](const std::vector<P2>& poly) {
                for (size_t i = 0; i < poly.size(); i++) {
                    const P2 a = poly[i], b = poly[(i + 1) % poly.size()];
                    if (std::hypot(p.u - a.u, p.v - a.v) <= eps || onSegment(p, a, b, eps)) return true;
                }
                return false;
            };
            if (closeTo(outer)) return true;
            for (const auto& h : holes) if (closeTo(h)) return true;
            return false;
        };
        auto insertVertex = [&](P2 p) {
            for (const Tri& t : tris)
                for (int k = 0; k < 3; k++) if (std::hypot(p.u - t[(size_t)k].u, p.v - t[(size_t)k].v) <= 4 * eps) return;
            std::vector<Tri> next;
            for (const Tri& t : tris) {
                int onEdge = -1;
                for (int k = 0; k < 3 && onEdge < 0; k++) if (onSegment(p, t[(size_t)k], t[(size_t)((k + 1) % 3)], eps)) onEdge = k;
                if (onEdge >= 0) {
                    const P2 a = t[(size_t)onEdge], b = t[(size_t)((onEdge + 1) % 3)], c = t[(size_t)((onEdge + 2) % 3)];
                    next.push_back({ a, p, c });
                    next.push_back({ p, b, c });
                    continue;
                }
                bool inside = true;
                for (int k = 0; k < 3 && inside; k++) {
                    const P2 a = t[(size_t)k], b = t[(size_t)((k + 1) % 3)];
                    const double l = std::hypot(b.u - a.u, b.v - a.v);
                    inside = l > 0 && area2(a, b, p) / l > eps;
                }
                if (inside) { next.push_back({ t[0], t[1], p }); next.push_back({ t[1], t[2], p }); next.push_back({ t[2], t[0], p }); }
                else next.push_back(t);
            }
            tris = std::move(next);
        };
        for (const Sheet::Fold& fo : s.folds)
            for (const Vector2 q : { fo.a, fo.b }) { const P2 p = toP2(q); if (!onBoundary(p)) insertVertex(p); }
    }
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
            fail(fmt("fold %g ends inside the sheet: its panels are joined round the end of the fold (a fold must run from edge to edge: the outline, a hole or a cut, or end where other folds meet it and close off a vertex)", e.fold));
        tree.join(left, right);
        L->hinges.push_back({ e.fold, left, right });
        foldHinges[(size_t)e.fold]++;
    }
    for (size_t i = 0; i < foldHinges.size(); i++)
        if (!foldHinges[i]) fail(fmt("fold %g does not cross the sheet (no panels on its two sides meet along it)", (double)i));
    for (int i = 1; i < n; i++)
        if (tree.find(i) != tree.find(0))
            fail(fmt("panel %g is not joined to panel 0 by any fold: cuts or holes split the sheet into pieces (make the pieces separate sheets)", i));

    // Loops: a hinge lies on a loop unless removing it disconnects the panels (a bridge). Only done when there are more hinges
    // than a tree has, so the common sheet pays nothing.
    L->loopHinge.assign(L->hinges.size(), 0);
    if ((int)L->hinges.size() > n - 1) {
        for (size_t h = 0; h < L->hinges.size(); h++) {
            UnionFind rest((size_t)n);
            for (size_t k = 0; k < L->hinges.size(); k++) if (k != h) rest.join(L->hinges[k].left, L->hinges[k].right);
            L->loopHinge[h] = rest.find(L->hinges[h].left) == rest.find(L->hinges[h].right);
            L->cyclic |= L->loopHinge[h] != 0;
        }
        // A fold with several hinges shares one angle between them, which no loop can ask for (the two halves of a crease
        // that two layers cross are folded in opposite senses): the fold must be cut at its vertices.
        for (size_t f = 0; f < L->folds.size(); f++) {
            int count = 0, onLoop = 0;
            for (size_t h = 0; h < L->hinges.size(); h++) if (L->hinges[h].fold == (int)f) { count++; onLoop += L->loopHinge[h] != 0; }
            if (count > 1 && onLoop > 0)
                fail(fmt("fold %g joins %g pairs of panels and lies on a loop of the crease pattern: a crease in a pattern with loops must run between two vertices (Sheet::splitAtVertices() cuts the folds apart)", (double)f, (double)count));
        }
    }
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
void Sheet::invalidate() { layout_.reset(); treeRoot_ = -2; loopKey_.clear(); loopRad_.clear(); }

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
    parentHinge_.assign(n, -1);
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
            parentHinge_[(size_t)other] = (int)h;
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
    if (layout()->cyclic) return 0.f;                   // thin hinges, so loops close exactly
    const float g = gap < 0 ? thickness : gap;
    return std::fabs(a) < 1e-6f ? 0.f : (a > 0 ? 1.f : -1.f) * (thickness + g) / 2;
}

namespace {
// Every panel's transform at the current angles, in tree order.
constexpr double kPi = 3.14159265358979323846;

// The turn of a hinge: the child swings about the fold line (offset `h0` above the mid-plane) by `ang` radians.
// S points from the fold line into the child; the axis is S x N, so a positive turn lifts S towards +N.
Rig hingeTurn(const FoldGeom& f, bool childLeft, double ang, double h0) {
    const double sgnSide = childLeft ? 1.0 : -1.0;
    const double S[3] = { f.n.u * sgnSide, 0, f.n.v * sgnSide };
    const double axis[3] = { -S[2], 0, S[0] };
    const double pivot[3] = { f.a.u, h0, f.a.v };
    return turnAbout(axis, pivot, ang);
}

// Every panel's transform at the current angles, in tree order. `loopRad` (a sheet with loops): the solved angle of every
// hinge in radians, by hinge; the hinges are thin.
std::vector<Rig> solveRigs(Sheet& s, const std::vector<int>& order, const std::vector<int>& parent,
                           const std::vector<int>& parentFold, const std::vector<int>& parentHinge, const std::vector<char>& childLeft,
                           const SheetLayout& L, const std::vector<double>* loopRad = nullptr) {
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
        const double ang = loopRad ? (*loopRad)[(size_t)parentHinge[(size_t)p]] : fo.angle * (kPi / 180.0);
        const double h0 = loopRad || std::fabs(fo.angle) < 1e-6f ? 0.0 : (fo.angle > 0 ? 1 : -1) * (s.thickness + g) / 2.0;
        rig[(size_t)p] = mul(rig[(size_t)parent[(size_t)p]], hingeTurn(f, childLeft[(size_t)p] != 0, ang, h0));
        const float* gv = fo.give;
        if (gv[0] != 0 || gv[1] != 0 || gv[2] != 0 || gv[3] != 0 || gv[4] != 0 || gv[5] != 0) {   // the hinge gives: a small shift and turn of the child, in its flat frame
            Rig give;
            const double rl = std::sqrt((double)gv[3] * gv[3] + (double)gv[4] * gv[4] + (double)gv[5] * gv[5]);
            if (rl > 1e-12) { const double k[3] = { gv[3] / rl, gv[4] / rl, gv[5] / rl }, o[3] = { f.a.u, 0, f.a.v }; give = turnAbout(k, o, rl); }
            give.t[0] += gv[0]; give.t[1] += gv[1]; give.t[2] += gv[2];
            rig[(size_t)p] = mul(rig[(size_t)p], give);
        }
    }
    return rig;
}
// ------------------------------------------------------------------ loops: rigid origami
// The panels of a sheet with loops are posed by the hinge tree (a spanning tree of the hinge graph) with every hinge's angle
// known; the hinges left out of the tree (chords) close the loops, and each demands that the panel it joins sits where the
// tree puts it. The residual of a chord is the difference of the two rigid transforms of that panel (rotation entries and
// translation / scale). Zero for every chord = every loop closed = the rotations about the creases of each vertex compose to
// the identity.
struct LoopCtx {
    const SheetLayout* L = nullptr;
    const std::vector<int>* order = nullptr;
    const std::vector<int>* parent = nullptr;
    const std::vector<int>* parentHinge = nullptr;
    const std::vector<char>* childLeft = nullptr;
    std::vector<int> chords;
    double scale = 1;
};

std::vector<Rig> loopRigs(const LoopCtx& c, const std::vector<double>& rad) {
    std::vector<Rig> rig(c.L->panels.size());
    for (int p : *c.order) {
        const int par = (*c.parent)[(size_t)p];
        if (par < 0) continue;
        const int h = (*c.parentHinge)[(size_t)p];
        rig[(size_t)p] = mul(rig[(size_t)par], hingeTurn(c.L->folds[(size_t)c.L->hinges[(size_t)h].fold], (*c.childLeft)[(size_t)p] != 0, rad[(size_t)h], 0));
    }
    return rig;
}

void loopResidual(const LoopCtx& c, const std::vector<double>& rad, std::vector<double>& out) {
    const std::vector<Rig> rig = loopRigs(c, rad);
    out.clear();
    for (int h : c.chords) {
        const SheetLayout::Hinge& hg = c.L->hinges[(size_t)h];
        const Rig via = mul(rig[(size_t)hg.left], hingeTurn(c.L->folds[(size_t)hg.fold], false, rad[(size_t)h], 0));
        const Rig& want = rig[(size_t)hg.right];
        for (int i = 0; i < 9; i++) out.push_back(via.m[i] - want.m[i]);
        for (int i = 0; i < 3; i++) out.push_back((via.t[i] - want.t[i]) / c.scale);
    }
}

double maxAbs(const std::vector<double>& v) { double m = 0; for (double x : v) m = std::max(m, std::fabs(x)); return m; }

// Solves A x = b for a symmetric positive definite A (n x n, row-major) by Gaussian elimination with pivoting.
bool solveLinear(std::vector<double> A, std::vector<double> b, size_t n, std::vector<double>& x) {
    for (size_t i = 0; i < n; i++) {
        size_t piv = i;
        for (size_t r = i + 1; r < n; r++) if (std::fabs(A[r * n + i]) > std::fabs(A[piv * n + i])) piv = r;
        if (std::fabs(A[piv * n + i]) < 1e-300) return false;
        if (piv != i) { for (size_t k = 0; k < n; k++) std::swap(A[i * n + k], A[piv * n + k]); std::swap(b[i], b[piv]); }
        for (size_t r = i + 1; r < n; r++) {
            const double f = A[r * n + i] / A[i * n + i];
            if (f == 0) continue;
            for (size_t k = i; k < n; k++) A[r * n + k] -= f * A[i * n + k];
            b[r] -= f * b[i];
        }
    }
    x.assign(n, 0);
    for (size_t i = n; i-- > 0;) {
        double s = b[i];
        for (size_t k = i + 1; k < n; k++) s -= A[i * n + k] * x[k];
        x[i] = s / A[i * n + i];
    }
    return true;
}

// Damped Gauss-Newton (Levenberg-Marquardt) on the unknown hinge angles `x`, from the start `x`, until the residual is ~0.
// Returns the largest residual entry reached.
double loopSolve(const LoopCtx& c, std::vector<double> rad, const std::vector<int>& unk, std::vector<double>& x, int maxIter) {
    const size_t n = unk.size();
    std::vector<double> r, rn;
    auto eval = [&](const std::vector<double>& xx, std::vector<double>& out) {
        for (size_t i = 0; i < n; i++) rad[(size_t)unk[i]] = xx[i];
        loopResidual(c, rad, out);
    };
    eval(x, r);
    double cost = 0;
    for (double v : r) cost += v * v;
    double mu = 1e-6;
    for (int it = 0; it < maxIter && n > 0; it++) {
        if (maxAbs(r) < 1e-13) break;
        const size_t m = r.size();
        std::vector<double> J(m * n), plus, minus;
        const double h = 1e-6;
        for (size_t j = 0; j < n; j++) {
            std::vector<double> xp = x, xm = x;
            xp[j] += h; xm[j] -= h;
            eval(xp, plus); eval(xm, minus);
            for (size_t i = 0; i < m; i++) J[i * n + j] = (plus[i] - minus[i]) / (2 * h);
        }
        std::vector<double> A(n * n, 0), g(n, 0);
        for (size_t i = 0; i < m; i++)
            for (size_t a = 0; a < n; a++) {
                const double ja = J[i * n + a];
                if (ja == 0) continue;
                g[a] -= ja * r[i];
                for (size_t b = 0; b < n; b++) A[a * n + b] += ja * J[i * n + b];
            }
        bool accepted = false;
        for (int tries = 0; tries < 14 && !accepted; tries++) {
            std::vector<double> Ad = A, dx;
            for (size_t a = 0; a < n; a++) Ad[a * n + a] += mu;
            if (!solveLinear(Ad, g, n, dx)) { mu *= 10; continue; }
            std::vector<double> xn = x;
            for (size_t a = 0; a < n; a++) xn[a] += dx[a];
            eval(xn, rn);
            double cn = 0;
            for (double v : rn) cn += v * v;
            if (cn < cost) { x = xn; r = rn; cost = cn; mu = std::max(mu * 0.2, 1e-14); accepted = true; }
            else mu *= 10;
        }
        if (!accepted) break;
    }
    return maxAbs(r);
}

}  // namespace

const std::vector<double>* Sheet::loopAngles() {
    const auto L = layout();
    if (!L->cyclic) return nullptr;
    ensureTree();
    const int H = (int)L->hinges.size();
    std::vector<char> driven((size_t)H, 0), isDrive(folds.size(), 0);
    if (drive.empty()) fail("this crease pattern has loops: name the folds you drive in Sheet::drive (one per degree of freedom); the other creases on loops are solved");
    for (int f : drive) {
        if (f < 0 || f >= (int)folds.size()) fail(fmt("drive names fold %g, which does not exist", f));
        isDrive[(size_t)f] = 1;
    }
    std::vector<double> key;
    for (int f : drive) key.push_back(folds[(size_t)f].angle);
    key.push_back((double)drive.size());
    if (!loopRad_.empty() && loopKey_ == key && loopRad_.size() == (size_t)H) return &loopRad_;

    std::vector<double> base((size_t)H, 0), sigma((size_t)H, 1);
    std::vector<int> unk;
    double dmax = 0;
    for (int h = 0; h < H; h++) {
        const int f = L->hinges[(size_t)h].fold;
        base[(size_t)h] = folds[(size_t)f].angle * (kPi / 180.0);
        driven[(size_t)h] = isDrive[(size_t)f];
        if (L->loopHinge[(size_t)h] && !driven[(size_t)h]) {
            const Crease cr = folds[(size_t)f].crease;
            if (cr != Crease::Valley && cr != Crease::Mountain)
                fail(fmt("fold %g lies on a loop and is not driven: give it a mountain or valley assignment (Fold::crease = Valley or Mountain) so the solve starts on the right branch", f));
            sigma[(size_t)h] = cr == Crease::Valley ? 1 : -1;
            unk.push_back(h);
        } else if (driven[(size_t)h]) dmax = std::max(dmax, std::fabs(base[(size_t)h]));
    }
    LoopCtx c;
    c.L = L.get(); c.order = &order_; c.parent = &parent_; c.parentHinge = &parentHinge_; c.childLeft = &childIsLeft_;
    std::vector<char> inTree((size_t)H, 0);
    for (int p : order_) if (parentHinge_[(size_t)p] >= 0) inTree[(size_t)parentHinge_[(size_t)p]] = 1;
    for (int h = 0; h < H; h++) if (!inTree[(size_t)h]) c.chords.push_back(h);
    c.scale = std::max({ L->u1 - L->u0, L->v1 - L->v0, 1e-6 });

    (void)dmax;
    std::vector<double> rad = base;
    std::vector<double> x(unk.size(), 0);
    double err = 0;
    bool moved = false;
    // Drivers with the same stage number move together; stages follow one after the other (default: all in stage 0). Each stage goes
    // from 0 to its angles in steps of about 3 degrees while the earlier stages stay where they are: a path from the flat sheet that
    // depends on the driving angles alone. (Two stages: first fold in half, then fold the doubled sheet.)
    auto stageOf = [&](int f) { for (size_t i = 0; i < drive.size(); i++) if (drive[i] == f) return i < driveStage.size() ? driveStage[i] : 0; return 0; };
    std::vector<int> stages;
    for (int f : drive) { const int s = stageOf(f); if (std::find(stages.begin(), stages.end(), s) == stages.end()) stages.push_back(s); }
    std::sort(stages.begin(), stages.end());
    for (int stage : stages) {
        double target = 0;
        for (int h = 0; h < H; h++) if (driven[(size_t)h] && L->loopHinge[(size_t)h] && stageOf(L->hinges[(size_t)h].fold) == stage) target = std::max(target, std::fabs(base[(size_t)h]));
        if (target < 1e-9) continue;
        moved = true;
        const int steps = std::max(1, (int)std::ceil(target * 180 / kPi / 3.0));
        for (int k = 1; k <= steps; k++) {
            const double lam = (double)k / steps;
            std::vector<double> at = base;
            for (int h = 0; h < H; h++) {
                if (!driven[(size_t)h] || !L->loopHinge[(size_t)h]) continue;
                const int s = stageOf(L->hinges[(size_t)h].fold);
                at[(size_t)h] = s < stage ? base[(size_t)h] : s == stage ? base[(size_t)h] * lam : 0.0;
            }
            if (k == 1) {                                 // a bifurcation (the flat sheet, a flat fold): choose the branch of the M/V assignment
                // Flat is where several branches meet, so the first step must start on the one the assignment names: every crease at rest
                // moves with its assigned sign (valley +, mountain -). The seeds are deterministic (a fixed hash of the attempt and the
                // crease), tried in turn; the first that closes with every kicked crease clear of zero and on its sign wins.
                std::vector<double> x0 = x;
                std::vector<size_t> rest;
                for (size_t i = 0; i < unk.size(); i++) if (std::fabs(x0[i]) < 1e-6) rest.push_back(i);
                bool good = false, haveWeak = false;
                std::vector<double> bestX = x, weakX = x;
                double bestErr = 1e9;
                for (int attempt = 0; attempt < 48 && !good; attempt++) {
                    std::vector<double> xs = x0;
                    for (size_t i : rest) {
                        uint64_t z = (uint64_t)(attempt + 1) * 0x9E3779B97F4A7C15ull + (uint64_t)(i + 1) * 0xBF58476D1CE4E5B9ull;
                        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull; z = (z ^ (z >> 27)) * 0x94D049BB133111EBull; z ^= z >> 31;
                        const double m = attempt == 0 ? 1.0 : 0.15 + 1.85 * ((double)(z >> 11) / 9007199254740992.0);
                        xs[i] = sigma[(size_t)unk[i]] * lam * target * m;
                    }
                    const double e = loopSolve(c, at, unk, xs, 60);
                    bool strict = true, weak = true;                 // strict: every kicked crease moved on its sign; weak: none went the wrong way (one may stay flat, as line 2 does while line 1 folds)
                    for (size_t i : rest) {
                        const double v = xs[i] * sigma[(size_t)unk[i]];
                        if (v < 1e-4) strict = false;
                        if (v < -1e-4) weak = false;
                    }
                    if (e < 1e-10 && strict) { x = xs; err = e; good = true; }
                    else {
                        if (e < 1e-10 && weak && !haveWeak) { haveWeak = true; weakX = xs; }
                        if (e < bestErr) { bestErr = e; bestX = xs; }
                    }
                }
                if (!good && haveWeak) { x = weakX; err = loopSolve(c, at, unk, x, k == steps ? 200 : 60); good = true; }
                if (!good) {
                    int bad = -1;
                    for (size_t i : rest) if (bestX[i] * sigma[(size_t)unk[i]] < 1e-4) { bad = L->hinges[(size_t)unk[i]].fold; break; }
                    if (bad >= 0 && bestErr < 1e-10)
                        fail(fmt("the mountain/valley assignment does not match any way this pattern folds from flat: fold %g would have to turn the other way (or stay flat); a rigid pattern folds along one branch, so swap valley and mountain on the creases round the vertex (Maekawa: valleys minus mountains is 2 or -2) or check which side the driving fold folds to", bad));
                    x = bestX; err = loopSolve(c, at, unk, x, k == steps ? 200 : 60);
                }
                else if (k == steps) err = loopSolve(c, at, unk, x, 200);
            } else
            err = loopSolve(c, at, unk, x, k == steps ? 200 : 60);
        }
    }
    if (!moved) {
        std::vector<double> r;
        loopResidual(c, rad, r);
        err = maxAbs(r);
    }
    for (size_t i = 0; i < unk.size(); i++) rad[(size_t)unk[i]] = x[i];
    if (err > 1e-8) {
        std::vector<double> r;
        loopResidual(c, rad, r);
        size_t worst = 0;
        for (size_t i = 0; i < r.size(); i++) if (std::fabs(r[i]) > std::fabs(r[worst])) worst = i;
        const SheetLayout::Hinge& hg = L->hinges[(size_t)c.chords[worst / 12]];
        fail(fmt("the crease pattern does not close at these driving angles: the loop through fold %g (panels %g and %g) is off by %g (a vertex that cannot fold rigidly that far, or the wrong number of driving folds: check `drive`, the mountain/valley assignment and that every interior vertex has four or more creases)",
                 (double)hg.fold, (double)hg.left, (double)hg.right, err));
    }
    for (size_t i = 0; i < unk.size(); i++) {           // the angle as a turn within -180..180 (the same rotation as the solver's)
        double deg = std::fmod(x[i] * (180.0 / kPi), 360.0);
        if (deg > 180) deg -= 360; else if (deg < -180) deg += 360;
        folds[(size_t)L->hinges[(size_t)unk[i]].fold].angle = (float)deg;
    }
    loopKey_ = key;
    loopRad_ = rad;
    return &loopRad_;
}

bool Sheet::hasLoops() { return layout()->cyclic; }
int Sheet::hingeCount() { return (int)layout()->hinges.size(); }
int Sheet::hingeFold(int h) { const auto L = layout(); if (h < 0 || h >= (int)L->hinges.size()) throw std::out_of_range("Sheet: no hinge " + std::to_string(h)); return L->hinges[(size_t)h].fold; }
int Sheet::hingeLeft(int h) { const auto L = layout(); if (h < 0 || h >= (int)L->hinges.size()) throw std::out_of_range("Sheet: no hinge " + std::to_string(h)); return L->hinges[(size_t)h].left; }
int Sheet::hingeRight(int h) { const auto L = layout(); if (h < 0 || h >= (int)L->hinges.size()) throw std::out_of_range("Sheet: no hinge " + std::to_string(h)); return L->hinges[(size_t)h].right; }
bool Sheet::hingeOnLoop(int h) { const auto L = layout(); if (h < 0 || h >= (int)L->hinges.size()) throw std::out_of_range("Sheet: no hinge " + std::to_string(h)); return L->loopHinge[(size_t)h] != 0; }

float Sheet::closureError() {
    const auto L = layout();
    const std::vector<double>* rad = loopAngles();
    if (!rad) return 0;
    LoopCtx c;
    c.L = L.get(); c.order = &order_; c.parent = &parent_; c.parentHinge = &parentHinge_; c.childLeft = &childIsLeft_;
    std::vector<char> inTree(L->hinges.size(), 0);
    for (int p : order_) if (parentHinge_[(size_t)p] >= 0) inTree[(size_t)parentHinge_[(size_t)p]] = 1;
    const std::vector<Rig> rig = loopRigs(c, *rad);
    double worst = 0;
    for (size_t h = 0; h < L->hinges.size(); h++) {
        if (inTree[h]) continue;
        const SheetLayout::Hinge& hg = L->hinges[h];
        const Rig via = mul(rig[(size_t)hg.left], hingeTurn(L->folds[(size_t)hg.fold], false, (*rad)[h], 0));
        for (const Tri& t : L->panels[(size_t)hg.right])
            for (const P2& p : t) {
                const double in[3] = { p.u, 0, p.v };
                double a[3], b[3];
                via.apply(in, a);
                rig[(size_t)hg.right].apply(in, b);
                worst = std::max(worst, std::hypot(std::hypot(a[0] - b[0], a[1] - b[1]), a[2] - b[2]));
            }
    }
    return (float)worst;
}

int Sheet::splitAtVertices() {
    std::vector<P2> outer;
    for (Vector2 p : outline) outer.push_back(toP2(p));
    std::vector<std::vector<P2>> holeP;
    for (const auto& h : holes) { std::vector<P2> q; for (Vector2 p : h) q.push_back(toP2(p)); holeP.push_back(std::move(q)); }
    auto insideSheet = [&](P2 p) {
        if (outer.size() < 3 || !inPoly(p, outer)) return false;
        for (const auto& h : holeP) if (h.size() >= 3 && inPoly(p, h)) return false;
        return true;
    };
    std::vector<Fold> out;
    for (size_t i = 0; i < folds.size(); i++) {
        const Fold& f = folds[i];
        const P2 a = toP2(f.a);
        const double du = (double)f.b.x - f.a.x, dv = (double)f.b.y - f.a.y, len = std::hypot(du, dv);
        std::vector<double> cuts;
        if (len > 0) {
            const P2 dir{ du / len, dv / len };
            for (size_t j = 0; j < folds.size(); j++) {
                if (j == i) continue;
                const P2 c = toP2(folds[j].a);
                const double eu = (double)folds[j].b.x - folds[j].a.x, ev = (double)folds[j].b.y - folds[j].a.y, el = std::hypot(eu, ev);
                if (el <= 0) continue;
                const double den = dir.u * ev - dir.v * eu;
                if (std::fabs(den) < 1e-12 * el) continue;                          // parallel
                const double wu = c.u - a.u, wv = c.v - a.v;
                const double s = (wu * ev - wv * eu) / den, t = (wu * dir.v - wv * dir.u) / den;   // a + dir s = c + e t
                const double tm = t * el;
                const double tol = 1e-7 * std::max(1.0, len);
                if (tm < -tol || tm > el + tol || s <= tol || s >= len - tol) continue;
                if (!insideSheet({ a.u + dir.u * s, a.v + dir.v * s })) continue;
                cuts.push_back(s);
            }
            std::sort(cuts.begin(), cuts.end());
            std::vector<double> merged;
            for (double s : cuts) if (merged.empty() || s - merged.back() > 1e-7 * std::max(1.0, len)) merged.push_back(s);
            cuts = merged;
        }
        double from = 0;
        for (size_t k = 0; k <= cuts.size(); k++) {
            const double to = k < cuts.size() ? cuts[k] : len;
            Fold piece = f;
            if (k > 0) piece.a = { (float)(a.u + (du / len) * from), (float)(a.v + (dv / len) * from) };
            if (k < cuts.size()) piece.b = { (float)(a.u + (du / len) * to), (float)(a.v + (dv / len) * to) };
            out.push_back(piece);
            from = to;
        }
    }
    const int added = (int)out.size() - (int)folds.size();
    folds = std::move(out);
    invalidate();
    return added;
}

std::vector<Matrix> Sheet::panelMatrices() {
    ensureTree();
    const auto L = layout();
    const std::vector<double>* rad = loopAngles();
    const auto rigs = solveRigs(*this, order_, parent_, parentFold_, parentHinge_, childIsLeft_, *L, rad);
    std::vector<Matrix> out;
    for (const Rig& r : rigs) out.push_back(toMatrix(r));
    return out;
}
Matrix Sheet::panelMatrix(int panel) {
    const auto all = panelMatrices();
    if (panel < 0 || panel >= (int)all.size()) throw std::out_of_range("Sheet: no panel " + std::to_string(panel));
    return all[(size_t)panel];
}
// ------------------------------------------------------------------ curl
namespace {

// One curled panel's bend, in the panel's flat (u, v) frame: the arc starts on the axis line (through
// `o`, direction `ax`) and bends along `d`, the unit direction in the plane away from it.
struct CurlFrame {
    bool on = false;
    double kappa = 0;                   // curvature, 1/m
    P2 o{}, ax{}, d{};
};

// Where a flat point (x = u, y = height, z = v) and its normal go under the bend. The surface at distance s
// from the axis turns by phi = kappa s about the axis: it is an arc of radius 1/kappa, so the hinge line (s = 0)
// does not move at all, and its tangent is the flat panel's.
void bendLocal(const CurlFrame& c, Vector3& p, Vector3& n) {
    if (!c.on) return;
    const double wu = p.x - c.o.u, wv = p.z - c.o.v;
    const double s = wu * c.d.u + wv * c.d.v, t = wu * c.ax.u + wv * c.ax.v;
    const double phi = c.kappa * s, sn = std::sin(phi), cs = std::cos(phi);
    const double sinc = std::fabs(phi) < 1e-4 ? 1 - phi * phi / 6 : sn / phi;
    const double versed = std::fabs(phi) < 1e-4 ? phi / 2 : (1 - cs) / phi;         // (1 - cos phi) / phi
    const double along = s * sinc - (double)p.y * sn, up = s * versed + (double)p.y * cs;
    const double nd0 = n.x * c.d.u + n.z * c.d.v, nt = n.x * c.ax.u + n.z * c.ax.v;
    const double nd = nd0 * cs - n.y * sn, ny = nd0 * sn + n.y * cs;
    p.x = (float)(c.o.u + c.ax.u * t + c.d.u * along);
    p.z = (float)(c.o.v + c.ax.v * t + c.d.v * along);
    p.y = (float)up;
    n = { (float)(c.d.u * nd + c.ax.u * nt), (float)ny, (float)(c.d.v * nd + c.ax.v * nt) };
}

// The bend of every curled panel at the current angles. Throws for a panel nothing may curl.
std::vector<CurlFrame> curlFrames(Sheet& s) {
    const auto L = s.layout();
    const int n = (int)L->panels.size();
    std::vector<CurlFrame> out((size_t)n);
    for (const Sheet::Curl& c : s.curls) {
        if (c.panel < 0 || c.panel >= n) throw std::out_of_range("Sheet: curl on panel " + std::to_string(c.panel) + ", which does not exist");
        if (!std::isfinite(c.angle) || !std::isfinite(c.axis)) fail("curl angle and axis must be finite");
        for (int q = 0; q < n; q++)
            if (s.panelParent(q) == c.panel)
                fail(fmt("panel %g cannot curl: other panels hang from it and a bend would tear their hinges (curl a leaf panel, or a sheet with one panel)", c.panel));
        if (c.angle == 0) continue;
        const auto& tris = L->panels[(size_t)c.panel];
        double ca = 0, cu = 0, cv = 0;                                  // area centroid
        for (const Tri& t : tris) {
            const double a = area2(t[0], t[1], t[2]);
            ca += a; cu += a * (t[0].u + t[1].u + t[2].u) / 3; cv += a * (t[0].v + t[1].v + t[2].v) / 3;
        }
        if (ca <= 0) continue;
        const P2 centre{ cu / ca, cv / ca };
        CurlFrame f;
        const int fold = s.panelFold(c.panel);
        if (fold >= 0) {
            const FoldGeom& g = L->folds[(size_t)fold];
            const double side = g.dist(centre) >= 0 ? 1 : -1;
            f.o = g.a; f.ax = g.dir; f.d = { g.n.u * side, g.n.v * side };
        } else {
            const double ang = (double)c.axis * 3.14159265358979323846 / 180;
            f.o = centre; f.ax = { std::cos(ang), std::sin(ang) }; f.d = { -f.ax.v, f.ax.u };
        }
        double reach = 0;                                               // the farthest a vertex is from the axis
        for (const Tri& t : tris)
            for (const P2& p : t) reach = std::max(reach, std::fabs((p.u - f.o.u) * f.d.u + (p.v - f.o.v) * f.d.v));
        if (reach <= 0) continue;
        f.kappa = (double)c.angle * 3.14159265358979323846 / 180 / reach;
        f.on = true;
        out[(size_t)c.panel] = f;
    }
    return out;
}

}  // namespace

Vector3 Sheet::point(int panel, Vector2 uv, float h) {
    const Matrix m = panelMatrix(panel);                 // (throws for a bad panel)
    Vector3 local{ uv.x, h, uv.y }, n{ 0, 1, 0 };
    if (!curls.empty()) {
        const auto frames = curlFrames(*this);
        bendLocal(frames[(size_t)panel], local, n);
    }
    return Vector3Transform(local, m);
}
Sheet::Curl& Sheet::curl(int panel) {
    for (Curl& c : curls) if (c.panel == panel) return c;
    curls.push_back({ panel, 0, 0 });
    return curls.back();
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
    const Vector2 uv{ fo.a.x + (fo.b.x - fo.a.x) * s, fo.a.y + (fo.b.y - fo.a.y) * s };
    if (child < 0) {                                    // a fold that closes a loop: the panels of its first hinge
        const auto L = layout();
        for (const SheetLayout::Hinge& hg : L->hinges)
            if (hg.fold == i) return point(fromChild ? hg.right : hg.left, uv, hingeHeight(i));
        throw std::invalid_argument("Sheet: fold " + std::to_string(i) + " hinges no panel");
    }
    return point(fromChild ? child : parent_[(size_t)child], uv, hingeHeight(i));
}

// ------------------------------------------------------------------ meshes
namespace {

// The flat (unposed) vertices of one face set, with the panel each belongs to.
struct Flat {
    std::vector<float> pos, nrm, uv, aux;
    std::vector<int> panel;
    void vert(int p, double x, double y, double z, double nx, double ny, double nz, double u, double v, float a = 0) {
        pos.insert(pos.end(), { (float)x, (float)y, (float)z });
        nrm.insert(nrm.end(), { (float)nx, (float)ny, (float)nz });
        uv.insert(uv.end(), { (float)u, (float)v });
        aux.push_back(a);
        panel.push_back(p);
    }
};
struct FlatSheet { Flat front, back, edge, contact; };

struct BEdge { P2 a, b; };                  // a panel's boundary edge, the panel's inside on its left

// The edges of a panel's triangles that no other triangle of the panel shares.
std::vector<BEdge> boundaryOf(const std::vector<Tri>& tris) {
    std::map<EKey, int> count;
    for (const Tri& t : tris) for (int e = 0; e < 3; e++) count[ekey(t[(size_t)e], t[(size_t)(e + 1) % 3])]++;
    std::vector<BEdge> out;
    for (const Tri& t : tris)
        for (int e = 0; e < 3; e++) {
            const P2 a = t[(size_t)e], b = t[(size_t)(e + 1) % 3];
            if (count[ekey(a, b)] == 1) out.push_back({ a, b });
        }
    return out;
}

P2 midP(P2 p, P2 q) {                       // the same answer whichever triangle asks, so shared edges split alike
    if (lessP(q, p)) std::swap(p, q);
    return { (p.u + q.u) / 2, (p.v + q.v) / 2 };
}
void subdivide(const Tri& t, int level, std::vector<Tri>& out) {
    if (level <= 0) { out.push_back(t); return; }
    const P2 ab = midP(t[0], t[1]), bc = midP(t[1], t[2]), ca = midP(t[2], t[0]);
    subdivide({ t[0], ab, ca }, level - 1, out);
    subdivide({ ab, t[1], bc }, level - 1, out);
    subdivide({ ca, bc, t[2] }, level - 1, out);
    subdivide({ ab, bc, ca }, level - 1, out);
}

// How many times the panels' triangles are quartered (0 unless the look needs vertices inside a panel).
int tessLevel(const Sheet& s, const SheetLayout& L) {
    if (!(s.lightLayers || !s.curls.empty())) return 0;
    const double longest = std::max(L.u1 - L.u0, L.v1 - L.v0);
    const double target = s.tessellation > 0 ? s.tessellation : std::max(longest / 28, 0.003);
    double maxEdge = 0;
    size_t tris = 0;
    for (const auto& panel : L.panels)
        for (const Tri& t : panel) {
            tris++;
            for (int e = 0; e < 3; e++) {
                const P2 a = t[(size_t)e], b = t[(size_t)(e + 1) % 3];
                maxEdge = std::max(maxEdge, std::hypot(b.u - a.u, b.v - a.v));
            }
        }
    int level = 0;
    while (level < 6 && maxEdge / (double)(1 << level) > target) level++;
    while (level > 0 && (double)tris * std::pow(4.0, level) > 60000) level--;
    return level;
}

bool onFoldLine(const FoldGeom& f, P2 a, P2 b, double eps) {
    const double m = f.along({ (a.u + b.u) / 2, (a.v + b.v) / 2 });
    return std::fabs(f.dist(a)) <= eps && std::fabs(f.dist(b)) <= eps && m >= -eps && m <= f.len + eps;
}

using Runs = std::vector<std::pair<double, double>>;      // intervals along a fold line, sorted and disjoint

// The stretches of fold `f` that a panel's boundary lies along.
Runs foldRuns(const std::vector<BEdge>& edges, const FoldGeom& f, double eps) {
    Runs runs;
    for (const BEdge& e : edges) {
        if (!onFoldLine(f, e.a, e.b, eps)) continue;
        double s0 = f.along(e.a), s1 = f.along(e.b);
        if (s0 > s1) std::swap(s0, s1);
        runs.push_back({ s0, s1 });
    }
    std::sort(runs.begin(), runs.end());
    Runs merged;
    for (const auto& r : runs) {
        if (!merged.empty() && r.first <= merged.back().second + eps) merged.back().second = std::max(merged.back().second, r.second);
        else merged.push_back(r);
    }
    return merged;
}
Runs overlap(const Runs& a, const Runs& b, double eps) {
    Runs out;
    for (const auto& x : a)
        for (const auto& y : b) {
            const double s0 = std::max(x.first, y.first), s1 = std::min(x.second, y.second);
            if (s1 - s0 > eps) out.push_back({ s0, s1 });
        }
    std::sort(out.begin(), out.end());
    return out;
}
Runs unite(Runs a, const Runs& b, double eps) {
    a.insert(a.end(), b.begin(), b.end());
    std::sort(a.begin(), a.end());
    Runs merged;
    for (const auto& r : a) {
        if (!merged.empty() && r.first <= merged.back().second + eps) merged.back().second = std::max(merged.back().second, r.second);
        else merged.push_back(r);
    }
    return merged;
}
bool inRuns(const Runs& runs, double s, double eps) {
    for (const auto& r : runs) if (s >= r.first - eps && s <= r.second + eps) return true;
    return false;
}

// What is drawn as ink: the stretches of each fold that a hinge joins, and the cut edges.
struct FoldInk { int fold, panel; Runs runs; };         // `panel`: one the fold hinges (its hinge height is the same from both)
struct CutEdge { int panel; P2 a, b; };

// Everything flat about a sheet that its fold angles do not change.
struct Built {
    FlatSheet flat;
    int level = 0;
    std::vector<FoldInk> foldInk;
    std::vector<CutEdge> cutEdges;
    std::vector<std::vector<Tri>> coarse;               // the panels' triangles, for the layer test
};

std::shared_ptr<Built> buildFlat(Sheet& s) {
    const auto L = s.layout();
    auto built = std::make_shared<Built>();
    FlatSheet& out = built->flat;
    const double T = s.thickness, hh = T / 2, G = s.gap < 0 ? s.thickness : s.gap;
    const double scale = std::max({ L->u1 - L->u0, L->v1 - L->v0, 1e-6 });
    const double eps = std::max(2e-6, 1e-6 * scale);
    double pu0 = s.printMin.x, pv0 = s.printMin.y, pu1 = s.printMax.x, pv1 = s.printMax.y;
    if (pu1 <= pu0 || pv1 <= pv0) { pu0 = L->u0; pv0 = L->v0; pu1 = L->u1; pv1 = L->v1; }
    const double pw = std::max(pu1 - pu0, 1e-9), ph = std::max(pv1 - pv0, 1e-9);
    auto fu = [&](double u) { return (u - pu0) / pw; };
    auto bu = [&](double u) { return (pu1 - u) / pw; };
    auto pv = [&](double v) { return (v - pv0) / ph; };
    const int level = tessLevel(s, *L);
    built->level = level;
    const int pieces = 1 << level;

    std::vector<std::vector<BEdge>> boundary(L->panels.size());
    for (size_t k = 0; k < L->panels.size(); k++) {
        const int p = (int)k;
        boundary[k] = boundaryOf(L->panels[k]);
        std::vector<Tri> fine;
        for (const Tri& t : L->panels[k]) subdivide(t, level, fine);
        for (const Tri& t : fine) {
            // triangles are counter-clockwise in (u, v); the front faces +y, so it winds a, c, b.
            const int fo[3] = { 0, 2, 1 };
            for (int i : fo) out.front.vert(p, t[(size_t)i].u, hh, t[(size_t)i].v, 0, 1, 0, fu(t[(size_t)i].u), pv(t[(size_t)i].v));
            for (int i = 0; i < 3; i++) out.back.vert(p, t[(size_t)i].u, -hh, t[(size_t)i].v, 0, -1, 0, bu(t[(size_t)i].u), pv(t[(size_t)i].v));
        }
        if (T <= 0) continue;
        for (const BEdge& e : boundary[k]) {                 // the edge strip, in 2^level pieces so a bend can follow it
            double du = e.b.u - e.a.u, dv = e.b.v - e.a.v;
            const double l = std::sqrt(du * du + dv * dv);
            if (l <= 0) continue;
            const double nx = dv / l, nz = -du / l;           // outward, in the plane
            for (int j = 0; j < pieces; j++) {
                const P2 a{ e.a.u + du * j / pieces, e.a.v + dv * j / pieces }, b{ e.a.u + du * (j + 1) / pieces, e.a.v + dv * (j + 1) / pieces };
                auto v = [&](P2 q, double h) { out.edge.vert(p, q.u, h, q.v, nx, 0, nz, 0, 0); };
                v(a, hh); v(b, hh); v(b, -hh);
                v(a, hh); v(b, -hh); v(a, -hh);
            }
        }
    }
    built->coarse = L->panels;

    // Hinge pieces: the stretches where the panels either side of a fold both have their border on it.
    std::vector<Runs> foldUnion(L->folds.size());
    std::vector<int> foldPanel(L->folds.size(), -1);
    for (const SheetLayout::Hinge& hg : L->hinges) {
        const FoldGeom& f = L->folds[(size_t)hg.fold];
        const Runs run = overlap(foldRuns(boundary[(size_t)hg.left], f, eps), foldRuns(boundary[(size_t)hg.right], f, eps), eps);
        foldUnion[(size_t)hg.fold] = unite(foldUnion[(size_t)hg.fold], run, eps);
        if (foldPanel[(size_t)hg.fold] < 0) foldPanel[(size_t)hg.fold] = hg.left;
        if (T + G <= 0 || !s.closeFolds) continue;
        // The bridge closes the hinge gap with a strip from one panel's face edge to the other's, on both faces: a
        // fold shows one continuous surface, never the light between the panels. Flat, the strip has no width.
        for (const auto& r : run) {
            const P2 A{ f.a.u + f.dir.u * r.first, f.a.v + f.dir.v * r.first }, B{ f.a.u + f.dir.u * r.second, f.a.v + f.dir.v * r.second };
            const int L_ = hg.left, R_ = hg.right;
            auto fv = [&](int p, P2 q) { out.front.vert(p, q.u, hh, q.v, 0, 1, 0, fu(q.u), pv(q.v)); };
            auto bv = [&](int p, P2 q) { out.back.vert(p, q.u, -hh, q.v, 0, -1, 0, bu(q.u), pv(q.v)); };
            // Seen flat, with the left panel on the +n side of the fold, the quad runs LA, RA, RB, LB counter-clockwise.
            fv(L_, A); fv(R_, B); fv(R_, A);   fv(L_, A); fv(L_, B); fv(R_, B);
            bv(L_, A); bv(R_, A); bv(R_, B);   bv(L_, A); bv(R_, B); bv(L_, B);
        }
    }
    for (size_t i = 0; i < L->folds.size(); i++)
        if (foldPanel[i] >= 0 && !foldUnion[i].empty()) built->foldInk.push_back({ (int)i, foldPanel[i], foldUnion[i] });
    for (size_t k = 0; k < L->panels.size(); k++)
        for (const BEdge& e : boundary[k]) {
            bool hinge = false;
            for (size_t i = 0; i < L->folds.size() && !hinge; i++) {
                const FoldGeom& f = L->folds[i];
                hinge = onFoldLine(f, e.a, e.b, eps) && inRuns(foldUnion[i], f.along({ (e.a.u + e.b.u) / 2, (e.a.v + e.b.v) / 2 }), eps);
            }
            if (!hinge) built->cutEdges.push_back({ (int)k, e.a, e.b });
        }

    // Contact skirt: each panel's footprint, and a soft ring round it that fades out (alpha 0 on the outer rim).
    if (s.contactShadow > 0) {
        const double w = std::max(1e-5, (double)s.contactWidth);
        for (size_t k = 0; k < L->panels.size(); k++) {
            const int p = (int)k;
            for (const Tri& t : L->panels[k]) for (int i : { 0, 1, 2 }) out.contact.vert(p, t[(size_t)i].u, 0, t[(size_t)i].v, 0, 1, 0, 0, 0, 0);
            std::map<std::pair<double, double>, P2> sum;
            for (const BEdge& e : boundary[k]) {
                const double l = std::hypot(e.b.u - e.a.u, e.b.v - e.a.v);
                if (l <= 0) continue;
                const P2 n{ (e.b.v - e.a.v) / l, -(e.b.u - e.a.u) / l };
                for (const P2& q : { e.a, e.b }) { P2& acc = sum[{ q.u, q.v }]; acc.u += n.u; acc.v += n.v; }
            }
            auto outer = [&](P2 q, P2 n) {                    // the ring's rim at a boundary vertex: along the mitre, widened at corners
                const P2 acc = sum[{ q.u, q.v }];
                const double l = std::hypot(acc.u, acc.v);
                if (l < 1e-9) return P2{ q.u + n.u * w, q.v + n.v * w };
                const P2 d{ acc.u / l, acc.v / l };
                const double c = std::max(0.35, d.u * n.u + d.v * n.v);
                return P2{ q.u + d.u * w / c, q.v + d.v * w / c };
            };
            for (const BEdge& e : boundary[k]) {
                const double l = std::hypot(e.b.u - e.a.u, e.b.v - e.a.v);
                if (l <= 0) continue;
                const P2 n{ (e.b.v - e.a.v) / l, -(e.b.u - e.a.u) / l };
                const P2 a2 = outer(e.a, n), b2 = outer(e.b, n);
                auto in = [&](P2 q) { out.contact.vert(p, q.u, 0, q.v, 0, 1, 0, 0, 0, 0); };
                auto rim = [&](P2 q) { out.contact.vert(p, q.u, 0, q.v, 0, 1, 0, 0, 0, 1); };
                in(e.a); in(e.b); rim(b2);
                in(e.a); rim(b2); rim(a2);
            }
        }
    }
    return built;
}

// A sheet at its current angles: every panel's matrix and bend.
struct Pose {
    std::vector<Matrix> m;
    std::vector<CurlFrame> curl;
    bool bent = false;
};
Pose makePose(Sheet& s) {
    Pose p;
    p.m = s.panelMatrices();
    p.curl = curlFrames(s);
    for (const CurlFrame& c : p.curl) p.bent |= c.on;
    return p;
}

// Moves a flat set by the panel matrices (after each curled panel's bend).
SheetMeshData poseFlat(const Flat& f, const Pose& pose) {
    SheetMeshData d;
    d.position.resize(f.pos.size());
    d.normal.resize(f.nrm.size());
    d.uv = f.uv;
    for (size_t i = 0; i < f.panel.size(); i++) {
        const int pn = f.panel[i];
        const Matrix& a = pose.m[(size_t)pn];
        Vector3 p{ f.pos[3 * i], f.pos[3 * i + 1], f.pos[3 * i + 2] }, n{ f.nrm[3 * i], f.nrm[3 * i + 1], f.nrm[3 * i + 2] };
        if (pose.bent) bendLocal(pose.curl[(size_t)pn], p, n);
        d.position[3 * i] = a.m0 * p.x + a.m4 * p.y + a.m8 * p.z + a.m12;
        d.position[3 * i + 1] = a.m1 * p.x + a.m5 * p.y + a.m9 * p.z + a.m13;
        d.position[3 * i + 2] = a.m2 * p.x + a.m6 * p.y + a.m10 * p.z + a.m14;
        d.normal[3 * i] = a.m0 * n.x + a.m4 * n.y + a.m8 * n.z;
        d.normal[3 * i + 1] = a.m1 * n.x + a.m5 * n.y + a.m9 * n.z;
        d.normal[3 * i + 2] = a.m2 * n.x + a.m6 * n.y + a.m10 * n.z;
    }
    return d;
}

// The flat panel point (u, h, v) in the sheet's space, bent and posed.
Vector3 posePoint(const Pose& pose, int panel, double u, double h, double v) {
    Vector3 p{ (float)u, (float)h, (float)v }, n{ 0, 1, 0 };
    if (pose.bent) bendLocal(pose.curl[(size_t)panel], p, n);
    return Vector3Transform(p, pose.m[(size_t)panel]);
}

// Light through layers: per vertex, the share of back light that gets through the stack the vertex is in
// (itself and every other panel lying parallel to it, between half a layer pitch and a dozen away, whose flat
// outline covers the spot along the normal). One layer: 1; N layers: transmission^(N - 1). Written as the
// colour's alpha; the shader reads it as a share of translucency (Material::vertexTranslucency).
void applyLayers(const Sheet& s, const Built& b, const Pose& pose, const Flat& f, SheetMeshData& d) {
    const size_t n = pose.m.size();
    const size_t verts = f.panel.size();
    d.color.assign(verts * 4, 255);
    if (n < 2 || verts == 0) return;
    const double G = s.gap < 0 ? s.thickness : s.gap, pitch = s.thickness + G;
    if (pitch <= 0) return;
    const double k = paperTransmission(s.thickness), lo = 0.5 * pitch, hi = 12 * pitch;
    struct Box { double u0 = 1e300, v0 = 1e300, u1 = -1e300, v1 = -1e300; };
    std::vector<Box> box(n);
    for (size_t q = 0; q < n; q++)
        for (const Tri& t : b.coarse[q])
            for (const P2& p : t) { box[q].u0 = std::min(box[q].u0, p.u); box[q].u1 = std::max(box[q].u1, p.u); box[q].v0 = std::min(box[q].v0, p.v); box[q].v1 = std::max(box[q].v1, p.v); }
    const double tol = 1e-6;
    for (size_t i = 0; i < verts; i++) {
        const size_t p = (size_t)f.panel[i];
        const Matrix& mp = pose.m[p];
        const double x = d.position[3 * i], y = d.position[3 * i + 1], z = d.position[3 * i + 2];
        int layers = 1;
        for (size_t q = 0; q < n; q++) {
            if (q == p) continue;
            const Matrix& mq = pose.m[q];
            if (std::fabs((double)mp.m4 * mq.m4 + (double)mp.m5 * mq.m5 + (double)mp.m6 * mq.m6) < 0.9) continue;
            const double dx = x - mq.m12, dy = y - mq.m13, dz = z - mq.m14;
            const double h = dx * mq.m4 + dy * mq.m5 + dz * mq.m6;
            if (std::fabs(h) < lo || std::fabs(h) > hi) continue;
            const double u = dx * mq.m0 + dy * mq.m1 + dz * mq.m2, v = dx * mq.m8 + dy * mq.m9 + dz * mq.m10;
            if (u < box[q].u0 - tol || u > box[q].u1 + tol || v < box[q].v0 - tol || v > box[q].v1 + tol) continue;
            const P2 pt{ u, v };
            bool inside = false;
            for (const Tri& t : b.coarse[q])
                if (area2(t[0], t[1], pt) >= -tol && area2(t[1], t[2], pt) >= -tol && area2(t[2], t[0], pt) >= -tol) { inside = true; break; }
            layers += inside;
        }
        d.color[4 * i + 3] = (unsigned char)std::lround(255.0 * std::pow(k, layers - 1));
    }
}

// The contact skirt on the object's y = 0 plane: a footprint of each panel, darkest where the paper touches.
SheetMeshData poseContact(const Sheet& s, const Built& b, const Flat& f, const Pose& pose) {
    SheetMeshData d;
    const size_t verts = f.panel.size();
    d.position.resize(verts * 3);
    d.normal.assign(verts * 3, 0);
    d.uv.assign(verts * 2, 0);
    d.color.assign(verts * 4, 0);
    const float y = std::max(s.lift * 0.35f, 0.00005f);
    for (size_t i = 0; i < verts; i++) {
        const Vector3 q = posePoint(pose, f.panel[i], f.pos[3 * i], 0, f.pos[3 * i + 2]);
        d.position[3 * i] = q.x; d.position[3 * i + 1] = y; d.position[3 * i + 2] = q.z;
        d.normal[3 * i + 1] = 1;
        const double high = std::max(0.0, (double)q.y - s.thickness / 2 - s.lift) / 0.012;
        // The skirt darkens the ground beside the sheet, never paper: where another panel lies below this plane (a layer folded
        // under it) the skirt would be drawn over that paper, so it fades out there.
        bool overPaper = false;
        for (size_t o = 0; o < pose.m.size() && !overPaper; o++) {
            const Matrix& mo = pose.m[o];
            const double ny = mo.m5;
            if (std::fabs(ny) < 0.3) continue;
            const double hy = mo.m13 - ((double)mo.m4 * (q.x - mo.m12) + (double)mo.m6 * (q.z - mo.m14)) / ny;
            const double top = hy + s.thickness / (2 * std::fabs(ny));
            if (top >= (double)y - 1e-7) continue;
            const double dx = q.x - mo.m12, dy = hy - mo.m13, dz = q.z - mo.m14;
            const P2 pt{ dx * mo.m0 + dy * mo.m1 + dz * mo.m2, dx * mo.m8 + dy * mo.m9 + dz * mo.m10 };
            for (const Tri& t : b.coarse[o])
                if (area2(t[0], t[1], pt) >= -1e-6 && area2(t[1], t[2], pt) >= -1e-6 && area2(t[2], t[0], pt) >= -1e-6) { overPaper = true; break; }
        }
        const double alpha = (f.aux[i] > 0.5 || overPaper) ? 0 : (double)s.contactShadow / (1 + high * high);
        d.color[4 * i + 3] = (unsigned char)std::lround(std::clamp(alpha, 0.0, 1.0) * 255);
    }
    return d;
}

SheetMesh poseAll(Sheet& s, const Built& b) {
    const Pose pose = makePose(s);
    SheetMesh m;
    m.front = poseFlat(b.flat.front, pose);
    m.back = poseFlat(b.flat.back, pose);
    m.edge = poseFlat(b.flat.edge, pose);
    if (s.lightLayers && s.thickness > 0) {
        applyLayers(s, b, pose, b.flat.front, m.front);
        applyLayers(s, b, pose, b.flat.back, m.back);
    }
    if (!b.flat.contact.pos.empty()) m.contact = poseContact(s, b, b.flat.contact, pose);
    return m;
}

// ------------------------------------------------------------------ ink
// Dash patterns, in units of Ink::unit: draw, gap, draw, gap... (origami: valley dashed, mountain dash-dot)
std::vector<double> dashPattern(Sheet::Crease c) {
    if (c == Sheet::Crease::Valley) return { 1.0, 0.55 };
    if (c == Sheet::Crease::Mountain) return { 1.5, 0.4, 0.15, 0.4 };
    return {};
}

void inkPaths(Sheet& s, const Built& b, const Pose& pose, Lines& foldLines, Lines& edgeLines) {
    const auto L = s.layout();
    foldLines.paths.clear();
    edgeLines.paths.clear();
    const double longest = std::max(L->u1 - L->u0, L->v1 - L->v0);
    const double unit = s.ink.unit > 0 ? s.ink.unit : std::max(0.002, longest / 40);
    auto path = [&](Lines& into, std::vector<Vector3> pts) {
        Lines::Path p;
        p.points = std::move(pts);
        p.color = s.ink.color;
        p.width = s.ink.width;
        into.paths.push_back(std::move(p));
    };
    if (s.ink.folds) {
        for (const FoldInk& fi : b.foldInk) {
            const Sheet::Fold& fo = s.folds[(size_t)fi.fold];
            if (fo.crease == Sheet::Crease::None) continue;
            const FoldGeom& g = L->folds[(size_t)fi.fold];
            const Sheet::Crease style = fo.crease == Sheet::Crease::Auto ? (fo.angle < 0 ? Sheet::Crease::Mountain : Sheet::Crease::Valley) : fo.crease;
            const std::vector<double> pat = dashPattern(style);
            const double h = s.hingeHeight(fi.fold);
            auto at = [&](double t) { return posePoint(pose, fi.panel, g.a.u + g.dir.u * t, h, g.a.v + g.dir.v * t); };
            for (const auto& run : fi.runs) {
                if (pat.empty()) { path(foldLines, { at(run.first), at(run.second) }); continue; }
                double t = run.first;
                size_t k = 0;
                int guard = 0;
                while (t < run.second && guard++ < 4000) {
                    const double len = pat[k % pat.size()] * unit;
                    if (k % 2 == 0) path(foldLines, { at(t), at(std::min(t + len, run.second)) });
                    t += len;
                    k++;
                }
            }
        }
    }
    if (s.ink.edges) {
        const int pieces = std::max(1, 1 << b.level);
        const bool bend = pose.bent;
        const int steps = bend ? std::max(pieces, 8) : 1;
        for (const CutEdge& e : b.cutEdges) {
            for (int side = 0; side < (s.ink.back ? 2 : 1); side++) {
                const double h = (side ? -0.5 : 0.5) * s.thickness;
                std::vector<Vector3> pts;
                for (int j = 0; j <= steps; j++)
                    pts.push_back(posePoint(pose, e.panel, e.a.u + (e.b.u - e.a.u) * j / steps, h, e.a.v + (e.b.v - e.a.v) * j / steps));
                path(edgeLines, std::move(pts));
            }
        }
    }
}

}  // namespace

SheetMesh sheetMesh(Sheet& s) { return poseAll(s, *buildFlat(s)); }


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
    const SheetMeshData& part(int i) const { return i == 0 ? posed.front : i == 1 ? posed.back : i == 2 ? posed.edge : posed.contact; }
};

std::vector<float> anglesOf(const Sheet& s) {
    std::vector<float> a;
    for (const Sheet::Fold& f : s.folds) a.push_back(f.angle);
    for (const Sheet::Curl& c : s.curls) { a.push_back((float)c.panel); a.push_back(c.angle); a.push_back(c.axis); }
    return a;
}

}  // namespace

void expandSheet(Object3D& o, SheetPtr s) {
    if (!s) throw std::invalid_argument("g3d: add(Sheet) needs a sheet");
    s->layout();                                     // validates the definition (throws)
    const auto flat = buildFlat(*s);
    auto state = std::make_shared<SheetState>();
    state->posed = poseAll(*s, *flat);
    state->angles = anglesOf(*s);

    Object3D* group = o.add();
    group->name = "sheet";
    const char* names[4] = { "sheet-front", "sheet-back", "sheet-edge", "sheet-contact" };
    g3d::Material contact;
    contact.color = BLACK;
    contact.unlit = true;
    contact.opacity = 0.999f;                        // drawn with the see-through objects, its alpha is per vertex
    contact.castShadow = contact.receiveShadow = false;
    contact.doubleSided = true;
    Material mats[4] = { s->front, s->back, s->front, contact };
    if (s->drawFront) mats[0].dynamicMap = drawnPrint(*s, *s->layout(), false);
    if (s->drawBack) mats[1].dynamicMap = drawnPrint(*s, *s->layout(), true);
    mats[0].doubleSided = mats[1].doubleSided = false;
    {   // the shared fibre map repeats every 10 cm of paper, whatever the sheet's size
        const PrintRect r = printRectOf(*s, *s->layout());
        const auto fibre = paperFibreMap();
        for (int i = 0; i < 2; i++)
            if (mats[i].dynamicNormalMap && mats[i].dynamicNormalMap == fibre)
                mats[i].normalTile = { (float)((r.u1 - r.u0) / 0.1), (float)((r.v1 - r.v0) / 0.1) };
    }
    mats[2].map.clear();
    mats[2].dynamicMap.reset();
    mats[2].normalMap.clear();
    mats[2].dynamicNormalMap.reset();
    mats[2].color = s->edgeColor;
    mats[2].doubleSided = true;
    if (s->lightLayers) for (int i = 0; i < 3; i++) mats[i].vertexTranslucency = true;   // the colour alpha is the light share, never opacity
    auto geoms = std::make_shared<std::vector<GeometryPtr>>();
    for (int i = 0; i < 4; i++) {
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
            if (!d.color.empty()) {
                m.colors = (unsigned char*)MemAlloc((unsigned)d.color.size());
                std::copy(d.color.begin(), d.color.end(), m.colors);
            }
            UploadMesh(&m, true);
            return m;
        });
        geoms->push_back(g);
        Object3D* c = group->add(g, mats[i]);
        c->name = names[i];
    }
    auto foldLines = std::make_shared<Lines>(), edgeLines = std::make_shared<Lines>();
    foldLines->lift = (float)(s->thickness / 2 + 0.00012);          // the fold line rides on the hinge axis: mid-plane when flat
    edgeLines->lift = 0.00012f;
    if (s->ink.folds) group->add(foldLines)->name = "sheet-ink-folds";
    if (s->ink.edges) group->add(edgeLines)->name = "sheet-ink-edges";
    auto refreshInk = [s, flat, foldLines, edgeLines] {
        foldLines->liftPx = edgeLines->liftPx = 2 * s->ink.width;      // so a wide stroke on a sloping face does not sink into it
        if (s->ink.folds || s->ink.edges) inkPaths(*s, *flat, makePose(*s), *foldLines, *edgeLines);
    };
    refreshInk();
    group->up = [s, flat, state, geoms, refreshInk](int t, Object3D&) {
        if (s->up) s->up(t, *s);
        const std::vector<float> now = anglesOf(*s);
        if (now == state->angles) return;
        state->angles = now;
        state->posed = poseAll(*s, *flat);
        for (int i = 0; i < 4; i++) {
            if (!(*geoms)[(size_t)i]) continue;
            const bool colours = !state->part(i).color.empty();
            (*geoms)[(size_t)i]->update([state, i](Mesh& m) {
                const SheetMeshData& d = state->part(i);
                if ((int)(d.position.size() / 3) != m.vertexCount) return;
                std::copy(d.position.begin(), d.position.end(), m.vertices);
                std::copy(d.normal.begin(), d.normal.end(), m.normals);
                if (!d.color.empty() && m.colors) std::copy(d.color.begin(), d.color.end(), m.colors);
            }, Geometry::PositionBuffer | Geometry::NormalBuffer | (colours ? (unsigned)Geometry::ColorBuffer : 0u));
        }
        refreshInk();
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
