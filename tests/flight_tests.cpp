// flight_tests.cpp -- planet:: S7: the flight from orbit to the street (docs/planet.md, "S7").
//
// Path maths only, no window. Every check that guards a feature is run again with the feature broken
// (FlightOptions::debugBreak) and must fail.
#include "rmtn/raymotion.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <map>
#include <random>
#include <string>
#include <vector>

using namespace rmtn;
namespace pl = rmtn::planet;
namespace tl = rmtn::planet::tiles;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("  FAILED %s:%d  %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static const double DEG = pl::kPi / 180;
static double sq(double x) { return x * x; }

static std::shared_ptr<const tl::Terrain> viennaTerrain() {
    static std::shared_ptr<const tl::Terrain> t = [] {
        tl::TerrainOptions o;
        o.dem.push_back(tl::demXyz(std::filesystem::path(media::resolve("data/geo/vienna/vienna.pmtiles")).parent_path().string() + "/dem"));
        return std::make_shared<const tl::Terrain>(o);
    }();
    return t;
}
static std::shared_ptr<const tl::Terrain> proceduralTerrain() { static auto t = std::make_shared<const tl::Terrain>(); return t; }

// The journey of the example: orbit, region, city, block, street in Vienna.
static pl::Journey vienna() { return pl::spaceToStreet("Vienna", 0, 0); }
static pl::FlightOptions viennaOptions(int debugBreak = 0) {
    pl::FlightOptions o;
    o.terrain = viennaTerrain();
    o.seconds = 24;
    o.debugBreak = debugBreak;
    return o;
}

// ---------------------------------------------------------------- 1. the curve itself
static void leg() {
    std::printf("[flight] van Wijk's curve\n");
    struct Case { double d, w0, w1, rho; };
    const Case cases[] = { { 1.0e6, 2.0e6, 300, 1.41421356 }, { 5.0e4, 800, 800, 1.41421356 }, { 3.0e3, 90, 7000, 1.0 }, { 2.0e5, 4.0e7, 50, 2.0 }, { 0, 1.0e7, 2, 1.41421356 }, { 800, 6, 6, 0.8 } };
    double worstEnd = 0, worstSpeed = 0;
    for (const Case& c : cases) {
        const pl::Leg L = pl::makeLeg(c.d, c.w0, c.w1, c.rho);
        worstEnd = std::max({ worstEnd, std::fabs(L.width(L.length) / c.w1 - 1), c.d > 0 ? std::fabs(L.pan(L.length) - 1) : 0.0, std::fabs(L.width(0) / c.w0 - 1), std::fabs(L.pan(0)) });
        // The metric speed, (rho^2 du / w ds)^2 + (d ln w / ds)^2, is rho^2 all along the leg.
        const int n = 400;
        for (int i = 1; i < n; i++) {
            const double s = L.length * i / n, h = L.length * 1e-6;
            const double dln = (std::log(L.width(s + h)) - std::log(L.width(s - h))) / (2 * h);
            const double du = c.d * (L.pan(s + h) - L.pan(s - h)) / (2 * h);
            const double speed = std::sqrt(sq(c.rho * c.rho * du / L.width(s)) + dln * dln);
            worstSpeed = std::max(worstSpeed, std::fabs(speed / c.rho - 1));
        }
    }
    std::printf("  6 legs: end point and width off by %.2e (relative); metric speed varies by %.2e\n", worstEnd, worstSpeed);
    CHECK(worstEnd < 1e-6);
    CHECK(worstSpeed < 1e-3);
    // A pure zoom is exponential: the same factor in equal steps.
    const pl::Leg z = pl::makeLeg(0, 1.0e7, 10, 1.41421356);
    const double r1 = z.width(z.length * 0.25) / z.width(0), r2 = z.width(z.length * 0.5) / z.width(z.length * 0.25);
    std::printf("  pure zoom: width ratio over two equal quarters %.6f and %.6f\n", r1, r2);
    CHECK(std::fabs(r1 - r2) < 1e-9);
}

// ---------------------------------------------------------------- 2. perceived speed
// Where the ray through NDC (x, y) (half-heights from the centre) meets the sphere of radius `rg`; false if it misses.
static bool hitSphere(const pl::Camera& c, double x, double y, double rg, pl::DVec3& hit) {
    const double th = std::tan(c.fov * 0.5 * DEG);
    const pl::DVec3 right = pl::normalize(pl::cross(c.forward, c.up));
    const pl::DVec3 d = pl::normalize(c.forward + right * (x * th) + c.up * (y * th));
    const double b = pl::dot(c.position, d), cc = pl::dot(c.position, c.position) - rg * rg, disc = b * b - cc;
    if (disc < 0) return false;
    const double t = -b - std::sqrt(disc);
    if (t <= 0) return false;
    hit = c.position + d * t;
    return true;
}
static bool project(const pl::Camera& c, const pl::DVec3& p, double& x, double& y) {
    const pl::DVec3 v = p - c.position, right = pl::normalize(pl::cross(c.forward, c.up));
    const double z = pl::dot(v, c.forward), th = std::tan(c.fov * 0.5 * DEG);
    if (z <= 0) return false;
    x = pl::dot(v, right) / z / th; y = pl::dot(v, c.up) / z / th;
    return true;
}
// The image flow, in pixels, of the ground at three points round the centre of the picture (left, right, below, a quarter of the
// half-height out) between two cameras, from the camera path and the distance to the ground: the mean of those that see ground.
static double flowPx(const pl::Camera& a, const pl::Camera& b, double groundHeight, int heightPx) {
    const double pts[3][2] = { { 0.25, 0 }, { -0.25, 0 }, { 0, -0.25 } };
    double sum = 0;
    int n = 0;
    for (const auto& p : pts) {
        pl::DVec3 hit;
        double x, y;
        if (!hitSphere(a, p[0], p[1], pl::radius + groundHeight, hit) || !project(b, hit, x, y)) continue;
        sum += std::hypot(x - p[0], y - p[1]) * heightPx * 0.5;
        n++;
    }
    return n ? sum / n : -1;
}
struct FlowRun { double lo = 1e30, hi = 0, median = 0, at0 = 0, at1 = 0; int frames = 0; };
static FlowRun flowRun(const pl::Flight& f, double uFrom, double uTo, int frames, double groundHeight) {
    FlowRun r;
    std::vector<double> v;
    for (int i = 0; i + 1 < frames; i++) {
        const double u = uFrom + (uTo - uFrom) * i / (frames - 1), un = uFrom + (uTo - uFrom) * (i + 1) / (frames - 1);
        const double fl = flowPx(f.camera(u), f.camera(un), groundHeight, 1080);
        if (fl < 0) continue;
        v.push_back(fl);
        r.lo = std::min(r.lo, fl); r.hi = std::max(r.hi, fl);
    }
    std::sort(v.begin(), v.end());
    r.frames = (int)v.size();
    r.median = v[v.size() / 2];
    r.at0 = v.front(); r.at1 = v.back();
    return r;
}
static void perceivedSpeed() {
    std::printf("[flight] perceived speed across the descent\n");
    const pl::Journey j = vienna();
    const int frames = 720;     // 24 s at 30 fps; one frame is 1/720 of u, so the flow is px per frame
    // The ease is left out: the speed ramps up and down over the first and last 6 % of the time.
    const pl::Flight good(j.keys, viennaOptions());
    for (int i = 0; i <= 8; i++) {
        const double u = 0.10 + 0.8 * i / 8;
        const pl::FlightState s = good.at(u);
        std::printf("    u %.2f  distance %10.1f m  altitude %10.1f m  flow %.2f px/frame\n", u, s.distance, s.altitude, flowPx(good.camera(u), good.camera(u + 1.0 / 720), 170, 1080));
    }
    const FlowRun a = flowRun(good, 0.10, 0.90, frames * 4 / 5, 170);
    std::printf("  van Wijk: flow near the picture centre %.2f .. %.2f px/frame (median %.2f), spread %.2fx over %d frames, from 12 000 km to 40 m\n", a.lo, a.hi, a.median, a.hi / a.lo, a.frames);
    pl::Flight linear(j.keys, viennaOptions(1));
    const FlowRun b = flowRun(linear, 0.10, 0.90, frames * 4 / 5, 170);
    std::printf("  distance linear in time: %.4f .. %.2f px/frame, spread %.0fx\n", b.lo, b.hi, b.hi / std::max(b.lo, 1e-9));
    CHECK(a.hi / a.lo < 3.0);
    CHECK(b.hi / b.lo > 8 * (a.hi / a.lo));
    // Across the waypoints: the flow just before and after each key has no step (the join is rounded and the speed carries through).
    double worstStep = 0;
    for (int i = 1; i < 4; i++) {
        const double tk = good.keyTime(i);
        const double before = flowPx(good.camera(tk - 0.01), good.camera(tk - 0.01 + 1.0 / 720), 170, 1080), after = flowPx(good.camera(tk + 0.01), good.camera(tk + 0.01 + 1.0 / 720), 170, 1080);
        worstStep = std::max(worstStep, std::max(before, after) / std::min(before, after));
        std::printf("  key %d at u %.3f: flow %.2f before, %.2f after\n", i, tk, before, after);
    }
    CHECK(worstStep < 1.6);
}

// ---------------------------------------------------------------- 3. clearance
struct ClearRun { double minClear = 1e30, minAlt = 1e30, worstU = 0; int frames = 0, below = 0; };
static ClearRun clearanceRun(const std::vector<pl::Waypoint>& keys, const pl::FlightOptions& o, int frames, double minWanted) {
    const pl::Flight f(keys, o);
    ClearRun r;
    for (int i = 0; i < frames; i++) {
        const double u = (double)i / (frames - 1);
        const pl::Camera c = f.camera(u);
        const pl::Geo g = pl::toGeo(c.position);
        const double ground = o.terrain->height(g.lon, g.lat, std::max(2.0, g.alt * 0.02));
        const double clear = g.alt - ground;
        if (clear < r.minClear) { r.minClear = clear; r.worstU = u; }
        if (clear < minWanted) r.below++;
        r.minAlt = std::min(r.minAlt, g.alt);
    }
    r.frames = frames;
    return r;
}
// A low flight along a line, legs 1.5 km long, `agl` metres above the ground at every waypoint and 600 m from the point looked at.
static std::vector<pl::Waypoint> lowPath(const tl::Terrain& t, double lon0, double lat0, double lon1, double lat1, int legs, double agl, double distance) {
    std::vector<pl::Waypoint> k;
    for (int i = 0; i <= legs; i++) {
        const double f = (double)i / legs;
        k.push_back({ { lon0 + (lon1 - lon0) * f, lat0 + (lat1 - lat0) * f, agl }, distance, 90.0 + 20.0 * std::sin(f * 3), -9, 45 });
    }
    return k;
}
static void clearance() {
    std::printf("[flight] clearance from the terrain\n");
    // The procedural range: 24.5 E 47.0 N is inside the Carpathian-like ridges of the procedural terrain (peaks of 3 to 4.5 km).
    pl::FlightOptions o;
    o.terrain = proceduralTerrain();
    o.seconds = 40;
    const auto keys = lowPath(*o.terrain, 24.3, 47.1, 25.4, 47.3, 60, 40, 500);
    const ClearRun on = clearanceRun(keys, o, 4000, o.minClearance);
    pl::FlightOptions broken = o; broken.debugBreak = 3;
    const ClearRun off = clearanceRun(keys, broken, 4000, o.minClearance);
    std::printf("  procedural range, 4000 frames over 110 km: minimum clearance %.2f m (u %.3f), frames below %.2f m: %d;  clearance off: %.1f m, %d frames below\n",
                on.minClear, on.worstU, o.minClearance, on.below, off.minClear, off.below);
    CHECK(on.below == 0 && on.minClear >= o.minClearance);
    CHECK(off.minClear < -5 && off.below > 100);
    // The Vienna DEM: a low run from the Danube canal to the Kahlenberg (480 m) at 6 m above the ground.
    pl::FlightOptions v = viennaOptions();
    v.seconds = 40;
    const auto vk = lowPath(*v.terrain, 16.372, 48.212, 16.340, 48.274, 40, 6, 250);
    const ClearRun von = clearanceRun(vk, v, 4000, v.minClearance);
    pl::FlightOptions vb = v; vb.debugBreak = 3;
    const ClearRun voff = clearanceRun(vk, vb, 4000, v.minClearance);
    std::printf("  Vienna DEM to the Kahlenberg: minimum clearance %.2f m, frames below: %d;  clearance off: %.1f m, %d frames below\n", von.minClear, von.below, voff.minClear, voff.below);
    CHECK(von.below == 0);
    CHECK(voff.below > 50);
    // The example's own path from orbit to the street: the least clearance over every frame.
    const pl::Journey j = vienna();
    const ClearRun ex = clearanceRun(j.keys, viennaOptions(), 6000, 0);
    std::printf("  the space-to-street path, 6000 frames: minimum clearance %.2f m at u %.4f, lowest altitude %.2f m\n", ex.minClear, ex.worstU, ex.minAlt);
    CHECK(ex.minClear >= 1.2 && ex.minAlt > 0);
    // Roofs: a 90 m tower at the end of the run; the camera 30 m above the ground passes over it.
    pl::FlightOptions towers = viennaOptions();
    const double lon0 = 16.3700, lat0 = 48.2080;
    towers.obstacle = [](double lon, double lat) { const double e = (lon - 16.3712) * 111320 * std::cos(48.208 * DEG), n = (lat - 48.2080) * 110540; return std::hypot(e, n) < 120 ? 90.0 + 175 : -1e30; };
    std::vector<pl::Waypoint> tk;
    for (int i = 0; i <= 10; i++) tk.push_back({ { lon0 + 0.0002 * i, lat0, 28 }, 150, 90, -10, 45 });
    const pl::Flight tf(tk, towers);
    double minOver = 1e30;
    int inside = 0;
    for (int i = 0; i < 2000; i++) {
        const pl::Camera c = tf.camera((double)i / 1999);
        const pl::Geo g = pl::toGeo(c.position);
        const double e = (g.lon - 16.3712) * 111320 * std::cos(48.208 * DEG), n = (g.lat - 48.2080) * 110540;
        if (std::hypot(e, n) < 120) { minOver = std::min(minOver, g.alt - 265); inside++; }
    }
    pl::FlightOptions tb = towers; tb.debugBreak = 3;
    const pl::Flight tfb(tk, tb);
    double minOverBroken = 1e30;
    for (int i = 0; i < 2000; i++) {
        const pl::Geo g = pl::toGeo(tfb.camera((double)i / 1999).position);
        const double e = (g.lon - 16.3712) * 111320 * std::cos(48.208 * DEG), n = (g.lat - 48.2080) * 110540;
        if (std::hypot(e, n) < 120) minOverBroken = std::min(minOverBroken, g.alt - 265);
    }
    std::printf("  a 90 m roof in the way: %d frames over it, lowest %.2f m above the roof; clearance off: %.1f m\n", inside, minOver, minOverBroken);
    CHECK(inside > 50 && minOver >= 1.2);
    CHECK(minOverBroken < 0);
}

// ---------------------------------------------------------------- 4b. no jump over roofs
// A field of 30 m blocks (40 m cells, a hash decides which stand) round the street end of the journey: the path crosses their edges. The clearance
// used to follow them one frame at a time, a step of the building's height; it is now taken over a window of the film's time.
static void roofs() {
    std::printf("[flight] the clearance over roofs has no step\n");
    const pl::Journey j = vienna();
    auto blocks = [&](double lon, double lat) {
        const double e = (lon - j.street.lon) * 111320 * std::cos(j.street.lat * DEG), n = (lat - j.street.lat) * 110540;
        const int cx = (int)std::floor(e / 40.0), cy = (int)std::floor(n / 40.0);
        const unsigned h = (unsigned)(cx * 73856093) ^ (unsigned)(cy * 19349663);
        return (h >> 7) % 3 == 0 ? viennaTerrain()->height(lon, lat, 20) + 30.0 : -1e30;
    };
    double endOver = 1e9;
    auto worstStep = [&](int debugBreak, double& minOver) {
        pl::FlightOptions o = viennaOptions(debugBreak);
        o.seconds = 28;
        o.obstacle = blocks;
        const pl::Flight f(j.keys, o);
        double worst = 0;
        minOver = 1e9;
        pl::DVec3 p1{}, p2{};
        for (int i = 0; i <= 839; i++) {
            const auto st = f.at(i / 839.0);
            const pl::DVec3 p = st.camera.position;
            if (i >= 2 && i >= 600) worst = std::max(worst, pl::length(p - p1 * 2 + p2));
            p2 = p1; p1 = p;
            if (st.ground > -1e29 && st.altitude < 2500) minOver = std::min(minOver, st.altitude - st.ground);
            if (i == 839) endOver = st.altitude - st.ground;
        }
        return worst;
    };
    double over = 0, overBroken = 0;
    const double smooth = worstStep(0, over), broken = worstStep(7, overBroken);
    std::printf("  worst second difference of the camera position from frame 600 (metres a frame squared): %.2f; with the window off (break 7): %.2f; closest to the ground envelope %.2f m\n", smooth, broken, over);
    CHECK(smooth < 2.0);
    CHECK(broken > 8.0);
    CHECK(over >= 1.0);
    std::printf("  the last frame is %.2f m over the ground (the landing is not held up by the roofs before it)\n", endOver);
    CHECK(endOver < 4.0);
}

// ---------------------------------------------------------------- 4. purity
static void purity() {
    std::printf("[flight] the path is a pure function of u\n");
    const pl::Journey j = vienna();
    const pl::Flight f(j.keys, viennaOptions());
    const int n = 300;
    std::vector<pl::Camera> seq;
    for (int i = 0; i < n; i++) seq.push_back(f.camera((double)i / (n - 1)));
    std::vector<int> order(n);
    for (int i = 0; i < n; i++) order[(size_t)i] = i;
    std::mt19937 rng(7);
    std::shuffle(order.begin(), order.end(), rng);
    int differ = 0;
    const pl::Flight g(j.keys, viennaOptions());      // a second object built from the same arguments
    for (int i : order) {
        const pl::Camera c = g.camera((double)i / (n - 1)), &s = seq[(size_t)i];
        if (c.position.x != s.position.x || c.position.y != s.position.y || c.position.z != s.position.z || c.forward.x != s.forward.x || c.forward.y != s.forward.y ||
            c.forward.z != s.forward.z || c.up.x != s.up.x || c.up.y != s.up.y || c.up.z != s.up.z || c.fov != s.fov) differ++;
    }
    std::printf("  %d frames evaluated in shuffled order by a second Flight: %d differ (bitwise)\n", n, differ);
    CHECK(differ == 0);
    {   // the same with each frame leaning on the last one asked (history, debugBreak 6): the check must see it
        const pl::Flight seq1(j.keys, viennaOptions(6)), shuf(j.keys, viennaOptions(6));
        std::vector<pl::Camera> a1;
        for (int i = 0; i < n; i++) a1.push_back(seq1.camera((double)i / (n - 1)));
        int bad = 0;
        for (int i : order) { const pl::Camera c = shuf.camera((double)i / (n - 1)); if (c.position.x != a1[(size_t)i].position.x || c.position.y != a1[(size_t)i].position.y) bad++; }
        std::printf("  with history: %d of %d frames differ\n", bad, n);
        CHECK(bad > n / 2);
    }
    // flyTo too, and the same u twice.
    const pl::Camera a = pl::flyTo(j.keys[0], j.keys[4], 0.37), b = pl::flyTo(j.keys[0], j.keys[4], 0.37);
    CHECK(a.position.x == b.position.x && a.forward.y == b.forward.y && a.up.z == b.up.z);
    // The ends are the waypoints: the first camera is `distance` back from the first target, the last at the street.
    const pl::Camera c0 = f.camera(0), c1 = f.camera(1);
    const pl::Geo g1 = pl::toGeo(c1.position);
    std::printf("  start %.0f km up; end at lon %.5f lat %.5f, %.2f m above the ground (street target %.5f %.5f)\n", pl::toGeo(c0.position).alt / 1000, g1.lon, g1.lat, g1.alt - viennaTerrain()->height(g1.lon, g1.lat, 2), j.street.lon, j.street.lat);
    CHECK(std::fabs(pl::toGeo(c0.position).alt - (j.keys[0].distance + viennaTerrain()->height(j.keys[0].target.lon, j.keys[0].target.lat, 100000))) < 1000);
    CHECK(std::fabs(g1.lon - j.street.lon) < 2e-5 && std::fabs(g1.lat - j.street.lat) < 2e-5);
    for (int i = 0; i < 5; i++) CHECK(std::fabs(f.keyTime(i) - f.keyTime(i)) == 0);
}

// ---------------------------------------------------------------- 5. no flips
static double angleBetween(const pl::DVec3& a, const pl::DVec3& b) { return std::acos(std::clamp(pl::dot(a, b), -1.0, 1.0)) / DEG; }
struct FlipRun { double forward = 0, up = 0, total = 0; };
static FlipRun flipRun(const std::vector<pl::Waypoint>& keys, int debugBreak, int frames) {
    pl::FlightOptions o;
    o.debugBreak = debugBreak;
    o.maxBank = 0;
    const pl::Flight f(keys, o);
    FlipRun r;
    pl::Camera prev = f.camera(0);
    for (int i = 1; i < frames; i++) {
        const pl::Camera c = f.camera((double)i / (frames - 1));
        const double af = angleBetween(prev.forward, c.forward), au = angleBetween(prev.up, c.up);
        r.forward = std::max(r.forward, af); r.up = std::max(r.up, au); r.total = std::max(r.total, std::hypot(af, au));
        prev = c;
    }
    return r;
}
static void flips() {
    std::printf("[flight] no flips in the orientation\n");
    // Looking straight down with north up, to the horizon with the heading 20 degrees the short way round north (350 -> 10).
    const std::vector<pl::Waypoint> through = { { { 16.37, 48.2, 0 }, 3000, 350, -90, 40 }, { { 16.37, 48.2, 0 }, 60, 10, -5, 40 } };
    const FlipRun s = flipRun(through, 0, 480);
    const FlipRun e = flipRun(through, 2, 480);
    std::printf("  350 -> 10 degrees and nadir -> -5, 480 frames: largest step of the view direction %.3f deg, of the up vector %.3f deg;  Euler numbers: %.3f / %.3f\n", s.forward, s.up, e.forward, e.up);
    CHECK(s.forward < 0.4 && s.up < 0.4);
    CHECK(e.forward > 0.4 || e.up > 0.4);
    // Through the nadir: the heading turns 150 degrees while looking straight down (a twist about the view), then tilts.
    const std::vector<pl::Waypoint> twist = { { { 16.37, 48.2, 0 }, 3000, 0, -90, 40 }, { { 16.37, 48.2, 0 }, 1500, 150, -90, 40 }, { { 16.37, 48.2, 0 }, 80, 200, -6, 40 } };
    const FlipRun t = flipRun(twist, 0, 600);
    std::printf("  a 150 degree twist at the nadir, then the tilt: largest steps %.3f / %.3f deg per frame\n", t.forward, t.up);
    CHECK(t.forward < 2.0 && t.up < 2.0);
    // And the whole example path.
    const pl::Journey j = vienna();
    const FlipRun x = flipRun(j.keys, 0, 720);
    std::printf("  the space-to-street path, 720 frames: largest steps %.3f / %.3f deg per frame\n", x.forward, x.up);
    CHECK(x.forward < 0.8 && x.up < 0.8);
}

// ---------------------------------------------------------------- 6. bank
struct BankRun { double maxAbs = 0, atTurn = 0; int sign = 0, agree = 0, turning = 0; };
static BankRun bankRun(const std::vector<pl::Waypoint>& keys, int debugBreak) {
    pl::FlightOptions o;
    o.seconds = 10;
    o.debugBreak = debugBreak;
    const pl::Flight f(keys, o);
    BankRun r;
    const double du = 0.05 / o.seconds;
    for (int i = 1; i < 800; i++) {
        const double u = (double)i / 800;
        const pl::FlightState st = f.at(u);
        // The turn, from the camera's own positions: the sign of (velocity x acceleration) . up is negative for a right turn.
        const pl::DVec3 pm = f.ideal(u - du).position, p0 = f.ideal(u).position, pp = f.ideal(u + du).position;
        const pl::DVec3 vel = pp - pm, acc = pp - p0 * 2 + pm, up = pl::normalize(p0);
        const double turn = -pl::dot(pl::cross(vel, acc), up) / std::max(pl::length(vel) * pl::length(acc), 1e-30);   // +1 a right turn
        r.maxAbs = std::max(r.maxAbs, std::fabs(st.bank));
        if (std::fabs(turn) > 0.5 && std::fabs(st.bank) > 0.5) { r.turning++; if ((turn > 0) == (st.bank > 0)) r.agree++; }
        if (std::fabs(st.bank) > std::fabs(r.atTurn)) r.atTurn = st.bank;
    }
    return r;
}
static void bank() {
    std::printf("[flight] bank from the lateral acceleration\n");
    // Straight: a pan due north at a constant heading and pitch. The speed changes (the ease, the arch of the zoom) but the track does not bend.
    const std::vector<pl::Waypoint> straight = { { { 16.37, 47.9, 30 }, 400, 0, -12, 45 }, { { 16.37, 48.2, 30 }, 400, 0, -12, 45 } };
    const BankRun s = bankRun(straight, 0), sb = bankRun(straight, 4);
    std::printf("  straight run: largest bank %.4f deg;  banking from the whole acceleration: %.2f deg\n", s.maxAbs, sb.maxAbs);
    CHECK(s.maxAbs < 0.05);
    CHECK(sb.maxAbs > 2);
    // A turn to the right (the heading grows, the camera swings clockwise round the point it looks at) and one to the left.
    const std::vector<pl::Waypoint> right = { { { 16.37, 48.2, 30 }, 300, 0, -12, 45 }, { { 16.37, 48.2, 30 }, 300, 90, -12, 45 } };
    const std::vector<pl::Waypoint> left = { { { 16.37, 48.2, 30 }, 300, 0, -12, 45 }, { { 16.37, 48.2, 30 }, 300, -90, -12, 45 } };
    const BankRun r = bankRun(right, 0), l = bankRun(left, 0);
    std::printf("  right turn: bank %+.2f deg at most, sign agrees with the turn in %d of %d frames;  left turn: %+.2f deg, %d of %d\n", r.atTurn, r.agree, r.turning, l.atTurn, l.agree, l.turning);
    CHECK(r.atTurn > 3 && l.atTurn < -3);
    CHECK(r.turning > 100 && r.agree == r.turning);
    CHECK(l.turning > 100 && l.agree == l.turning);
    const BankRun rf = bankRun(right, 5);
    std::printf("  bank sign flipped (debugBreak 5): sign agrees in %d of %d frames\n", rf.agree, rf.turning);
    CHECK(rf.turning > 100 && rf.agree == 0);
    CHECK(r.maxAbs <= 12.0001 && l.maxAbs <= 12.0001);
    // No bank high above the air.
    const std::vector<pl::Waypoint> space = { { { 16.37, 48.2, 0 }, 3.0e6, 0, -90, 45 }, { { 16.37, 48.2, 0 }, 2.0e6, 90, -90, 45 } };
    const BankRun hi = bankRun(space, 0);
    std::printf("  the same turn 2000 km up: largest bank %.4f deg\n", hi.maxAbs);
    CHECK(hi.maxAbs < 0.01);
}

// ---------------------------------------------------------------- 7. feel and the rest
static void feel() {
    std::printf("[flight] shake, wind, timing\n");
    const pl::Journey j = vienna();
    const pl::Flight f(j.keys, viennaOptions());
    // Shake: deterministic, zero outside cloud, scaled by the amount.
    const pl::Camera c = f.camera(0.5);
    const pl::Camera a = pl::shake(c, 3.25, 1.0), b = pl::shake(c, 3.25, 1.0), z = pl::shake(c, 3.25, 0.0), h = pl::shake(c, 3.25, 0.5);
    double dev = 0, dev2 = 0;
    for (int i = 0; i < 300; i++) { const double t = i / 30.0; dev = std::max(dev, angleBetween(c.forward, pl::shake(c, t, 1.0).forward)); dev2 = std::max(dev2, angleBetween(c.forward, pl::shake(c, t, 0.5).forward)); }
    std::printf("  shake: same time twice identical %d, amount 0 unchanged %d, largest tilt over 10 s %.3f deg (half amount %.3f)\n", a.forward.x == b.forward.x && a.up.y == b.up.y, z.forward.x == c.forward.x, dev, dev2);
    CHECK(a.forward.x == b.forward.x && a.up.y == b.up.y);
    CHECK(z.forward.x == c.forward.x && z.up.y == c.up.y);
    CHECK(dev > 0.1 && dev < 0.5 && dev2 < dev * 0.7);
    (void)h;
    CHECK(pl::cloudDensity(2300, 1500, 3200, 0.5) > 0.45 && pl::cloudDensity(200, 1500, 3200, 0.5) == 0 && pl::cloudDensity(9000, 1500, 3200, 0.5) == 0);
    // Wind: silent in space, loudest in the thick air where it is still fast, gone again at the end.
    const pl::FlightState top = f.at(0.02), mid = f.at(0.8), end = f.at(1.0);
    std::printf("  wind level: orbit %.5f, at u 0.8 (%.0f m up, %.0f m/s) %.3f, at the street %.4f\n", pl::windLevel(top.air, top.speed), mid.altitude, mid.speed, pl::windLevel(mid.air, mid.speed), pl::windLevel(end.air, end.speed));
    CHECK(pl::windLevel(top.air, top.speed) < 1e-3 && pl::windLevel(mid.air, mid.speed) > 0.3 && pl::windLevel(end.air, end.speed) < 0.2);
    const std::vector<float> w = pl::windTrack(f, 8000);
    double rms0 = 0, rms1 = 0, rms2 = 0;
    const size_t n = w.size();
    for (size_t i = 0; i < n / 5; i++) rms0 += w[i] * w[i];
    for (size_t i = n * 3 / 5; i < n * 4 / 5; i++) rms1 += w[i] * w[i];
    for (size_t i = n * 4 / 5; i < n; i++) rms2 += w[i] * w[i];
    rms0 = std::sqrt(rms0 / (n / 5)); rms1 = std::sqrt(rms1 / (n / 5)); rms2 = std::sqrt(rms2 / (n / 5));
    std::printf("  wind track, %zu samples: rms in the first fifth %.4f, in the fourth %.4f, in the last %.4f\n", n, rms0, rms1, rms2);
    CHECK(rms0 < 0.02 && rms1 > 0.05 && rms1 > 5 * rms0);
    // Timing from the legs: time share of a leg is its length over the total (the ease aside); the lengths printed.
    std::printf("  legs (van Wijk length): ");
    for (double l : f.legs()) std::printf("%.2f ", l);
    std::printf("= %.2f; key times u:", f.length());
    for (int i = 0; i < (int)j.keys.size(); i++) std::printf(" %.3f", f.keyTime(i));
    std::printf("\n");
    double sum = 0;
    for (double l : f.legs()) sum += l;
    CHECK(std::fabs(sum - f.length()) < 1e-9);
    CHECK(f.keyTime(0) < 1e-6 && std::fabs(f.keyTime(4) - 1) < 1e-6);
    // A mid-flight keyframe's time follows its distance along the path: the key times are increasing.
    for (int i = 1; i < 5; i++) CHECK(f.keyTime(i) > f.keyTime(i - 1));
    // Cost.
    const auto t0 = std::chrono::steady_clock::now();
    double acc = 0;
    for (int i = 0; i < 2000; i++) acc += f.at((double)i / 1999).altitude;
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / 2000;
    std::printf("  FlightState at one u: %.3f ms (%.0f)\n", ms, acc * 0);
    // The chase camera over the procedural range.
    const std::vector<pl::Geo> track = { { 24.2, 47.0, 0 }, { 24.6, 47.2, 0 }, { 25.0, 47.1, 0 }, { 25.4, 47.3, 0 } };
    double minAbove = 1e30, maxRoll = 0, maxPitch = 0, minCam = 1e30;
    pl::ChaseOptions co;
    for (int i = 0; i <= 600; i++) {
        const pl::ChaseShot s = pl::chase(track, i / 600.0, proceduralTerrain(), co);
        const double ground = proceduralTerrain()->height(s.aircraft.geo.lon, s.aircraft.geo.lat, 20);
        minAbove = std::min(minAbove, s.aircraft.geo.alt - ground);
        const pl::Geo cg = pl::toGeo(s.camera.position);
        minCam = std::min(minCam, cg.alt - proceduralTerrain()->height(cg.lon, cg.lat, 20));
        maxRoll = std::max(maxRoll, std::fabs(s.aircraft.roll)); maxPitch = std::max(maxPitch, std::fabs(s.aircraft.pitch));
    }
    std::printf("  chase over the range, 601 frames: aircraft at least %.1f m above the ground, camera %.1f m, roll up to %.1f, pitch up to %.1f deg\n", minAbove, minCam, maxRoll, maxPitch);
    CHECK(minAbove >= co.agl - 1e-6 && minCam > 2);
    CHECK(maxRoll <= co.maxBank + 1e-9);
}

static void journey() {
    std::printf("[flight] the space-to-street journey\n");
    const pl::Journey v = pl::spaceToStreet("Vienna", 0, 0), w = pl::spaceToStreet("wien", 0, 0), l = pl::spaceToStreet("", 2.35, 48.85);
    std::printf("  Vienna: %s at %.4f, %.4f covered %d, heading %.0f, %zu keys; Wien the same: %d; Paris by lon/lat: covered %d\n", v.name.c_str(), v.lon, v.lat, v.covered, v.heading, v.keys.size(), w.lon == v.lon, l.covered);
    CHECK(v.covered && v.keys.size() == 5 && w.lon == v.lon && !l.covered && !v.archive.empty());
    CHECK(std::fabs(v.lon - 16.37) < 0.1 && std::fabs(v.lat - 48.21) < 0.1);
    bool threw = false;
    try { pl::spaceToStreet("Atlantis", 0, 0); } catch (const std::runtime_error&) { threw = true; }
    CHECK(threw);
    const pl::Journey tok = pl::spaceToStreet("Tokyo", 0, 0);
    std::printf("  Tokyo found at %.2f, %.2f\n", tok.lon, tok.lat);
    CHECK(std::fabs(tok.lon - 139.7) < 1 && std::fabs(tok.lat - 35.7) < 1);
}

int main() try {
    planet::earthdata::enable(false);                                  // the old tests describe the fallback look
    leg();
    perceivedSpeed();
    clearance();
    roofs();
    purity();
    flips();
    bank();
    feel();
    journey();
    std::printf(failures ? "FAILED: %d\n" : "all flight checks passed\n", failures);
    return failures ? 1 : 0;
} catch (const std::exception& e) {
    std::printf("exception: %s\n", e.what());
    return 1;
}
