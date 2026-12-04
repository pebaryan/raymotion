// papercraft.cpp -- papercraft models: unfold a mesh into a net of g3d::Sheet pieces, fold it up from `assemble`, and the papercraft look.
//
// Pipeline (see include/rmtn/papercraft.hpp for the model):
//   clean (weld, drop degenerates, consistent outward winding) -> faces (merge coplanar triangles) -> seams (straight runs of
//   edges between two faces, dihedral angle and its sign) -> spanning tree (keep flat and short seams) -> layout (place faces
//   across tree seams; a face that overlaps or pinches the piece starts a new piece) -> tabs (one trapezoid on each cut seam) ->
//   outline and folds per piece -> Sheets, packed on the desk.
// Maths in doubles. Every step is deterministic: ties break on indices, nothing is random.
#include "rmtn/papercraft.hpp"
#include "rmtn/popup.hpp"
#include <raylib.h>
#include <raymath.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <mutex>
#include <numeric>
#include <set>
#include <stdexcept>
#include <unordered_map>

namespace rmtn {
namespace g3d {

namespace {

constexpr double kPi = 3.14159265358979323846;
struct V3 { double x = 0, y = 0, z = 0; };
V3 operator+(V3 a, V3 b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
V3 operator-(V3 a, V3 b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
V3 operator*(V3 a, double s) { return { a.x * s, a.y * s, a.z * s }; }
double dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 cross(V3 a, V3 b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
double len(V3 a) { return std::sqrt(dot(a, a)); }
V3 norm(V3 a) { const double l = len(a); return l > 0 ? a * (1 / l) : a; }
V3 toV(Vector3 v) { return { v.x, v.y, v.z }; }
Vector3 toF(V3 v) { return { (float)v.x, (float)v.y, (float)v.z }; }

struct V2 { double x = 0, y = 0; };
V2 operator+(V2 a, V2 b) { return { a.x + b.x, a.y + b.y }; }
V2 operator-(V2 a, V2 b) { return { a.x - b.x, a.y - b.y }; }
V2 operator*(V2 a, double s) { return { a.x * s, a.y * s }; }
double dot(V2 a, V2 b) { return a.x * b.x + a.y * b.y; }
double cross(V2 a, V2 b) { return a.x * b.y - a.y * b.x; }
double len(V2 a) { return std::sqrt(dot(a, a)); }
Vector2 toF(V2 v) { return { (float)v.x, (float)v.y }; }
V2 toV(Vector2 v) { return { v.x, v.y }; }

[[noreturn]] void fail(const std::string& what) { throw std::invalid_argument("PaperNet: " + what); }
std::string fmt(const char* f, double a = 0, double b = 0, double c = 0) {
    char buf[320];
    std::snprintf(buf, sizeof buf, f, a, b, c);
    return buf;
}

uint64_t edgeKey(int a, int b) { if (a > b) std::swap(a, b); return ((uint64_t)(uint32_t)a << 32) | (uint32_t)b; }
double smooth01(double x) { x = std::clamp(x, 0.0, 1.0); return x * x * (3 - 2 * x); }

// ------------------------------------------------------------------ winding
// Makes the triangles of every connected piece wind the same way, and closed pieces outward (positive volume).
// `parallel`, when given, has its corners swapped along with every flipped triangle. Throws for an edge shared by more than 2.
void orientTriangles(const std::vector<V3>& pos, std::vector<std::array<int, 3>>& tri, std::vector<std::array<int, 3>>* parallel, bool strict = true) {
    const int n = (int)tri.size();
    std::unordered_map<uint64_t, std::vector<int>> edges;
    edges.reserve((size_t)n * 2);
    for (int t = 0; t < n; t++)
        for (int e = 0; e < 3; e++) edges[edgeKey(tri[(size_t)t][(size_t)e], tri[(size_t)t][(size_t)((e + 1) % 3)])].push_back(t);
    for (auto& kv : edges)
        if (strict && kv.second.size() > 2)
            fail(fmt("an edge is shared by %g triangles; the mesh is not a manifold (cut it into closed solids, or fix the doubled faces)", (double)kv.second.size()));
    auto flip = [&](int t) {
        std::swap(tri[(size_t)t][1], tri[(size_t)t][2]);
        if (parallel) std::swap((*parallel)[(size_t)t][1], (*parallel)[(size_t)t][2]);
    };
    auto has = [&](int t, int u, int v) {
        for (int e = 0; e < 3; e++) if (tri[(size_t)t][(size_t)e] == u && tri[(size_t)t][(size_t)((e + 1) % 3)] == v) return true;
        return false;
    };
    std::vector<int> comp((size_t)n, -1);
    int ncomp = 0;
    for (int s = 0; s < n; s++) {
        if (comp[(size_t)s] >= 0) continue;
        std::vector<int> members{ s }, stack{ s };
        comp[(size_t)s] = ncomp;
        while (!stack.empty()) {
            const int t = stack.back();
            stack.pop_back();
            for (int e = 0; e < 3; e++) {
                const int u = tri[(size_t)t][(size_t)e], v = tri[(size_t)t][(size_t)((e + 1) % 3)];
                for (int m : edges[edgeKey(u, v)]) {
                    if (m == t || comp[(size_t)m] >= 0) continue;
                    comp[(size_t)m] = ncomp;
                    if (!has(m, v, u)) flip(m);
                    members.push_back(m);
                    stack.push_back(m);
                }
            }
        }
        bool closed = true;
        double vol = 0;
        for (int t : members) {
            for (int e = 0; e < 3; e++)
                if (edges[edgeKey(tri[(size_t)t][(size_t)e], tri[(size_t)t][(size_t)((e + 1) % 3)])].size() != 2) closed = false;
            vol += dot(pos[(size_t)tri[(size_t)t][0]], cross(pos[(size_t)tri[(size_t)t][1]], pos[(size_t)tri[(size_t)t][2]])) / 6;
        }
        if (closed && vol < 0) for (int t : members) flip(t);
        ncomp++;
    }
}

// ------------------------------------------------------------------ the procedural solids
struct Build {
    PaperMesh& m;
    int v(V3 p) { m.position.push_back(toF(p)); return (int)m.position.size() - 1; }
    void t(int a, int b, int c) { m.index.push_back(a); m.index.push_back(b); m.index.push_back(c); }
    void quad(int a, int b, int c, int d) { t(a, b, c); t(a, c, d); }
    void fan(const std::vector<int>& loop) { for (size_t i = 1; i + 1 < loop.size(); i++) t(loop[0], loop[i], loop[i + 1]); }
    // The caps and sides of a prism between two parallel polygons (rings a and b, same count, in order round).
    void prismBetween(const std::vector<int>& a, const std::vector<int>& b) {
        const size_t n = a.size();
        fan(a);
        std::vector<int> rb(b.rbegin(), b.rend());
        fan(rb);
        for (size_t i = 0; i < n; i++) quad(a[i], a[(i + 1) % n], b[(i + 1) % n], b[i]);
    }
    // A closed solid from a bottom ring and a top ring of vertices, then every part orientated outward.
};

void finish(PaperMesh& m) {      // consistent outward winding for the builders
    std::vector<V3> pos;
    for (Vector3 p : m.position) pos.push_back(toV(p));
    std::vector<std::array<int, 3>> tri;
    for (size_t i = 0; i + 2 < m.index.size(); i += 3) tri.push_back({ m.index[i], m.index[i + 1], m.index[i + 2] });
    orientTriangles(pos, tri, nullptr);
    m.index.clear();
    for (auto& t : tri) { m.index.push_back(t[0]); m.index.push_back(t[1]); m.index.push_back(t[2]); }
}

PaperMesh appended(PaperMesh a, const PaperMesh& b) {
    const int off = (int)a.position.size();
    for (Vector3 p : b.position) a.position.push_back(p);
    for (int i : b.index) a.index.push_back(i + off);
    return a;
}

// A box with its bottom at y = 0, centred in x and z, then moved by `at`.
PaperMesh boxAt(float w, float h, float d, Vector3 at) {
    PaperMesh m = PaperMesh::box(w, h, d);
    m.move(at);
    return m;
}

// A frustum (n-sided, bottom radius r0 at y = 0, top radius r1 at y = h) as a solid. r1 = 0 is a pyramid.
PaperMesh frustum(int n, float r0, float r1, float h, float twist = 0) {
    PaperMesh m;
    Build b{ m };
    std::vector<int> lo, hi;
    for (int i = 0; i < n; i++) {
        const double a = twist + 2 * kPi * i / n;
        lo.push_back(b.v({ r0 * std::cos(a), 0, r0 * std::sin(a) }));
    }
    if (r1 > 0) {
        for (int i = 0; i < n; i++) {
            const double a = twist + 2 * kPi * i / n;
            hi.push_back(b.v({ r1 * std::cos(a), h, r1 * std::sin(a) }));
        }
        b.prismBetween(lo, hi);
    } else {
        const int apex = b.v({ 0, h, 0 });
        b.fan(lo);
        for (int i = 0; i < n; i++) b.t(lo[(size_t)i], lo[(size_t)((i + 1) % n)], apex);
    }
    finish(m);
    return m;
}

// Turns a mesh about the origin (axis angles in degrees, x then y then z) and moves it.
void turnMove(PaperMesh& m, double ax, double ay, double az, Vector3 at) {
    const double cx = std::cos(ax * kPi / 180), sx = std::sin(ax * kPi / 180), cy = std::cos(ay * kPi / 180), sy = std::sin(ay * kPi / 180),
                 cz = std::cos(az * kPi / 180), sz = std::sin(az * kPi / 180);
    for (Vector3& p : m.position) {
        double x = p.x, y = p.y, z = p.z, t;
        t = y * cx - z * sx; z = y * sx + z * cx; y = t;
        t = x * cy + z * sy; z = -x * sy + z * cy; x = t;
        t = x * cz - y * sz; y = x * sz + y * cz; x = t;
        p = { (float)(x + at.x), (float)(y + at.y), (float)(z + at.z) };
    }
}

Color mixc(Color a, Color b, double t) {
    return { (unsigned char)std::lround(a.r + (b.r - a.r) * t), (unsigned char)std::lround(a.g + (b.g - a.g) * t),
             (unsigned char)std::lround(a.b + (b.b - a.b) * t), 255 };
}

}  // namespace

void PaperMesh::scale(float s) { for (Vector3& p : position) p = { p.x * s, p.y * s, p.z * s }; }
void PaperMesh::move(Vector3 d) { for (Vector3& p : position) p = { p.x + d.x, p.y + d.y, p.z + d.z }; }

PaperMesh PaperMesh::fromMesh(const Mesh& m) {
    PaperMesh out;
    if (!m.vertices || m.vertexCount <= 0) return out;
    for (int i = 0; i < m.vertexCount; i++) out.position.push_back({ m.vertices[3 * i], m.vertices[3 * i + 1], m.vertices[3 * i + 2] });
    if (m.texcoords) for (int i = 0; i < m.vertexCount; i++) out.uv.push_back({ m.texcoords[2 * i], m.texcoords[2 * i + 1] });
    if (m.colors) for (int i = 0; i < m.vertexCount; i++) out.color.push_back({ m.colors[4 * i], m.colors[4 * i + 1], m.colors[4 * i + 2], m.colors[4 * i + 3] });
    if (m.indices) for (int i = 0; i < m.triangleCount * 3; i++) out.index.push_back(m.indices[i]);
    else for (int i = 0; i + 2 < m.vertexCount; i += 3) { out.index.push_back(i); out.index.push_back(i + 1); out.index.push_back(i + 2); }   // unindexed: three vertices per triangle
    return out;
}

PaperMesh PaperMesh::box(float w, float h, float d) {
    PaperMesh m;
    Build b{ m };
    const float x = w / 2, z = d / 2;
    std::vector<int> lo{ b.v({ -x, 0, -z }), b.v({ x, 0, -z }), b.v({ x, 0, z }), b.v({ -x, 0, z }) };
    std::vector<int> hi{ b.v({ -x, h, -z }), b.v({ x, h, -z }), b.v({ x, h, z }), b.v({ -x, h, z }) };
    b.prismBetween(lo, hi);
    finish(m);
    return m;
}

PaperMesh PaperMesh::prism(int sides, float radius, float height) {
    sides = std::max(3, sides);
    PaperMesh m;
    Build b{ m };
    std::vector<int> lo, hi;
    for (int i = 0; i < sides; i++) {
        const double a = 2 * kPi * i / sides;
        lo.push_back(b.v({ radius * std::cos(a), 0, radius * std::sin(a) }));
        hi.push_back(b.v({ radius * std::cos(a), height, radius * std::sin(a) }));
    }
    b.prismBetween(lo, hi);
    finish(m);
    return m;
}

PaperMesh PaperMesh::icosphere(float radius, int subdivisions) {
    PaperMesh m;
    const double t = (1 + std::sqrt(5.0)) / 2;
    const double p[12][3] = { { -1, t, 0 }, { 1, t, 0 }, { -1, -t, 0 }, { 1, -t, 0 }, { 0, -1, t }, { 0, 1, t },
                              { 0, -1, -t }, { 0, 1, -t }, { t, 0, -1 }, { t, 0, 1 }, { -t, 0, -1 }, { -t, 0, 1 } };
    std::vector<V3> pos;
    for (auto& q : p) pos.push_back(norm({ q[0], q[1], q[2] }));
    const int f[20][3] = { { 0, 11, 5 }, { 0, 5, 1 }, { 0, 1, 7 }, { 0, 7, 10 }, { 0, 10, 11 }, { 1, 5, 9 }, { 5, 11, 4 }, { 11, 10, 2 }, { 10, 7, 6 }, { 7, 1, 8 },
                           { 3, 9, 4 }, { 3, 4, 2 }, { 3, 2, 6 }, { 3, 6, 8 }, { 3, 8, 9 }, { 4, 9, 5 }, { 2, 4, 11 }, { 6, 2, 10 }, { 8, 6, 7 }, { 9, 8, 1 } };
    std::vector<std::array<int, 3>> tris;
    for (auto& q : f) tris.push_back({ q[0], q[1], q[2] });
    for (int s = 0; s < std::clamp(subdivisions, 0, 3); s++) {
        std::map<uint64_t, int> mid;
        auto midpoint = [&](int a, int bb) {
            const uint64_t k = edgeKey(a, bb);
            auto it = mid.find(k);
            if (it != mid.end()) return it->second;
            pos.push_back(norm((pos[(size_t)a] + pos[(size_t)bb]) * 0.5));
            return mid[k] = (int)pos.size() - 1;
        };
        std::vector<std::array<int, 3>> next;
        for (auto& q : tris) {
            const int a = midpoint(q[0], q[1]), b = midpoint(q[1], q[2]), c = midpoint(q[2], q[0]);
            next.push_back({ q[0], a, c }); next.push_back({ q[1], b, a }); next.push_back({ q[2], c, b }); next.push_back({ a, b, c });
        }
        tris = next;
    }
    for (V3 q : pos) m.position.push_back({ (float)(q.x * radius), (float)(q.y * radius + radius), (float)(q.z * radius) });
    for (auto& q : tris) { m.index.push_back(q[0]); m.index.push_back(q[1]); m.index.push_back(q[2]); }
    finish(m);
    return m;
}

PaperMesh PaperMesh::lExtrusion(float size, float height) {
    PaperMesh m;
    Build b{ m };
    const float s = size, h = size / 2, o = -size / 2;
    const float px[6] = { 0, s, s, h, h, 0 }, pz[6] = { 0, 0, h, h, s, s };
    std::vector<int> lo, hi;
    for (int i = 0; i < 6; i++) { lo.push_back(b.v({ o + px[i], 0, o + pz[i] })); hi.push_back(b.v({ o + px[i], height, o + pz[i] })); }
    // the L is non-convex: fan its caps from the inner corner so no triangle leaves it
    for (int cap = 0; cap < 2; cap++) {
        const auto& r = cap ? hi : lo;
        b.t(r[0], r[1], r[2]); b.t(r[0], r[2], r[3]); b.t(r[0], r[3], r[4]); b.t(r[0], r[4], r[5]);
    }
    for (int i = 0; i < 6; i++) b.quad(lo[(size_t)i], lo[(size_t)((i + 1) % 6)], hi[(size_t)((i + 1) % 6)], hi[(size_t)i]);
    finish(m);
    return m;
}

PaperMesh PaperMesh::house() {
    // A pentagonal prism (gable), the front facing +z, and a chimney as its own box.
    PaperMesh m;
    Build b{ m };
    const float W = 0.14f, D = 0.12f, Hw = 0.085f, Hr = 0.145f;
    const float cx[5] = { -W / 2, W / 2, W / 2, 0, -W / 2 }, cy[5] = { 0, 0, Hw, Hr, Hw };
    std::vector<int> back, front;
    for (int i = 0; i < 5; i++) { back.push_back(b.v({ cx[i], cy[i], -D / 2 })); front.push_back(b.v({ cx[i], cy[i], D / 2 })); }
    b.prismBetween(back, front);
    finish(m);
    m = appended(m, boxAt(0.024f, 0.05f, 0.024f, { 0.04f, 0.1f, -0.02f }));
    m.baseColor = { 240, 226, 190, 255 };
    m.shader = [](Vector3 p, Vector3 n) -> Color {
        const Color plaster{ 242, 228, 192, 255 }, tile{ 190, 74, 58, 255 }, tileDark{ 148, 52, 42, 255 }, glass{ 150, 200, 230, 255 }, frame{ 250, 246, 236, 255 },
                    wood{ 126, 78, 46, 255 }, brick{ 168, 84, 62, 255 }, brickDark{ 130, 62, 46, 255 }, base{ 160, 150, 136, 255 };
        if (p.x > 0.027f && p.x < 0.053f && p.z > -0.033f && p.z < -0.007f && p.y > 0.098f) {   // the chimney
            const double r = std::fmod(p.y * 400, 1.0);
            return (n.y > 0.5f) ? Color{ 90, 80, 76, 255 } : (r < 0.12 ? brickDark : brick);
        }
        if (n.y > 0.35f) {                                                                       // roof tiles
            const double row = std::fmod((double)p.z * 150 + (double)p.y * 80, 1.0);
            return row < 0.1 ? tileDark : tile;
        }
        if (n.y < -0.5f) return base;
        if (std::fabs(n.z) > 0.9f && n.z > 0) {                                                  // the front: door and two windows
            if (p.x > -0.016f && p.x < 0.016f && p.y < 0.062f) return (p.x > 0.008f && p.y > 0.028f && p.y < 0.034f) ? Color{ 238, 190, 70, 255 } : wood;
            for (int w = -1; w <= 1; w += 2) {
                const double dx = p.x - w * 0.045, dy = p.y - 0.052;
                if (std::fabs(dx) < 0.014 && std::fabs(dy) < 0.014) return (std::fabs(dx) < 0.0014 || std::fabs(dy) < 0.0014) ? frame : glass;
            }
            if (p.y > 0.098f && std::fabs(p.x) < 0.012f) {                                       // an attic round window
                const double dd = std::hypot((double)p.x, (double)p.y - 0.113);
                if (dd < 0.011) return dd < 0.0095 ? glass : frame;
            }
        }
        if (std::fabs(n.x) > 0.9f) {                                                             // the side walls: one window
            const double dz = p.z, dy = p.y - 0.052;
            if (std::fabs(dz) < 0.014 && std::fabs(dy) < 0.014) return (std::fabs(dz) < 0.0014 || std::fabs(dy) < 0.0014) ? frame : glass;
        }
        return plaster;
    };
    return m;
}

PaperMesh PaperMesh::rocket() {
    PaperMesh m;
    Build b{ m };
    const int N = 6;
    struct Ring { float r, y; };
    const Ring rings[4] = { { 0.040f, 0.215f }, { 0.040f, 0.050f }, { 0.031f, 0.0f }, { 0.0f, 0.0f } };
    std::vector<std::vector<int>> rv;
    for (int k = 0; k < 3; k++) {
        std::vector<int> ring;
        for (int i = 0; i < N; i++) {
            const double a = 2 * kPi * i / N;
            ring.push_back(b.v({ rings[k].r * std::cos(a), rings[k].y, rings[k].r * std::sin(a) }));
        }
        rv.push_back(ring);
    }
    const int apex = b.v({ 0, 0.31f, 0 });
    for (int i = 0; i < N; i++) {
        b.t(rv[0][(size_t)i], rv[0][(size_t)((i + 1) % N)], apex);
        b.quad(rv[0][(size_t)i], rv[1][(size_t)i], rv[1][(size_t)((i + 1) % N)], rv[0][(size_t)((i + 1) % N)]);
        b.quad(rv[1][(size_t)i], rv[2][(size_t)i], rv[2][(size_t)((i + 1) % N)], rv[1][(size_t)((i + 1) % N)]);
    }
    b.fan(rv[2]);
    finish(m);
    for (int k = 0; k < 4; k++) {      // four fins, each a thin closed solid standing in the body's wall
        PaperMesh fin;
        Build fb{ fin };
        const float t = 0.0035f;
        const float prof[4][2] = { { 0.036f, 0.12f }, { 0.095f, 0.0f }, { 0.095f, 0.04f }, { 0.036f, 0.05f } };   // (radial, y)
        std::vector<int> l, r;
        for (auto& q : prof) { l.push_back(fb.v({ q[0], q[1], -t / 2 })); r.push_back(fb.v({ q[0], q[1], t / 2 })); }
        fb.prismBetween(l, r);
        finish(fin);
        turnMove(fin, 0, -90.0 * k, 0, { 0, 0, 0 });
        m = appended(m, fin);
    }
    m.baseColor = { 240, 240, 244, 255 };
    m.shader = [](Vector3 p, Vector3 n) -> Color {
        const Color white{ 244, 244, 248, 255 }, red{ 214, 62, 56, 255 }, navy{ 44, 70, 130, 255 }, glass{ 148, 206, 236, 255 }, rim{ 120, 126, 138, 255 };
        const double rr = std::hypot((double)p.x, (double)p.z);
        if (rr < 0.0455 && n.y > -0.5f && std::fabs(n.y) < 0.95f && p.y > 0.2f) return red;   // the nose cone
        if (rr > 0.05) return (p.y < 0.03 || std::fabs(p.x) + std::fabs(p.z) < 0.0) ? navy : navy;   // fins
        const double dz = std::hypot((double)p.x, (double)p.y - 0.13), dz2 = std::hypot((double)p.z, (double)p.y - 0.13);
        const double d = n.z > 0.9f ? std::hypot((double)p.x, (double)p.y - 0.13) : (n.x > 0.9f ? dz2 : 9);
        (void)dz;
        if (d < 0.0125) return d < 0.0105 ? glass : rim;
        if (p.y > 0.185 && p.y < 0.2) return red;
        if (p.y < 0.065 && p.y > 0.05) return navy;
        if (p.y < 0.05) return navy;
        return white;
    };
    return m;
}

PaperMesh PaperMesh::fox() {
    PaperMesh m = boxAt(0.05f, 0.05f, 0.11f, { 0, 0.05f, -0.02f });                     // body
    m = appended(m, boxAt(0.046f, 0.044f, 0.04f, { 0, 0.082f, 0.058f }));                // head
    {   // snout: a four-sided frustum pointing forward (+z)
        PaperMesh s = frustum(4, 0.028f, 0.010f, 0.04f, (float)(kPi / 4));
        turnMove(s, 90, 0, 0, { 0, 0.090f, 0.078f });
        m = appended(m, s);
    }
    for (int k = -1; k <= 1; k += 2) {                                                    // ears
        PaperMesh e = frustum(4, 0.016f, 0, 0.045f, (float)(kPi / 4));
        turnMove(e, 0, 0, 0, { 0.015f * k, 0.126f, 0.060f });
        m = appended(m, e);
    }
    for (int k = 0; k < 4; k++) {                                                         // legs
        PaperMesh l = boxAt(0.014f, 0.05f, 0.014f, { (k % 2 ? 0.016f : -0.016f), 0, (k < 2 ? 0.03f : -0.06f) });
        m = appended(m, l);
    }
    {   // tail: a pyramid lying back and up
        PaperMesh t = frustum(4, 0.024f, 0, 0.11f, (float)(kPi / 4));
        turnMove(t, -115, 0, 0, { 0, 0.085f, -0.07f });
        m = appended(m, t);
    }
    m.baseColor = { 226, 120, 48, 255 };
    m.shader = [](Vector3 p, Vector3 n) -> Color {
        const Color orange{ 228, 116, 44, 255 }, cream{ 246, 236, 214, 255 }, dark{ 66, 48, 44, 255 }, nose{ 30, 26, 30, 255 };
        if (p.y < 0.052f && std::fabs(p.x) > 0.005f && p.z > -0.1f && p.y > 0.0f && std::fabs(n.y) < 0.9f) return dark;       // socks (the legs)
        if (p.y < 0.052f && n.y > 0.9f) return dark;
        if (p.z > 0.092f && n.z > 0.5f) return nose;                                                                          // nose tip
        if (n.y < -0.6f) return cream;                                                                                         // belly
        if (p.y > 0.115f && p.z > 0.04f) return n.y > 0.6f ? dark : (std::fabs(p.x) < 0.012f ? Color{ 236, 150, 120, 255 } : orange);       // ears
        if (p.z > 0.06f && p.y < 0.088f && n.y < 0.3f) return cream;                                                           // cheeks and muzzle
        if (p.z < -0.1f && p.y > 0.03f) return std::hypot((double)p.z + 0.13, (double)p.y - 0.12) < 0.0 ? cream : (p.z < -0.13f ? cream : orange);   // tail tip
        return orange;
    };
    return m;
}

// ------------------------------------------------------------------ geometry helpers (2D)
namespace {

struct Tri2 { V2 p[3]; };

// True when the interiors of two triangles overlap by more than `eps` along every axis (touching, even along a whole edge, is not an overlap).
bool triOverlap(const Tri2& a, const Tri2& b, double eps) {
    for (int k = 0; k < 2; k++) {
        const Tri2& s = k ? b : a;
        for (int i = 0; i < 3; i++) {
            const V2 e = s.p[(i + 1) % 3] - s.p[i];
            const double l = len(e);
            if (l < 1e-15) continue;
            const V2 n{ -e.y / l, e.x / l };
            double a0 = 1e300, a1 = -1e300, b0 = 1e300, b1 = -1e300;
            for (int j = 0; j < 3; j++) {
                const double da = dot(a.p[j], n), db = dot(b.p[j], n);
                a0 = std::min(a0, da); a1 = std::max(a1, da); b0 = std::min(b0, db); b1 = std::max(b1, db);
            }
            if (a1 <= b0 + eps || b1 <= a0 + eps) return false;
        }
    }
    return true;
}

// The best separation along the edge normals of two convex polygons (positive: they are at least that far apart; negative: they overlap by that much).
double polyGap(const V2* a, int na, const V2* b, int nb) {
    double best = -1e300;
    for (int k = 0; k < 2; k++) {
        const V2* s = k ? b : a;
        const int ns = k ? nb : na;
        for (int i = 0; i < ns; i++) {
            const V2 e = s[(i + 1) % ns] - s[i];
            const double l = len(e);
            if (l < 1e-15) continue;
            const V2 n{ -e.y / l, e.x / l };
            double a0 = 1e300, a1 = -1e300, b0 = 1e300, b1 = -1e300;
            for (int j = 0; j < na; j++) { const double d = dot(a[j], n); a0 = std::min(a0, d); a1 = std::max(a1, d); }
            for (int j = 0; j < nb; j++) { const double d = dot(b[j], n); b0 = std::min(b0, d); b1 = std::max(b1, d); }
            best = std::max(best, std::max(b0 - a1, a0 - b1));
        }
    }
    return best;
}

double distPointSeg(V2 p, V2 a, V2 b, double* t = nullptr) {
    const V2 d = b - a;
    const double l2 = dot(d, d);
    double u = l2 > 0 ? dot(p - a, d) / l2 : 0;
    u = std::clamp(u, 0.0, 1.0);
    if (t) *t = u;
    return len(p - (a + d * u));
}

struct Xf {      // a rotation and a translation in the plane
    double c = 1, s = 0, tx = 0, ty = 0;
    V2 operator()(V2 p) const { return { c * p.x - s * p.y + tx, s * p.x + c * p.y + ty }; }
};

}  // namespace

// ------------------------------------------------------------------ the net's private state
struct PaperNet::State {
    struct Fold { int piece, fold; double full; int depth; };
    struct Piece {
        Vector3 m{ 0, 0, 0 };                    // the root panel's flat translation (the sheet's lift)
        double R1[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };      // sheet frame -> model rotation of the root face (columns e1, n, e2)
        V3 t1;                                   // the model place of the root panel's origin
        V3 dpack;                                // desk offset of the sheet origin
        double axis[3] = { 0, 1, 0 }, angle = 0; // R1 as an axis and angle
        int rootPanel = 0;
    };
    std::vector<Fold> folds;
    std::vector<Piece> piece;
    std::vector<Matrix> matrix;                  // last pose, per piece
    std::vector<std::array<Vector2, 3>> triFlat; // per net triangle: the corners in its piece's sheet coordinates
    std::shared_ptr<PaperMesh> mesh;             // for the print (copied: scripts rebuild every frame)
    double diag = 1;
    int depthMax = 1;
};

namespace {

struct Frame {
    V3 e1, e2, n;
    double d = 0;
    V2 local(V3 p) const { return { dot(p, e1), dot(p, e2) }; }
};

Frame frameOf(V3 n, V3 on) {
    Frame f;
    f.n = norm(n);
    const V3 ref = std::fabs(f.n.x) < 0.9 ? V3{ 1, 0, 0 } : V3{ 0, 0, 1 };
    f.e1 = norm(ref - f.n * dot(ref, f.n));
    f.e2 = cross(f.e1, f.n);                // (e1, n, e2) is right-handed: u -> e1, h -> n, v -> e2
    f.d = dot(f.n, on);
    return f;
}

// Everything the unfolder works on.
struct Work {
    std::vector<V3> pos;
    std::vector<std::array<int, 3>> tri, srcVert;
    std::vector<int> src;
    std::vector<int> faceOfTri;
    std::vector<Frame> frame;
    std::vector<V3> faceN;
    std::unordered_map<uint64_t, std::vector<int>> edgeTris;
    std::unordered_map<uint64_t, int> seamOfEdge;
    double diag = 1;
    double eps = 1e-9;
};

struct PlacedFace {
    std::vector<Tri2> tris;
    std::vector<V2> corners;       // matching Face::corners
    V2 lo, hi;
};

struct PieceBuild {
    std::vector<int> faces;
    std::vector<Xf> xf;            // per face index (sparse: by face id)
    std::vector<std::vector<V2>> tabs;       // tab polygons (4 points) already placed
    std::vector<int> tabSeam;
};

}  // namespace

// ------------------------------------------------------------------ unfold
namespace {

void cleanMesh(const PaperMesh& m, const UnfoldOptions& o, Work& w, bool strict = true) {
    if (m.position.empty() || m.index.size() < 3) fail("the mesh is empty");
    if (m.index.size() % 3) fail("the mesh's index count is not a multiple of 3");
    if (m.triangleCount() > o.maxTriangles)
        fail(fmt("the mesh has %g triangles; the limit is %g (unfolding works on low-poly meshes: reduce it first, the engine has no simplifier)", m.triangleCount(), o.maxTriangles));
    for (int i : m.index) if (i < 0 || i >= (int)m.position.size()) fail("the mesh's index is out of range");
    const double sc = o.scale;
    V3 lo{ 1e300, 1e300, 1e300 }, hi{ -1e300, -1e300, -1e300 };
    for (Vector3 p : m.position) {
        lo = { std::min(lo.x, p.x * sc), std::min(lo.y, p.y * sc), std::min(lo.z, p.z * sc) };
        hi = { std::max(hi.x, p.x * sc), std::max(hi.y, p.y * sc), std::max(hi.z, p.z * sc) };
    }
    w.diag = std::max(len(hi - lo), 1e-6);
    w.eps = w.diag * 1e-7;
    const double q = w.diag * 1e-6;
    std::map<std::array<long long, 3>, std::vector<int>> cells;
    std::vector<int> weld(m.position.size());
    for (size_t i = 0; i < m.position.size(); i++) {
        const V3 p = toV(m.position[i]) * sc;
        const std::array<long long, 3> c{ (long long)std::floor(p.x / q), (long long)std::floor(p.y / q), (long long)std::floor(p.z / q) };
        int found = -1;
        for (long long dx = -1; dx <= 1 && found < 0; dx++)
            for (long long dy = -1; dy <= 1 && found < 0; dy++)
                for (long long dz = -1; dz <= 1 && found < 0; dz++) {
                    auto it = cells.find({ c[0] + dx, c[1] + dy, c[2] + dz });
                    if (it == cells.end()) continue;
                    for (int id : it->second) if (len(w.pos[(size_t)id] - p) <= q) { found = id; break; }
                }
        if (found < 0) { found = (int)w.pos.size(); w.pos.push_back(p); cells[c].push_back(found); }
        weld[i] = found;
    }
    std::set<std::array<int, 3>> seen;
    for (int t = 0; t < m.triangleCount(); t++) {
        const std::array<int, 3> sv{ m.index[(size_t)(3 * t)], m.index[(size_t)(3 * t + 1)], m.index[(size_t)(3 * t + 2)] };
        const std::array<int, 3> id{ weld[(size_t)sv[0]], weld[(size_t)sv[1]], weld[(size_t)sv[2]] };
        if (id[0] == id[1] || id[1] == id[2] || id[0] == id[2]) continue;
        const double area = len(cross(w.pos[(size_t)id[1]] - w.pos[(size_t)id[0]], w.pos[(size_t)id[2]] - w.pos[(size_t)id[0]])) / 2;
        if (area < 1e-12 * w.diag * w.diag) continue;
        std::array<int, 3> key = id;
        std::sort(key.begin(), key.end());
        if (!seen.insert(key).second) continue;
        w.tri.push_back(id);
        w.srcVert.push_back(sv);
        w.src.push_back(t);
    }
    if (w.tri.empty()) fail("the mesh has no usable triangles");
    orientTriangles(w.pos, w.tri, &w.srcVert, strict);
    for (int t = 0; t < (int)w.tri.size(); t++)
        for (int e = 0; e < 3; e++) w.edgeTris[edgeKey(w.tri[(size_t)t][(size_t)e], w.tri[(size_t)t][(size_t)((e + 1) % 3)])].push_back(t);
}

V3 triNormal(const Work& w, int t) {
    const auto& T = w.tri[(size_t)t];
    return cross(w.pos[(size_t)T[1]] - w.pos[(size_t)T[0]], w.pos[(size_t)T[2]] - w.pos[(size_t)T[0]]);
}

// Merges triangles into planar faces; a face is a single simple loop of vertex ids, or it falls back to one triangle per face.
void buildFaces(Work& w, PaperNet& net, double coplanarDeg) {
    const int n = (int)w.tri.size();
    const double cosTol = std::cos(coplanarDeg * kPi / 180);
    std::vector<int> group((size_t)n, -1);
    std::vector<std::vector<int>> groups;
    auto neighbours = [&](int t, std::vector<int>& out) {
        out.clear();
        for (int e = 0; e < 3; e++)
            for (int m : w.edgeTris[edgeKey(w.tri[(size_t)t][(size_t)e], w.tri[(size_t)t][(size_t)((e + 1) % 3)])]) if (m != t) out.push_back(m);
    };
    std::vector<int> nb;
    for (int s = 0; s < n; s++) {
        if (group[(size_t)s] >= 0) continue;
        const V3 ns = norm(triNormal(w, s));
        std::vector<int> members{ s }, stack{ s };
        group[(size_t)s] = (int)groups.size();
        while (!stack.empty()) {
            const int t = stack.back();
            stack.pop_back();
            neighbours(t, nb);
            for (int m : nb) {
                if (group[(size_t)m] >= 0) continue;
                if (dot(norm(triNormal(w, m)), ns) < cosTol) continue;
                group[(size_t)m] = (int)groups.size();
                members.push_back(m);
                stack.push_back(m);
            }
        }
        std::sort(members.begin(), members.end());
        groups.push_back(members);
    }
    // A group must have one simple boundary loop; otherwise it is split into its triangles.
    auto loopOf = [&](const std::vector<int>& members, std::vector<int>& loop) {
        std::set<int> in(members.begin(), members.end());
        std::map<int, int> next;
        size_t count = 0;
        for (int t : members)
            for (int e = 0; e < 3; e++) {
                const int a = w.tri[(size_t)t][(size_t)e], b = w.tri[(size_t)t][(size_t)((e + 1) % 3)];
                bool inner = false;
                for (int m : w.edgeTris[edgeKey(a, b)]) if (m != t && in.count(m)) inner = true;
                if (inner) continue;
                if (next.count(a)) return false;
                next[a] = b;
                count++;
            }
        if (next.empty()) return false;
        loop.clear();
        const int start = next.begin()->first;
        int v = start;
        do {
            loop.push_back(v);
            auto it = next.find(v);
            if (it == next.end()) return false;
            v = it->second;
        } while (v != start && loop.size() <= count);
        return loop.size() == count;
    };
    std::vector<std::vector<int>> finalTris;
    std::vector<std::vector<int>> finalLoops;
    for (const auto& g : groups) {
        std::vector<int> loop;
        if (g.size() > 1 && loopOf(g, loop)) { finalTris.push_back(g); finalLoops.push_back(loop); continue; }
        for (int t : g) {
            finalTris.push_back({ t });
            finalLoops.push_back({ w.tri[(size_t)t][0], w.tri[(size_t)t][1], w.tri[(size_t)t][2] });
        }
    }
    w.faceOfTri.assign((size_t)n, -1);
    for (size_t f = 0; f < finalTris.size(); f++) {
        PaperNet::Face face;
        face.triangles = finalTris[f];
        face.corners = finalLoops[f];
        V3 nsum;
        double area = 0;
        for (int t : face.triangles) { const V3 c = triNormal(w, t); nsum = nsum + c; area += len(c) / 2; w.faceOfTri[(size_t)t] = (int)f; }
        face.normal = toF(norm(nsum));
        w.faceN.push_back(norm(nsum));
        face.area = (float)area;
        net.faces.push_back(face);
    }
    for (size_t f = 0; f < net.faces.size(); f++) {
        const auto& face = net.faces[f];
        w.frame.push_back(frameOf(w.faceN[f], w.pos[(size_t)face.corners[0]]));
    }
}

// A straight run of edges between the same two faces. Computes each seam's fold angle (negative = mountain, convex seen from outside).
void buildSeams(Work& w, PaperNet& net) {
    for (int f = 0; f < (int)net.faces.size(); f++) {
        const std::vector<int>& loop = net.faces[(size_t)f].corners;
        const int m = (int)loop.size();
        std::vector<int> nbf((size_t)m, -1);
        for (int i = 0; i < m; i++) {
            const int a = loop[(size_t)i], b = loop[(size_t)((i + 1) % m)];
            for (int t : w.edgeTris[edgeKey(a, b)]) if (w.faceOfTri[(size_t)t] != f) nbf[(size_t)i] = w.faceOfTri[(size_t)t];
        }
        auto dirOf = [&](int i) { return norm(w.pos[(size_t)loop[(size_t)((i + 1) % m)]] - w.pos[(size_t)loop[(size_t)i]]); };
        auto breakBefore = [&](int i) {        // is there a break between edge i-1 and edge i
            const int p = (i + m - 1) % m;
            if (nbf[(size_t)p] != nbf[(size_t)i]) return true;
            const V3 d0 = dirOf(p), d1 = dirOf(i);
            return len(cross(d0, d1)) > 1e-6 || dot(d0, d1) < 0;
        };
        int start = 0;
        for (int i = 0; i < m; i++) if (breakBefore(i)) { start = i; break; }
        int i = 0;
        while (i < m) {
            const int e0 = (start + i) % m;
            int j = i + 1;
            while (j < m && !breakBefore((start + j) % m)) j++;
            if (nbf[(size_t)e0] >= 0 && nbf[(size_t)e0] != f) {
                const uint64_t k0 = edgeKey(loop[(size_t)e0], loop[(size_t)((e0 + 1) % m)]);
                if (!w.seamOfEdge.count(k0)) {
                    PaperNet::Seam s;
                    s.a = f;
                    s.b = nbf[(size_t)e0];
                    for (int k = i; k <= j; k++) s.run.push_back(loop[(size_t)((start + k) % m)]);
                    const int id = (int)net.seams.size();
                    for (int k = i; k < j; k++) {
                        const uint64_t key = edgeKey(loop[(size_t)((start + k) % m)], loop[(size_t)((start + k + 1) % m)]);
                        if (w.seamOfEdge.count(key)) fail("the faces' outlines disagree about a seam (a T-junction in the mesh)");
                        w.seamOfEdge[key] = id;
                    }
                    const V3 P = w.pos[(size_t)s.run.front()], Q = w.pos[(size_t)s.run.back()];
                    s.length = (float)len(Q - P);
                    const V3 nA = toV(net.faces[(size_t)s.a].normal), nB = toV(net.faces[(size_t)s.b].normal);
                    const V3 c = cross(nA, nB);
                    const double phi = std::atan2(len(c), dot(nA, nB)) * 180 / kPi;
                    const double sgn = dot(norm(Q - P), c);
                    s.angle = (float)(sgn > 0 ? -phi : phi);
                    net.seams.push_back(s);
                }
            }
            i = j;
        }
    }
}

void spanningTree(Work& w, PaperNet& net) {
    (void)w;
    const int nf = (int)net.faces.size();
    std::vector<int> uf((size_t)nf);
    std::iota(uf.begin(), uf.end(), 0);
    auto find = [&](int x) { while (uf[(size_t)x] != x) { uf[(size_t)x] = uf[(size_t)uf[(size_t)x]]; x = uf[(size_t)x]; } return x; };
    float maxLen = 1e-9f;
    for (auto& s : net.seams) maxLen = std::max(maxLen, s.length);
    std::vector<int> order(net.seams.size());
    std::iota(order.begin(), order.end(), 0);
    auto keep = [&](int i) {                 // flat and short seams are kept, sharp and long ones cut
        const auto& s = net.seams[(size_t)i];
        return (1 - std::fabs(s.angle) / 180.0) * 0.7 + (1 - s.length / maxLen) * 0.3;
    };
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return keep(a) > keep(b); });
    for (auto& s : net.seams) s.cut = true;
    for (int i : order) {
        auto& s = net.seams[(size_t)i];
        const int a = find(s.a), b = find(s.b);
        if (a == b) continue;
        uf[(size_t)a] = b;
        s.cut = false;
    }
}

}  // namespace

// ------------------------------------------------------------------ layout, tabs, outlines
namespace {

struct Layout {
    Work& w;
    PaperNet& net;
    const UnfoldOptions& opt;
    std::vector<PlacedFace> placed;           // by face
    std::vector<Xf> xf;                       // by face
    std::vector<int> pieceOf;                 // by face
    std::vector<PieceBuild> pieces;
    // run nodes: union-find over (face, vertex) corners
    std::unordered_map<uint64_t, int> node;
    std::vector<int> uf;
    double eps = 1e-9, epsC = 1e-8;

