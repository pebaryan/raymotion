// planet_street.cpp -- planet:: S5 of 0.16: the street. The CPU side: one data tile of OpenStreetMap vector tiles turned
// into buildings, roads, water, trees and lamps in the tile's own metric frame, and the ground under the city (water carved
// into the DEM, the DEM tapered at the data's edge, the paint of the ground). No GL here: the layer is planet_street_layer.cpp.
// See include/rmtn/planet_street.hpp and docs/planet.md ("S5").
#include "rmtn/planet_street.hpp"
#include "rmtn/timeline.hpp"
#include <earcut/earcut.hpp>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <map>
#include <set>
#include <unordered_map>

namespace rmtn {
namespace planet {
namespace street {

namespace {
constexpr double DEG = kPi / 180, RAD = 180 / kPi;
int g_break = 0;

double sq(double x) { return x * x; }
double smooth01(double a, double b, double x) { const double t = std::clamp((x - a) / (b - a), 0.0, 1.0); return t * t * (3 - 2 * t); }
uint64_t mix64(uint64_t x) { return h64(x); }
double unit(uint64_t h) { return (double)(mix64(h) >> 11) * (1.0 / 9007199254740992.0); }

// ---------------------------------------------------------------- the procedural suburb outside the data
// Past the archive's edge there is nothing to build, and a square of city on plain fields reads as a cut-out. So the city is continued
// by rule: a grid of 80 m blocks (tile units, so the same block is the same in every tile), each a 4 x 4 lot grid of low houses
// with a garden, streets between. Density falls with the distance from the data, wobbled by noise so the boundary is irregular.
// Nothing here is mapped: it is labelled procedural in the docs and in TileModel::procedural.
namespace sub {
constexpr double kCell = 400, kLot = 100, kStreet = 36;           // tile units (0.2 m each at z15)
double vnoise(double x, double y, uint64_t salt) {
    const double fx = std::floor(x), fy = std::floor(y), tx = x - fx, ty = y - fy;
    auto h = [&](double a, double b) { return unit(((uint64_t)(int64_t)a * 73856093ull) ^ ((uint64_t)(int64_t)b * 19349663ull) ^ (salt * 83492791ull)); };
    const double sx = tx * tx * (3 - 2 * tx), sy = ty * ty * (3 - 2 * ty);
    return (h(fx, fy) * (1 - sx) + h(fx + 1, fy) * sx) * (1 - sy) + (h(fx, fy + 1) * (1 - sx) + h(fx + 1, fy + 1) * sx) * sy;
}
double wobble(double gx, double gy) { if (g_break == 3) return 0.5; return 0.6 * vnoise(gx / 5200.0, gy / 5200.0, 11) + 0.4 * vnoise(gx / 1500.0, gy / 1500.0, 12); }   // 0..1, features of 1 km and 300 m
// Where the point (gx, gy) is: metres from the data's rectangle (0 inside) and east/north of its centre.
void locate(const geo::Bounds& b, int z, double gx, double gy, double& d, double& east, double& north) {
    const int tx = (int)std::floor(gx / 4096), ty = (int)std::floor(gy / 4096);
    const geo::LonLat ll = geo::vt::tileToLonLat(z, tx, ty, gx - tx * 4096.0, gy - ty * 4096.0, 4096);
    const double mx = radius * DEG * std::cos(ll.lat * DEG), my = radius * DEG;
    const double dx = std::max({ (b.west - ll.lon) * mx, (ll.lon - b.east) * mx, 0.0 }), dy = std::max({ (b.south - ll.lat) * my, (ll.lat - b.north) * my, 0.0 });
    d = std::hypot(dx, dy);
    east = (ll.lon - 0.5 * (b.west + b.east)) * mx;
    north = (ll.lat - 0.5 * (b.south + b.north)) * my;
}
double outside(const geo::Bounds& b, int z, double gx, double gy) { double d, e, n; locate(b, z, gx, gy, d, e, n); return d; }
// How built-up the place is, 1 at the data's edge to 0 at `reach` metres. The boundary is roughened by `wobble` and reaches further along a few
// radial roads (five fixed bearings), where the city runs out along the road.
double density(const geo::Bounds& b, int z, double gx, double gy, double reach) {
    double d, e, n;
    locate(b, z, gx, gy, d, e, n);
    static const double bearings[5] = { 22, 97, 163, 238, 306 };                  // degrees clockwise from north
    double spoke = 0;
    for (double a : bearings) {
        const double s = std::sin(a * DEG), c = std::cos(a * DEG), along = e * s + n * c, perp = std::fabs(e * c - n * s);
        if (along > 0) spoke = std::max(spoke, std::exp(-(perp / 380) * (perp / 380)));
    }
    if (g_break == 3) spoke = 0;                                                  // (test: no district structure at all)
    const double eff = d + (wobble(gx, gy) - 0.5) * reach - 0.3 * reach * spoke;
    return 1.0 - smooth01(0.08 * reach, reach, eff);
}
// Neighbourhoods: low-frequency noise (about 500 m and 250 m across) that thins out whole districts together, 0..1.
double cluster(double gx, double gy) {
    if (g_break == 3) return 0.5;
    const double v = 0.65 * vnoise(gx / 2500.0, gy / 2500.0, 21) + 0.35 * vnoise(gx / 1250.0, gy / 1250.0, 22);
    return smooth01(0.3, 0.7, v);
}
struct Lot { bool house = false, tree = false; double x0 = 0, y0 = 0, x1 = 0, y1 = 0, height = 0; };
// Whether block (cx, cy) is there at all (its streets and lots): the district noise against the density at its middle.
bool blockOn(const geo::Bounds& b, int z, double reach, int cx, int cy) {
    const double centreX = cx * kCell + kCell / 2, centreY = cy * kCell + kCell / 2;
    const double dens = density(b, z, centreX, centreY, reach);
    const uint64_t hc = mix64((uint64_t)(int64_t)cx * 0x9E3779B1ull ^ (uint64_t)(int64_t)cy * 0x85EBCA77ull);
    const double cl = g_break == 4 ? unit(hc ^ 0x77ull) : cluster(centreX, centreY);       // (test: a coin per block instead of districts)
    return dens > 0.02 && cl + (unit(hc) - 0.5) * 0.1 <= 1.15 * dens;
}
// The lot (lx, ly) of block (cx, cy) in global units: its house, if any.
Lot lotAt(const geo::Bounds& b, int z, double reach, int cx, int cy, int lx, int ly) {
    Lot l;
    const double bx = cx * kCell, by = cy * kCell;
    const double centreX = bx + kCell / 2, centreY = by + kCell / 2;
    const double d = outside(b, z, centreX, centreY);
    const double dens = density(b, z, centreX, centreY, reach);
    const uint64_t hc = mix64((uint64_t)(int64_t)cx * 0x9E3779B1ull ^ (uint64_t)(int64_t)cy * 0x85EBCA77ull);
    if (!blockOn(b, z, reach, cx, cy)) return l;                                   // the block is not there at all
    const uint64_t hl = mix64(hc ^ (uint64_t)(lx * 4 + ly + 1) * 0xC2B2AE3Dull);
    if (unit(hl) > 0.35 + 0.6 * dens) return l;                                    // an empty lot: more of them toward the edge
    const double lotX = bx + kStreet / 2 + (kCell - kStreet) / 4 * lx, lotY = by + kStreet / 2 + (kCell - kStreet) / 4 * ly, lot = (kCell - kStreet) / 4;
    const double w1 = 46 + 22 * unit(hl ^ 1), h1 = 42 + 24 * unit(hl ^ 2);
    const double ox = (lot - w1) * (0.15 + 0.7 * unit(hl ^ 3)), oy = (lot - h1) * (0.15 + 0.7 * unit(hl ^ 4));
    l.house = true;
    l.x0 = lotX + ox; l.y0 = lotY + oy; l.x1 = l.x0 + w1; l.y1 = l.y0 + h1;
    const double near = 1.0 - smooth01(0.0, 0.35 * reach, d);
    l.height = 6.0 + 3.5 * unit(hl ^ 5) + 9.0 * near * near * unit(hl ^ 6);
    l.tree = unit(hl ^ 7) < 0.55;
    return l;
}
} // namespace sub

struct V2 { double x = 0, y = 0; };
V2 operator+(V2 a, V2 b) { return { a.x + b.x, a.y + b.y }; }
V2 operator-(V2 a, V2 b) { return { a.x - b.x, a.y - b.y }; }
V2 operator*(V2 a, double s) { return { a.x * s, a.y * s }; }
double dot(V2 a, V2 b) { return a.x * b.x + a.y * b.y; }
double len(V2 a) { return std::hypot(a.x, a.y); }

double areaOf(const std::vector<V2>& r) {                      // signed, positive when counter-clockwise (x east, y north)
    double a = 0;
    for (size_t i = 0; i < r.size(); i++) { const V2& p = r[i]; const V2& q = r[(i + 1) % r.size()]; a += p.x * q.y - q.x * p.y; }
    return 0.5 * a;
}
bool inRing(const std::vector<V2>& r, V2 p) {
    bool in = false;
    for (size_t i = 0, j = r.size() - 1; i < r.size(); j = i++)
        if ((r[i].y > p.y) != (r[j].y > p.y) && p.x < (r[j].x - r[i].x) * (p.y - r[i].y) / (r[j].y - r[i].y) + r[i].x) in = !in;
    return in;
}
// Sutherland-Hodgman against one half plane: keeps dot(p, nrm) <= off.
std::vector<V2> clipHalf(const std::vector<V2>& in, V2 nrm, double off) {
    std::vector<V2> out;
    for (size_t i = 0; i < in.size(); i++) {
        const V2 a = in[i], b = in[(i + 1) % in.size()];
        const double da = dot(a, nrm) - off, db = dot(b, nrm) - off;
        if (da <= 0) out.push_back(a);
        if ((da < 0 && db > 0) || (da > 0 && db < 0)) out.push_back(a + (b - a) * (da / (da - db)));
    }
    return out;
}
std::vector<V2> clipBox(std::vector<V2> r, double x0, double y0, double x1, double y1) {
    r = clipHalf(r, { 1, 0 }, x1);
    if (!r.empty()) r = clipHalf(r, { -1, 0 }, -x0);
    if (!r.empty()) r = clipHalf(r, { 0, 1 }, y1);
    if (!r.empty()) r = clipHalf(r, { 0, -1 }, -y0);
    return r;
}
std::vector<V2> cleanRing(const std::vector<V2>& r, double eps = 0.02) {          // drops repeated points
    std::vector<V2> out;
    for (const V2& p : r)
        if (out.empty() || len(p - out.back()) > eps) out.push_back(p);
    while (out.size() > 1 && len(out.front() - out.back()) <= eps) out.pop_back();
    return out;
}

// ---------------------------------------------------------------- the tile's frame
// x east, north, from the tile's centre; one metre of tile unit is `mpu` metres at the centre's latitude.
struct TileFrame {
    int z = 0, tx = 0, ty = 0, extent = 4096;
    double lon0 = 0, lat0 = 0, mpu = 1, width = 0;
    TileFrame() = default;
    TileFrame(int zoom, int x, int y, int ext) : z(zoom), tx(x), ty(y), extent(ext) {
        const geo::LonLat c = geo::vt::tileToLonLat(z, tx, ty, extent / 2.0, extent / 2.0, extent);
        lon0 = c.lon; lat0 = c.lat;
        mpu = 2 * kPi * radius * std::cos(lat0 * DEG) / (std::ldexp(1.0, z) * extent);
        width = mpu * extent;
    }
    V2 local(double px, double py) const { return { (px - extent / 2.0) * mpu, (extent / 2.0 - py) * mpu }; }
    double lonAt(double e) const { return lon0 + e / (radius * std::cos(lat0 * DEG)) * RAD; }
    double latAt(double n) const { return lat0 + n / radius * RAD; }
    V2 toLocal(double lon, double lat) const { return { (lon - lon0) * DEG * radius * std::cos(lat0 * DEG), (lat - lat0) * DEG * radius }; }
};

// ---------------------------------------------------------------- the ground under a tile
Ground makeGround(const TileFrame& f, const tiles::Terrain* terrain) {
    Ground g;
    const double margin = 24;
    g.step = 4;
    g.minE = g.minN = -f.width / 2 - margin;
    g.nx = g.ny = (int)std::ceil((f.width + 2 * margin) / g.step) + 1;
    g.h.assign((size_t)g.nx * g.ny, 0.f);
    if (!terrain) return g;
    for (int j = 0; j < g.ny; j++)
        for (int i = 0; i < g.nx; i++)
            g.h[(size_t)j * g.nx + i] = (float)terrain->height(f.lonAt(g.minE + i * g.step), f.latAt(g.minN + j * g.step), g.step);
    return g;
}

// ---------------------------------------------------------------- one tile's vertices
struct Vx { double e = 0, n = 0, h = 0; float u = 0, v = 0; };

void pushVx(MeshData& m, const Vx& a, float nx, float ny, float nz, const unsigned char* col) {
    m.position.push_back((float)a.e); m.position.push_back((float)frameY(a.h, a.e, a.n)); m.position.push_back((float)-a.n);
    m.normal.push_back(nx); m.normal.push_back(ny); m.normal.push_back(nz);
    m.uv.push_back(a.u); m.uv.push_back(a.v);
    m.colour.insert(m.colour.end(), col, col + 4);
}
// A triangle facing `want` (frame axes: x east, y up, z = -north): the winding is fixed to match.
void pushTri(MeshData& m, Vx a, Vx b, Vx c, float nx, float ny, float nz, const unsigned char* col) {
    const double ax = a.e, ay = frameY(a.h, a.e, a.n), az = -a.n, bx = b.e, by = frameY(b.h, b.e, b.n), bz = -b.n, cx = c.e, cy = frameY(c.h, c.e, c.n), cz = -c.n;
    const double ux = bx - ax, uy = by - ay, uz = bz - az, vx = cx - ax, vy = cy - ay, vz = cz - az;
    const double gx = uy * vz - uz * vy, gy = uz * vx - ux * vz, gz = ux * vy - uy * vx;
    if (gx * nx + gy * ny + gz * nz < 0) std::swap(b, c);
    pushVx(m, a, nx, ny, nz, col); pushVx(m, b, nx, ny, nz, col); pushVx(m, c, nx, ny, nz, col);
}
// A triangle clipped to the tile's box, with heights and uvs carried along.
void pushClipped(MeshData& m, const Vx& a, const Vx& b, const Vx& c, double lo, double hi, const unsigned char* col) {
    std::vector<Vx> poly{ a, b, c };
    for (int side = 0; side < 4; side++) {
        std::vector<Vx> out;
        auto dist = [&](const Vx& p) { return side == 0 ? p.e - hi : side == 1 ? lo - p.e : side == 2 ? p.n - hi : lo - p.n; };
        for (size_t i = 0; i < poly.size(); i++) {
            const Vx& p = poly[i]; const Vx& q = poly[(i + 1) % poly.size()];
            const double dp = dist(p), dq = dist(q);
            if (dp <= 0) out.push_back(p);
            if ((dp < 0 && dq > 0) || (dp > 0 && dq < 0)) {
                const double t = dp / (dp - dq);
                Vx r;
                r.e = p.e + (q.e - p.e) * t; r.n = p.n + (q.n - p.n) * t; r.h = p.h + (q.h - p.h) * t;
                r.u = (float)(p.u + (q.u - p.u) * t); r.v = (float)(p.v + (q.v - p.v) * t);
                out.push_back(r);
            }
        }
        poly = std::move(out);
        if (poly.size() < 3) return;
    }
    for (size_t i = 1; i + 1 < poly.size(); i++) pushTri(m, poly[0], poly[i], poly[i + 1], 0, 1, 0, col);
}

void colourOf(unsigned rgb, unsigned char* out, double shade = 1) {
    out[0] = (unsigned char)std::clamp((int)(((rgb >> 16) & 255) * shade), 0, 255);
    out[1] = (unsigned char)std::clamp((int)(((rgb >> 8) & 255) * shade), 0, 255);
    out[2] = (unsigned char)std::clamp((int)((rgb & 255) * shade), 0, 255);
    out[3] = 255;
}

// ---------------------------------------------------------------- the water of a data tile: carved heights and levels
// Water polygons are rasterised (2 m cells, tile plus a margin) and blurred, so the DEM can be lowered at them: the Danube
// Canal is not in the 10 m model, and a water surface level with the ground is invisible.
bool waterKind(const geo::vt::Feature& f) {
    if (f.type != 3) return false;
    const std::string kind = f.text("kind"), detail = f.text("kind_detail");
    return kind == "water" && (detail.empty() || detail == "river" || detail == "lake" || detail == "basin" || detail == "reservoir" || detail == "pond");
}
bool riverFeature(const geo::vt::Feature& f) { return f.text("kind_detail") == "river"; }

struct TileWater {
    int n = 0;
    double step = 2, minE = 0, minN = 0;
    std::vector<float> cover, bed;
    std::vector<float> quay, quayBed;                         // the same, blurred 10 m wide: the promenade along the water
    std::vector<double> level;                                // by feature index in the tile's water layer (0 for non-water)
    bool any = false;
    float at(const std::vector<float>& g, double e, double nn) const {
        const double fx = std::clamp((e - minE) / step, 0.0, n - 1.001), fy = std::clamp((nn - minN) / step, 0.0, n - 1.001);
        const int i = (int)fx, j = (int)fy;
        const double tx = fx - i, ty = fy - j;
        auto v = [&](int a, int b) { return g[(size_t)b * n + a]; };
        return (float)((v(i, j) * (1 - tx) + v(i + 1, j) * tx) * (1 - ty) + (v(i, j + 1) * (1 - tx) + v(i + 1, j + 1) * tx) * ty);
    }
};

void boxBlur(std::vector<float>& g, int n, int radius) {
    std::vector<float> tmp(g.size());
    const float inv = 1.f / (2 * radius + 1);
    for (int pass = 0; pass < 2; pass++) {
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++) {
                float s = 0;
                for (int k = -radius; k <= radius; k++) {
                    const int a = pass == 0 ? std::clamp(i + k, 0, n - 1) : i, b = pass == 0 ? j : std::clamp(j + k, 0, n - 1);
                    s += g[(size_t)b * n + a];
                }
                tmp[(size_t)j * n + i] = s * inv;
            }
        g.swap(tmp);
    }
}

void fillRings(const std::vector<std::vector<V2>>& rings, TileWater& w, float bed) {
    std::vector<double> xs;
    for (int j = 0; j < w.n; j++) {
        const double y = w.minN + (j + 0.5) * w.step;
        xs.clear();
        for (const auto& r : rings)
            for (size_t i = 0, k = r.size() - 1; i < r.size(); k = i++)
                if ((r[i].y > y) != (r[k].y > y)) xs.push_back(r[i].x + (y - r[i].y) / (r[k].y - r[i].y) * (r[k].x - r[i].x));
        std::sort(xs.begin(), xs.end());
        for (size_t a = 0; a + 1 < xs.size(); a += 2) {
            const int i0 = std::max(0, (int)std::ceil((xs[a] - w.minE) / w.step - 0.5)), i1 = std::min(w.n - 1, (int)std::floor((xs[a + 1] - w.minE) / w.step - 0.5));
            for (int i = i0; i <= i1; i++) { w.cover[(size_t)j * w.n + i] = 1.f; w.bed[(size_t)j * w.n + i] = bed; }
        }
    }
}

std::vector<std::vector<V2>> ringsOf(const geo::vt::Feature& f, const TileFrame& fr, size_t polygon) {
    std::vector<std::vector<V2>> out;
    for (const auto& ring : f.polygons[polygon]) {
        std::vector<V2> r;
        for (const geo::vt::Pt& p : ring) r.push_back(fr.local(p.x, p.y));
        out.push_back(cleanRing(r));
    }
    return out;
}

class WaterField {
public:
    WaterField(std::shared_ptr<const geo::vt::Archive> a, int zoom, std::shared_ptr<const tiles::Terrain> base) : a_(std::move(a)), zoom_(zoom), base_(std::move(base)) {}
    // Heights with the water carved in. `h` is the uncarved height at (lon, lat).
    double carve(double h, double lon, double lat) const {
        int tx, ty;
        double px, py;
        geo::vt::lonLatToTile({ lon, lat }, zoom_, tx, ty, px, py, 4096);
        const TileWater* t = tile(tx, ty);
        if (!t || !t->any) return h;
        const TileFrame fr = frameOf(tx, ty);
        const V2 p = fr.toLocal(lon, lat);
        const double q = t->at(t->quay, p.x, p.y);
        if (q > 0.02) {                                           // the quay: a level promenade 1.2 m over the water within about 10 m, a short wall up to the street
            const double prom = t->at(t->quayBed, p.x, p.y) / q + 2.7;
            h += smooth01(0.02, 0.2, q) * (std::min(h, prom) - h);
        }
        const double m = t->at(t->cover, p.x, p.y);
        if (m < 0.02) return h;
        const double bed = t->at(t->bed, p.x, p.y) / std::max(m, 1e-4);
        const double k = smooth01(0.02, 0.6, m);
        return h + k * (std::min(h, bed) - h);
    }
    // How near the water is: about 0.5 at its edge, 0 fourteen metres away (the quay's extent).
    double quayAt(double lon, double lat) const {
        int tx, ty;
        double px, py;
        geo::vt::lonLatToTile({ lon, lat }, zoom_, tx, ty, px, py, 4096);
        const TileWater* t = tile(tx, ty);
        if (!t || !t->any) return 0;
        const V2 p = frameOf(tx, ty).toLocal(lon, lat);
        return t->at(t->quay, p.x, p.y);
    }
    // How much of the place is water, 0 on land to 1 in the middle of a river: the bank is where this is between the two.
    double coverAt(double lon, double lat) const {
        int tx, ty;
        double px, py;
        geo::vt::lonLatToTile({ lon, lat }, zoom_, tx, ty, px, py, 4096);
        const TileWater* t = tile(tx, ty);
        if (!t || !t->any) return 0;
        const V2 p = frameOf(tx, ty).toLocal(lon, lat);
        return t->at(t->cover, p.x, p.y);
    }
    double riverLevel() const { scanRivers(); return river_; }
    const TileWater* tile(int tx, int ty) const {
        const uint64_t key = ((uint64_t)tx << 32) | (uint64_t)ty;
        auto it = tiles_.find(key);
        if (it != tiles_.end()) return it->second.get();
        std::shared_ptr<TileWater> out = build(tx, ty);
        tiles_[key] = out;
        return out.get();
    }
    TileFrame frameOf(int tx, int ty) const {
        auto it = frames_.find(((uint64_t)tx << 32) | (uint64_t)ty);
        if (it != frames_.end()) return it->second;
        return frames_[((uint64_t)tx << 32) | (uint64_t)ty] = TileFrame(zoom_, tx, ty, 4096);
    }
    int zoom() const { return zoom_; }
private:
    // The 25th percentile of the (uncarved) heights round the river polygons' vertices, less a margin: the river's water level.
    void scanRivers() const {
        if (scanned_) return;
        scanned_ = true;
        std::vector<double> hs;
        const geo::Bounds b = dataBounds(*a_, zoom_);
        int x0, y0, x1, y1;
        double px, py;
        geo::vt::lonLatToTile({ b.west + 1e-9, b.north - 1e-9 }, zoom_, x0, y0, px, py, 4096);
        geo::vt::lonLatToTile({ b.east - 1e-9, b.south + 1e-9 }, zoom_, x1, y1, px, py, 4096);
        for (int ty = y0; ty <= y1; ty++)
            for (int tx = x0; tx <= x1; tx++) {
                geo::vt::Tile data;
                if (!a_->vector(zoom_, tx, ty, data)) continue;
                const geo::vt::Layer* wl = data.find("water");
                if (!wl) continue;
                const TileFrame fr = frameOf(tx, ty);
                for (const geo::vt::Feature& f : wl->features) {
                    if (!waterKind(f) || !riverFeature(f)) continue;
                    for (const auto& poly : f.polygons)
                        for (const geo::vt::Pt& p : poly[0]) {
                            if (p.x < 0 || p.y < 0 || p.x > fr.extent || p.y > fr.extent) continue;
                            const V2 l = fr.local(p.x, p.y);
                            hs.push_back(base_ ? base_->height(fr.lonAt(l.x), fr.latAt(l.y), 6) : 0);
                        }
                }
            }
        if (hs.empty()) { river_ = 0; return; }
        std::sort(hs.begin(), hs.end());
        river_ = hs[hs.size() / 4] - 0.4;
    }
    std::shared_ptr<TileWater> build(int tx, int ty) const {
        auto out = std::make_shared<TileWater>();
        geo::vt::Tile data;
        if (!a_->vector(zoom_, tx, ty, data)) return out;
        const geo::vt::Layer* wl = data.find("water");
        if (!wl) return out;
        const TileFrame fr = frameOf(tx, ty);
        out->step = 2;
        out->minE = out->minN = -fr.width / 2 - 16;
        out->n = (int)std::ceil((fr.width + 32) / out->step) + 1;
        out->cover.assign((size_t)out->n * out->n, 0.f);
        out->bed.assign((size_t)out->n * out->n, 0.f);
        out->level.assign(wl->features.size(), 0.0);
        scanRivers();
        for (size_t fi = 0; fi < wl->features.size(); fi++) {
            const geo::vt::Feature& f = wl->features[fi];
            if (!waterKind(f)) continue;
            const bool river = riverFeature(f);
            for (size_t pi = 0; pi < f.polygons.size(); pi++) {
                const auto rings = ringsOf(f, fr, pi);
                if (rings.empty() || rings[0].size() < 3) continue;
                double level = river_;
                if (!river) {
                    std::vector<double> hs;
                    for (const V2& p : rings[0]) hs.push_back(base_ ? base_->height(fr.lonAt(p.x), fr.latAt(p.y), 4) : 0);
                    std::sort(hs.begin(), hs.end());
                    level = hs[hs.size() / 4] - 0.3;
                }
                out->level[fi] = level;
                fillRings(rings, *out, (float)(level - (river ? 1.5 : 1.0)));
                out->any = true;
            }
        }
        if (!out->any) return out;
        // blur coverage and (coverage x bed) together, so the bed height the carve reads is the covering water's, not a mix with 0
        for (size_t i = 0; i < out->bed.size(); i++) out->bed[i] *= out->cover[i];
        out->quay = out->cover; out->quayBed = out->bed;
        boxBlur(out->quay, out->n, 7);
        boxBlur(out->quayBed, out->n, 7);
        boxBlur(out->cover, out->n, 1);
        boxBlur(out->bed, out->n, 1);
        return out;
    }
    std::shared_ptr<const geo::vt::Archive> a_;
    int zoom_;
    std::shared_ptr<const tiles::Terrain> base_;
    mutable std::map<uint64_t, std::shared_ptr<TileWater>> tiles_;
    mutable std::map<uint64_t, TileFrame> frames_;
    mutable bool scanned_ = false;
    mutable double river_ = 0;
};

std::map<std::string, std::shared_ptr<WaterField>>& fields() { static std::map<std::string, std::shared_ptr<WaterField>> m; return m; }

int zoomFor(const geo::vt::Archive& a, int requested) { return requested > 0 ? std::min(requested, a.info().maxZoom) : a.info().maxZoom; }

// ---------------------------------------------------------------- roads
struct RoadStyle { double width = 5, lift = 0.06; unsigned colour = 0x4a4a4c; bool marks = false, path = false; };
RoadStyle roadStyle(const std::string& kind, const std::string& detail) {
    RoadStyle s;
    if (kind == "major_road") {
        s.marks = true;
        if (detail == "motorway" || detail == "trunk") { s.width = 14; s.lift = 0.15; s.colour = 0x3f3f43; }
        else if (detail == "primary") { s.width = 12; s.lift = 0.14; s.colour = 0x424246; }
        else if (detail == "secondary") { s.width = 10; s.lift = 0.12; s.colour = 0x454549; }
        else if (detail == "tertiary") { s.width = 8; s.lift = 0.10; s.colour = 0x49494d; }
        else { s.width = 7; s.lift = 0.095; s.colour = 0x4a4a4e; }
    } else if (kind == "minor_road" || kind == "other") {
        if (detail == "living_street") { s.width = 5.5; s.lift = 0.075; s.colour = 0x57575a; }
        else if (detail == "service") { s.width = 3.8; s.lift = 0.06; s.colour = 0x5c5c5e; }
        else if (detail == "pedestrian") { s.width = 6; s.lift = 0.065; s.colour = 0xa59f92; s.path = true; }
        else { s.width = 6.5; s.lift = 0.08; s.colour = 0x4e4e52; }
    } else {                                                    // paths
        s.path = true;
        if (detail == "pedestrian") { s.width = 6; s.lift = 0.065; s.colour = 0xa59f92; }
        else if (detail == "footway" || detail == "sidewalk") { s.width = detail == "sidewalk" ? 1.8 : 2.2; s.lift = detail == "sidewalk" ? 0.035 : 0.04; s.colour = 0xa09a8d; }
        else if (detail == "cycleway") { s.width = 2.2; s.lift = 0.05; s.colour = 0x8f5c52; }
        else if (detail == "steps") { s.width = 2.2; s.lift = 0.045; s.colour = 0x8c877d; }
        else if (detail == "crossing") { s.width = 3; s.lift = 0.09; s.colour = 0x6b6b6d; }
        else { s.width = 1.6; s.lift = 0.045; s.colour = 0x8b7d68; }
    }
    return s;
}

// A centreline densified and given miter normals.
struct Line {
    std::vector<V2> p, nrm;
    std::vector<double> arc;
};
Line makeLine(const std::vector<V2>& in, double maxStep) {
    Line l;
    std::vector<V2> pts;
    for (size_t i = 0; i < in.size(); i++) {
        if (i == 0) { pts.push_back(in[0]); continue; }
        const V2 a = in[i - 1], b = in[i];
        const int k = std::max(1, (int)std::ceil(len(b - a) / maxStep));
        for (int j = 1; j <= k; j++) pts.push_back(a + (b - a) * ((double)j / k));
    }
    pts = cleanRing(pts, 1e-3);
    l.p = pts;
    const size_t n = pts.size();
    l.nrm.resize(n);
    l.arc.assign(n, 0);
    for (size_t i = 0; i < n; i++) {
        V2 d0 = i > 0 ? pts[i] - pts[i - 1] : pts[1] - pts[0], d1 = i + 1 < n ? pts[i + 1] - pts[i] : d0;
        const double l0 = std::max(len(d0), 1e-9), l1 = std::max(len(d1), 1e-9);
        d0 = d0 * (1 / l0); d1 = d1 * (1 / l1);
        V2 n0{ -d0.y, d0.x }, n1{ -d1.y, d1.x };
        V2 m = n0 + n1;
        const double ml = len(m);
        if (ml < 1e-6) m = n0; else m = m * (1 / ml);
        const double c = std::max(dot(m, n0), 0.55);                // the miter is at most 1 / 0.55 of the half width
        l.nrm[i] = m * (1 / c);
        if (i > 0) l.arc[i] = l.arc[i - 1] + len(pts[i] - pts[i - 1]);
    }
    return l;
}

// A tile's builder state.
struct Builder {
    const TileFrame& f;
    const Ground& ground;
    const Options& o;
    TileModel& m;
    const geo::Bounds* data = nullptr;
    double half;                                                 // half the tile's width, or more when the buffer is kept
    double bx0, bx1;                                             // the box polygons are clipped to
    double edgeLeft(V2 p) const {                                // metres inside the data's edge (large when there is no edge to speak of)
        if (!data || o.edge <= 0) return 1e9;
        const double w = (data->west - f.lon0) * DEG * radius * std::cos(f.lat0 * DEG), e = (data->east - f.lon0) * DEG * radius * std::cos(f.lat0 * DEG);
        const double s = (data->south - f.lat0) * DEG * radius, n = (data->north - f.lat0) * DEG * radius;
        return std::min({ p.x - w, e - p.x, p.y - s, n - p.y });
    }
    double fade(V2 p) const { return o.edge <= 0 ? 1.0 : smooth01(0, o.edge, edgeLeft(p)); }
    double h(V2 p) const { return ground.at(p.x, p.y); }
    const tiles::Terrain* terrain = nullptr;
    double exact(V2 p) const { return terrain ? terrain->height(f.lonAt(p.x), f.latAt(p.y), ground.step) : 0.0; }   // the terrain itself, for what must meet it (wall feet)
};

// ---- ribbons
void strip(Builder& b, MeshData& out, const Line& l, double offset, double width, double lift, unsigned rgb, double dash, double gap, bool fadeWidth, double shade = 1) {
    unsigned char col[4];
    colourOf(rgb, col, shade);
    const size_t n = l.p.size();
    if (n < 2) return;
    auto side = [&](size_t i, double s) {
        const double wf = fadeWidth ? b.fade(l.p[i]) : 1.0;
        const double w = width * wf;
        const V2 q = l.p[i] + l.nrm[i] * (offset * wf + s * 0.5 * w);
        Vx v;
        v.e = q.x; v.n = q.y; v.h = b.h(q) + lift;
        return std::pair<Vx, double>(v, w);
    };
    const double lo = -b.half, hi = b.half;
    for (size_t i = 0; i + 1 < n; i++) {
        if (dash > 0) {
            const double mid = 0.5 * (l.arc[i] + l.arc[i + 1]);
            if (std::fmod(mid, dash + gap) > dash) continue;
        }
        const auto a0 = side(i, -1), a1 = side(i, 1), b0 = side(i + 1, -1), b1 = side(i + 1, 1);
        if (a0.second < 0.05 && b0.second < 0.05) continue;
        pushClipped(out, a0.first, a1.first, b1.first, lo, hi, col);
        pushClipped(out, a0.first, b1.first, b0.first, lo, hi, col);
    }
}

void addLamp(Builder& b, V2 p, bool osm, uint64_t hash) {
    if (std::fabs(p.x) >= b.half || std::fabs(p.y) >= b.half) return;
    if (!osm && unit(hash ^ 0x1a2b) > b.fade(p)) return;
    LampSpot s;
    s.x = (float)p.x; s.z = (float)-p.y; s.y = (float)frameY(b.h(p), p.x, p.y);
    s.osm = osm;
    s.hash = (unsigned)(hash & 0xffffffffu);
    b.m.lamps.push_back(s);
}

// ---------------------------------------------------------------- the building roofs
struct Fit { bool ok = false; V2 d, nrm; double s0 = 0, s1 = 0, t0 = 0, t1 = 0; };
Fit rectFit(const std::vector<V2>& r) {
    Fit fit;
    if (r.size() < 4 || r.size() > 10) return fit;
    size_t best = 0;
    double bl = 0;
    for (size_t i = 0; i < r.size(); i++) { const double l = len(r[(i + 1) % r.size()] - r[i]); if (l > bl) { bl = l; best = i; } }
    if (bl < 3) return fit;
    fit.d = (r[(best + 1) % r.size()] - r[best]) * (1 / bl);
    fit.nrm = { -fit.d.y, fit.d.x };
    fit.s0 = fit.t0 = 1e18; fit.s1 = fit.t1 = -1e18;
    for (const V2& p : r) {
        const double s = dot(p, fit.d), t = dot(p, fit.nrm);
        fit.s0 = std::min(fit.s0, s); fit.s1 = std::max(fit.s1, s); fit.t0 = std::min(fit.t0, t); fit.t1 = std::max(fit.t1, t);
    }
    const double box = (fit.s1 - fit.s0) * (fit.t1 - fit.t0);
    fit.ok = box > 12 && std::fabs(areaOf(r)) / box >= 0.9 && (fit.t1 - fit.t0) >= 4 && (fit.t1 - fit.t0) <= 22;
    return fit;
}
bool convex(const std::vector<V2>& r) {
    double sign = 0;
    for (size_t i = 0; i < r.size(); i++) {
        const V2 a = r[(i + 1) % r.size()] - r[i], c = r[(i + 2) % r.size()] - r[(i + 1) % r.size()];
        const double cr = a.x * c.y - a.y * c.x;
        if (std::fabs(cr) < 1e-9) continue;
        if (sign == 0) sign = cr; else if (sign * cr < 0) return false;
    }
    return true;
}

struct Poly {
    std::vector<V2> outer;
    std::vector<std::vector<V2>> holes;
    int part = 0;
    double height = 0, minHeight = 0;
    bool tagged = false;
    std::string roofShape;
    uint64_t id = 0;
    double area = 0;
    V2 lo, hi;
};

void buildBuildings(Builder& b, const geo::vt::Tile& tile, geo::vt::Schema schema) {
    const Options& o = b.o;
    const geo::vt::Layer* layer = tile.find(schema == geo::vt::Schema::OpenMapTiles ? "building" : "buildings");
    if (!layer) return;
    std::vector<Poly> polys;
    for (const geo::vt::Feature& ft : layer->features) {
        if (ft.type != 3) continue;
        const std::string kind = ft.text("kind"), detail = ft.text("kind_detail");
        if (schema != geo::vt::Schema::OpenMapTiles && kind != "building" && kind != "building_part") continue;
        if (detail == "roof" || detail == "elevator" || detail == "carport" || detail == "canopy") continue;
        if (ft.number("layer", 0) < 0) continue;
        const bool part = kind == "building_part" || ft.text("part") == "yes";
        for (size_t pi = 0; pi < ft.polygons.size(); pi++) {
            Poly p;
            p.part = part ? 1 : 0;
            auto rings = ringsOf(ft, b.f, pi);
            if (rings.empty() || rings[0].size() < 3) continue;
            std::vector<V2> outer = clipBox(rings[0], -b.half, -b.half, b.half, b.half);
            outer = cleanRing(outer);
            if (outer.size() < 3) continue;
            if (areaOf(outer) < 0) std::reverse(outer.begin(), outer.end());
            p.outer = outer;
            p.area = std::fabs(areaOf(outer));
            if (p.area < 4) continue;
            for (size_t k = 1; k < rings.size(); k++) {
                std::vector<V2> hole = cleanRing(rings[k]);
                if (hole.size() < 3) continue;
                bool inside = true;                               // a courtyard cut by the tile edge is dropped (the wall would be a cut edge)
                for (const V2& q : hole) if (std::fabs(q.x) >= b.half - 0.05 || std::fabs(q.y) >= b.half - 0.05) inside = false;
                if (!inside) continue;
                if (areaOf(hole) > 0) std::reverse(hole.begin(), hole.end());      // clockwise
                p.holes.push_back(std::move(hole));
            }
            p.id = ft.hasId ? ft.id : (uint64_t)(ft.polygons[pi][0][0].x * 73856093u) ^ (uint64_t)(ft.polygons[pi][0][0].y * 19349663u) ^ ((uint64_t)b.f.tx << 20) ^ b.f.ty;
            const double hv = geo::vt::buildingHeight(ft, -1, o.floorHeight);
            p.tagged = hv > 0 && g_break != 2;                  // (break 2, tests: tags ignored, every height estimated)
            p.height = p.tagged ? hv : 0;
            p.minHeight = geo::vt::buildingBase(ft);
            p.roofShape = ft.text("roof_shape");
            if (p.roofShape.empty()) p.roofShape = ft.text("roof:shape");
            p.lo = p.hi = p.outer[0];
            for (const V2& q : p.outer) { p.lo.x = std::min(p.lo.x, q.x); p.lo.y = std::min(p.lo.y, q.y); p.hi.x = std::max(p.hi.x, q.x); p.hi.y = std::max(p.hi.y, q.y); }
            polys.push_back(std::move(p));
        }
    }
    // An outline that its own parts stand on is drawn by the parts: the outline is dropped when most of it is covered.
    std::vector<size_t> parts;
    for (size_t i = 0; i < polys.size(); i++) if (polys[i].part) parts.push_back(i);
    std::vector<char> drop(polys.size(), 0);
    for (size_t i = 0; i < polys.size(); i++) {
        const Poly& p = polys[i];
        if (p.part || parts.empty()) continue;
        int hit = 0, total = 0;
        const double step = std::max(2.0, std::sqrt(p.area) / 6);
        for (double y = p.lo.y + step / 2; y < p.hi.y; y += step)
            for (double x = p.lo.x + step / 2; x < p.hi.x; x += step) {
                if (!inRing(p.outer, { x, y })) continue;
                total++;
                for (size_t k : parts) {
                    const Poly& q = polys[k];
                    if (x < q.lo.x || x > q.hi.x || y < q.lo.y || y > q.hi.y) continue;
                    if (inRing(q.outer, { x, y })) { hit++; break; }
                }
            }
        if (total > 0 && hit * 10 >= total * 6) drop[i] = 1;
    }
    for (size_t i = 0; i < polys.size(); i++) {
        if (drop[i]) continue;
        Poly& p = polys[i];
        V2 centroid{ 0, 0 };
        for (const V2& q : p.outer) centroid = centroid + q;
        centroid = centroid * (1.0 / p.outer.size());
        const double fd = b.fade(centroid);
        if (unit(p.id ^ 0x9e3779b9) >= std::pow(fd, 0.7)) continue;
        // the lowest ground under the footprint
        double base = 1e18;
        auto see = [&](V2 q) { base = std::min(base, b.h(q)); };
        for (const V2& q : p.outer) see(q);
        for (size_t k = 0; k < p.outer.size(); k++) {
            const V2 a = p.outer[k], c = p.outer[(k + 1) % p.outer.size()];
            const int steps = std::min(40, (int)(len(c - a) / 4));
            for (int s = 1; s <= steps; s++) see(a + (c - a) * ((double)s / (steps + 1)));
        }
        const double step = std::max(4.0, std::sqrt(p.area) / 8);
        for (double y = p.lo.y + step / 2; y < p.hi.y; y += step)
            for (double x = p.lo.x + step / 2; x < p.hi.x; x += step) if (inRing(p.outer, { x, y })) see({ x, y });
        double height = p.height;
        if (!p.tagged) {
            height = 9.5 + 11.5 * unit(p.id ^ 0x77) + std::min(8.0, p.area / 450.0);
            b.m.buildingsEstimated++;
        }
        height *= 0.55 + 0.45 * fd;
        if (height < 2) height = 2;
        const double minH = std::min(p.minHeight, height - 1.0);

        BuildingInfo info;
        info.part = p.part; info.base = base; info.tagged = p.tagged; info.minHeight = std::max(minH, 0.0); info.area = p.area;
        // roof
        std::string shape = p.roofShape;
        int roof = 0;
        Fit fit;
        if (shape == "gabled" || shape == "gable" || shape == "side_hipped" || shape == "hipped" || shape == "hip" || shape == "pyramidal" || shape == "pyramid") {
            if (shape == "pyramidal" || shape == "pyramid") roof = (convex(p.outer) && p.outer.size() <= 8 && p.holes.empty()) ? 3 : 0;
            else { fit = rectFit(p.outer); roof = fit.ok && p.holes.empty() ? ((shape[0] == 'h' || shape[0] == 's') && p.outer.size() == 4 ? 2 : 1) : 0; }
        }
        if (roof == 0 && o.estimatedRoofs && shape.empty() && !p.part && p.holes.empty() && height < 40) {
            fit = rectFit(p.outer);
            const double r = unit(p.id ^ 0x5151);
            if (fit.ok && r < 0.7) roof = (r < 0.45 || p.outer.size() != 4) ? 1 : 2;
        }
        const bool tower = roof == 0 && height > 45 && p.area < 700 && p.holes.empty() && p.outer.size() <= 10 && convex(p.outer);
        if (tower) roof = 3;                                    // a tall slender shaft is a spire: a pyramid on a plain shaft
        double rise = 0;
        if (roof == 1 || roof == 2) rise = std::clamp(0.32 * (fit.t1 - fit.t0), 1.5, 5.5);
        if (roof == 3) rise = tower ? 0.42 * height : std::clamp(0.4 * std::sqrt(p.area), 2.0, 9.0);
        rise = std::min(rise, height - minH - 0.5);
        if (rise < 0.8) { roof = 0; rise = 0; }
        info.roof = roof;
        const double eave = height - rise;
        info.eave = eave; info.top = height; info.base = base;
        const double tc = 0.5 * (fit.t0 + fit.t1), hw = 0.5 * (fit.t1 - fit.t0);
        auto roofH = [&](V2 q) -> double {                       // height above `base` of the roof surface over q
            if (roof == 1) return eave + rise * std::max(0.0, 1.0 - std::fabs(dot(q, fit.nrm) - tc) / hw);
            if (roof == 2) {
                const double s = dot(q, fit.d), t = dot(q, fit.nrm), sc = 0.5 * (fit.s0 + fit.s1), hl = 0.5 * (fit.s1 - fit.s0);
                return eave + rise * std::max(0.0, std::min(1.0 - std::fabs(t - tc) / hw, (hl - std::fabs(s - sc)) / hw));
            }
            return eave;                                        // flat, and the walls of a pyramid (its fan starts at the eave)
        };
        // colours
        unsigned char wall[4], rf[4];
        static const unsigned palette[] = { 0xe8dcc0, 0xdcc9a0, 0xe6c9a8, 0xcfd6c0, 0xd9d2c8, 0xe9e0b8, 0xc9bfae, 0xd8b8a0, 0xe3d2b4, 0xd0c8b8 };
        colourOf(palette[mix64(p.id ^ 0x33) % (sizeof palette / sizeof palette[0])], wall, 0.94 + 0.12 * unit(p.id ^ 0x44));
        colourOf(roof ? ((mix64(p.id ^ 0x55) & 1) ? 0x8c4b3b : 0x5b5f68) : 0x77736d, rf, 0.9 + 0.2 * unit(p.id ^ 0x66));
        wall[3] = rf[3] = (unsigned char)(10 + mix64(p.id ^ 0x77) % 240);   // the vertex alpha is this building's hash for the distance fade (Material::distFadeStart): 0.04 .. 0.98

        info.wallFirst = b.m.walls.vertices();
        // walls
        const double bottomFlat = b.h(centroid) - 0.12;
        auto wallRing = [&](const std::vector<V2>& ring) {
            const size_t n = ring.size();
            for (size_t k = 0; k < n; k++) {
                const V2 a = ring[k], c = ring[(k + 1) % n];
                const double L = len(c - a);
                if (L < 0.05) continue;
                const double cut = b.half - 1e-4;
                const bool onCut = (std::fabs(a.x) >= cut && std::fabs(c.x) >= cut && a.x * c.x > 0) || (std::fabs(a.y) >= cut && std::fabs(c.y) >= cut && a.y * c.y > 0);
                if (onCut && o.clipTiles) continue;               // the wall along a tile cut belongs to no building
                const V2 dir = (c - a) * (1 / L);
                const V2 out{ dir.y, -dir.x };
                // stations along the edge: every <= 10 m, and where a pitched roof's ridge crosses
                std::vector<double> ts{ 0.0 };
                const int pieces = std::max(1, (int)std::ceil(L / 10.0));
                for (int s = 1; s < pieces; s++) ts.push_back((double)s / pieces);
                if (roof == 1 || roof == 2) {
                    const double ta = dot(a, fit.nrm) - tc, tb = dot(c, fit.nrm) - tc;
                    if (ta * tb < 0) ts.push_back(ta / (ta - tb));
                    if (roof == 2) {
                        const double sa = dot(a, fit.d), sb = dot(c, fit.d), sc = 0.5 * (fit.s0 + fit.s1), hl = 0.5 * (fit.s1 - fit.s0);
                        for (double e : { sc - (hl - hw), sc + (hl - hw) }) if ((sa - e) * (sb - e) < 0) ts.push_back((sa - e) / (sa - sb));
                    }
                }
                ts.push_back(1.0);
                std::sort(ts.begin(), ts.end());
                const int cols = std::max(1, (int)std::lround(L / 2.4));
                const bool plain = L < 1.4 || tower;
                for (size_t s = 0; s + 1 < ts.size(); s++) {
                    if (ts[s + 1] - ts[s] < 1e-6) continue;
                    const V2 q0 = a + (c - a) * ts[s], q1 = a + (c - a) * ts[s + 1];
                    double bot0, bot1;
                    if (o.baseMode == 1) bot0 = bot1 = bottomFlat;
                    else { bot0 = b.exact(q0) - 0.12; bot1 = b.exact(q1) - 0.12; }
                    const double top0 = base + roofH(q0), top1 = base + roofH(q1);
                    if (info.minHeight > 0) bot0 = bot1 = base + info.minHeight;         // a part standing on others starts at its min_height, flat
                    if (top0 - bot0 < 0.02 && top1 - bot1 < 0.02) continue;
                    const float u0 = plain ? 0.01f : (float)(cols * ts[s] / 4.0), u1 = plain ? 0.01f : (float)(cols * ts[s + 1] / 4.0);
                    const double fl = 1.0 / (o.floorHeight * 4);
                    Vx v00{ q0.x, q0.y, bot0, u0, (float)((bot0 - base) * fl) }, v10{ q1.x, q1.y, bot1, u1, (float)((bot1 - base) * fl) };
                    Vx v11{ q1.x, q1.y, top1, u1, (float)((top1 - base) * fl) }, v01{ q0.x, q0.y, top0, u0, (float)((top0 - base) * fl) };
                    pushTri(b.m.walls, v00, v10, v11, (float)out.x, 0, (float)-out.y, wall);
                    pushTri(b.m.walls, v00, v11, v01, (float)out.x, 0, (float)-out.y, wall);
                }
            }
        };
        wallRing(p.outer);
        for (const auto& hole : p.holes) wallRing(hole);
        info.wallCount = b.m.walls.vertices() - info.wallFirst;
        // roof
        auto earRoof = [&](const std::vector<V2>& outer, const std::vector<std::vector<V2>>& holes, bool pitched) {
            std::vector<std::vector<std::array<double, 2>>> rings;
            std::vector<V2> flat;
            auto add = [&](const std::vector<V2>& r) {
                std::vector<std::array<double, 2>> q;
                for (const V2& v : r) { q.push_back({ v.x, v.y }); flat.push_back(v); }
                rings.push_back(std::move(q));
            };
            add(outer);
            for (const auto& hole : holes) add(hole);
            const std::vector<uint32_t> idx = mapbox::earcut<uint32_t>(rings);
            for (size_t k = 0; k + 2 < idx.size(); k += 3) {
                Vx t[3];
                for (int c = 0; c < 3; c++) {
                    const V2 q = flat[idx[k + c]];
                    t[c].e = q.x; t[c].n = q.y; t[c].h = base + (pitched ? roofH(q) : eave + rise * 0);
                }
                // the roof plane's normal
                float nx = 0, ny = 1, nz = 0;
                if (pitched) {
                    const double ex = t[1].e - t[0].e, en = t[1].n - t[0].n, eh = t[1].h - t[0].h, fx = t[2].e - t[0].e, fn = t[2].n - t[0].n, fh = t[2].h - t[0].h;
                    double gx = en * fh - eh * fn, gy = eh * fx - ex * fh, gz = ex * fn - en * fx;            // (east, north, up) cross product
                    if (gz < 0) { gx = -gx; gy = -gy; gz = -gz; }
                    const double gl = std::sqrt(gx * gx + gy * gy + gz * gz);
                    nx = (float)(gx / gl); ny = (float)(gz / gl); nz = (float)(-gy / gl);
                }
                pushTri(b.m.roofs, t[0], t[1], t[2], nx, ny, nz, rf);
            }
        };
        if (roof == 0) earRoof(p.outer, p.holes, false);
        else if (roof == 1) {
            for (int side = 0; side < 2; side++) {
                std::vector<V2> half = clipHalf(p.outer, side ? fit.nrm * -1.0 : fit.nrm, side ? -tc : tc);
                half = cleanRing(half);
                if (half.size() >= 3) earRoof(half, {}, true);
            }
        } else if (roof == 2) {
            // four planes over a quadrilateral: the ridge's ends are where the hips meet
            const double sc = 0.5 * (fit.s0 + fit.s1), hl = 0.5 * (fit.s1 - fit.s0);
            auto at = [&](double s, double t) { return fit.d * s + fit.nrm * t; };
            V2 r0 = at(sc - (hl - hw), tc), r1 = at(sc + (hl - hw), tc);
            const std::vector<V2>& c = p.outer;
            // each footprint edge makes a face with the ridge end nearest to it, and the end walls make triangles
            auto face = [&](V2 a, V2 d2, V2 e1, V2 e2) {
                Vx t[4];
                V2 pts[4] = { a, d2, e1, e2 };
                for (int k = 0; k < 4; k++) { t[k].e = pts[k].x; t[k].n = pts[k].y; t[k].h = base + roofH(pts[k]); }
                pushTri(b.m.roofs, t[0], t[1], t[2], 0, 1, 0, rf);
                if (len(e1 - e2) > 1e-3) pushTri(b.m.roofs, t[0], t[2], t[3], 0, 1, 0, rf);
            };
            for (size_t k = 0; k < 4; k++) {
                const V2 a = c[k], d2 = c[(k + 1) % 4];
                const V2 mid = (a + d2) * 0.5;
                const double sm = dot(mid, fit.d) - sc, tm = dot(mid, fit.nrm) - tc;
                const bool endFace = std::fabs(sm) / std::max(hl, 1e-6) > std::fabs(tm) / std::max(hw, 1e-6);
                if (endFace) { const V2 r = sm > 0 ? r1 : r0; face(a, d2, r, r); }
                else { const V2 rA = dot(a, fit.d) - sc > 0 ? r1 : r0, rB = dot(d2, fit.d) - sc > 0 ? r1 : r0; face(a, d2, rB, rA); }
            }
            (void)r0; (void)r1;
        } else if (roof == 3) {
            V2 apex{ 0, 0 };
            for (const V2& q : p.outer) apex = apex + q;
            apex = apex * (1.0 / p.outer.size());
            for (size_t k = 0; k < p.outer.size(); k++) {
                const V2 a = p.outer[k], c = p.outer[(k + 1) % p.outer.size()];
                Vx t0{ a.x, a.y, base + eave }, t1{ c.x, c.y, base + eave }, t2{ apex.x, apex.y, base + eave + rise };
                const V2 mid = (a + c) * 0.5, dir = c - a;
                const V2 out{ dir.y, -dir.x };
                const double ol = std::max(len(out), 1e-9);
                const double sl = rise / std::max(len(mid - apex), 1e-3);
                const double nl = std::sqrt(1 + sl * sl);
                pushTri(b.m.roofs, t0, t1, t2, (float)(out.x / ol / nl * 1.0 * (sl > 0 ? 1 : 1)), (float)(1 / nl), (float)(-out.y / ol / nl), rf);
            }
        }
        // the flat roof of a part or building with holes: nothing more
        if (info.wallCount == 0 && b.m.roofs.vertices() == 0) continue;
        for (const V2& q : p.outer) { info.corner.push_back(q.x); info.corner.push_back(-q.y); info.corner.push_back(b.h(q)); }
        b.m.buildings.push_back(std::move(info));
    }
}

} // namespace

// ---------------------------------------------------------------- public: the ground of a tile
double Ground::at(double e, double n) const {
    if (nx < 2 || ny < 2) return 0;
    const double fx = std::clamp((e - minE) / step, 0.0, nx - 1.0001), fy = std::clamp((n - minN) / step, 0.0, ny - 1.0001);
    const int i = (int)fx, j = (int)fy;
    const double tx = fx - i, ty = fy - j;
    auto v = [&](int a, int b) { return (double)h[(size_t)b * nx + a]; };
    return (v(i, j) * (1 - tx) + v(i + 1, j) * tx) * (1 - ty) + (v(i, j + 1) * (1 - tx) + v(i + 1, j + 1) * tx) * ty;
}

double frameY(double h, double e, double n) { return h - (e * e + n * n) / (2 * radius); }

geo::Bounds dataBounds(const geo::vt::Archive& archive, int zoom) {
    const geo::vt::ArchiveInfo& info = archive.info();
    geo::Bounds b = info.bounds;
    if (!info.hasBounds) { b.west = -180; b.east = 180; b.south = -85; b.north = 85; }
    const int z = zoomFor(archive, zoom);
    int x0, y0, x1, y1;
    double px, py;
    geo::vt::lonLatToTile({ b.west + 1e-9, b.north - 1e-9 }, z, x0, y0, px, py, 4096);
    geo::vt::lonLatToTile({ b.east - 1e-9, b.south + 1e-9 }, z, x1, y1, px, py, 4096);
    const geo::LonLat nw = geo::vt::tileToLonLat(z, x0, y0, 0, 0, 4096), se = geo::vt::tileToLonLat(z, x1 + 1, y1 + 1, 0, 0, 4096);
    geo::Bounds out;
    out.west = nw.lon; out.north = nw.lat; out.east = se.lon; out.south = se.lat;
    return out;
}

void testBreak(int what) { g_break = what; }

// ---------------------------------------------------------------- public: building a tile
namespace {
std::shared_ptr<const TileModel> buildImpl(const geo::vt::Tile& tile, int z, int x, int y, const Options& options, const tiles::Terrain* terrain, const geo::Bounds* data) {
    const auto t0 = std::chrono::steady_clock::now();
    auto model = std::make_shared<TileModel>();
    TileModel& m = *model;
    int extent = 4096;
    if (!tile.layers.empty()) extent = tile.layers[0].extent;
    const TileFrame f(z, x, y, extent);
    m.z = z; m.x = x; m.y = y; m.lon = f.lon0; m.lat = f.lat0; m.size = f.width;
    m.ground = makeGround(f, terrain);
    const Ground& ground = m.ground;
    const geo::vt::Schema schema = geo::vt::schemaOf(tile);
    Options opt = options;
    Builder b{ f, ground, opt, m, data, 0, 0, 0 };
    b.terrain = terrain;
    b.half = f.width / 2 + (options.clipTiles ? 0.0 : 64 * f.mpu);
    b.bx0 = -b.half; b.bx1 = b.half;
    const double tileHalf = f.width / 2;

    if (options.buildings) buildBuildings(b, tile, schema);

    // ---- roads, rails, lamps
    const geo::vt::Layer* roads = tile.find(schema == geo::vt::Schema::OpenMapTiles ? "transportation" : "roads");
    std::vector<V2> osmLamps;
    if (const geo::vt::Layer* pois = tile.find(schema == geo::vt::Schema::OpenMapTiles ? "poi" : "pois"))
        for (const geo::vt::Feature& ft : pois->features) {
            if (ft.type != 1 || ft.points.empty()) continue;
            const std::string kind = ft.text("kind").empty() ? ft.text("class") : ft.text("kind");
            const V2 p = f.local(ft.points[0].x, ft.points[0].y);
            if (std::fabs(p.x) >= tileHalf || std::fabs(p.y) >= tileHalf) continue;       // half-open: the neighbour tile owns what is on the cut
            const uint64_t id = ft.hasId ? ft.id : (uint64_t)(ft.points[0].x * 2654435761u) ^ ((uint64_t)ft.points[0].y << 17) ^ ((uint64_t)x << 40) ^ ((uint64_t)y << 20);
            if (kind == "street_lamp" && options.lamps) { osmLamps.push_back(p); addLamp(b, p, true, id); }
            else if (kind == "tree" && options.trees) {
                if (unit(id ^ 0x8123) > b.fade(p)) continue;
                TreeSpot t;
                t.x = (float)p.x; t.z = (float)-p.y; t.y = (float)frameY(ground.at(p.x, p.y), p.x, p.y);
                t.scale = (float)(0.75 + 0.6 * unit(id ^ 0x71));
                t.hash = (unsigned)(mix64(id) & 0xffffffffu);
                m.trees.push_back(t);
            }
        }
    if (roads && (options.roads || options.lamps)) {
        std::vector<V2> lampSites;                                                          // where procedural lamps went (for spacing across roads)
        for (const geo::vt::Feature& ft : roads->features) {
            if (ft.type != 2) continue;
            const std::string kind = ft.text("kind"), detail = ft.text("kind_detail");
            const geo::vt::Item item = geo::vt::classify(schema, roads->name, ft);
            if (item.kind != geo::vt::Kind::Road && item.kind != geo::vt::Kind::Rail) continue;
            if (ft.text("is_tunnel") == "true" || ft.number("is_tunnel", 0) > 0 || detail == "subway" || ft.number("layer", 0) < 0) continue;
            const bool bridge = ft.text("is_bridge") == "true" || ft.number("is_bridge", 0) > 0;
            const uint64_t id = ft.hasId ? ft.id : (uint64_t)(ft.lines.empty() || ft.lines[0].empty() ? 0 : ft.lines[0][0].x * 31 + ft.lines[0][0].y);
            for (const auto& lineUnits : ft.lines) {
                if (lineUnits.size() < 2) continue;
                std::vector<V2> pts;
                for (const geo::vt::Pt& q : lineUnits) pts.push_back(f.local(q.x, q.y));
                pts = cleanRing(pts, 0.05);
                if (pts.size() < 2) continue;
                if (item.kind == geo::vt::Kind::Rail) {
                    if (!options.roads) continue;
                    const bool tram = detail == "tram" || kind == "tram";
                    const Line l = makeLine(pts, 3);
                    if (!tram) strip(b, m.rails, l, 0, 3.2, 0.05, 0x6d675e, 0, 0, true);
                    for (double s : { -0.72, 0.72 }) strip(b, m.rails, l, s, 0.1, tram ? 0.075 : 0.1, 0x35353a, 0, 0, true);
                    continue;
                }
                const RoadStyle st = roadStyle(kind.empty() ? item.detail : kind, detail);
                const Line l = makeLine(pts, st.marks ? 2.5 : 5);
                if (options.roads && l.p.size() >= 2) {
                    const double lift = options.roadLift ? st.lift : 0.0;
                    if (bridge && l.arc.back() > 4) {
                        // a deck with thickness, parapets, abutments and piers; it runs 4 m past each end of the mapped bridge so it meets the road on the ground
                        auto unitV = [](V2 v) { const double q = std::max(len(v), 1e-9); return V2{ v.x / q, v.y / q }; };
                        std::vector<V2> ext = l.p;
                        ext.insert(ext.begin(), l.p.front() - unitV(l.p[1] - l.p[0]) * 4.0);
                        ext.push_back(l.p.back() + unitV(l.p.back() - l.p[l.p.size() - 2]) * 4.0);
                        const Line dl = makeLine(ext, 3);
                        const double hA = b.h(dl.p.front()) + st.lift + 0.03, hB = b.h(dl.p.back()) + st.lift + 0.03;
                        MeshData& out = m.bridges;
                        unsigned char col[4], stone[4], dark[4];
                        colourOf(st.colour, col); colourOf(0x8c877e, stone); colourOf(0x6f6b64, dark);
                        const double L = dl.arc.back();
                        auto top = [&](size_t k) { return hA + (hB - hA) * (dl.arc[k] / L); };
                        auto vx = [&](size_t k, double s, double up) {
                            const double w = 0.5 * st.width * b.fade(dl.p[k]);
                            const V2 q = dl.p[k] + dl.nrm[k] * (s * w);
                            Vx v; v.e = q.x; v.n = q.y; v.h = top(k) + up;
                            return v;
                        };
                        auto inBox = [&](const Vx& a) { return std::fabs(a.e) <= tileHalf && std::fabs(a.n) <= tileHalf; };
                        // an upright or sloping quad (ENU normal ne, nn, nh), skipped when it leaves the tile
                        auto quad = [&](const Vx& a, const Vx& c, const Vx& c2, const Vx& a2, double ne, double nn, double nh, const unsigned char* colr) {
                            if (!inBox(a) || !inBox(c) || !inBox(c2) || !inBox(a2)) return;
                            pushTri(out, a, c, c2, (float)ne, (float)nh, (float)-nn, colr); pushTri(out, a, c2, a2, (float)ne, (float)nh, (float)-nn, colr);
                        };
                        const double thick = 0.9;
                        const bool rail = !st.path && st.width >= 5;
                        for (size_t i = 0; i + 1 < dl.p.size(); i++) {
                            pushClipped(out, vx(i, -1, 0), vx(i, 1, 0), vx(i + 1, 1, 0), -tileHalf, tileHalf, col);
                            pushClipped(out, vx(i, -1, 0), vx(i + 1, 1, 0), vx(i + 1, -1, 0), -tileHalf, tileHalf, col);
                            const V2 d = unitV(dl.p[i + 1] - dl.p[i]);
                            const V2 left{ -d.y, d.x };
                            quad(vx(i, -1, -thick), vx(i + 1, -1, -thick), vx(i + 1, 1, -thick), vx(i, 1, -thick), 0, 0, -1, dark);        // the underside
                            for (double s : { -1.0, 1.0 }) {
                                quad(vx(i, s, 0), vx(i + 1, s, 0), vx(i + 1, s, -thick), vx(i, s, -thick), left.x * s, left.y * s, 0, stone);   // the deck's side
                                if (!rail) continue;
                                const double in = 0.3 / std::max(0.5 * st.width, 0.5);                                                         // parapet: 0.3 m thick, 1 m high
                                quad(vx(i, s, 0), vx(i + 1, s, 0), vx(i + 1, s, 1.0), vx(i, s, 1.0), left.x * s, left.y * s, 0, stone);          // outer face
                                quad(vx(i, s * (1 - in), 0), vx(i + 1, s * (1 - in), 0), vx(i + 1, s * (1 - in), 1.0), vx(i, s * (1 - in), 1.0), -left.x * s, -left.y * s, 0, stone);
                                quad(vx(i, s, 1.0), vx(i + 1, s, 1.0), vx(i + 1, s * (1 - in), 1.0), vx(i, s * (1 - in), 1.0), 0, 0, 1, stone);   // its top
                            }
                        }
                        // abutments at both ends and piers between: columns from the underside to the bed
                        auto column = [&](double arc, double halfAcross, double halfAlong, double down) {
                            size_t i = 0;
                            while (i + 2 < dl.p.size() && dl.arc[i + 1] < arc) i++;
                            const double t = (arc - dl.arc[i]) / std::max(1e-6, dl.arc[i + 1] - dl.arc[i]);
                            const V2 c = dl.p[i] + (dl.p[i + 1] - dl.p[i]) * t;
                            const V2 d = unitV(dl.p[i + 1] - dl.p[i]), left{ -d.y, d.x };
                            const double hw = halfAcross * 0.5 * st.width;
                            const double h0 = hA + (hB - hA) * (arc / L) - thick;
                            const double h1 = std::min(h0 - 0.5, b.h(c) - down);
                            V2 corner[4] = { c - d * halfAlong - left * hw, c + d * halfAlong - left * hw, c + d * halfAlong + left * hw, c - d * halfAlong + left * hw };
                            for (int k = 0; k < 4; k++) {
                                Vx a, c2, a2, c3;
                                const V2 p0 = corner[k], p1 = corner[(k + 1) % 4];
                                a.e = p0.x; a.n = p0.y; a.h = h0; c2.e = p1.x; c2.n = p1.y; c2.h = h0; a2.e = p0.x; a2.n = p0.y; a2.h = h1; c3.e = p1.x; c3.n = p1.y; c3.h = h1;
                                const V2 fnrm = k == 0 ? V2{ 0, 0 } - left : k == 1 ? d : k == 2 ? left : V2{ 0, 0 } - d;
                                quad(a, c2, c3, a2, fnrm.x, fnrm.y, 0, dark);
                            }
                        };
                        column(0.5, 1.0, 0.6, 3.0);
                        column(L - 0.5, 1.0, 0.6, 3.0);
                        const int piers = (int)(L / 22.0);
                        for (int k = 1; k <= piers; k++) column(L * k / (piers + 1), 0.7, 0.8, 1.5);
                    } else {
                        strip(b, m.roads, l, 0, st.width, lift, st.colour, 0, 0, true);
                        if (st.marks && options.roadLift) {
                            const double w = st.width, ml = lift + 0.035;
                            for (double s : { -1.0, 1.0 }) strip(b, m.marks, l, s * (w / 2 - 0.35), 0.14, ml, 0xe8e6e0, 0, 0, true);
                            if (ft.text("oneway") != "yes") strip(b, m.marks, l, 0, 0.14, ml, 0xe8e0c0, 3, 6, true);
                            else if (w >= 9) for (double s : { -0.5, 0.5 }) strip(b, m.marks, l, s * (w / 2 - 0.35) * 0.0 + s * 3.2, 0.12, ml, 0xe8e6e0, 2.5, 6, true);
                        }
                    }
                }
                // lamps along roads you drive on and promenades: alternate sides, 38 m apart
                if (options.lamps && (st.path == false || detail == "pedestrian") && detail != "service" && l.arc.back() > 12) {
                    const double spacing = st.marks ? 34.0 : 42.0;
                    const double off = 0.5 * st.width + 1.0;
                    int k = 0;
                    for (double s = 0.15 * spacing + unit(id ^ 0x42) * spacing * 0.6; s < l.arc.back(); s += spacing, k++) {
                        size_t i = 0;
                        while (i + 2 < l.p.size() && l.arc[i + 1] < s) i++;
                        const double t = (s - l.arc[i]) / std::max(1e-6, l.arc[i + 1] - l.arc[i]);
                        const V2 c = l.p[i] + (l.p[i + 1] - l.p[i]) * t, nrm = l.nrm[i] * ((k & 1) ? 1.0 : -1.0);
                        const V2 p = c + nrm * (off / std::max(len(nrm), 1.0) * 1.0);
                        bool near = false;
                        for (const V2& q : osmLamps) if (len(q - p) < 14) { near = true; break; }
                        for (const V2& q : lampSites) if (len(q - p) < 14) { near = true; break; }
                        if (near) continue;
                        lampSites.push_back(p);
                        addLamp(b, p, false, id * 977 + (uint64_t)k);
                    }
                }
            }
        }
    }
    // lamps and trees must not stand inside a building
    {
        std::vector<const BuildingInfo*> none;
        (void)none;
    }

    // ---- landuse mask for the lawns; trees in parks
    std::vector<std::vector<V2>> parkRings;
    if (const geo::vt::Layer* lu = tile.find(schema == geo::vt::Schema::OpenMapTiles ? "park" : "landuse")) {
        constexpr int N = 256;
        m.parkMask.assign((size_t)N * N, 0.f);
        const double cell = f.width / N;
        for (const geo::vt::Feature& ft : lu->features) {
            if (ft.type != 3) continue;
            const std::string kind = ft.text("kind");
            const bool lawn = kind == "park" || kind == "garden" || kind == "grass" || kind == "dog_park" || kind == "playground" || kind == "meadow" || kind == "recreation_ground" || kind == "village_green" || kind == "cemetery" || schema == geo::vt::Schema::OpenMapTiles;
            if (!lawn) continue;
            const uint64_t id = ft.hasId ? ft.id : 0;
            for (size_t pi = 0; pi < ft.polygons.size(); pi++) {
                const auto rings = ringsOf(ft, f, pi);
                if (rings.empty() || rings[0].size() < 3) continue;
                V2 lo = rings[0][0], hi = lo;
                for (const V2& q : rings[0]) { lo.x = std::min(lo.x, q.x); lo.y = std::min(lo.y, q.y); hi.x = std::max(hi.x, q.x); hi.y = std::max(hi.y, q.y); }
                const int i0 = std::max(0, (int)((lo.x + f.width / 2) / cell)), i1 = std::min(N - 1, (int)((hi.x + f.width / 2) / cell));
                const int j0 = std::max(0, (int)((f.width / 2 - hi.y) / cell)), j1 = std::min(N - 1, (int)((f.width / 2 - lo.y) / cell));
                for (int j = j0; j <= j1; j++)
                    for (int i = i0; i <= i1; i++) {
                        const V2 c{ -f.width / 2 + (i + 0.5) * cell, f.width / 2 - (j + 0.5) * cell };
                        bool in = inRing(rings[0], c);
                        for (size_t k = 1; k < rings.size() && in; k++) if (inRing(rings[k], c)) in = false;
                        if (in) m.parkMask[(size_t)j * N + i] = 1.f;
                    }
                // a park keeps its own trees on a loose grid
                if (kind == "park" || kind == "garden") {
                    const double sp = 11.0;
                    const double ar = std::fabs(areaOf(rings[0]));
                    if (ar > 1200 && options.trees) {
                        for (double yy = std::floor(lo.y / sp) * sp; yy < hi.y; yy += sp)
                            for (double xx = std::floor(lo.x / sp) * sp; xx < hi.x; xx += sp) {
                                const uint64_t h = mix64(((uint64_t)(int64_t)std::floor(xx / sp) * 73856093ull) ^ ((uint64_t)(int64_t)std::floor(yy / sp) * 19349663ull) ^ (uint64_t)z * 0x9e37ull);
                                V2 p{ xx + unit(h) * sp, yy + unit(h ^ 0x55) * sp };
                                if (unit(h ^ 0x99) > 0.38) continue;
                                if (std::fabs(p.x) >= tileHalf || std::fabs(p.y) >= tileHalf || !inRing(rings[0], p)) continue;
                                bool hole = false;
                                for (size_t k = 1; k < rings.size(); k++) if (inRing(rings[k], p)) hole = true;
                                if (hole || unit(h ^ 0xa1) > b.fade(p)) continue;
                                TreeSpot t;
                                t.x = (float)p.x; t.z = (float)-p.y; t.y = (float)frameY(ground.at(p.x, p.y), p.x, p.y);
                                t.scale = (float)(0.8 + 0.7 * unit(h ^ 0x13));
                                t.hash = (unsigned)(h & 0xffffffffu);
                                m.trees.push_back(t);
                            }
                    }
                }
                (void)id;
            }
        }
    }

    // ---- trees and lamps that landed inside a building are dropped
    if (!m.buildings.empty()) {
        struct Foot { std::vector<V2> ring; V2 lo, hi; };
        std::vector<Foot> feet;
        for (const BuildingInfo& bi : m.buildings) {
            Foot ft;
            for (size_t k = 0; k + 2 < bi.corner.size(); k += 3) ft.ring.push_back({ bi.corner[k], -bi.corner[k + 1] });
            ft.lo = ft.hi = ft.ring[0];
            for (const V2& q : ft.ring) { ft.lo.x = std::min(ft.lo.x, q.x); ft.lo.y = std::min(ft.lo.y, q.y); ft.hi.x = std::max(ft.hi.x, q.x); ft.hi.y = std::max(ft.hi.y, q.y); }
            feet.push_back(std::move(ft));
        }
        auto inside = [&](double e, double n) {
            for (const Foot& ft : feet) if (e >= ft.lo.x && e <= ft.hi.x && n >= ft.lo.y && n <= ft.hi.y && inRing(ft.ring, { e, n })) return true;
            return false;
        };
        m.trees.erase(std::remove_if(m.trees.begin(), m.trees.end(), [&](const TreeSpot& t) { return inside(t.x, -t.z); }), m.trees.end());
        m.lamps.erase(std::remove_if(m.lamps.begin(), m.lamps.end(), [&](const LampSpot& l) { return inside(l.x, -l.z); }), m.lamps.end());
    }
    if (m.trees.size() > 2500) m.trees.resize(2500);
    if (m.lamps.size() > 900) m.lamps.resize(900);

    // ---- water
    if (options.water)
        if (const geo::vt::Layer* wl = tile.find("water")) {
            std::shared_ptr<WaterField> wf;
            auto reg = fields().find(options.archive);
            if (reg != fields().end() && reg->second->zoom() == z) wf = reg->second;
            const TileWater* tw = wf ? wf->tile(x, y) : nullptr;
            for (size_t fi = 0; fi < wl->features.size(); fi++) {
                const geo::vt::Feature& ft = wl->features[fi];
                if (!waterKind(ft)) continue;
                for (size_t pi = 0; pi < ft.polygons.size(); pi++) {
                    const auto rings = ringsOf(ft, f, pi);
                    if (rings.empty() || rings[0].size() < 3) continue;
                    std::vector<V2> outer = clipBox(rings[0], -tileHalf, -tileHalf, tileHalf, tileHalf);
                    outer = cleanRing(outer);
                    if (outer.size() < 3 || std::fabs(areaOf(outer)) < 20) continue;
                    WaterPiece w;
                    w.river = riverFeature(ft);
                    if (tw && fi < tw->level.size() && tw->level[fi] != 0) w.level = tw->level[fi];
                    else {
                        std::vector<double> hs;
                        for (const V2& q : outer) hs.push_back(ground.at(q.x, q.y));
                        std::sort(hs.begin(), hs.end());
                        w.level = hs[hs.size() / 4] - 0.3;
                    }
                    w.lift = (float)frameY(w.level, 0, 0);
                    for (const V2& q : outer) { w.outline.push_back((float)q.x); w.outline.push_back((float)-q.y); }
                    m.water.push_back(std::move(w));
                }
            }
        }
    m.buildSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    return model;
}
} // namespace

std::shared_ptr<const TileModel> buildTileFrom(const geo::vt::Tile& tile, int z, int x, int y, const Options& options, const tiles::Terrain* terrain) {
    return buildImpl(tile, z, x, y, options, terrain, nullptr);
}

std::shared_ptr<const TileModel> buildTile(const geo::vt::Archive& archive, int z, int x, int y, const Options& options, const tiles::Terrain* terrain) {
    geo::vt::Tile data;
    if (!archive.vector(z, x, y, data)) return nullptr;
    const geo::Bounds bounds = dataBounds(archive, z);
    return buildImpl(data, z, x, y, options, terrain, options.suburbs && options.edge > 0 ? nullptr : &bounds);   // with a suburb past the edge the data itself is not thinned
}

bool suburbBlockOn(const Options& options, const geo::Bounds& data, int z, double lon, double lat) {
    int tx, ty;
    double px, py;
    geo::vt::lonLatToTile({ lon, lat }, z, tx, ty, px, py, 4096);
    return sub::blockOn(data, z, options.suburbReach, (int)std::floor((tx * 4096.0 + px) / sub::kCell), (int)std::floor((ty * 4096.0 + py) / sub::kCell));
}

std::shared_ptr<const TileModel> buildSuburbTile(const geo::Bounds& data, int z, int x, int y, const Options& options, const tiles::Terrain* terrain) {
    const double reach = options.suburbReach;
    geo::vt::Tile tile;
    geo::vt::Layer bl, rl, pl;
    bl.name = "buildings"; rl.name = "roads"; pl.name = "pois";
    auto text = [](const char* s) { geo::vt::Value v; v.kind = geo::vt::Value::String; v.text = s; return v; };
    auto num = [](double n) { geo::vt::Value v; v.kind = geo::vt::Value::Number; v.number = n; return v; };
    const double ox = x * 4096.0, oy = y * 4096.0;
    const int c0x = (int)std::floor((ox - sub::kCell) / sub::kCell), c1x = (int)std::floor((ox + 4096 + sub::kCell) / sub::kCell);
    const int c0y = (int)std::floor((oy - sub::kCell) / sub::kCell), c1y = (int)std::floor((oy + 4096 + sub::kCell) / sub::kCell);
    std::map<std::pair<int, int>, bool> exists;
    auto blockExists = [&](int cx, int cy) {
        auto it = exists.find({ cx, cy });
        if (it != exists.end()) return it->second;
        bool any = false;
        for (int lx = 0; lx < 4 && !any; lx++) for (int ly = 0; ly < 4 && !any; ly++) any = sub::lotAt(data, z, reach, cx, cy, lx, ly).house;
        return exists[{ cx, cy }] = any;
    };
    for (int cy = c0y; cy <= c1y; cy++)
        for (int cx = c0x; cx <= c1x; cx++) {
            if (!blockExists(cx, cy)) continue;
            for (int lx = 0; lx < 4; lx++)
                for (int ly = 0; ly < 4; ly++) {
                    const sub::Lot l = sub::lotAt(data, z, reach, cx, cy, lx, ly);
                    if (!l.house) continue;
                    const uint64_t id = mix64((uint64_t)(int64_t)cx * 0x9E3779B1ull ^ (uint64_t)(int64_t)cy * 0x85EBCA77ull ^ (uint64_t)(lx * 4 + ly + 1) * 0xC2B2AE3Dull) | 1;
                    auto P = [&](double gx, double gy) { geo::vt::Pt p; p.x = (int)std::lround(gx - ox); p.y = (int)std::lround(gy - oy); return p; };
                    geo::vt::Feature f;
                    f.type = 3; f.id = id; f.hasId = true;
                    f.tags.push_back({ "kind", text("building") });
                    f.tags.push_back({ "height", num(l.height) });
                    f.polygons.push_back({ { P(l.x0, l.y0), P(l.x1, l.y0), P(l.x1, l.y1), P(l.x0, l.y1) } });
                    bl.features.push_back(std::move(f));
                    if (l.tree) {
                        geo::vt::Feature t;
                        t.type = 1; t.id = id ^ 0x55; t.hasId = true;
                        t.tags.push_back({ "kind", text("tree") });
                        t.points.push_back(P(l.x1 + 12, l.y0 + 14));
                        pl.features.push_back(std::move(t));
                    }
                }
            // streets on the block's west and south edges, and the others where the neighbour is empty
            const double bx = cx * sub::kCell, by = cy * sub::kCell;
            auto road = [&](double ax, double ay, double bx2, double by2) {
                geo::vt::Feature r;
                r.type = 2; r.id = mix64((uint64_t)(int64_t)(ax * 7 + ay * 13 + bx2 * 31 + by2 * 57)) | 1; r.hasId = true;
                r.tags.push_back({ "kind", text("minor_road") });
                geo::vt::Pt a, b;
                a.x = (int)std::lround(ax - ox); a.y = (int)std::lround(ay - oy); b.x = (int)std::lround(bx2 - ox); b.y = (int)std::lround(by2 - oy);
                r.lines.push_back({ a, b });
                rl.features.push_back(std::move(r));
            };
            road(bx, by, bx, by + sub::kCell);
            road(bx, by, bx + sub::kCell, by);
            if (!blockExists(cx + 1, cy)) road(bx + sub::kCell, by, bx + sub::kCell, by + sub::kCell);
            if (!blockExists(cx, cy + 1)) road(bx, by + sub::kCell, bx + sub::kCell, by + sub::kCell);
        }
    tile.layers.push_back(std::move(bl));
    tile.layers.push_back(std::move(rl));
    tile.layers.push_back(std::move(pl));
    Options o = options;
    o.parks = false;
    o.lamps = false;                                                   // a suburb has no mapped lamps and thousands of generated ones would cost more than they show
    const auto built = buildImpl(tile, z, x, y, o, terrain, nullptr);
    auto copy = std::make_shared<TileModel>(*built);
    copy->procedural = true;
    copy->buildingsEstimated = (int)copy->buildings.size();
    return copy;
}

// ---------------------------------------------------------------- the terrain under the city
namespace {
class CityDem : public tiles::DemSource {
public:
    CityDem(std::vector<tiles::DemPtr> base, std::shared_ptr<WaterField> water, geo::Bounds data, double taper, unsigned seed, bool wide, std::string key)
        : base_(std::move(base)), water_(std::move(water)), data_(data), taper_(taper), seed_(seed), wide_(wide), key_(std::move(key)) {}
    bool sample(double lon, double lat, double resolution, double& metres) const override {
        const double mx = radius * DEG * std::cos(lat * DEG), my = radius * DEG;
        const double dx = std::max({ (data_.west - lon) * mx, (lon - data_.east) * mx, 0.0 }), dy = std::max({ (data_.south - lat) * my, (lat - data_.north) * my, 0.0 });
        const double d = std::hypot(dx, dy);
        // With a global height grid behind it the DEM is used wherever it covers: its own edge (tens of kilometres out) blends into the
        // global ground inside Terrain, so the city does not end in a patch of procedural relief a few kilometres from the data. Without
        // one (a clean checkout) the DEM tapers into the procedural relief over `taper_` metres past the data, as before.
        const double w = wide_ ? (taper_ <= 0 && d > 0 ? 0.0 : 1.0) : taper_ <= 0 ? (d > 0 ? 0.0 : 1.0) : 1.0 - smooth01(0, taper_, d);
        if (w <= 0) return false;
        double h = 0;
        bool have = false;
        for (const tiles::DemPtr& s : base_) if (s->sample(lon, lat, resolution, h)) { have = true; break; }
        if (!have) return false;
        if (water_ && d == 0) h = water_->carve(h, lon, lat);          // the canal is carved inside the data only
        if (w < 1) {
            const double proc = tiles::Terrain::procedural(lon, lat, resolution, seed_);
            h = proc + w * (h - proc);
        }
        metres = h;
        return true;
    }
    std::string key() const override { return key_; }
private:
    std::vector<tiles::DemPtr> base_;
    std::shared_ptr<WaterField> water_;
    geo::Bounds data_;
    double taper_;
    unsigned seed_;
    bool wide_;
    std::string key_;
};

// The paint of the ground: the archive's vector picture, faded to nothing over `feather` metres inside the data's edge.
class FeatheredPaint : public tiles::RasterSource {
public:
    std::string credit() const override { return inner_->credit(); }
    FeatheredPaint(tiles::RasterPtr inner, tiles::RasterPtr waterOnly, geo::Bounds data, double feather, std::shared_ptr<WaterField> water, bool suburbs, int zoom, double reach, std::string key)
        : inner_(std::move(inner)), waterOnly_(std::move(waterOnly)), data_(data), feather_(feather), water_(std::move(water)), suburbs_(suburbs), zoom_(zoom), reach_(reach), key_(std::move(key)) {}
    bool sample(double lon, double lat, double resolution, Color& c) const override {
        const double mx = radius * DEG * std::cos(lat * DEG), my = radius * DEG;
        const double inside = std::min({ (lon - data_.west) * mx, (data_.east - lon) * mx, (lat - data_.south) * my, (data_.north - lat) * my });
        if (inside <= 0) {                                             // past the data: the water of the coarser tiles (the Danube), over the suburb's ground where there is one
            Color w;
            if (waterOnly_ && waterOnly_->sample(lon, lat, resolution, w) && w.a > 8) {
                if (suburbs_ && suburbPaint(lon, lat, c)) { const double k = w.a / 255.0; c.r = (unsigned char)std::lround(c.r + (w.r - c.r) * k); c.g = (unsigned char)std::lround(c.g + (w.g - c.g) * k); c.b = (unsigned char)std::lround(c.b + (w.b - c.b) * k); c.a = (unsigned char)std::max<int>(c.a, w.a); return true; }
                c = w;
                return true;
            }
            if (!suburbs_) return false;
            return suburbPaint(lon, lat, c);
        }
        if (!inner_->sample(lon, lat, resolution, c)) return false;
        if (water_) {                                                  // the quay: stone paving on the promenade and its wall, not the map's lawn stretched over a slope
            const double q = water_->quayAt(lon, lat);
            if (q > 0.2) {
                const double m = water_->coverAt(lon, lat);
                const double cell = 0.6, e = lon * mx / cell, n = lat * my / cell;                              // 0.6 m flags of a slightly different stone
                const double j = 0.88 + 0.24 * unit(h64((uint64_t)(int64_t)std::floor(e) * 73856093ull ^ (uint64_t)(int64_t)std::floor(n) * 19349663ull));
                const double joint = (std::fmod(e, 1.0) < 0.06 || std::fmod(n, 1.0) < 0.06) ? 0.82 : 1.0;      // joints between the flags
                const double wall = q < 0.27 ? 0.78 : 1.0;                                                       // the retaining wall is darker
                const double coping = (m < 0.1 && m > 0.0) ? 1.12 : 1.0;                                         // a paler edge at the water
                const double s = j * joint * wall * coping;
                c.r = (unsigned char)std::clamp((int)(0x9a * s), 0, 255); c.g = (unsigned char)std::clamp((int)(0x95 * s), 0, 255); c.b = (unsigned char)std::clamp((int)(0x8a * s), 0, 255);
                c.a = 255;
            }
        }
        if (suburbs_ && inside < 160) {                                // a gentle blend over the data's last 160 m into the suburb's tones, so there is no step at the edge
            double gx, gy;
            globalUnits(lon, lat, gx, gy);
            const unsigned rgb = suburbRgb(gx, gy);
            const double k = 0.5 * (1.0 - smooth01(0, 160, inside));
            c.r = (unsigned char)std::lround(c.r + ((int)((rgb >> 16) & 255) - (int)c.r) * k); c.g = (unsigned char)std::lround(c.g + ((int)((rgb >> 8) & 255) - (int)c.g) * k); c.b = (unsigned char)std::lround(c.b + ((int)(rgb & 255) - (int)c.b) * k);   // signed: an unsigned difference wrapped where the suburb tone was darker, and the channel became noise
        }
        const double f = feather_ <= 0 || suburbs_ ? 1.0 : smooth01(0, feather_, inside);
        c.a = (unsigned char)std::lround(c.a * f);
        return c.a > 0;
    }
    // The colour of the suburb's ground at global tile units (gx, gy): street, house footprint, lawn or garden, by the same lots the geometry uses.
    unsigned suburbRgb(double gx, double gy) const {
        const int cx = (int)std::floor(gx / sub::kCell), cy = (int)std::floor(gy / sub::kCell);
        const double u = gx - cx * sub::kCell, v = gy - cy * sub::kCell;
        unsigned rgb = 0x5f784b;                                         // a garden (tones darker than the plain map: they stand in for the roofs, shade and asphalt of the houses that fade out with distance)
        if (u < sub::kStreet / 2 || u > sub::kCell - sub::kStreet / 2 || v < sub::kStreet / 2 || v > sub::kCell - sub::kStreet / 2) rgb = 0x74726d;   // street
        else {
            const double lot = (sub::kCell - sub::kStreet) / 4;
            const int lx = std::clamp((int)((u - sub::kStreet / 2) / lot), 0, 3), ly = std::clamp((int)((v - sub::kStreet / 2) / lot), 0, 3);
            const sub::Lot l = sub::lotAt(data_, zoom_, reach_, cx, cy, lx, ly);
            if (l.house && gx >= l.x0 && gx <= l.x1 && gy >= l.y0 && gy <= l.y1) rgb = 0x7a7268;
            else if (unit(((uint64_t)(int64_t)std::floor(gx / 70) * 73856093ull) ^ ((uint64_t)(int64_t)std::floor(gy / 70) * 19349663ull)) < 0.25) rgb = 0x6a8453;   // a lawn, a yard
        }
        return rgb;
    }
    void globalUnits(double lon, double lat, double& gx, double& gy) const {
        int tx, ty;
        double px, py;
        geo::vt::lonLatToTile({ lon, lat }, zoom_, tx, ty, px, py, 4096);
        gx = tx * 4096.0 + px; gy = ty * 4096.0 + py;
    }
    // The ground of the procedural suburb at (lon, lat), and an alpha that falls with the density, so the procedural ground shows through more and more.
    // Gaps between neighbourhoods are fields: nothing is painted there.
    bool suburbPaint(double lon, double lat, Color& c) const {
        double gx, gy;
        globalUnits(lon, lat, gx, gy);
        const double dens = sub::density(data_, zoom_, gx, gy, reach_);
        const double a = smooth01(0.0, 0.3, dens);
        if (a <= 0.01) return false;
        // The edge of the ground is the 0.5 contour of the blocks' on/off values interpolated between block centres, seen through a
        // warp of a few tens of metres: rounded and irregular, not the staircase of 80 m cells (the houses stay on their lots).
        const double wx = gx + (sub::vnoise(gx / 1100.0, gy / 1100.0, 31) - 0.5) * sub::kCell * 1.4, wy = gy + (sub::vnoise(gx / 1100.0 + 17.3, gy / 1100.0 + 5.1, 32) - 0.5) * sub::kCell * 1.4;
        const double fx = wx / sub::kCell - 0.5, fy = wy / sub::kCell - 0.5;
        const int ix = (int)std::floor(fx), iy = (int)std::floor(fy);
        const double tx = fx - ix, ty = fy - iy;
        auto on = [&](int i, int j) { return sub::blockOn(data_, zoom_, reach_, i, j) ? 1.0 : 0.0; };
        const double cover = (on(ix, iy) * (1 - tx) + on(ix + 1, iy) * tx) * (1 - ty) + (on(ix, iy + 1) * (1 - tx) + on(ix + 1, iy + 1) * tx) * ty;
        const double edge = smooth01(0.3, 0.7, cover);
        if (edge <= 0.01) return false;
        const unsigned rgb = suburbRgb(gx, gy);
        c.r = (unsigned char)((rgb >> 16) & 255); c.g = (unsigned char)((rgb >> 8) & 255); c.b = (unsigned char)(rgb & 255);
        c.a = (unsigned char)std::lround(255 * std::pow(a, 0.8) * edge);
        return true;
    }
    std::string key() const override { return key_; }
private:
    tiles::RasterPtr inner_, waterOnly_;
    geo::Bounds data_;
    double feather_;
    std::shared_ptr<WaterField> water_;
    bool suburbs_ = false;
    int zoom_ = 15;
    double reach_ = 2600;
    std::string key_;
};
} // namespace

tiles::TerrainOptions streetTerrain(const tiles::TerrainOptions& base, const Options& options, double taper) {
    const std::shared_ptr<const geo::vt::Archive> a = geo::vt::openArchive(options.archive);
    const int z = zoomFor(*a, options.zoom);
    const std::string key = options.archive + "|" + std::to_string(z);
    auto it = fields().find(options.archive);
    tiles::TerrainOptions plain = base;
    std::shared_ptr<tiles::Terrain> uncarved = std::make_shared<tiles::Terrain>(plain);
    std::string dk;
    for (const auto& d : base.dem) dk += d->key() + ";";
    const std::string fkey = key + "|" + dk;
    static std::map<std::string, std::shared_ptr<WaterField>> byKey;
    std::shared_ptr<WaterField> wf;
    auto bk = byKey.find(fkey);
    if (bk != byKey.end()) wf = bk->second; else wf = byKey[fkey] = std::make_shared<WaterField>(a, z, uncarved);
    fields()[options.archive] = wf;
    (void)it;
    tiles::TerrainOptions out = base;
    out.dem.clear();
    char tag[96];
    std::snprintf(tag, sizeof tag, "|taper%g|s%u", taper, base.seed);
    const bool wide = base.procedural && (base.global || (base.globalHeights && earthdata::haveHeights()));
    out.dem.push_back(std::make_shared<CityDem>(base.dem, wf, dataBounds(*a, z), taper, base.seed, wide, "city:" + fkey + tag + (wide ? "|wide" : "")));
    return out;
}

tiles::RasterPtr groundPaint(const Options& options, double feather) {
    const std::shared_ptr<const geo::vt::Archive> a = geo::vt::openArchive(options.archive);
    geo::vt::Style s;
    s.earth = 0xb4aca0ff; s.park = 0x6e9a56ff; s.landuse = 0xb2b89cff; s.natural = 0x86b070ff; s.water = 0x4d6366ff; s.building = 0x8d857aff;
    s.roads = false; s.buildings = true; s.outlines = false; s.minZoom = options.drapeMinZoom;
    tiles::RasterPtr inner = tiles::rasterVector(options.archive, s);
    tiles::RasterPtr water;                                           // past the data's edge: the water only, from the same tiles
    if (options.drapeWater) {
        geo::vt::Style w;
        w.earth = w.landuse = w.natural = w.park = w.building = w.road = w.minorRoad = w.path = w.rail = 0;
        w.water = 0x4d6366ff; w.roads = false; w.buildings = false; w.outlines = false; w.minZoom = options.drapeMinZoom;
        water = tiles::rasterVector(options.archive, w);
    }
    char tag[64];
    std::snprintf(tag, sizeof tag, "|f%g|z%d%d", feather, options.drapeMinZoom, (int)options.drapeWater);
    const auto wf = fields().find(options.archive);
    return std::make_shared<FeatheredPaint>(inner, water, dataBounds(*a, zoomFor(*a, options.zoom)), feather, wf == fields().end() ? nullptr : wf->second, options.suburbs && feather > 0, zoomFor(*a, options.zoom), options.suburbReach, "feather:" + inner->key() + tag + "|bank|sub" + std::to_string(options.suburbs && feather > 0) + "r" + std::to_string((int)options.suburbReach));
}

// ---------------------------------------------------------------- roofs for a flight to clear
namespace {
bool insideFootprint(const BuildingInfo& b, double x, double z) {
    bool in = false;
    const size_t n = b.corner.size() / 3;
    for (size_t i = 0, j = n ? n - 1 : 0; i < n; j = i++) {
        const double xi = b.corner[i * 3], zi = b.corner[i * 3 + 1], xj = b.corner[j * 3], zj = b.corner[j * 3 + 1];
        if ((zi > z) != (zj > z) && x < (xj - xi) * (z - zi) / (zj - zi) + xi) in = !in;
    }
    return in;
}
} // namespace

std::function<double(double, double)> obstacleField(const Options& options, std::shared_ptr<const tiles::Terrain> terrain) {
    struct State {
        Options options;
        std::shared_ptr<const geo::vt::Archive> archive;
        std::shared_ptr<const tiles::Terrain> terrain;
        int zoom = 15, x0 = 0, y0 = 0, x1 = -1, y1 = -1;
        geo::Bounds data;
        std::string key;
        std::string prefix;                      // the cache key of this field: models are pure, so every field with the same inputs shares them
    };
    auto st = std::make_shared<State>();
    st->options = options;
    st->archive = geo::vt::openArchive(options.archive);
    st->terrain = terrain;
    st->zoom = zoomFor(*st->archive, options.zoom);
    st->data = dataBounds(*st->archive, st->zoom);
    char tag[160];
    std::snprintf(tag, sizeof tag, "|z%d|e%g|s%d|r%g|f%g|", st->zoom, options.edge, options.suburbs, options.suburbReach, options.floorHeight);
    st->prefix = options.archive + tag + (terrain ? terrain->key() : std::string("flat")) + "/";
    double px, py;
    geo::vt::lonLatToTile({ st->data.west + 1e-9, st->data.north - 1e-9 }, st->zoom, st->x0, st->y0, px, py);
    geo::vt::lonLatToTile({ st->data.east - 1e-9, st->data.south + 1e-9 }, st->zoom, st->x1, st->y1, px, py);
    return [st](double lon, double lat) -> double {
        int tx, ty;
        double px, py;
        geo::vt::lonLatToTile({ lon, lat }, st->zoom, tx, ty, px, py);
        const bool inData = tx >= st->x0 && tx <= st->x1 && ty >= st->y0 && ty <= st->y1;
        if (!inData && !(st->options.suburbs && st->options.edge > 0)) return -1e30;
        const std::string key = st->prefix + std::to_string(tx) + "/" + std::to_string(ty);
        static std::map<std::string, std::shared_ptr<const TileModel>> models;
        auto it = models.find(key);
        if (it == models.end()) {
            std::shared_ptr<const TileModel> m = inData ? buildTile(*st->archive, st->zoom, tx, ty, st->options, st->terrain.get())
                                                        : buildSuburbTile(st->data, st->zoom, tx, ty, st->options, st->terrain.get());
            it = models.emplace(key, m).first;
        }
        const TileModel* m = it->second.get();
        if (!m) return -1e30;
        const double e = (lon - m->lon) * DEG * radius * std::cos(m->lat * DEG), n = (lat - m->lat) * DEG * radius;
        double top = -1e30;
        for (const BuildingInfo& b : m->buildings)
            if (insideFootprint(b, e, -n)) top = std::max(top, b.base + b.top);
        return top;
    };
}

} } } // rmtn::planet::street
