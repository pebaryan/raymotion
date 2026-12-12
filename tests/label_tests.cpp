// label_tests.cpp -- planet:: S6: labels with collision and fade (docs/planet.md, "S6").
//
// All of it is pure logic on layouts (no window): the layout is a function of the camera, the viewport, the options and the data.
// Every check that guards a feature is run again with the feature broken (Options switches or labels::testBreak) and must fail.
#include "rmtn/raymotion.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

using namespace rmtn;
namespace pl = rmtn::planet;
namespace lb = rmtn::planet::labels;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("  FAILED %s:%d  %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static const int W = 960, H = 540;
static const float FOV = 40;
static const double K = H / (2.0 * std::tan(FOV * 0.5 * 3.14159265358979323846 / 180.0));   // pixels per metre at one metre

static lb::Options baseOptions() {
    lb::Options o;
    o.archive = media::resolve("data/geo/vienna/vienna.pmtiles");
    return o;
}
static pl::Camera viennaCam(double dist, double elevation, double heading = 180, double lon = 16.3726, double lat = 48.2085) {
    return pl::Camera::orbit({ lon, lat, 0 }, dist, heading, elevation, FOV);
}

// The ink rectangles of a label, the way the collision pass sees it (without padding): one box, or a square a letter for a road.
static std::vector<std::array<double, 4>> ink(const lb::Placed& p) {
    std::vector<std::array<double, 4>> r;
    if (!p.along) { r.push_back({ p.x0, p.y0, p.x1, p.y1 }); return r; }
    const double hs = p.size * 0.52;
    for (const lb::Glyph& g : p.glyphs) r.push_back({ g.x - hs, g.y - hs, g.x + hs, g.y + hs });
    return r;
}
// Depth (in pixels) of the deepest overlap of two labels' ink.
static double overlap(const lb::Placed& a, const lb::Placed& b) {
    double best = 0;
    for (const auto& p : ink(a))
        for (const auto& q : ink(b)) {
            const double ox = std::min(p[2], q[2]) - std::max(p[0], q[0]), oy = std::min(p[3], q[3]) - std::max(p[1], q[1]);
            if (ox > 0 && oy > 0) best = std::max(best, std::min(ox, oy));
        }
    return best;
}

// 1. No two drawn labels overlap, at any frame of a descent from 20 000 km to 50 m.
struct Overlaps { int frames = 0, pairs = 0, bad = 0, labels = 0, maxLabels = 0; double worst = 0; };
static Overlaps descentOverlaps(bool collision) {
    Overlaps r;
    lb::Options o = baseOptions();
    o.collision = collision;
    const int N = 64;
    for (int i = 0; i < N; i++) {
        const double u = (double)i / (N - 1), dist = std::exp(std::log(2e7) * (1 - u) + std::log(50.0) * u);
        const double elev = 90 - 52 * std::clamp((u - 0.5) / 0.5, 0.0, 1.0);
        const double lon = 12.0 + (16.3726 - 12.0) * std::clamp((u - 0.1) / 0.5, 0.0, 1.0), lat = 49.0 + (48.2085 - 49.0) * std::clamp((u - 0.1) / 0.5, 0.0, 1.0);
        const lb::Layout L = lb::layout(viennaCam(dist, elev, 180, lon, lat), W, H, o);
        std::vector<const lb::Placed*> vis;
        for (const lb::Placed& p : L.labels) if (p.alpha >= 0.35f) vis.push_back(&p);
        r.frames++; r.labels += (int)vis.size(); r.maxLabels = std::max(r.maxLabels, (int)vis.size());
        for (size_t a = 0; a < vis.size(); a++)
            for (size_t b = a + 1; b < vis.size(); b++) {
                r.pairs++;
                const double d = overlap(*vis[a], *vis[b]);
                if (d > 1.0) { r.bad++; r.worst = std::max(r.worst, d); }
            }
    }
    return r;
}
static void noOverlap() {
    const Overlaps on = descentOverlaps(true);
    std::printf("[labels] descent 20000 km -> 50 m, %d frames: %d labels drawn in all (at most %d at once), %d pairs compared, %d overlapping (worst %.2f px)\n",
                on.frames, on.labels, on.maxLabels, on.pairs, on.bad, on.worst);
    CHECK(on.bad == 0);
    CHECK(on.labels > 300);
    const Overlaps off = descentOverlaps(false);
    std::printf("[labels] break: collision off -> %d labels, %d pairs, %d overlapping (worst %.2f px)\n", off.labels, off.pairs, off.bad, off.worst);
    CHECK(off.bad > 20);
}

// 2. A label's opacity depends on the camera and nothing else.
struct Seq { std::vector<lb::Layout> L; };
static std::vector<pl::Camera> sequenceCameras() {
    std::vector<pl::Camera> c;
    for (int i = 0; i < 14; i++) {
        const double u = (double)i / 13, dist = std::exp(std::log(3e6) * (1 - u) + std::log(120.0) * u);
        c.push_back(viennaCam(dist, 90 - 50 * u, 180 - 40 * u, 14.5 + 1.9 * u, 48.6 - 0.4 * u));
    }
    return c;
}
// Compares each frame rendered inside a forward sequence with the same frame rendered alone, after the others in reverse order.
static void purityRun(int& compared, int& differ, double& worstAlpha, double& worstPix) {
    lb::Options o = baseOptions();
    const auto cams = sequenceCameras();
    std::vector<lb::Layout> seq;
    for (const pl::Camera& c : cams) seq.push_back(lb::layout(c, W, H, o));
    compared = differ = 0; worstAlpha = worstPix = 0;
    for (int k = (int)cams.size() - 1; k >= 0; k--) {
        const lb::Layout alone = lb::layout(cams[(size_t)k], W, H, o);
        bool same = alone.labels.size() == seq[(size_t)k].labels.size();
        if (same)
            for (size_t i = 0; i < alone.labels.size(); i++) {
                const lb::Placed &a = alone.labels[i], &b = seq[(size_t)k].labels[i];
                compared++;
                worstAlpha = std::max(worstAlpha, (double)std::fabs(a.alpha - b.alpha));
                if (a.id != b.id || std::memcmp(&a.alpha, &b.alpha, sizeof(float)) != 0 || a.glyphs.size() != b.glyphs.size()) { differ++; continue; }
                for (size_t g = 0; g < a.glyphs.size(); g++) worstPix = std::max(worstPix, (double)std::fabs(a.glyphs[g].x - b.glyphs[g].x) + std::fabs(a.glyphs[g].y - b.glyphs[g].y));
                if (std::memcmp(&a.x0, &b.x0, sizeof(float) * 4) != 0) differ++;
            }
        else differ++;
    }
}
static void purity() {
    int compared, differ; double wa, wp;
    purityRun(compared, differ, wa, wp);
    std::printf("[labels] purity: %d labels over 14 frames compared alone vs in sequence: %d differ, worst alpha difference %g, worst glyph shift %g px\n", compared, differ, wa, wp);
    CHECK(compared > 300);
    CHECK(differ == 0);
    lb::testBreak(1);
    purityRun(compared, differ, wa, wp);
    lb::testBreak(0);
    std::printf("[labels] break: opacity carried from the previous frame -> %d of %d differ, worst alpha difference %g\n", differ, compared, wa);
    CHECK(differ > 5);
    // continuity: between two cameras a hair apart no label's opacity jumps
    lb::Options o = baseOptions();
    double worstStep = 0; int pairs = 0; char worstName[160] = "";
    for (double dist : { 2e7, 3e6, 3e5, 3e4, 8e3, 3e3, 1200.0, 400.0, 120.0 }) {
        const lb::Layout a = lb::layout(viennaCam(dist, 60), W, H, o), b = lb::layout(viennaCam(dist * 1.0005, 60), W, H, o);
        for (const lb::Placed& p : a.labels) {
            const lb::Placed* q = b.find(p.id);
            if (!q) { worstStep = std::max(worstStep, (double)p.alpha); pairs++; continue; }
            const double st = std::fabs(p.alpha - q->alpha); pairs++;
            if (st > worstStep) { worstStep = st; std::snprintf(worstName, sizeof worstName, "%s %s at %.0f m (%.3f -> %.3f)", lb::name(p.kind), p.text.c_str(), dist, p.alpha, q->alpha); }
        }
    }
    std::printf("[labels] continuity: %d labels at 9 distances, camera moved 0.05%% (about half a pixel on screen): largest opacity step %.3f, %s\n", pairs, worstStep, worstName);
    CHECK(worstStep < 0.25);
}

// How many drawn labels (opacity >= 0.35) have an ink box that leaves the planet's disc: a corner or edge point whose ray through the pixel misses the sphere.
static int boxesOffDisc(const pl::Camera& cam, const lb::Layout& L) {
    const pl::DVec3 fwd = normalize(cam.forward), right = normalize(cross(fwd, cam.up)), up = cross(right, fwd);
    const double tanY = std::tan(cam.fov * 0.5 * 3.14159265358979323846 / 180.0), tanX = tanY * W / H, c0 = dot(cam.position, cam.position) - pl::radius * pl::radius;
    int bad = 0;
    for (const lb::Placed& p : L.labels) {
        if (p.alpha < 0.35f) continue;
        bool off = false;
        for (int iy = 0; iy < 3 && !off; iy++)
            for (int ix = 0; ix < 5 && !off; ix++) {
                const double x = p.x0 + (p.x1 - p.x0) * ix / 4.0, y = p.y0 + (p.y1 - p.y0) * iy / 2.0;
                const pl::DVec3 d = normalize(fwd + right * ((x - W * 0.5) / (W * 0.5) * tanX) + up * (-(y - H * 0.5) / (H * 0.5) * tanY));
                const double b = dot(cam.position, d);
                if (!(b < 0 && b * b - c0 > 0)) off = true;
            }
        if (off) bad++;
    }
    return bad;
}

// 3. Behind the limb, behind a building: not drawn.
static void limbAndBuildings() {
    // far-side labels project inside the disc but lie behind the limb: seen with the horizon test off, gone with it on
    const pl::Camera cams[] = { viennaCam(2.0e7, 90, 180, 16.4, 48.2), viennaCam(2.5e6, 22, 180, 16.4, 48.2), viennaCam(8.0e6, 35, 60, 16.4, 48.2) };
    lb::Options on = baseOptions(), off = baseOptions();
    off.occlusion = false;
    int hiddenByLimb = 0, stillOn = 0, allOn = 0, allOff = 0, shownBreak = 0;
    std::string names;
    for (const pl::Camera& cam : cams) {
        const lb::Layout A = lb::layout(cam, W, H, on), B = lb::layout(cam, W, H, off);
        lb::testBreak(4);
        const lb::Layout C = lb::layout(cam, W, H, on);
        lb::testBreak(0);
        for (const lb::Placed& p : A.labels) if (p.alpha >= 0.35f) allOn++;
        for (const lb::Placed& p : B.labels) {
            if (p.alpha < 0.35f) continue;
            allOff++;
            const lb::Placed* a = A.find(p.id);
            const lb::Placed* c = C.find(p.id);
            if (!a || a->alpha < 0.02f) {
                hiddenByLimb++;
                if (names.size() < 150) names += p.text + ", ";
                if (c && c->alpha >= 0.35f) shownBreak++;
            } else if (a->alpha < 0.35f * p.alpha) stillOn++;
        }
    }
    std::printf("[labels] limb: 3 cameras, %d labels drawn with the horizon test, %d without; %d lie behind the limb (%s...) and are gone with it\n",
                allOn, allOff, hiddenByLimb, names.c_str());
    CHECK(hiddenByLimb >= 5);
    CHECK(allOff > allOn);
    std::printf("[labels] break: horizon test off through testBreak(4) -> %d of those %d drawn\n", shownBreak, hiddenByLimb);
    CHECK(shownBreak >= hiddenByLimb - 1);
    (void)stillOn;
    // no label stands in space: the boxes of the labels drawn lie inside the disc; with the fade off many do not
    int offOn = 0, offBreak = 0, drawn = 0;
    for (const pl::Camera& cam : cams) {
        const lb::Layout A = lb::layout(cam, W, H, on);
        for (const lb::Placed& p : A.labels) if (p.alpha >= 0.35f) drawn++;
        offOn += boxesOffDisc(cam, A);
        lb::testBreak(4);
        offBreak += boxesOffDisc(cam, lb::layout(cam, W, H, on));
        lb::testBreak(0);
    }
    std::printf("[labels] disc: %d labels drawn over 3 cameras, %d with a box outside the disc silhouette; break (fade off): %d\n", drawn, offOn, offBreak);
    CHECK(offOn == 0);
    CHECK(offBreak >= 5);

    // a street scene with a synthetic depth picture: a wall nearer than every street label, covering the left half of the screen
    const pl::Camera street = viennaCam(450, 50, 200);
    lb::Options so = baseOptions();
    const lb::Layout open = lb::layout(street, W, H, so);
    g3d::DepthPicture dp;
    dp.valid = true; dp.width = W; dp.height = H; dp.nearPlane = 0.5f; dp.farPlane = 2.0e6f; dp.logarithmic = true;
    dp.depth.assign((size_t)W * H, 1.0f);                                    // nothing drawn
    const float wall = (float)(std::log2(1.0 + 120.0) / std::log2(1.0 + (double)dp.farPlane));   // a building 120 m from the camera
    for (int y = 0; y < H; y++) for (int x = 0; x < W / 2; x++) dp.depth[(size_t)y * W + x] = wall;
    const lb::Layout cut = lb::layout(street, W, H, so, &dp);
    int leftOpen = 0, leftCut = 0, rightOpen = 0, rightCut = 0;
    for (const lb::Placed& p : open.labels) {
        if (p.kind != lb::Kind::Street || p.alpha < 0.35f) continue;
        const float cx = (p.x0 + p.x1) * 0.5f;
        const lb::Placed* q = cut.find(p.id);
        const bool drawn = q && q->alpha >= 0.35f;
        if (cx < W * 0.4f) { leftOpen++; if (drawn) leftCut++; }
        if (cx > W * 0.6f) { rightOpen++; if (drawn) rightCut++; }
    }
    std::printf("[labels] buildings: street labels with a nearer wall over the left half: left %d -> %d drawn, right %d -> %d drawn\n", leftOpen, leftCut, rightOpen, rightCut);
    CHECK(leftOpen >= 3 && rightOpen >= 3);
    CHECK(leftCut == 0);
    CHECK(rightCut == rightOpen);
    // broken: occlusion off (and the same through the picture ignored)
    so.occlusion = false;
    const lb::Layout ign = lb::layout(street, W, H, so, &dp);
    int leftIgn = 0;
    for (const lb::Placed& p : ign.labels) if (p.kind == lb::Kind::Street && p.alpha >= 0.35f && (p.x0 + p.x1) * 0.5f < W * 0.4f) leftIgn++;
    std::printf("[labels] break: occlusion off -> %d labels drawn behind the wall\n", leftIgn);
    CHECK(leftIgn >= 3);
}

// 4. Street labels lie along their road.
static double segDist(double px, double py, double ax, double ay, double bx, double by) {
    const double dx = bx - ax, dy = by - ay, l2 = dx * dx + dy * dy;
    const double t = l2 > 0 ? std::clamp(((px - ax) * dx + (py - ay) * dy) / l2, 0.0, 1.0) : 0;
    return std::hypot(px - (ax + t * dx), py - (ay + t * dy));
}
struct Along { int labels = 0, glyphs = 0, upside = 0, curved = 0; double worst = 0, mean = 0, maxAngle = 0; };
static Along streetCheck(const pl::Camera& cam, const lb::Layout& L) {
    // the roads of the tile(s) round the camera, decoded here on their own, projected with the camera
    const auto archive = geo::vt::openArchive(media::resolve("data/geo/vienna/vienna.pmtiles"));
    std::map<std::string, std::vector<std::vector<std::array<double, 2>>>> roads;
    int tx0, ty0; double px, py;
    geo::vt::lonLatToTile({ 16.3726, 48.2085 }, 15, tx0, ty0, px, py);
    for (int tx = tx0 - 1; tx <= tx0 + 1; tx++)
        for (int ty = ty0 - 1; ty <= ty0 + 1; ty++) {
            geo::vt::Tile t;
            if (!archive->vector(15, tx, ty, t)) continue;
            const geo::vt::Layer* ly = t.find("roads");
            if (!ly) continue;
            for (const geo::vt::Feature& f : ly->features) {
                const std::string nm = f.text("name");
                if (nm.empty()) continue;
                for (const auto& line : f.lines) {
                    std::vector<std::array<double, 2>> pts;
                    for (const auto& pt : line) {
                        const geo::LonLat ll = geo::vt::tileToLonLat(15, tx, ty, pt.x, pt.y, ly->extent);
                        double x, y;
                        if (lb::project(cam, W, H, pl::toEcef({ ll.lon, ll.lat, 0 }), x, y) > 0) pts.push_back({ x, y });
                    }
                    if (pts.size() >= 2) roads[nm].push_back(pts);
                }
            }
        }
    Along r;
    double sum = 0;
    for (const lb::Placed& p : L.labels) {
        if (!p.along || p.kind != lb::Kind::Street || p.alpha < 0.35f) continue;
        const auto it = roads.find(p.text);
        if (it == roads.end()) continue;
        r.labels++;
        double turn = 0, prev = 0;
        for (size_t g = 0; g < p.glyphs.size(); g++) {
            const lb::Glyph& gl = p.glyphs[g];
            double best = 1e9;
            for (const auto& line : it->second)
                for (size_t i = 1; i < line.size(); i++) best = std::min(best, segDist(gl.x, gl.y, line[i - 1][0], line[i - 1][1], line[i][0], line[i][1]));
            r.worst = std::max(r.worst, best); sum += best; r.glyphs++;
            double a = gl.angle;
            while (a > 180) a -= 360;
            while (a <= -180) a += 360;
            { r.maxAngle = std::max(r.maxAngle, std::fabs(a)); if (std::fabs(a) > 110) r.upside++; }     // a letter of a curving road may lean a little past vertical
            if (g) turn += std::fabs(a - prev);
            prev = a;
        }
        if (turn > 12) r.curved++;
        if (p.glyphs.size() > 1 && p.glyphs.back().x - p.glyphs.front().x < -0.5f) r.upside += 100;   // the whole text runs right to left
    }
    r.mean = r.glyphs ? sum / r.glyphs : 0;
    return r;
}
static void streets() {
    lb::Options o = baseOptions();
    const std::vector<pl::Camera> cams = { viennaCam(380, 55, 200), viennaCam(520, 62, 120, 16.3668, 48.2057), viennaCam(420, 58, 20, 16.3604, 48.2080) };
    Along total;
    for (const pl::Camera& cam : cams) {
        const lb::Layout L = lb::layout(cam, W, H, o);
        const Along a = streetCheck(cam, L);
        total.labels += a.labels; total.glyphs += a.glyphs; total.upside += a.upside; total.curved += a.curved;
        total.worst = std::max(total.worst, a.worst); total.mean += a.mean * a.glyphs; total.maxAngle = std::max(total.maxAngle, a.maxAngle);
    }
    total.mean /= std::max(1, total.glyphs);
    std::printf("[labels] streets: %d labels (%d curved), %d letters: centres %.2f px from the road on average, at most %.2f px; steepest letter %.1f deg; %d upside down\n",
                total.labels, total.curved, total.glyphs, total.mean, total.worst, total.maxAngle, total.upside);
    CHECK(total.labels >= 12);
    CHECK(total.curved >= 2);
    CHECK(total.worst < 3.5);
    CHECK(total.upside == 0);
    for (int brk : { 2, 3 }) {
        lb::testBreak(brk);
        Along b;
        for (const pl::Camera& cam : cams) {
            const lb::Layout L = lb::layout(cam, W, H, o);
            const Along a = streetCheck(cam, L);
            b.labels += a.labels; b.glyphs += a.glyphs; b.upside += a.upside; b.worst = std::max(b.worst, a.worst);
        }
        lb::testBreak(0);
        std::printf("[labels] break: %s -> %d labels, worst %.2f px off the road, %d letters upside down\n",
                    brk == 2 ? "straight placement" : "no flip", b.labels, b.worst, b.upside);
        if (brk == 2) CHECK(b.worst > 6);
        else CHECK(b.upside > 10);
    }
}

// 5. What is labelled changes with the scale as designed.
static void scales() {
    lb::Options o = baseOptions();
    struct Row { const char* name; double dist, elev, lon, lat; };
    const Row rows[] = {
        { "orbit 20000 km", 2.0e7, 90, 12, 48 }, { "continent 3000 km", 3.0e6, 90, 12, 48 }, { "region 300 km", 3.0e5, 90, 15.0, 48.0 },
        { "city 30 km", 3.0e4, 90, 16.37, 48.2 }, { "town 12 km", 1.2e4, 70, 16.37, 48.2 }, { "district 6 km", 6.0e3, 70, 16.37, 48.2 },
        { "quarter 3 km", 3.0e3, 65, 16.37, 48.2 }, { "streets 900 m", 900, 55, 16.3726, 48.2085 }, { "street 150 m", 150, 40, 16.3726, 48.2085 } };
    std::printf("[labels] scale sets (%dx%d, fov %g; ground resolution = distance / %.0f):\n", W, H, FOV, K);
    std::map<std::string, std::array<int, 7>> n;
    for (const Row& r : rows) {
        const lb::Layout L = lb::layout(viennaCam(r.dist, r.elev, 180, r.lon, r.lat), W, H, o);
        std::array<int, 7> c = { L.count(lb::Kind::Ocean) + L.count(lb::Kind::Sea), L.count(lb::Kind::Country), L.count(lb::Kind::Capital) + L.count(lb::Kind::City),
                                  L.count(lb::Kind::Region), L.count(lb::Kind::District), L.count(lb::Kind::River) + L.count(lb::Kind::Lake), L.count(lb::Kind::Street) };
        n[r.name] = c;
        std::printf("    %-18s %5.1f m/px  water bodies %2d  countries %2d  cities %3d  regions %2d  districts %2d  rivers/lakes %2d  streets %3d  (%d candidates, %d tiles)\n",
                    r.name, r.dist / K, c[0], c[1], c[2], c[3], c[4], c[5], c[6], L.candidates, L.tiles);
    }
    const auto& orbit = n["orbit 20000 km"];
    CHECK(orbit[1] >= 3 && orbit[6] == 0 && orbit[4] == 0);
    CHECK(n["continent 3000 km"][1] >= 5);
    CHECK(n["region 300 km"][2] >= 8 && n["region 300 km"][6] == 0 && n["region 300 km"][1] <= 2);
    CHECK(n["district 6 km"][4] >= 6 && n["district 6 km"][1] == 0);
    CHECK(n["quarter 3 km"][6] >= 1);
    CHECK(n["streets 900 m"][6] >= 15);
    CHECK(n["street 150 m"][2] == 0 && n["street 150 m"][1] == 0 && n["street 150 m"][4] <= 2);
    // streets appear below a stated altitude: none above 5.5 km of distance (7 m/px) in any frame of a slow approach
    int farStreets = 0, firstAt = 0;
    for (double dist = 20000; dist > 800; dist *= 0.97) {
        const lb::Layout L = lb::layout(viennaCam(dist, 70), W, H, o);
        const int s = L.count(lb::Kind::Street, 0.02f);
        if (s && !firstAt) firstAt = (int)dist;
        if (dist > 7.2 * K && s) farStreets++;
    }
    std::printf("[labels] streets first appear at %d m from the ground (%.1f m/px); frames with a street label above 7 m/px: %d\n", firstAt, firstAt / K, farStreets);
    CHECK(farStreets == 0);
    CHECK(firstAt > 0);
}

// 6. The projection used for the labels is the scene camera's.
static void projection() {
    const pl::Camera cam = viennaCam(900, 55, 200);
    const pl::Geo g{ 16.3726, 48.2085, 0 };
    double x, y;
    const double z = lb::project(cam, W, H, pl::toEcef(g), x, y);
    // by hand: camera-space components
    const pl::DVec3 d = pl::toEcef(g) - cam.position;
    const pl::DVec3 right = normalize(cross(cam.forward, cam.up)), up = cross(right, cam.forward);
    const double zz = dot(d, cam.forward), f = (H * 0.5) / std::tan(cam.fov * 0.5 * 3.14159265358979323846 / 180.0);
    const double hx = W * 0.5 + dot(d, right) / zz * f, hy = H * 0.5 - dot(d, up) / zz * f;
    std::printf("[labels] projection: (%.3f, %.3f) at %.1f m; by hand (%.3f, %.3f) at %.1f m\n", x, y, z, hx, hy, zz);
    CHECK(std::fabs(x - hx) < 0.01 && std::fabs(y - hy) < 0.01 && std::fabs(z - zz) < 0.01);
}

// 7. Cost of laying a frame out (CPU, the caches warm).
static void cost() {
    lb::Options o = baseOptions();
    struct Row { const char* name; pl::Camera cam; };
    const Row rows[] = { { "orbit", viennaCam(2.0e7, 90, 180, 12, 48) }, { "region", viennaCam(3.0e5, 90, 180, 15, 48) }, { "district", viennaCam(6.0e3, 70) }, { "street", viennaCam(450, 50, 200) } };
    for (const Row& r : rows) {
        lb::layout(r.cam, W, H, o);
        const auto t0 = std::chrono::steady_clock::now();
        const int N = 30;
        int n = 0;
        for (int i = 0; i < N; i++) n = (int)lb::layout(r.cam, W, H, o).labels.size();
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / N;
        std::printf("[labels] cost: %-8s %6.2f ms a layout (%d labels)\n", r.name, ms, n);
        CHECK(ms < 60);
    }
}

int main() try {
    planet::earthdata::enable(false);                                  // the old tests describe the fallback look
    SetTraceLogLevel(LOG_WARNING);
    projection();
    noOverlap();
    purity();
    limbAndBuildings();
    streets();
    scales();
    cost();
    std::printf("[labels] %s\n", failures ? "FAILED" : "all passed");
    return failures ? 1 : 0;
} catch (const std::exception& e) {
    std::fprintf(stderr, "label_tests: %s\n", e.what());
    return 1;
}