    int nodeOf(int face, int v) {
        const uint64_t k = ((uint64_t)(uint32_t)face << 32) | (uint32_t)v;
        auto it = node.find(k);
        if (it != node.end()) return it->second;
        const int id = (int)uf.size();
        uf.push_back(id);
        node[k] = id;
        return id;
    }
    int find(int x) { while (uf[(size_t)x] != x) { uf[(size_t)x] = uf[(size_t)uf[(size_t)x]]; x = uf[(size_t)x]; } return x; }
    bool hasNode(int face, int v) const { return node.count(((uint64_t)(uint32_t)face << 32) | (uint32_t)v) > 0; }

    V2 local(int f, int v) const { return w.frame[(size_t)f].local(w.pos[(size_t)v]); }

    PlacedFace flatten(int f, const Xf& x) const {
        PlacedFace pf;
        const auto& face = net.faces[(size_t)f];
        for (int t : face.triangles) {
            Tri2 tr;
            for (int k = 0; k < 3; k++) tr.p[k] = x(local(f, w.tri[(size_t)t][(size_t)k]));
            pf.tris.push_back(tr);
        }
        pf.lo = { 1e300, 1e300 };
        pf.hi = { -1e300, -1e300 };
        for (int c : face.corners) {
            const V2 p = x(local(f, c));
            pf.corners.push_back(p);
            pf.lo = { std::min(pf.lo.x, p.x), std::min(pf.lo.y, p.y) };
            pf.hi = { std::max(pf.hi.x, p.x), std::max(pf.hi.y, p.y) };
        }
        return pf;
    }

