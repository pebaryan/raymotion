// planet_lines.cpp -- planet:: S7b of 0.16: rivers and country borders as thin screen-width lines on the ground.
// See include/rmtn/planet_lines.hpp and docs/planet.md ("S7b").
#include "rmtn/planet_lines.hpp"
#include <rlgl.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <map>
#include <mutex>
#include <unordered_map>

namespace rmtn {
namespace planet {
namespace lines {

namespace {
constexpr double DEG = kPi / 180;
std::atomic<int> gBreak{ 0 };

double smooth(double a, double b, double x) {                       // 0 at a, 1 at b (either order)
    if (a == b) return x >= a ? 1.0 : 0.0;
    const double t = std::clamp((x - a) / (b - a), 0.0, 1.0);
    return t * t * (3 - 2 * t);
}

// ---------------------------------------------------------------- the data, in 2 degree buckets
struct Seg { float lon0, lat0, lon1, lat1, lengthKm; };
struct Bucket {
    DVec3 centre;                                                   // unit vector
    double cap = 0;                                                 // angular radius of what it holds, radians
    std::vector<Seg> segs;
};
struct Set { std::vector<Bucket> buckets; size_t segments = 0; };

constexpr double kCell = 2.0;
DVec3 unitAt(double lon, double lat) { const double cl = std::cos(lat * DEG); return { cl * std::cos(lon * DEG), cl * std::sin(lon * DEG), std::sin(lat * DEG) }; }

double kmBetween(double lon0, double lat0, double lon1, double lat1) {
    return std::acos(std::clamp(dot(unitAt(lon0, lat0), unitAt(lon1, lat1)), -1.0, 1.0)) * radius / 1000.0;
}

class Builder {
public:
    void add(const Seg& s) {
        // The bucket of the segment's middle: a segment is far shorter than a bucket, and the bucket's cap has a margin for it.
        const double lon = 0.5 * (s.lon0 + s.lon1), lat = 0.5 * (s.lat0 + s.lat1);
        const int ix = (int)std::floor((lon + 180.0) / kCell), iy = (int)std::floor((lat + 90.0) / kCell);
        by_[(int64_t)iy * 1000 + ix].push_back(s);
    }
    Set finish() {
        Set out;
        for (auto& [key, segs] : by_) {
            const int iy = (int)(key / 1000), ix = (int)(key % 1000);
            Bucket b;
            const double lon = -180.0 + (ix + 0.5) * kCell, lat = -90.0 + (iy + 0.5) * kCell;
            b.centre = unitAt(lon, lat);
            double cap = 0;
            for (const Seg& s : segs) {
                cap = std::max(cap, std::acos(std::clamp(dot(b.centre, unitAt(s.lon0, s.lat0)), -1.0, 1.0)));
                cap = std::max(cap, std::acos(std::clamp(dot(b.centre, unitAt(s.lon1, s.lat1)), -1.0, 1.0)));
            }
            b.cap = cap + 0.002;
            b.segs = std::move(segs);
            out.segments += b.segs.size();
            out.buckets.push_back(std::move(b));
        }
        return out;
    }
private:
    std::map<int64_t, std::vector<Seg>> by_;
};

void addPolyline(Builder& b, const std::vector<geo::LonLat>& pts, bool length) {
    double km = 0;
    if (length) for (size_t i = 0; i + 1 < pts.size(); i++) km += kmBetween(pts[i].lon, pts[i].lat, pts[i + 1].lon, pts[i + 1].lat);
    for (size_t i = 0; i + 1 < pts.size(); i++) {
        if (std::fabs(pts[i + 1].lon - pts[i].lon) > 180.0) continue;           // across the antimeridian: skip the one segment
        b.add({ (float)pts[i].lon, (float)pts[i].lat, (float)pts[i + 1].lon, (float)pts[i + 1].lat, (float)km });
    }
}

Set riversAt(geo::Detail d) {
    Builder b;
    for (const geo::Feature& f : geo::rivers(d).features)
        for (const auto& line : f.geometry.lines) addPolyline(b, line, true);
    return b.finish();
}

// The edges two countries share. Natural Earth's countries are built so that a shared border has the same vertices on both
// sides; an edge seen once is a coast, and is left to the tiles.
Set bordersAt(geo::Detail d) {
    struct Key { int64_t a, b; bool operator==(const Key& o) const { return a == o.a && b == o.b; } };
    struct KeyHash { size_t operator()(const Key& k) const { return (size_t)(k.a * 1000003ull ^ k.b * 7919ull); } };
    struct Edge { float lon0, lat0, lon1, lat1; int owner; int seen; };
    std::unordered_map<Key, Edge, KeyHash> edges;
    auto q = [](const geo::LonLat& p) { return (int64_t)std::llround((p.lon + 200.0) * 1e4) * 4000000ll + (int64_t)std::llround((p.lat + 100.0) * 1e4); };
    int owner = 0;
    for (const geo::Feature& f : geo::countries(d).features) {
        owner++;
        for (const auto& polygon : f.geometry.polygons)
            for (const geo::Ring& ring : polygon) {
                const size_t n = ring.size();
                for (size_t i = 0; i < n; i++) {
                    const geo::LonLat &p = ring[i], &r = ring[(i + 1) % n];
                    int64_t ka = q(p), kb = q(r);
                    if (ka == kb) continue;
                    const Key k{ std::min(ka, kb), std::max(ka, kb) };
                    auto it = edges.find(k);
                    if (it == edges.end()) edges.emplace(k, Edge{ (float)p.lon, (float)p.lat, (float)r.lon, (float)r.lat, owner, 1 });
                    else if (it->second.owner != owner) it->second.seen++;
                }
            }
    }
    std::vector<std::pair<std::pair<int64_t, int64_t>, Edge>> shared;          // sorted, so the order does not depend on the hash table
    for (const auto& [k, e] : edges)
        if (e.seen >= 2 && std::fabs(e.lon1 - e.lon0) < 180.f) shared.push_back({ { k.a, k.b }, e });
    std::sort(shared.begin(), shared.end(), [](const auto& x, const auto& y) { return x.first < y.first; });
    Builder b;
    for (const auto& s : shared) b.add({ s.second.lon0, s.second.lat0, s.second.lon1, s.second.lat1, 0 });
    return b.finish();
}

const Set& riverSet(geo::Detail d) {
    static std::mutex m;
    static std::map<int, Set> all;
    std::lock_guard<std::mutex> lock(m);
    auto it = all.find((int)d);
    return it != all.end() ? it->second : all.emplace((int)d, riversAt(d)).first->second;
}
const Set& borderSet(geo::Detail d) {
    static std::mutex m;
    static std::map<int, Set> all;
    std::lock_guard<std::mutex> lock(m);
    auto it = all.find((int)d);
    return it != all.end() ? it->second : all.emplace((int)d, bordersAt(d)).first->second;
}

// ---------------------------------------------------------------- one frame
struct Proj {
    DVec3 pos, fwd, up, right;
    double tanY, tanX, K;
    int W, H;
    Proj(const Camera& c, int w, int h) : pos(c.position), W(w), H(h) {
        fwd = normalize(c.forward);
        right = normalize(cross(fwd, c.up));
        up = cross(right, fwd);
        tanY = std::tan(c.fov * 0.5 * DEG);
        tanX = tanY * (double)w / (double)h;
        K = (double)h / (2 * tanY);
    }
    double operator()(const DVec3& p, double& x, double& y) const {
        const DVec3 d = p - pos;
        const double z = dot(d, fwd);
        if (z <= 1e-3) return z;
        x = W * 0.5 + dot(d, right) / z / tanX * W * 0.5;
        y = H * 0.5 - dot(d, up) / z / tanY * H * 0.5;
        return z;
    }
};

struct Vertex { double x = 0, y = 0, z = 0, alpha = 0; bool ok = false; };

double outsideBy(const geo::Bounds& b, double lon, double lat) {       // metres outside a box (0 inside)
    const double my = radius * DEG, mx = my * std::cos(lat * DEG);
    const double dx = std::max({ (b.west - lon) * mx, (lon - b.east) * mx, 0.0 }), dy = std::max({ (b.south - lat) * my, (lat - b.north) * my, 0.0 });
    return std::hypot(dx, dy);
}

struct Frame {
    const Camera& cam;
    const Options& o;
    const Proj pj;
    const g3d::DepthPicture* depth;
    double R;                                                          // pixels scale: height / 1080
    Frame(const Camera& c, const Options& op, int w, int h, const g3d::DepthPicture* d) : cam(c), o(op), pj(c, w, h), depth(d), R((double)h / 1080.0) {}
};

// The share of a vertex that shows: the window of its ground resolution, the horizon, the depth picture, the places the city covers.
Vertex vertexAt(const Frame& f, Kind kind, double lonF, double latF, double lengthKm, double weight) {
    Vertex v;
    const double h = std::max(0.0, earthdata::height(lonF, latF));       // NaN (no grid) fails max(0, NaN) the right way: 0
    const DVec3 u = unitAt(lonF, latF), P = u * (radius + (std::isnan(h) ? 0.0 : h));
    v.z = f.pj(P, v.x, v.y);
    if (v.z <= 1.0) return v;
    const double mpp = v.z / f.pj.K;
    double a = weight;
    if (kind == Kind::River) {
        const double far = std::clamp(3.0 * lengthKm, 300.0, 6000.0);
        a *= smooth(f.o.riverGone, f.o.riverNear, mpp) * (1.0 - smooth(far, 1.7 * far, mpp));
    } else a *= smooth(f.o.borderGone, f.o.borderNear, mpp) * (1.0 - smooth(f.o.borderFar, 1.7 * f.o.borderFar, mpp));
    if (a <= 0.003) return v;
    if (f.o.occlusion) {
        const DVec3 toCam = f.cam.position - P;
        a *= smooth(0.0, 0.004, dot(u, normalize(toCam)));               // the sine of the elevation of the camera seen from there: below the horizon, nothing
        if (a <= 0.003) return v;
        if (f.depth && f.depth->valid && f.depth->width > 0) {
            const double sc = (double)f.depth->width / std::max(1, f.pj.W);
            const double tol = 0.008 * v.z + 2.0 + 2.5 * mpp;
            int seen = 0, tot = 0;
            for (int k = 0; k < 5; k++) {
                const int px = (int)std::lround(v.x * sc) + (k == 1) * 2 - (k == 2) * 2, py = (int)std::lround(v.y * sc) + (k == 3) * 2 - (k == 4) * 2;
                tot++;
                if (px < 0 || py < 0 || px >= f.depth->width || py >= f.depth->height || !(f.depth->distance(px, py) < v.z - tol)) seen++;
            }
            a *= smooth(0.3, 0.8, (double)seen / tot);
        }
    }
    for (const geo::Bounds& b : f.o.avoid) {
        const double d = outsideBy(b, lonF, latF);
        a *= smooth(0.0, std::max(f.o.avoidFade, 1.0), d);
    }
    if (kind == Kind::River)
        for (const geo::Bounds& b : f.o.avoidRivers) a *= smooth(0.0, std::max(f.o.avoidRiversFade, 1.0), outsideBy(b, lonF, latF));
    v.alpha = a;
    v.ok = a > 0.003;
    return v;
}

// A bucket can show anything only if some of it is above the horizon and in front.
bool bucketVisible(const Frame& f, const Bucket& b, double& distance) {
    const DVec3 c = b.centre * radius, d = c - f.cam.position;
    distance = length(d);
    const double camR = length(f.cam.position);
    const double horizon = camR > radius ? std::acos(radius / camR) : 0.0;
    if (std::acos(std::clamp(dot(b.centre, normalize(f.cam.position)), -1.0, 1.0)) > horizon + b.cap + 0.01) return false;
    // In the view cone (its half angle on the diagonal), widened by the angle the bucket's cap covers from here.
    const double ang = std::acos(std::clamp(dot(normalize(d), f.pj.fwd), -1.0, 1.0));
    const double aspect = (double)f.pj.W / f.pj.H;
    const double half = std::atan(f.pj.tanY * std::sqrt(1.0 + aspect * aspect));
    return ang < half + std::atan2(b.cap * radius, std::max(distance, 1.0)) + 0.05;
}

void layBucket(const Frame& f, const Bucket& b, Kind kind, double weight, Layout& out) {
    Stroke* cur = nullptr;
    const double width = kind == Kind::River ? f.o.riverWidth : f.o.borderWidth;
    double lastLon = 1e9, lastLat = 1e9;
    Vertex last;
    for (const Seg& s : b.segs) {
        Vertex a, c;
        const bool chained = cur && s.lon0 == lastLon && s.lat0 == lastLat;
        if (!chained) cur = nullptr;                                                    // a gap in the chain starts a new stroke
        a = chained ? last : vertexAt(f, kind, s.lon0, s.lat0, s.lengthKm, weight);
        c = vertexAt(f, kind, s.lon1, s.lat1, s.lengthKm, weight);
        lastLon = s.lon1; lastLat = s.lat1; last = c;
        if (!(a.z > 1.0 && c.z > 1.0) || (!a.ok && !c.ok)) { cur = nullptr; continue; }
        const double m = 40.0 * f.R;
        if ((a.x < -m && c.x < -m) || (a.x > f.pj.W + m && c.x > f.pj.W + m) || (a.y < -m && c.y < -m) || (a.y > f.pj.H + m && c.y > f.pj.H + m)) { cur = nullptr; continue; }
        if (!cur) {
            out.strokes.emplace_back();
            cur = &out.strokes.back();
            cur->kind = kind;
            cur->width = (float)(gBreak.load() == 1 ? 3000.0 / std::max(1e-6, 0.5 * (a.z + c.z) / f.pj.K) : width * f.R);
            cur->x.push_back((float)a.x); cur->y.push_back((float)a.y); cur->alpha.push_back((float)a.alpha);
        }
        cur->x.push_back((float)c.x); cur->y.push_back((float)c.y); cur->alpha.push_back((float)c.alpha);
        out.segments++;
    }
}

void layKind(const Frame& f, Kind kind, const Set& set, double weight, Layout& out) {
    if (weight <= 0.003) return;
    for (const Bucket& b : set.buckets) {
        double dist = 0;
        if (!bucketVisible(f, b, dist)) continue;
        // The coarse end of the window is the same for the whole bucket to within a bucket's size; skip what cannot show.
        const double mpp = std::max(0.0, dist - b.cap * radius) / f.pj.K;
        if (kind == Kind::River ? mpp > 1.7 * 6000.0 : mpp > 1.7 * f.o.borderFar) continue;
        out.buckets++;
        layBucket(f, b, kind, weight, out);
    }
}

// Natural Earth at one scale or two, by the ground resolution under the camera's view.
void detailsFor(double mpp, geo::Detail& coarse, geo::Detail& fine, double& w) {
    const geo::DetailMix m = geo::detailFor(mpp, true);
    coarse = m.coarse == geo::Detail::M110 ? geo::Detail::M50 : m.coarse;
    fine = m.fine == geo::Detail::M110 ? geo::Detail::M50 : m.fine;
    w = m.fineWeight;
}

Set customSet(const std::vector<std::vector<geo::LonLat>>& data, bool length) {
    Builder b;
    for (const auto& line : data) addPolyline(b, line, length);
    return b.finish();
}
} // namespace

double metresPerPixel(double distance, double fov, int height) { return distance / ((double)height / (2 * std::tan(fov * 0.5 * DEG))); }
void testBreak(int what) { gBreak.store(what); }
int borderSegments(geo::Detail scale) { return (int)borderSet(scale).segments; }

Layout layout(const Camera& camera, int width, int height, const Options& options, const g3d::DepthPicture* depth) {
    Layout out;
    out.width = width; out.height = height;
    if (width < 8 || height < 8) return out;
    const Frame f(camera, options, width, height, depth);
    if (options.useData) {
        static std::mutex m;
        std::lock_guard<std::mutex> lock(m);
        if (options.rivers) layKind(f, Kind::River, customSet(options.riverData, true), 1.0, out);
        if (options.borders) layKind(f, Kind::Border, customSet(options.borderData, false), 1.0, out);
        return out;
    }
    // The ground resolution at the nearest ground the camera sees decides the scale of the data (a mix of two near its limits).
    const double alt = std::max(10.0, length(camera.position) - radius);
    const double mppView = alt / f.pj.K;
    geo::Detail coarse, fine;
    double w;
    detailsFor(mppView, coarse, fine, w);
    for (const Kind kind : { Kind::Border, Kind::River }) {
        if (kind == Kind::River ? !options.rivers : !options.borders) continue;
        auto set = [&](geo::Detail d) -> const Set& { return kind == Kind::River ? riverSet(d) : borderSet(d); };
        if (fine == coarse) layKind(f, kind, set(coarse), 1.0, out);
        else { layKind(f, kind, set(coarse), 1.0 - w, out); layKind(f, kind, set(fine), w, out); }
    }
    return out;
}

void draw(const Layout& layout, const Ctx& c, Rectangle vp, const Options& options) {
    if (layout.strokes.empty()) return;
    rlDrawRenderBatchActive();
    auto at = [&](float x, float y) { return mapP(c, { vp.x + x, vp.y + y }); };
    for (const Stroke& s : layout.strokes) {
        const Color base = s.kind == Kind::River ? options.river : options.border;
        const float k = s.kind == Kind::River ? 0.9f : 0.78f;
        for (size_t i = 0; i + 1 < s.x.size(); i++) {
            const float a = 0.5f * (s.alpha[i] + s.alpha[i + 1]) * c.a;
            if (a < 0.01f) continue;
            const Vector2 p0 = at(s.x[i], s.y[i]), p1 = at(s.x[i + 1], s.y[i + 1]);
            Color soft = base, core = base;
            soft.a = (unsigned char)std::clamp((int)std::lround(255.0f * a * 0.26f), 0, 255);
            core.a = (unsigned char)std::clamp((int)std::lround(255.0f * a * k), 0, 255);
            DrawLineEx(p0, p1, (s.width + 1.7f) * c.s, soft);
            DrawLineEx(p0, p1, s.width * c.s, core);
        }
    }
    rlDrawRenderBatchActive();
}

void addLines(World& world, g3d::Scene& scene, const Options& options) {
    std::weak_ptr<World> weak = world.shared_from_this();
    scene.depthPicture.want = options.occlusion;
    scene.underlay = [weak, options](int t, g3d::Scene& s, const Ctx& c, Rectangle vp) {
        const auto w = weak.lock();
        if (!w || !w->camera || vp.width < 8 || vp.height < 8) return;
        const Layout L = layout(w->camera(t), (int)std::lround(vp.width), (int)std::lround(vp.height), options, s.depthPicture.valid ? &s.depthPicture : nullptr);
        draw(L, c, vp, options);
    };
}

} } } // rmtn::planet::lines