    // The transform that lays face `f` across `seam` next to the placed face `p`.
    Xf across(int f, int p, const PaperNet::Seam& seam) const {
        const int P = seam.run.front(), Q = seam.run.back();
        const V2 pp = xf[(size_t)p](local(p, P)), pq = xf[(size_t)p](local(p, Q));
        const V2 cp = local(f, P), cq = local(f, Q);
        const double ang = std::atan2((pq - pp).y, (pq - pp).x) - std::atan2((cq - cp).y, (cq - cp).x);
        Xf x;
        x.c = std::cos(ang); x.s = std::sin(ang);
        const V2 r{ x.c * cp.x - x.s * cp.y, x.s * cp.x + x.c * cp.y };
        x.tx = pp.x - r.x; x.ty = pp.y - r.y;
        return x;
    }

    // Does face `f` (laid with `pf`) clash with the faces already in piece `pc`? `parent` and `seam` describe where it is glued (-1: a root).
    bool clashes(int f, const PlacedFace& pf, int pc, int parent, const PaperNet::Seam* seam) {
        if (!opt.splitOverlaps) return false;
        for (int g : pieces[(size_t)pc].faces) {
            const PlacedFace& og = placed[(size_t)g];
            if (pf.hi.x < og.lo.x - epsC || og.hi.x < pf.lo.x - epsC || pf.hi.y < og.lo.y - epsC || og.hi.y < pf.lo.y - epsC) continue;
            for (const Tri2& a : pf.tris) for (const Tri2& b : og.tris) if (triOverlap(a, b, eps)) return true;
            const auto& gf = net.faces[(size_t)g];
            const auto& ff = net.faces[(size_t)f];
            for (size_t i = 0; i < pf.corners.size(); i++)
                for (size_t j = 0; j < og.corners.size(); j++) {
                    if (len(pf.corners[i] - og.corners[j]) > epsC) continue;
                    const int v = ff.corners[i];
                    bool ok = v == gf.corners[j] && parent >= 0 && seam &&
                              std::find(seam->run.begin(), seam->run.end(), v) != seam->run.end() && hasNode(g, v) && hasNode(parent, v) && find(nodeOf(g, v)) == find(nodeOf(parent, v));
                    if (!ok) return true;
                }
            auto onEdge = [&](const std::vector<V2>& pts, const std::vector<V2>& loop) {
                for (const V2& c : pts)
                    for (size_t j = 0; j < loop.size(); j++) {
                        const V2 a = loop[j], b = loop[(j + 1) % loop.size()];
                        double u;
                        if (distPointSeg(c, a, b, &u) < epsC && len(c - a) > epsC && len(c - b) > epsC) return true;
                    }
                return false;
            };
            if (onEdge(pf.corners, og.corners) || onEdge(og.corners, pf.corners)) return true;
        }
        return false;
    }

    void commit(int f, int pc, const Xf& x, PlacedFace pf, int parent, const PaperNet::Seam* seam) {
        xf[(size_t)f] = x;
        placed[(size_t)f] = std::move(pf);
        pieceOf[(size_t)f] = pc;
        for (int v : net.faces[(size_t)f].corners) nodeOf(f, v);
        if (parent >= 0 && seam)
            for (int v : seam->run) uf[(size_t)find(nodeOf(f, v))] = find(nodeOf(parent, v));
        pieces[(size_t)pc].faces.push_back(f);
    }

    void run() {
        const int nf = (int)net.faces.size();
        placed.resize((size_t)nf);
        xf.resize((size_t)nf);
        pieceOf.assign((size_t)nf, -1);
        eps = w.diag * 1e-8;
        epsC = w.diag * 1e-7;
        std::vector<std::vector<int>> adj((size_t)nf);                // kept seams
        for (size_t i = 0; i < net.seams.size(); i++)
            if (!net.seams[i].cut) { adj[(size_t)net.seams[i].a].push_back((int)i); adj[(size_t)net.seams[i].b].push_back((int)i); }
        // components of the tree and their roots
        std::vector<int> compOf((size_t)nf, -1);
        std::vector<std::vector<int>> comps;
        for (int s = 0; s < nf; s++) {
            if (compOf[(size_t)s] >= 0) continue;
            std::vector<int> members{ s };
            compOf[(size_t)s] = (int)comps.size();
            for (size_t k = 0; k < members.size(); k++)
                for (int sid : adj[(size_t)members[k]]) {
                    const auto& sm = net.seams[(size_t)sid];
                    const int o = sm.a == members[k] ? sm.b : sm.a;
                    if (compOf[(size_t)o] < 0) { compOf[(size_t)o] = (int)comps.size(); members.push_back(o); }
                }
            comps.push_back(members);
        }
        const V3 up = norm(toV(opt.rootUp));
        std::vector<char> done((size_t)nf, 0);
        for (const auto& comp : comps) {
            int root = comp[0];
            for (int f : comp) {
                const double a = dot(toV(net.faces[(size_t)f].normal), up), b = dot(toV(net.faces[(size_t)root].normal), up);
                if (a > b + 1e-9 || (std::fabs(a - b) <= 1e-9 && net.faces[(size_t)f].area > net.faces[(size_t)root].area + 1e-12)) root = f;
            }
            auto newPiece = [&](int f) {
                pieces.emplace_back();
                const int pc = (int)pieces.size() - 1;
                PlacedFace pf = flatten(f, Xf{});
                commit(f, pc, Xf{}, std::move(pf), -1, nullptr);
                net.faces[(size_t)f].parentSeam = -1;
                return pc;
            };
            newPiece(root);
            done[(size_t)root] = 1;
            struct Item { int face, parent, seam; };
            std::vector<Item> queue;
            auto push = [&](int f) {
                for (int sid : adj[(size_t)f]) {
                    const auto& sm = net.seams[(size_t)sid];
                    const int o = sm.a == f ? sm.b : sm.a;
                    if (!done[(size_t)o]) { done[(size_t)o] = 1; queue.push_back({ o, f, sid }); }
                }
            };
            push(root);
            for (size_t qi = 0; qi < queue.size(); qi++) {
                const Item it = queue[qi];
                auto& seam = net.seams[(size_t)it.seam];
                const int pc = pieceOf[(size_t)it.parent];
                const Xf x = across(it.face, it.parent, seam);
                PlacedFace pf = flatten(it.face, x);
                if (clashes(it.face, pf, pc, it.parent, &seam)) {
                    seam.cut = true;                                  // this seam is cut: the face starts a new piece
                    newPiece(it.face);
                } else {
                    commit(it.face, pc, x, std::move(pf), it.parent, &seam);
                    net.faces[(size_t)it.face].parentSeam = it.seam;
                }
                push(it.face);
            }
        }
        for (int f = 0; f < nf; f++) net.faces[(size_t)f].piece = pieceOf[(size_t)f];
    }
};

// ------------------------------------------------------------------ tabs
struct TabChoice { bool ok = false; V2 poly[4]; double width = 0; double ratio = 0; int side = 0; };

TabChoice placeTab(Layout& L, const PaperNet::Seam& seam, int pc, const UnfoldOptions& opt, double minGap) {
    PieceBuild& pb = L.pieces[(size_t)pc];
    static const double widths[] = { 1, 0.8, 0.62, 0.46, 0.33, 0.22, 0.15, 0.1 };
    static const double ratios[] = { 0.6, 1.0, 1.6, 2.6, 4.5, 8, 14 };
    TabChoice best;
    const int sides[2] = { seam.a, seam.b };
    for (double wf : widths)
        for (int sd = 0; sd < 2; sd++) {
            const int X = sides[sd];
            if (L.pieceOf[(size_t)X] != pc) continue;
            const bool fwd = X == seam.a;                             // X's outline runs along the seam from P to Q (a's order) or back
            const int S = fwd ? seam.run.front() : seam.run.back(), E = fwd ? seam.run.back() : seam.run.front();
            const V2 s = L.xf[(size_t)X](L.local(X, S)), e = L.xf[(size_t)X](L.local(X, E));
            const double Ls = len(e - s);
            if (Ls < 1e-9) continue;
            const V2 d = (e - s) * (1 / Ls);
            // the inside of X is the side its triangle on this edge lies on
            V2 third{};
            bool found = false;
            const int first = fwd ? seam.run[1] : seam.run[seam.run.size() - 2];
            for (int t : L.net.faces[(size_t)X].triangles) {
                const auto& T = L.w.tri[(size_t)t];
                bool hasS = false, hasF = false;
                for (int k = 0; k < 3; k++) { hasS |= T[(size_t)k] == S; hasF |= T[(size_t)k] == first; }
                if (!hasS || !hasF) continue;
                for (int k = 0; k < 3; k++) if (T[(size_t)k] != S && T[(size_t)k] != first) { third = L.xf[(size_t)X](L.local(X, T[(size_t)k])); found = true; }
            }
            if (!found) continue;
            V2 o{ -d.y, d.x };
            if (dot(o, third - s) > 0) o = o * -1;
            for (double r : ratios) {
                const double depth = opt.tabWidth * wf;
                const double off = std::min(depth * r, 0.4 * Ls);
                V2 poly[4] = { s, s + o * depth + d * off, e + o * depth - d * off, e };
                // the tab with its base lifted a little: it touches its own face along the seam and its neighbours at the seam's ends
                const double lift = 0.15;
                V2 core[4] = { s + (poly[1] - s) * lift, poly[1], poly[2], e + (poly[2] - e) * lift };
                const double clear = std::min(minGap, 0.05 * depth);
                bool ok = true;
                for (int g : pb.faces) {
                    const PlacedFace& og = L.placed[(size_t)g];
                    for (const Tri2& tr : og.tris) { if (polyGap(core, 4, tr.p, 3) < clear || polyGap(poly, 4, tr.p, 3) < -1e-7) { ok = false; break; } }
                    if (!ok) break;
                }
                for (size_t k = 0; ok && k < pb.tabs.size(); k++)
                    if (polyGap(core, 4, pb.tabs[k].data(), 4) < clear || polyGap(poly, 4, pb.tabs[k].data(), 4) < -1e-7) ok = false;
                if (ok) {
                    TabChoice c;
                    c.ok = true;
                    for (int k = 0; k < 4; k++) c.poly[k] = poly[k];
                    c.width = depth; c.ratio = r; c.side = sd;
                    return c;
                }
                if (!best.ok && wf == widths[7] && r == ratios[6] && sd == 0) {      // the smallest possible, as a last resort
                    for (int k = 0; k < 4; k++) best.poly[k] = poly[k];
                    best.width = depth; best.ratio = r; best.side = sd;
                }
            }
        }
    return best;
}

// Closed loops of directed edges joined by position.
struct DEdge { V2 a, b; };

std::vector<std::vector<V2>> chainLoops(const std::vector<DEdge>& edges, double tol) {
    std::vector<char> used(edges.size(), 0);
    std::vector<std::vector<V2>> loops;
    for (size_t s = 0; s < edges.size(); s++) {
        if (used[s]) continue;
        std::vector<V2> loop;
        size_t cur = s;
        for (;;) {
            used[cur] = 1;
            loop.push_back(edges[cur].a);
            size_t nxt = edges.size();
            int cands = 0;
            for (size_t k = 0; k < edges.size(); k++)
                if (!used[k] && len(edges[k].a - edges[cur].b) <= tol) { if (nxt == edges.size()) nxt = k; cands++; }
            if (cands > 1) fail("the outline of a piece touches itself at a corner (pinched); this should have been cut apart");
            if (nxt == edges.size()) {
                if (len(edges[s].a - edges[cur].b) > tol) fail("the outline of a piece does not close");
                break;
            }
            cur = nxt;
        }
        loops.push_back(loop);
    }
    return loops;
}

double polyArea2(const std::vector<V2>& p) {
    double a = 0;
    for (size_t i = 0; i < p.size(); i++) a += cross(p[i], p[(i + 1) % p.size()]);
    return a / 2;
}

std::vector<V2> dropCollinear(std::vector<V2> p, double tol) {
    bool changed = true;
    while (changed && p.size() > 3) {
        changed = false;
        for (size_t i = 0; i < p.size(); i++) {
            const V2 a = p[(i + p.size() - 1) % p.size()], b = p[i], c = p[(i + 1) % p.size()];
            const double l = len(c - a);
            if (l > 0 && std::fabs(cross(b - a, c - a)) / l < tol && dot(b - a, c - b) > 0) { p.erase(p.begin() + (long)i); changed = true; break; }
        }
    }
    return p;
}

}  // namespace

// ------------------------------------------------------------------ the print of a piece
namespace {

struct PrintData {
    struct PTri { V2 p[3]; int tri; };
    int w = 1, h = 1;
    double ppm = 1;
    std::vector<PTri> tris;
    std::vector<std::array<V2, 4>> tabs;
    Color tabColor, background;
    std::shared_ptr<const PaperMesh> mesh;
    std::vector<std::array<int, 3>> srcVert;       // per net triangle: the mesh's vertex indices of its corners
    std::vector<int> src;                          // per net triangle: the mesh's triangle index
    std::vector<V3> triNormal;                     // per net triangle: outward unit normal
    double scale = 1;
};

Color sampleImage(const Image& img, double u, double v) {
    u -= std::floor(u); v -= std::floor(v);
    const double x = u * (img.width - 1), y = v * (img.height - 1);
    const int x0 = (int)x, y0 = (int)y, x1 = std::min(x0 + 1, img.width - 1), y1 = std::min(y0 + 1, img.height - 1);
    const double fx = x - x0, fy = y - y0;
    const Color* px = (const Color*)img.data;
    auto at = [&](int xx, int yy) { return px[(size_t)yy * (size_t)img.width + (size_t)xx]; };
    const Color a = at(x0, y0), b = at(x1, y0), c = at(x0, y1), d = at(x1, y1);
    auto mix = [&](unsigned char ca, unsigned char cb, unsigned char cc, unsigned char cd) {
        return (unsigned char)std::lround((ca * (1 - fx) + cb * fx) * (1 - fy) + (cc * (1 - fx) + cd * fx) * fy);
    };
    return { mix(a.r, b.r, c.r, d.r), mix(a.g, b.g, c.g, d.g), mix(a.b, b.b, c.b, d.b), 255 };
}

// The colour of the mesh surface at barycentric (b0, b1, b2) of source triangle `st` whose corners are mesh vertices `sv`; `n` the outward normal.
Color colourOf(const PaperMesh& m, const Image* tex, int st, const std::array<int, 3>& sv, V3 n, double b0, double b1, double b2) {
    const double s = b0 + b1 + b2;
    b0 /= s; b1 /= s; b2 /= s;
    if (m.shader) {
        const V3 a = toV(m.position[(size_t)sv[0]]), b = toV(m.position[(size_t)sv[1]]), c = toV(m.position[(size_t)sv[2]]);
        return m.shader(toF(a * b0 + b * b1 + c * b2), toF(n));
    }
    if (tex) {
        const Vector2 u0 = m.uv[(size_t)sv[0]], u1 = m.uv[(size_t)sv[1]], u2 = m.uv[(size_t)sv[2]];
        return sampleImage(*tex, u0.x * b0 + u1.x * b1 + u2.x * b2, u0.y * b0 + u1.y * b1 + u2.y * b2);
    }
    if ((int)m.triColor.size() > st) return m.triColor[(size_t)st];
    if (m.color.size() == m.position.size()) {
        const Color c0 = m.color[(size_t)sv[0]], c1 = m.color[(size_t)sv[1]], c2 = m.color[(size_t)sv[2]];
        return { (unsigned char)std::lround(c0.r * b0 + c1.r * b1 + c2.r * b2), (unsigned char)std::lround(c0.g * b0 + c1.g * b1 + c2.g * b2),
                 (unsigned char)std::lround(c0.b * b0 + c1.b * b1 + c2.b * b2), 255 };
    }
    return m.baseColor;
}

Image makePrint(const PrintData& d) {
    Image img = GenImageColor(d.w, d.h, d.background);
    Color* px = (Color*)img.data;
    const PaperMesh& m = *d.mesh;
    Image tex{};
    bool haveTex = false;
    if (!m.texture.empty() && m.uv.size() == m.position.size()) {
        tex = LoadImage(m.texture.c_str());
        if (tex.data) { ImageFormat(&tex, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8); haveTex = true; }
    }
    auto fillTri = [&](const V2 p[3], const std::function<Color(double, double, double)>& colour) {
        const double x0 = std::min({ p[0].x, p[1].x, p[2].x }) * d.ppm, x1 = std::max({ p[0].x, p[1].x, p[2].x }) * d.ppm;
        const double y0 = std::min({ p[0].y, p[1].y, p[2].y }) * d.ppm, y1 = std::max({ p[0].y, p[1].y, p[2].y }) * d.ppm;
        const double den = cross(p[1] - p[0], p[2] - p[0]);
        if (std::fabs(den) < 1e-18) return;
        for (int y = std::max(0, (int)std::floor(y0) - 1); y <= std::min(d.h - 1, (int)std::ceil(y1) + 1); y++)
            for (int x = std::max(0, (int)std::floor(x0) - 1); x <= std::min(d.w - 1, (int)std::ceil(x1) + 1); x++) {
                const V2 q{ (x + 0.5) / d.ppm, (y + 0.5) / d.ppm };
                const double b1 = cross(q - p[0], p[2] - p[0]) / den, b2 = cross(p[1] - p[0], q - p[0]) / den, b0 = 1 - b1 - b2;
                const double slack = -0.6 / (d.ppm * std::sqrt(std::fabs(den)) + 1e-9);
                if (b0 < slack || b1 < slack || b2 < slack) continue;
                px[(size_t)y * (size_t)d.w + (size_t)x] = colour(std::max(b0, 0.0), std::max(b1, 0.0), std::max(b2, 0.0));
            }
    };
    for (const auto& t : d.tris) {
        const auto& sv = d.srcVert[(size_t)t.tri];
        const int st = d.src[(size_t)t.tri];
        const V3 n = d.triNormal[(size_t)t.tri];
        fillTri(t.p, [&](double b0, double b1, double b2) -> Color { return colourOf(m, haveTex ? &tex : nullptr, st, sv, n, b0, b1, b2); });
    }
    for (const auto& tb : d.tabs) {
        const V2 a[3] = { tb[0], tb[1], tb[2] }, b[3] = { tb[0], tb[2], tb[3] };
        fillTri(a, [&](double, double, double) { return d.tabColor; });
        fillTri(b, [&](double, double, double) { return d.tabColor; });
    }
    if (haveTex) UnloadImage(tex);
    return img;
}

}  // namespace

// ------------------------------------------------------------------ building the net
namespace {

Matrix toMatrix(const double R[9], V3 t) {
    Matrix m{};
    m.m0 = (float)R[0]; m.m4 = (float)R[1]; m.m8 = (float)R[2];  m.m12 = (float)t.x;
    m.m1 = (float)R[3]; m.m5 = (float)R[4]; m.m9 = (float)R[5];  m.m13 = (float)t.y;
    m.m2 = (float)R[6]; m.m6 = (float)R[7]; m.m10 = (float)R[8]; m.m14 = (float)t.z;
    m.m15 = 1;
    return m;
}

void axisAngle(const double R[9], double axis[3], double& angle) {
    const double tr = R[0] + R[4] + R[8];
    angle = std::acos(std::clamp((tr - 1) / 2, -1.0, 1.0));
    const double kx = R[7] - R[5], ky = R[2] - R[6], kz = R[3] - R[1];
    double l = std::sqrt(kx * kx + ky * ky + kz * kz);
    if (l > 1e-9) { axis[0] = kx / l; axis[1] = ky / l; axis[2] = kz / l; return; }
    if (angle < 1) { axis[0] = 0; axis[1] = 1; axis[2] = 0; angle = 0; return; }
    // a half turn: the axis is the column of (R + I) with the largest norm
    int best = 0;
    double bn = -1;
    for (int c = 0; c < 3; c++) {
        double v[3] = { R[c] + (c == 0), R[3 + c] + (c == 1), R[6 + c] + (c == 2) };
        const double nn = v[0] * v[0] + v[1] * v[1] + v[2] * v[2];
        if (nn > bn) { bn = nn; best = c; axis[0] = v[0]; axis[1] = v[1]; axis[2] = v[2]; }
    }
    (void)best;
    l = std::sqrt(bn);
    for (int i = 0; i < 3; i++) axis[i] /= l;
}

void rotation(const double axis[3], double angle, double R[9]) {
    const double c = std::cos(angle), s = std::sin(angle), o = 1 - c, x = axis[0], y = axis[1], z = axis[2];
    const double r[9] = { c + x * x * o, x * y * o - z * s, x * z * o + y * s, y * x * o + z * s, c + y * y * o, y * z * o - x * s,
                          z * x * o - y * s, z * y * o + x * s, c + z * z * o };
    std::copy(r, r + 9, R);
}

}  // namespace

PaperNetPtr unfoldUncached(const PaperMesh& mesh, const UnfoldOptions& opt) {
    auto netp = std::make_shared<PaperNet>();
    PaperNet& net = *netp;
    net.options = opt;
    net.thickness = opt.thickness;
    Work w;
    cleanMesh(mesh, opt, w);
    net.vertex.reserve(w.pos.size());
    for (V3 p : w.pos) net.vertex.push_back(toF(p));
    net.tri = w.tri;
    net.triSource = w.src;
    buildFaces(w, net, opt.coplanarDegrees);
    buildSeams(w, net);
    spanningTree(w, net);
    Layout L{ w, net, opt };
    L.run();
    const int nPieces = (int)L.pieces.size();

    // tabs
    std::vector<std::array<V2, 4>> tabPoly(net.seams.size());
    for (size_t i = 0; i < net.seams.size(); i++) {
        auto& s = net.seams[i];
        if (!s.cut || s.b < 0) continue;
        const int pcA = L.pieceOf[(size_t)s.a], pcB = L.pieceOf[(size_t)s.b];
        // the tab lives in a piece that holds one of the faces; prefer a's
        TabChoice c = placeTab(L, s, pcA, opt, 0.0001);
        if (!c.ok && pcB != pcA) { const TabChoice c2 = placeTab(L, s, pcB, opt, 0.0001); if (c2.ok || !c.width) c = c2; }
        if (!c.ok && !c.width) fail(fmt("no room for a glue tab on seam %g", (double)i));
        s.tabFace = c.side == 0 ? s.a : s.b;
        const int pc = L.pieceOf[(size_t)s.tabFace];
        s.tabDepth = (float)c.width;
        std::vector<V2> poly(c.poly, c.poly + 4);
        L.pieces[(size_t)pc].tabs.push_back(poly);
        L.pieces[(size_t)pc].tabSeam.push_back((int)i);
        tabPoly[i] = { poly[0], poly[1], poly[2], poly[3] };
        s.tab = { toF(poly[0]), toF(poly[1]), toF(poly[2]), toF(poly[3]) };       // piece layout coordinates for now; shifted below
    }

    // outlines, shifts, sheets
    auto state = std::make_shared<PaperNet::State>();
    state->mesh = std::make_shared<PaperMesh>(mesh);
    state->diag = w.diag;
    state->triFlat.resize(net.tri.size());
    net.pieces.resize((size_t)nPieces);
    const double tol = w.diag * 1e-7;
    std::vector<std::vector<V2>> outlineOf((size_t)nPieces);
    struct Out { std::vector<std::vector<V2>> loops; V2 lo, hi; };
    std::vector<Out> outs((size_t)nPieces);
    for (int pc = 0; pc < nPieces; pc++) {
        PieceBuild& pb = L.pieces[(size_t)pc];
        std::vector<DEdge> edges;
        for (int f : pb.faces) {
            const auto& face = net.faces[(size_t)f];
            const int m = (int)face.corners.size();
            const PlacedFace& pf = L.placed[(size_t)f];
            int i = 0;
            // start the walk at a seam change so a chain is never split by the loop's start
            std::vector<int> sid((size_t)m, -1);
            for (int k = 0; k < m; k++) {
                auto it = w.seamOfEdge.find(edgeKey(face.corners[(size_t)k], face.corners[(size_t)((k + 1) % m)]));
                if (it != w.seamOfEdge.end()) sid[(size_t)k] = it->second;
            }
            int start = 0;
            for (int k = 0; k < m; k++) if (sid[(size_t)k] != sid[(size_t)((k + m - 1) % m)] || sid[(size_t)k] < 0) { start = k; break; }
            while (i < m) {
                const int k = (start + i) % m;
                const int id = sid[(size_t)k];
                if (id >= 0 && !net.seams[(size_t)id].cut) { i++; continue; }          // a fold: inside the piece
                if (id >= 0 && net.seams[(size_t)id].tabFace == f) {
                    int j = i;
                    while (j < m && sid[(size_t)((start + j) % m)] == id) j++;
                    const auto& q = tabPoly[(size_t)id];
                    edges.push_back({ q[0], q[1] }); edges.push_back({ q[1], q[2] }); edges.push_back({ q[2], q[3] });
                    i = j;
                    continue;
                }
                edges.push_back({ pf.corners[(size_t)k], pf.corners[(size_t)((k + 1) % m)] });
                i++;
            }
        }
        Out& out = outs[(size_t)pc];
        out.loops = chainLoops(edges, tol);
        out.lo = { 1e300, 1e300 };
        out.hi = { -1e300, -1e300 };
        for (auto& lp : out.loops)
            for (V2 p : lp) { out.lo = { std::min(out.lo.x, p.x), std::min(out.lo.y, p.y) }; out.hi = { std::max(out.hi.x, p.x), std::max(out.hi.y, p.y) }; }
    }

    // pack: shelves of pieces left to right, tallest first
    std::vector<int> order((size_t)nPieces);
    std::iota(order.begin(), order.end(), 0);
    auto sizeOf = [&](int p) { return outs[(size_t)p].hi - outs[(size_t)p].lo; };
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return sizeOf(a).y > sizeOf(b).y; });
    double totalArea = 0;
    for (int p = 0; p < nPieces; p++) totalArea += (sizeOf(p).x + opt.pieceGap) * (sizeOf(p).y + opt.pieceGap);
    double maxW = opt.deskWidth > 0 ? opt.deskWidth : std::max(std::sqrt(totalArea * 1.5), sizeOf(order[0]).x);
    for (int p = 0; p < nPieces; p++) maxW = std::max(maxW, sizeOf(p).x);
    std::vector<V2> deskPos((size_t)nPieces);
    double x = 0, y = 0, rowH = 0, usedW = 0;
    for (int p : order) {
        const V2 sz = sizeOf(p);
        if (x > 0 && x + sz.x > maxW) { x = 0; y += rowH + opt.pieceGap; rowH = 0; }
        deskPos[(size_t)p] = { x, y };
        x += sz.x + opt.pieceGap;
        rowH = std::max(rowH, sz.y);
        usedW = std::max(usedW, x - opt.pieceGap);
    }
    const double usedH = y + rowH;
    for (auto& d : deskPos) d = d - V2{ usedW / 2, usedH / 2 };        // centre the layout on the origin

    state->piece.resize((size_t)nPieces);
    net.depthMax = 1;
    // depths
    std::vector<int> depth(net.faces.size(), 0);
    for (int pc = 0; pc < nPieces; pc++) for (int f : L.pieces[(size_t)pc].faces) {
        const int ps = net.faces[(size_t)f].parentSeam;
        if (ps < 0) depth[(size_t)f] = 0;
    }
    for (int pc = 0; pc < nPieces; pc++) {
        // faces were committed parent first, so one pass in order fixes the depths
        for (int f : L.pieces[(size_t)pc].faces) {
            const int ps = net.faces[(size_t)f].parentSeam;
            if (ps >= 0) {
                const auto& sm = net.seams[(size_t)ps];
                depth[(size_t)f] = depth[(size_t)(sm.a == f ? sm.b : sm.a)] + 1;
            }
            net.faces[(size_t)f].depth = depth[(size_t)f];
            net.depthMax = std::max(net.depthMax, depth[(size_t)f] + 1);
        }
    }
    state->depthMax = net.depthMax;

    for (int pc = 0; pc < nPieces; pc++) {
        PaperNet::Piece& piece = net.pieces[(size_t)pc];
        PieceBuild& pb = L.pieces[(size_t)pc];
        Out& out = outs[(size_t)pc];
        piece.faces = pb.faces;
        piece.root = pb.faces.front();
        piece.size = toF(out.hi - out.lo);
        piece.offset = toF(deskPos[(size_t)pc]);
        const V2 sh = out.lo;                                  // sheet = layout - sh
        auto sheet = std::make_shared<Sheet>();
        sheet->thickness = opt.thickness;
        sheet->gap = 0.02f * opt.thickness;                      // layers pressed together: a hinge sits 0.55 t off the mid-plane, not t, so the model closes tighter
        // the outline (largest loop) and any holes
        size_t big = 0;
        for (size_t k = 1; k < out.loops.size(); k++) if (std::fabs(polyArea2(out.loops[k])) > std::fabs(polyArea2(out.loops[big]))) big = k;
        for (size_t k = 0; k < out.loops.size(); k++) {
            std::vector<V2> lp = dropCollinear(out.loops[k], tol * 10);
            std::vector<Vector2> pts;
            for (V2 p : lp) pts.push_back(toF(p - sh));
            if (k == big) sheet->outline = pts; else sheet->holes.push_back(pts);
        }
        // faces' flat corners and triangles in sheet coordinates
        for (int f : pb.faces) {
            auto& face = net.faces[(size_t)f];
            for (V2 p : L.placed[(size_t)f].corners) face.flat.push_back(toF(p - sh));
            for (size_t k = 0; k < face.triangles.size(); k++) {
                const Tri2& tr = L.placed[(size_t)f].tris[k];
                state->triFlat[(size_t)face.triangles[k]] = { toF(tr.p[0] - sh), toF(tr.p[1] - sh), toF(tr.p[2] - sh) };
            }
        }
        // folds: the tree seams, then the tabs
        for (size_t i = 0; i < net.seams.size(); i++) {
            auto& s = net.seams[i];
            if (s.cut) continue;
            if (L.pieceOf[(size_t)s.a] != pc) continue;
            const V2 a = L.placed[(size_t)s.a].corners[(size_t)(std::find(net.faces[(size_t)s.a].corners.begin(), net.faces[(size_t)s.a].corners.end(), s.run.front()) - net.faces[(size_t)s.a].corners.begin())];
            const V2 b = L.placed[(size_t)s.a].corners[(size_t)(std::find(net.faces[(size_t)s.a].corners.begin(), net.faces[(size_t)s.a].corners.end(), s.run.back()) - net.faces[(size_t)s.a].corners.begin())];
            Sheet::Fold fo;
            fo.a = toF(a - sh); fo.b = toF(b - sh);
            fo.angle = 0;
            fo.crease = s.angle < 0 ? Sheet::Crease::Mountain : Sheet::Crease::Valley;
            sheet->folds.push_back(fo);
            s.fold = (int)sheet->folds.size() - 1;
            const int dpt = std::max(depth[(size_t)s.a], depth[(size_t)s.b]);
            state->folds.push_back({ pc, s.fold, s.angle, dpt });
        }
        for (size_t k = 0; k < pb.tabSeam.size(); k++) {
            auto& s = net.seams[(size_t)pb.tabSeam[k]];
            Sheet::Fold fo;
            fo.a = toF(toV(s.tab[0]) - sh); fo.b = toF(toV(s.tab[3]) - sh);
            const double sg = s.angle > 0 ? 1 : -1;
            const double dd = std::atan((1.6 * opt.thickness + 0.0002) / std::max(1e-4, (double)s.tabDepth)) * 180 / kPi;
            const double full = sg * (std::fabs(s.angle) + dd);
            fo.crease = full < 0 ? Sheet::Crease::Mountain : Sheet::Crease::Valley;
            sheet->folds.push_back(fo);
            s.tabFold = (int)sheet->folds.size() - 1;
            for (auto& q : s.tab) q = toF(toV(q) - sh);
            state->folds.push_back({ pc, s.tabFold, full, depth[(size_t)s.tabFace] + 1 });
            net.depthMax = std::max(net.depthMax, depth[(size_t)s.tabFace] + 2);
        }
        sheet->invalidate();
        const int panels = sheet->panelCount();
        if (panels != (int)pb.faces.size() + (int)pb.tabSeam.size())
            fail(fmt("a piece has %g panels, expected %g (faces and tabs): the outline and the folds disagree", panels, (double)(pb.faces.size() + pb.tabSeam.size())));
        for (int f : pb.faces) {
            auto& face = net.faces[(size_t)f];
            const V2 c = (toV(face.flat[0]) + toV(face.flat[1]) + toV(face.flat[2])) * (1.0 / 3);
            // a point inside the face: the centroid of its first triangle
            const auto& tf = state->triFlat[(size_t)face.triangles[0]];
            const V2 q = (toV(tf[0]) + toV(tf[1]) + toV(tf[2])) * (1.0 / 3);
            (void)c;
            face.panel = sheet->panelAt(toF(q));
            if (face.panel < 0) fail("a face's panel was not found in its sheet");
        }
        for (int sid : pb.tabSeam) {
            auto& s = net.seams[(size_t)sid];
            const V2 q = (toV(s.tab[0]) + toV(s.tab[1]) + toV(s.tab[2]) + toV(s.tab[3])) * 0.25;
            s.tabPanel = sheet->panelAt(toF(q));
        }
        sheet->root = net.faces[(size_t)piece.root].panel;
        // the look
        sheet->paper({ 255, 255, 255, 255 }, opt.backColor, 1.0f);
        sheet->edgeColor = opt.edgeColor;
        sheet->lightLayers = false;
        sheet->contactShadow = 0;
        sheet->front.vertexTranslucency = sheet->back.vertexTranslucency = false;
        sheet->ink.folds = opt.ink;
        sheet->ink.width = 1.4f;
        sheet->ink.color = { 70, 62, 72, 200 };
        sheet->printMin = { 0, 0 };
        sheet->printMax = toF(out.hi - out.lo);
        // the print
        auto pd = std::make_shared<PrintData>();
        const double pw = std::max(out.hi.x - out.lo.x, 1e-4), ph = std::max(out.hi.y - out.lo.y, 1e-4);
        pd->ppm = 2048.0 / std::max(pw, ph);
        pd->w = std::max(1, (int)std::ceil(pw * pd->ppm));
        pd->h = std::max(1, (int)std::ceil(ph * pd->ppm));
        pd->tabColor = opt.tabColor;
        pd->background = opt.tabColor;
        pd->mesh = state->mesh;
        pd->srcVert = w.srcVert;
        pd->src = w.src;
        for (int t = 0; t < (int)w.tri.size(); t++) pd->triNormal.push_back(norm(triNormal(w, t)));
        for (int f : pb.faces)
            for (int t : net.faces[(size_t)f].triangles) {
                PrintData::PTri pt;
                for (int k = 0; k < 3; k++) pt.p[k] = toV(state->triFlat[(size_t)t][(size_t)k]);
                pt.tri = t;
                pd->tris.push_back(pt);
            }
        for (int sid : pb.tabSeam) {
            const auto& tb = net.seams[(size_t)sid].tab;
            pd->tabs.push_back({ toV(tb[0]), toV(tb[1]), toV(tb[2]), toV(tb[3]) });
        }
        auto tex = std::make_shared<DynamicTexture>();
        tex->every = 1 << 30;
        tex->make = [pd](int) { return makePrint(*pd); };
        sheet->front.dynamicMap = tex;
        sheet->front.normalTile = { (float)(pw / 0.1), (float)(ph / 0.1) };
        piece.sheet = sheet;
        // the pose constants: the root panel's frame
        PaperNet::State::Piece& sp = state->piece[(size_t)pc];
        for (auto& fo : sheet->folds) fo.angle = 0;
        const Matrix rm = sheet->panelMatrix(sheet->root);
        sp.m = { rm.m12, rm.m13, rm.m14 };
        sp.rootPanel = sheet->root;
        const auto& rf = w.frame[(size_t)piece.root];
        const double R[9] = { rf.e1.x, rf.n.x, rf.e2.x, rf.e1.y, rf.n.y, rf.e2.y, rf.e1.z, rf.n.z, rf.e2.z };
        std::copy(R, R + 9, sp.R1);
        axisAngle(sp.R1, sp.axis, sp.angle);
        sp.t1 = rf.e1 * sh.x + rf.e2 * sh.y + rf.n * rf.d;      // the model point of the sheet's (u, h, v) = (0, 0, 0)
        sp.dpack = { deskPos[(size_t)pc].x, 0, deskPos[(size_t)pc].y };
    }
    state->matrix.assign((size_t)nPieces, MatrixIdentity());
    net.state = state;
    net.pose(net.assemble);
    return netp;
}

}  // namespace g3d
}  // namespace rmtn

// ------------------------------------------------------------------ pose and queries
namespace rmtn {
namespace g3d {

namespace {
V3 applyM(const Matrix& m, V3 p) {
    return { m.m0 * p.x + m.m4 * p.y + m.m8 * p.z + m.m12, m.m1 * p.x + m.m5 * p.y + m.m9 * p.z + m.m13, m.m2 * p.x + m.m6 * p.y + m.m10 * p.z + m.m14 };
}
V3 applyR(const Matrix& m, V3 p) {
    return { m.m0 * p.x + m.m4 * p.y + m.m8 * p.z, m.m1 * p.x + m.m5 * p.y + m.m9 * p.z, m.m2 * p.x + m.m6 * p.y + m.m10 * p.z };
}
}  // namespace

void PaperNet::pose(float sf) {
    State& st = *state;
    const double s = std::clamp((double)sf, 0.0, 1.0);
    const double stag = std::clamp((double)options.stagger, 0.0, 0.9);
    const double dmax = std::max(1, depthMax);
    for (const State::Fold& f : st.folds) {
        double p = s;
        if (stag > 0) p = smooth01((s - stag * (dmax - f.depth) / dmax) / (1 - stag));
        pieces[(size_t)f.piece].sheet->fold(f.fold).angle = (float)(f.full * p);
    }
    for (size_t pc = 0; pc < pieces.size(); pc++) {
        Sheet& sheet = *pieces[pc].sheet;
        const State::Piece& sp = st.piece[pc];
        double R[9];
        rotation(sp.axis, sp.angle * s, R);
        const V3 x0 = toV(sp.m);
        const V3 P0 = x0 + sp.dpack, P1 = sp.t1;
        V3 P = P0 + (P1 - P0) * s;
        auto G = [&](V3 x) {
            const V3 d = x - x0;
            return V3{ P.x + R[0] * d.x + R[1] * d.y + R[2] * d.z, P.y + R[3] * d.x + R[4] * d.y + R[5] * d.z, P.z + R[6] * d.x + R[7] * d.y + R[8] * d.z };
        };
        if (options.floorAtZero) {
            const std::vector<Matrix> pm = sheet.panelMatrices();
            double minY = 1e300;
            for (int f : pieces[pc].faces) {
                const Face& face = faces[(size_t)f];
                for (Vector2 c : face.flat) minY = std::min(minY, G(applyM(pm[(size_t)face.panel], { c.x, 0, c.y })).y);
            }
            if (minY < 0) P.y -= minY;
        }
        const V3 t{ P.x - (R[0] * x0.x + R[1] * x0.y + R[2] * x0.z), P.y - (R[3] * x0.x + R[4] * x0.y + R[5] * x0.z), P.z - (R[6] * x0.x + R[7] * x0.y + R[8] * x0.z) };
        st.matrix[pc] = toMatrix(R, t);
        if (options.ink) sheet.ink.color.a = (unsigned char)std::lround(200 * (1 - smooth01(s * 1.7)));
    }
}

Matrix PaperNet::pieceMatrix(int piece) const { return state->matrix.at((size_t)piece); }

Vector3 PaperNet::corner(int face, int k) {
    const Face& f = faces.at((size_t)face);
    const Vector2 c = f.flat.at((size_t)k);
    Sheet& sheet = *pieces[(size_t)f.piece].sheet;
    const V3 p = applyM(sheet.panelMatrix(f.panel), { c.x, 0, c.y });
    return toF(applyM(state->matrix[(size_t)f.piece], p));
}

Vector3 PaperNet::faceNormal(int face) {
    const Face& f = faces.at((size_t)face);
    Sheet& sheet = *pieces[(size_t)f.piece].sheet;
    return toF(norm(applyR(state->matrix[(size_t)f.piece], applyR(sheet.panelMatrix(f.panel), { 0, 1, 0 }))));
}

float PaperNet::closingError() {
    std::map<int, std::vector<V3>> at;
    for (size_t f = 0; f < faces.size(); f++)
        for (size_t k = 0; k < faces[f].corners.size(); k++) at[faces[f].corners[k]].push_back(toV(corner((int)f, (int)k)));
    double worst = 0;
    for (auto& kv : at)
        for (size_t i = 0; i < kv.second.size(); i++)
            for (size_t j = i + 1; j < kv.second.size(); j++) worst = std::max(worst, len(kv.second[i] - kv.second[j]));
    return (float)worst;
}

float PaperNet::tabClosure(int seam) {
    const Seam& s = seams.at((size_t)seam);
    if (s.tabFace < 0) return 0;
    const int other = s.tabFace == s.a ? s.b : s.a;
    const Face& tf = faces[(size_t)s.tabFace];
    Sheet& sheet = *pieces[(size_t)tf.piece].sheet;
    const Matrix pm = sheet.panelMatrix(s.tabPanel);
    const std::vector<Vector2> ends{ s.tab[0], s.tab[3] };
    const bool fwd = s.tabFace == s.a;
    const int ids[2] = { fwd ? s.run.front() : s.run.back(), fwd ? s.run.back() : s.run.front() };
    double worst = 0;
    for (int e = 0; e < 2; e++) {
        const V3 p = applyM(state->matrix[(size_t)tf.piece], applyM(pm, { ends[(size_t)e].x, 0, ends[(size_t)e].y }));
        const Face& of = faces[(size_t)other];
        for (size_t k = 0; k < of.corners.size(); k++)
            if (of.corners[k] == ids[e]) worst = std::max(worst, len(p - toV(corner(other, (int)k))));
    }
    return (float)worst;
}

std::vector<Vector2> PaperNet::flatTriangles(int face) const {
    const Face& f = faces.at((size_t)face);
    const Vector2 o = pieces[(size_t)f.piece].offset;
    std::vector<Vector2> out;
    for (int t : f.triangles)
        for (int k = 0; k < 3; k++) out.push_back({ state->triFlat[(size_t)t][(size_t)k].x + o.x, state->triFlat[(size_t)t][(size_t)k].y + o.y });
    return out;
}

std::vector<Vector2> PaperNet::flatTab(int seam) const {
    const Seam& s = seams.at((size_t)seam);
    if (s.tabFace < 0) return {};
    const Vector2 o = pieces[(size_t)faces[(size_t)s.tabFace].piece].offset;
    std::vector<Vector2> out;
    for (Vector2 p : s.tab) out.push_back({ p.x + o.x, p.y + o.y });
    return out;
}

int PaperNet::cutCount() const { int n = 0; for (const Seam& s : seams) n += s.cut && s.b >= 0; return n; }
int PaperNet::tabCount() const { int n = 0; for (const Seam& s : seams) n += s.tabFace >= 0; return n; }

// ------------------------------------------------------------------ test hooks for the clash detector
PaperClash paperClash(const Vector2 a[3], const Vector2 b[3]) {
    Tri2 ta, tb;
    for (int i = 0; i < 3; i++) { ta.p[i] = { a[i].x, a[i].y }; tb.p[i] = { b[i].x, b[i].y }; }
    const double eps = 1e-9, epsC = 1e-7;
    if (triOverlap(ta, tb, eps)) return PaperClash::Overlap;
    int shared = 0;
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) shared += len(ta.p[i] - tb.p[j]) <= epsC;
    if (shared == 1) return PaperClash::CornerTouch;
    if (shared >= 2) return PaperClash::None;                          // a whole edge in common: neighbours, not a clash
    for (int s = 0; s < 2; s++) {
        const Tri2& P = s ? tb : ta;
        const Tri2& Q = s ? ta : tb;
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 3; j++) {
                double u;
                if (distPointSeg(P.p[i], Q.p[j], Q.p[(j + 1) % 3], &u) < epsC && len(P.p[i] - Q.p[j]) > epsC && len(P.p[i] - Q.p[(j + 1) % 3]) > epsC) return PaperClash::CornerOnEdge;
            }
    }
    return PaperClash::None;
}

int layoutOverlaps(const PaperMesh& mesh, const UnfoldOptions& opt) {
    PaperNet net;
    net.options = opt;
    Work w;
    cleanMesh(mesh, opt, w);
    buildFaces(w, net, opt.coplanarDegrees);
    buildSeams(w, net);
    spanningTree(w, net);
    Layout L{ w, net, opt };
    L.run();
    int count = 0;
    for (const auto& pc : L.pieces)
        for (size_t i = 0; i < pc.faces.size(); i++)
            for (size_t j = i + 1; j < pc.faces.size(); j++) {
                bool hit = false;
                for (const Tri2& a : L.placed[(size_t)pc.faces[i]].tris)
                    for (const Tri2& b : L.placed[(size_t)pc.faces[j]].tris) hit = hit || triOverlap(a, b, L.eps);
                count += hit;
            }
    return count;
}

// ------------------------------------------------------------------ the cache and the scene
PaperNetPtr unfoldUncached(const PaperMesh& mesh, const UnfoldOptions& opt);

namespace {
struct Hasher {
    uint64_t h = 1469598103934665603ULL;
    void bytes(const void* p, size_t n) { const unsigned char* c = (const unsigned char*)p; for (size_t i = 0; i < n; i++) { h ^= c[i]; h *= 1099511628211ULL; } }
    template <class T> void pod(const T& v) { bytes(&v, sizeof v); }
};
uint64_t keyOf(const PaperMesh& m, const UnfoldOptions& o) {
    Hasher k;
    k.bytes(m.position.data(), m.position.size() * sizeof(Vector3));
    k.bytes(m.index.data(), m.index.size() * sizeof(int));
    k.bytes(m.uv.data(), m.uv.size() * sizeof(Vector2));
    k.bytes(m.color.data(), m.color.size() * sizeof(Color));
    k.bytes(m.triColor.data(), m.triColor.size() * sizeof(Color));
    k.bytes(m.texture.data(), m.texture.size());
    k.pod(m.baseColor);
    k.pod((int)(bool)m.shader);
    if (m.shader) k.pod((uint64_t)m.shader.target_type().hash_code());
    k.pod(o.scale); k.pod(o.tabWidth); k.pod(o.coplanarDegrees); k.pod(o.thickness); k.pod(o.pieceGap); k.pod(o.deskWidth); k.pod(o.maxTriangles);
    k.pod(o.splitOverlaps); k.pod(o.tabColor); k.pod(o.backColor); k.pod(o.edgeColor); k.pod(o.ink); k.pod(o.stagger); k.pod(o.floorAtZero); k.pod(o.rootUp);
    return k.h;
}
PaperNetPtr cloneNet(const PaperNet& src) {
    auto n = std::make_shared<PaperNet>(src);
    n->state = std::make_shared<PaperNet::State>(*src.state);
    for (auto& p : n->pieces) p.sheet = std::make_shared<Sheet>(*p.sheet);
    return n;
}
}  // namespace

PaperNetPtr unfold(const PaperMesh& mesh, const UnfoldOptions& options) {
    static std::mutex lock;
    static std::map<uint64_t, PaperNetPtr> cache;
    const uint64_t key = keyOf(mesh, options);
    {
        std::lock_guard<std::mutex> g(lock);
        auto it = cache.find(key);
        if (it != cache.end()) return cloneNet(*it->second);
    }
    PaperNetPtr built = unfoldUncached(mesh, options);
    {
        std::lock_guard<std::mutex> g(lock);
        if (cache.size() > 12) cache.clear();
        cache[key] = built;
    }
    return cloneNet(*built);
}

Object3D* addPaperNet(Object3D& parent, PaperNetPtr net) {
    if (!net) throw std::invalid_argument("PaperNet: addPaperNet needs a net");
    net->pose(net->assemble);
    Object3D* g = parent.add();
    g->name = "paper-net";
    auto objs = std::make_shared<std::vector<Object3D*>>();
    for (auto& p : net->pieces) objs->push_back(addSheet(*g, p.sheet));
    auto apply = [net, objs] {
        for (size_t i = 0; i < objs->size(); i++) {
            const Matrix m = net->pieceMatrix((int)i);
            (*objs)[i]->position = { m.m12, m.m13, m.m14 };
            (*objs)[i]->rotation = eulerOfMatrix(m);
        }
    };
    apply();
    g->up = [net, apply](int t, Object3D&) {
        if (net->up) net->up(t, *net);
        net->pose(net->assemble);
        apply();
    };
    return g;
}

Object3D* addPaperNet(Scene& scene, PaperNetPtr net) {
    Object3D* o = scene.add();
    addPaperNet(*o, std::move(net));
    return o;
}

}  // namespace g3d
}  // namespace rmtn

// ------------------------------------------------------------------ the papercraft look
namespace rmtn {
namespace g3d {

namespace {

uint64_t mix64(uint64_t z) {
    z += 0x9e3779b97f4a7c15ULL;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}
// A deterministic number in [-1, 1) from a seed and up to three indices.
double hash11(unsigned seed, uint64_t a, uint64_t b = 0, uint64_t c = 0) {
    const uint64_t h = mix64(mix64(mix64(seed * 0x9e3779b1ULL + a) + b) + c);
    return (double)(h >> 11) / 9007199254740992.0 * 2 - 1;
}

struct LookOut {
    PaperLookData& d;
    void vert(V3 p, V3 n, V2 uv, Color c) {
        d.position.push_back((float)p.x); d.position.push_back((float)p.y); d.position.push_back((float)p.z);
        d.normal.push_back((float)n.x); d.normal.push_back((float)n.y); d.normal.push_back((float)n.z);
        d.uv.push_back((float)uv.x); d.uv.push_back((float)uv.y);
        d.color.push_back(c.r); d.color.push_back(c.g); d.color.push_back(c.b); d.color.push_back(255);
    }
    void tri(V3 a, V3 b, V3 c, V2 ua, V2 ub, V2 uc, Color col, bool flat = true) {
        V3 n = norm(cross(b - a, c - a));
        (void)flat;
        vert(a, n, ua, col); vert(b, n, ub, col); vert(c, n, uc, col);
    }
};

}  // namespace

PaperLookData papercraftLookData(const PaperMesh& mesh, const PaperLook& look) {
    PaperLookData out;
    UnfoldOptions uo;
    uo.scale = look.scale;
    uo.maxTriangles = 200000;
    Work w;
    cleanMesh(mesh, uo, w, false);
    PaperNet net;
    buildFaces(w, net, look.coplanarDegrees);
    Image tex{};
    bool haveTex = false;
    if (!mesh.texture.empty() && mesh.uv.size() == mesh.position.size()) {
        tex = LoadImage(mesh.texture.c_str());
        if (tex.data) { ImageFormat(&tex, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8); haveTex = true; }
    }
    LookOut lo{ out };
    out.faceCount = (int)net.faces.size();
    const double sc = look.scale;
    const double gap = std::max(look.gap, look.tabs ? 0.0006f : 0.0f);
    // per face: the height function, then its triangles subdivided to about `cell`
    struct FaceFn {
        V3 c, e1, e2, n;
        double R = 1, j = 0, tilt = 0, bend = 0, shrink = 1;
        V3 axis;
        V3 at(V3 p) const {                  // the surface point for a flat point p of the face
            V3 q = c + (p - c) * shrink;
            const V3 d = q - c;
            const double sx = std::clamp(dot(d, e1) / R, -1.5, 1.5), sy = std::clamp(dot(d, e2) / R, -1.5, 1.5);
            const double h = j + tilt * dot(d, axis) + bend * sx * sy;
            return q + n * h;
        }
    };
    std::vector<FaceFn> fn(net.faces.size());
    for (size_t f = 0; f < net.faces.size(); f++) {
        const auto& face = net.faces[f];
        FaceFn& F = fn[f];
        F.n = w.faceN[f];
        V3 c{};
        double area = 0;
        for (int t : face.triangles) {
            const auto& T = w.tri[(size_t)t];
            const double a = len(triNormal(w, t)) / 2;
            c = c + (w.pos[(size_t)T[0]] + w.pos[(size_t)T[1]] + w.pos[(size_t)T[2]]) * (a / 3);
            area += a;
        }
        F.c = c * (1 / std::max(area, 1e-18));
        F.e1 = w.frame[f].e1; F.e2 = w.frame[f].e2;
        for (int v : face.corners) F.R = std::max(F.R * 0 + len(w.pos[(size_t)v] - F.c), f == 0 ? 0.0 : F.R);
        double R = 1e-9;
        for (int v : face.corners) R = std::max(R, len(w.pos[(size_t)v] - F.c));
        F.R = R;
        const double ang = (hash11(look.seed, f, 1) + 1) * kPi;
        F.axis = F.e1 * std::cos(ang) + F.e2 * std::sin(ang);
        F.j = hash11(look.seed, f, 2) * look.jitter;
        F.tilt = (hash11(look.seed, f, 3) * 0.5 + 0.5) * look.tilt * kPi / 180;
        F.bend = hash11(look.seed, f, 4) * look.bend * (face.corners.size() >= 4 ? 1.0 : 0.0);
        const double inr = std::sqrt(area / kPi);
        F.shrink = gap > 0 ? std::max(0.2, 1 - gap / std::max(inr, 1e-6)) : 1;
    }
    const double cell = 0.0015;                                  // printed detail is sampled per sub-triangle of about 1.5 mm
    auto faceColour = [&](int t, double b0, double b1, double b2) {
        return colourOf(mesh, haveTex ? &tex : nullptr, w.src[(size_t)t], w.srcVert[(size_t)t], norm(triNormal(w, t)), b0, b1, b2);
    };
    auto uvOf = [&](const FaceFn& F, V3 p) { return V2{ dot(p, F.e1) / 0.1, dot(p, F.e2) / 0.1 }; };
    for (size_t f = 0; f < net.faces.size(); f++) {
        const FaceFn& F = fn[f];
        for (int t : net.faces[f].triangles) {
            const auto& T = w.tri[(size_t)t];
            const V3 a = w.pos[(size_t)T[0]], b = w.pos[(size_t)T[1]], c = w.pos[(size_t)T[2]];
            const double edge = std::max({ len(b - a), len(c - b), len(a - c) });
            const bool detailed = mesh.shader || haveTex || mesh.color.size() == mesh.position.size();
            int k = (int)std::ceil(edge / cell);
            k = std::clamp(k, 1, (detailed ? 64 : look.bend > 0 ? 12 : 1));
            if (mesh.position.size() > 20000) k = 1;
            auto P = [&](int i, int j2) { return a * ((double)(k - i - j2) / k) + b * ((double)i / k) + c * ((double)j2 / k); };
            auto emit = [&](int i0, int j0, int i1, int j1, int i2, int j2) {
                const V3 p0 = P(i0, j0), p1 = P(i1, j1), p2 = P(i2, j2);
                const double bb0 = 1.0 / 3, bb1 = 1.0 / 3, bb2 = 1.0 / 3;
                const double sa = (double)(k * 3 - (i0 + i1 + i2) - (j0 + j1 + j2)) / (3.0 * k), sb = (double)(i0 + i1 + i2) / (3.0 * k), sc2 = (double)(j0 + j1 + j2) / (3.0 * k);
                (void)bb0; (void)bb1; (void)bb2;
                const Color col = faceColour(t, sa, sb, sc2);
                const V3 q0 = F.at(p0), q1 = F.at(p1), q2 = F.at(p2);
                lo.tri(q0, q1, q2, uvOf(F, p0), uvOf(F, p1), uvOf(F, p2), col);
            };
            for (int i = 0; i < k; i++)
                for (int j = 0; j < k - i; j++) {
                    emit(i, j, i + 1, j, i, j + 1);
                    if (i + j < k - 1) emit(i + 1, j, i + 1, j + 1, i, j + 1);
                }
        }
    }
    // seams: ink along every outline edge of every face, on the face's own side, a little above it
    const double inkLift = std::max(0.00012, look.jitter * 0.6) * 1.0;
    for (size_t f = 0; f < net.faces.size(); f++) {
        const FaceFn& F = fn[f];
        const auto& loop = net.faces[f].corners;
        const int m = (int)loop.size();
        for (int i = 0; i < m; i++) {
            const int va = loop[(size_t)i], vb = loop[(size_t)((i + 1) % m)];
            const V3 a = w.pos[(size_t)va], b = w.pos[(size_t)vb];
            const V3 d = norm(b - a);
            const V3 inward = norm(cross(F.n, d));            // into the face (counter-clockwise from outside)
            if (len(b - a) < 1e-9) continue;
            const uint64_t ek = edgeKey(va, vb);
            const double w0 = look.seamWidth * (1 + 0.35 * hash11(look.seed, ek, 7, 0)) / 2, w1 = look.seamWidth * (1 + 0.35 * hash11(look.seed, ek, 7, 1)) / 2;
            const V3 a2 = a + inward * w0, b2 = b + inward * w1;
            const Color base = faceColour(w.faceOfTri[(size_t)net.faces[f].triangles[0]] >= 0 ? net.faces[f].triangles[0] : 0, 1.0 / 3, 1.0 / 3, 1.0 / 3);
            const Color ink = mixc(base, look.seamColor, look.seamStrength);
            const V3 up = F.n * inkLift;
            const V3 A = F.at(a) + up, B = F.at(b) + up, A2 = F.at(a2) + up, B2 = F.at(b2) + up;
            lo.tri(A, B, B2, uvOf(F, a), uvOf(F, b), uvOf(F, b2), ink);
            lo.tri(A, B2, A2, uvOf(F, a), uvOf(F, b2), uvOf(F, a2), ink);
            out.seamSegments++;
        }
    }
    // tabs: a small flap along each cut seam of a spanning tree, lying just inside the neighbouring face
    if (look.tabs) {
        try {
            buildSeams(w, net);
            spanningTree(w, net);
            for (const auto& s : net.seams) {
                if (!s.cut || s.b < 0) continue;
                const int X = s.b;                                   // the flap hangs inside face b, from the seam
                const FaceFn& F = fn[(size_t)X];
                for (size_t k = 0; k + 1 < s.run.size(); k++) {
                    const V3 a = w.pos[(size_t)s.run[k]], b = w.pos[(size_t)s.run[k + 1]];
                    const V3 d = norm(b - a);
                    const V3 inward = norm(cross(F.n, d * -1.0));     // into face b: its outline runs the other way
                    const double depth = look.tabWidth;
                    const V3 off = F.n * -0.0002;
                    const V3 a2 = a + inward * depth + d * (depth * 0.5), b2 = b + inward * depth - d * (depth * 0.5);
                    const V3 A = F.at(a) + off, B = F.at(b) + off, A2 = F.at(a2) + off, B2 = F.at(b2) + off;
                    lo.tri(A, B, B2, uvOf(F, a), uvOf(F, b), uvOf(F, b2), look.tabColor);
                    lo.tri(A, B2, A2, uvOf(F, a), uvOf(F, b2), uvOf(F, a2), look.tabColor);
                }
                out.tabCount++;
            }
        } catch (const std::invalid_argument&) { /* an odd mesh: no tabs */ }
    }
    if (haveTex) UnloadImage(tex);
    return out;
}

GeometryPtr papercraftLook(const PaperMesh& mesh, const PaperLook& look) {
    // Scripts rebuild their scene every frame: the same mesh and look share one geometry (built and uploaded once).
    static std::mutex lock;
    static std::map<uint64_t, GeometryPtr> cache;
    Hasher k;
    k.pod(keyOf(mesh, UnfoldOptions{}));
    k.pod(look.seed); k.pod(look.coplanarDegrees); k.pod(look.seamWidth); k.pod(look.seamColor); k.pod(look.seamStrength); k.pod(look.jitter);
    k.pod(look.tilt); k.pod(look.bend); k.pod(look.gap); k.pod(look.tabs); k.pod(look.tabWidth); k.pod(look.tabColor); k.pod(look.thickness);
    k.pod(look.scale); k.pod(look.flatShaded);
    {
        std::lock_guard<std::mutex> g(lock);
        auto it = cache.find(k.h);
        if (it != cache.end()) return it->second;
    }
    auto m = std::make_shared<PaperMesh>(mesh);
    auto geo = std::make_shared<Geometry>([m, look] {
        const PaperLookData d = papercraftLookData(*m, look);
        Mesh out{};
        out.vertexCount = (int)(d.position.size() / 3);
        out.triangleCount = out.vertexCount / 3;
        out.vertices = (float*)MemAlloc((unsigned)(d.position.size() * sizeof(float)));
        out.normals = (float*)MemAlloc((unsigned)(d.normal.size() * sizeof(float)));
        out.texcoords = (float*)MemAlloc((unsigned)(d.uv.size() * sizeof(float)));
        out.colors = (unsigned char*)MemAlloc((unsigned)d.color.size());
        std::copy(d.position.begin(), d.position.end(), out.vertices);
        std::copy(d.normal.begin(), d.normal.end(), out.normals);
        std::copy(d.uv.begin(), d.uv.end(), out.texcoords);
        std::copy(d.color.begin(), d.color.end(), out.colors);
        UploadMesh(&out, false);
        return out;
    });
    std::lock_guard<std::mutex> g(lock);
    if (cache.size() > 12) cache.clear();
    cache[k.h] = geo;
    return geo;
}

Material papercraftMaterial(const PaperLook& look) {
    Material m = paperMaterial({ 255, 255, 255, 255 }, look.thickness);
    m.vertexTranslucency = false;
    m.doubleSided = look.gap > 0 || look.tabs;
    return m;
}

Object3D* addPapercraftMesh(Object3D& parent, const PaperMesh& mesh, const PaperLook& look) {
    return parent.add(papercraftLook(mesh, look), papercraftMaterial(look));
}
Object3D* addPapercraftMesh(Scene& scene, const PaperMesh& mesh, const PaperLook& look) {
    return scene.add(papercraftLook(mesh, look), papercraftMaterial(look));
}

}  // namespace g3d
}  // namespace rmtn
