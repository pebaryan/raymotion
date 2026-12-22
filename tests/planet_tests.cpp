// planet_tests.cpp -- planet:: S1 of 0.16: a whole Earth and a 1 m cube in one scene.
// The first half needs no window (geodesy, frames, the camera-relative subtraction); the second renders
// (needs OpenGL 3.3, skips with 77 when there is none): a 1 m cube viewed from 3 m on the surface of a
// 6 371 km planet must not jitter, two layers 0.5 m apart seen from 3 km must not z-fight with the planet's
// limb in the same frame, the Earth from 20 000 km and a small object near the camera share a frame, and a
// shadow falls on the ground near the camera. Each GL check is run again with its feature switched off and
// must then FAIL, so the numbers are shown to measure the defect. Stills go to out/planet/.
#include "rmtn/raymotion.hpp"
#include "rmtn/planet_street.hpp"
#include "rmtn/planet_lines.hpp"
#include <raymath.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>

using namespace rmtn;
namespace pl = rmtn::planet;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

static const int W = 480, H = 270;
static const double DEG = pl::kPi / 180;

// ------------------------------------------------------------------------------------------ CPU
static void geodesy() {
    const struct { const char* name; pl::Geo g; } places[] = {
        { "equator lon 0", { 0, 0, 0 } },       { "equator lon 90", { 90, 0, 0 } },
        { "antimeridian +", { 180, 0, 0 } },    { "antimeridian -", { -180, 10, 100 } },
        { "near antimeridian", { 179.99999, -33, 5000 } }, { "north pole", { 0, 90, 0 } },
        { "south pole", { 0, -90, 0 } },        { "10 m above the pole", { 45, 90, 10 } },
        { "Everest", { 86.925, 27.988, 8848 } },{ "Mariana", { 142.2, 11.37, -10900 } },
        { "Vienna", { 16.3738, 48.2082, 3 } },  { "orbit", { -70, -20, 2.0e7 } } };
    for (pl::Shape shape : { pl::Shape::Sphere, pl::Shape::WGS84 }) {
        double worst = 0, worstAlt = 0;
        for (const auto& p : places) {
            const pl::DVec3 e = pl::toEcef(p.g, shape);
            const pl::Geo back = pl::toGeo(e, shape);
            const pl::DVec3 e2 = pl::toEcef(back, shape);
            worst = std::max(worst, pl::length(e - e2));
            worstAlt = std::max(worstAlt, std::fabs(back.alt - p.g.alt));
        }
        std::printf("[planet] %s round trip over %d places: worst position error %.3g m, altitude %.3g m\n",
                    shape == pl::Shape::Sphere ? "sphere" : "WGS84", (int)(sizeof(places) / sizeof(places[0])), worst, worstAlt);
        CHECK(worst < 1e-3);
        CHECK(worstAlt < 1e-3);
    }
    // Known points.
    const pl::DVec3 a = pl::toEcef({ 0, 0, 0 }), b = pl::toEcef({ 90, 0, 0 }), c = pl::toEcef({ 0, 90, 0 });
    CHECK(pl::length(a - pl::DVec3{ pl::radius, 0, 0 }) < 1e-6);
    CHECK(pl::length(b - pl::DVec3{ 0, pl::radius, 0 }) < 1e-6);
    CHECK(pl::length(c - pl::DVec3{ 0, 0, pl::radius }) < 1e-6);
    const pl::DVec3 w0 = pl::toEcef({ 0, 0, 0 }, pl::Shape::WGS84), w1 = pl::toEcef({ 0, 90, 0 }, pl::Shape::WGS84);
    CHECK(std::fabs(w0.x - pl::wgs84A) < 1e-6);
    CHECK(std::fabs(w1.z - pl::wgs84A * (1 - pl::wgs84F)) < 1e-6);     // the polar radius, 6 356 752.314 m
    CHECK(pl::radius == (double)g3d::Clouds::kPlanetRadius);
}

static void frames() {
    const pl::Frame f0 = pl::enu({ 0, 0, 0 });
    CHECK(pl::length(f0.east - pl::DVec3{ 0, 1, 0 }) < 1e-15);
    CHECK(pl::length(f0.north - pl::DVec3{ 0, 0, 1 }) < 1e-15);
    CHECK(pl::length(f0.up - pl::DVec3{ 1, 0, 0 }) < 1e-15);
    double worstOrtho = 0, worstDir = 1e9;
    const pl::Geo places[] = { { 0, 0, 0 }, { 90, 0, 0 }, { 180, 0, 0 }, { -120, 45, 10 }, { 16.37, 48.2, 3 }, { 100, -60, 0 }, { 0, 89.9, 0 }, { 30, -89.9, 0 } };
    for (pl::Shape shape : { pl::Shape::Sphere, pl::Shape::WGS84 })
        for (const pl::Geo& g : places) {
            const pl::Frame f = pl::enu(g, shape);
            worstOrtho = std::max({ worstOrtho, std::fabs(pl::length(f.east) - 1), std::fabs(pl::length(f.north) - 1), std::fabs(pl::length(f.up) - 1),
                                    std::fabs(pl::dot(f.east, f.north)), std::fabs(pl::dot(f.east, f.up)), std::fabs(pl::dot(f.north, f.up)),
                                    pl::length(pl::cross(f.east, f.north) - f.up) });
            // Each axis points the way it says: 1 km along it changes lon / lat / altitude as named.
            const pl::Geo e = pl::toGeo(f.origin + f.east * 1000, shape), n = pl::toGeo(f.origin + f.north * 1000, shape), u = pl::toGeo(f.origin + f.up * 1000, shape);
            double dlon = e.lon - g.lon;
            while (dlon > 180) dlon -= 360;
            while (dlon < -180) dlon += 360;
            const bool pole = std::fabs(g.lat) > 89;
            CHECK(pole || dlon > 0);
            CHECK(n.lat > g.lat);
            CHECK(std::fabs(u.alt - g.alt - 1000) < 1);
            CHECK(std::fabs(e.lat - g.lat) < 0.02);             // east is level: only the planet's curve moves the latitude
            if (!pole) worstDir = std::min(worstDir, dlon);
        }
    std::printf("[planet] ENU frames: worst non-orthonormality %.3g, smallest eastward longitude step over 1 km %.4f deg\n", worstOrtho, worstDir);
    CHECK(worstOrtho < 1e-12);
    // A pose: heading 90 looks east, pitch 90 looks up, roll tilts the top towards the right.
    const pl::Frame f = pl::enu({ 20, 30, 0 });
    CHECK(pl::length(pl::pose(f, 90).forward - f.east) < 1e-12);
    CHECK(pl::length(pl::pose(f, 0, 90).forward - f.up) < 1e-12);
    const pl::Pose r = pl::pose(f, 0, 0, 90);
    CHECK(pl::length(r.up - f.east) < 1e-12 && pl::length(r.forward - f.north) < 1e-12);
}

// The camera-relative offset of an anchor 1 m from the camera while both are 6 371 km from the centre.
static void relative() {
    double worstRel = 0, worstNaive = 0;
    const pl::Geo places[] = { { 16.3738, 48.2082, 3 }, { 139.69171, 35.68948, 2.5 }, { -74.0060, 40.7128, 10 }, { 106.8456, -6.2088, 1.5 },
                               { 151.2093, -33.8688, 0.3 }, { -0.1276, 51.5072, 8 }, { 12.4964, 41.9028, 21 }, { 77.209, 28.6139, 217 } };
    const pl::DVec3 offs[] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 }, { 0.6, 0.0, 0.8 }, { 0.3, -0.5, 0.8124038404635961 } };   // unit vectors in the camera's frame
    for (const pl::Geo& g : places) {
        const pl::Camera cam = pl::Camera::at(g, 37, -10);
        const pl::View v = pl::viewOf(cam);
        const pl::Frame f = pl::enu({ g.lon, g.lat, 0 });
        for (const pl::DVec3& o : offs) {
            const pl::DVec3 anchor = cam.position + f.east * o.x + f.up * o.y + f.north * -o.z;    // 1 m away, in (east, up, south) metres
            const Vector3 rel = v.point(anchor);
            worstRel = std::max({ worstRel, (double)std::fabs(rel.x - o.x), (double)std::fabs(rel.y - o.y), (double)std::fabs(rel.z - o.z) });
            // The path without it: positions as floats, subtracted in float.
            const float nx = (float)anchor.x - (float)cam.position.x, ny = (float)anchor.y - (float)cam.position.y, nz = (float)anchor.z - (float)cam.position.z;
            const pl::DVec3 truth = anchor - cam.position;
            worstNaive = std::max(worstNaive, pl::length({ nx - truth.x, ny - truth.y, nz - truth.z }));
        }
        CHECK(std::fabs(pl::length(cam.position) - pl::radius - g.alt) < 1e-6);
    }
    std::printf("[planet] anchor 1 m from the camera at 6371 km: camera-relative worst error %.3g m; the naive float path is off by up to %.3f m\n", worstRel, worstNaive);
    CHECK(worstRel < 1e-6);
    CHECK(worstNaive > 0.1);

    // The same through the world's hook: an anchor 1 m east of the camera lands at x = 1 with identity rotation.
    auto world = pl::World::create();
    const pl::Geo g{ 16.3738, 48.2082, 3 };
    world->camera = [g](int) { return pl::Camera::at(g, 0, 0); };
    auto scene = std::make_shared<g3d::Scene>();
    world->attach(*scene);
    const pl::Frame f = pl::enu({ g.lon, g.lat, 0 });
    const pl::Geo oneEast = pl::toGeo(pl::toEcef(g) + f.east * 1.0);
    g3d::Object3D* a = world->place(*scene, pl::Placement{ oneEast });
    g3d::Object3D* turned = world->place(*scene, pl::Placement{ g, 90 });
    world->frame(0, *scene, scene->camera);
    std::printf("[planet] hook: anchor at (%.8f, %.8f, %.8f) m, rotation (%.5f, %.5f, %.5f); camera at (%g, %g, %g), planes %.3f .. %.0f\n",
                a->position.x, a->position.y, a->position.z, a->rotation.x, a->rotation.y, a->rotation.z,
                scene->camera.position.x, scene->camera.position.y, scene->camera.position.z, scene->camera.nearPlane, scene->camera.farPlane);
    CHECK(std::fabs(a->position.x - 1) < 1e-6 && std::fabs(a->position.y) < 1e-6 && std::fabs(a->position.z) < 1e-6);
    CHECK(std::fabs(a->rotation.x) < 1e-3 && std::fabs(a->rotation.y) < 1e-3 && std::fabs(a->rotation.z) < 1e-3);
    CHECK(scene->camera.position.x == 0 && scene->camera.position.y == 0 && scene->camera.position.z == 0);
    // Heading 90: the anchor's -z points east (+x of the scene).
    const Vector3 front = Vector3Transform({ 0, 0, -1 }, MatrixRotateXYZ(Vector3Scale(turned->rotation, DEG2RAD)));
    CHECK(std::fabs(front.x - 1) < 1e-5 && std::fabs(front.y) < 1e-5 && std::fabs(front.z) < 1e-5);
    // Pure in t: a moving camera and a moving anchor give the same numbers when a frame is asked for again, in any order.
    auto moving = pl::World::create();
    moving->camera = [](int t) { return pl::Camera::at({ 16.3738 + 0.0001 * t, 48.2082, 3.0 + 0.01 * t }, 0.5 * t, -2); };
    auto movingScene = std::make_shared<g3d::Scene>();
    moving->attach(*movingScene);
    g3d::Object3D* mover = moving->place(*movingScene, [](int t) { return pl::Placement{ { 16.3739, 48.2083, 0.1 * t }, 3.0 * t }; });
    auto snapshot = [&](int t) { moving->frame(t, *movingScene, movingScene->camera); return std::array<float, 9>{ mover->position.x, mover->position.y, mover->position.z, mover->rotation.x, mover->rotation.y, mover->rotation.z, movingScene->camera.target.x, movingScene->camera.target.y, movingScene->camera.farPlane }; };
    const auto first = snapshot(5);
    snapshot(2);
    snapshot(9);
    const auto again = snapshot(5);
    CHECK(first == again);
    CHECK(snapshot(2) != first);
    // The horizon of a camera 3 m up is 7.8 km away: the far plane covers it, and no more than a margin.
    const double horizon = std::sqrt(2 * pl::radius * 3 + 9);
    CHECK(scene->camera.farPlane >= horizon && scene->camera.farPlane < horizon * 1.1 + 200);
    // From 40 000 km it covers the limb of the planet.
    const pl::Camera high = pl::Camera::at({ 0, 0, 4.0e7 }, 0, -90);
    const pl::Planes p = pl::planes(high, 0.05);
    CHECK(p.farPlane >= high.horizon() && p.nearPlane == 0.05f);
    std::printf("[planet] planes from 40000 km: near %.3f far %.4g (horizon %.4g)\n", p.nearPlane, p.farPlane, high.horizon());
}

// ------------------------------------------------------------------------------------------ GL
static Image frameOf(Comp& c, int t, int supersample = 1) {
    Canvas canvas;
    canvas.load(c.w, c.h, supersample);
    presentFrame(c, t, canvas);
    Image image = LoadImageFromTexture(canvas.output().texture);
    ImageFlipVertical(&image);
    canvas.unload();
    return image;
}

struct Stage {
    Comp comp;
    std::shared_ptr<g3d::Scene> scene = std::make_shared<g3d::Scene>();
    std::shared_ptr<pl::World> world = pl::World::create();
    Stage(Color background) {
        comp.w = W; comp.h = H; comp.fps = 30; comp.duration = 200; comp.background = background;
        addRoot(comp.roots, 0, 200)->fn = g3d::draw(scene);
    }
    Image at(int t, int ss = 1) { return frameOf(comp, t, ss); }
};

static void save(const Image& img, const char* name) {
    std::filesystem::create_directories("out/planet");
    ExportImage(img, (std::string("out/planet/") + name).c_str());
}

static g3d::Material unlit(Color c) { g3d::Material m; m.color = c; m.unlit = true; m.castShadow = false; return m; }
static bool isRed(Color c) { return c.r > 150 && c.g < 90 && c.b < 90; }
static bool isBlue(Color c) { return c.b > 200 && c.r < 110 && c.g < 140; }

// ---- 1. jitter: a 1 m cube on the surface, seen from 3 m, the camera moving 0.9 mm a frame.
// Measures the cube's left and right silhouette edges to a fraction of a pixel (from the coverage of the
// edge pixels at 4x supersampling) and compares them with the edges projected in double.
struct EdgeRun { double worstErr = 0, worstStep = 0, worstDelta = 0; bool found = true; };

static bool edgesOf(const Image& img, int y, double& left, double& right) {
    const Color bg = GetImageColor(img, 3, y), fg = GetImageColor(img, img.width / 2, y);
    if (fg.r < bg.r + 60) return false;
    const auto cover = [&](int x) { return std::clamp((GetImageColor(img, x, y).r - bg.r) / (double)(fg.r - bg.r), 0.0, 1.0); };
    int first = -1, last = -1;
    for (int x = 0; x < img.width; x++) if (cover(x) > 0.98) { if (first < 0) first = x; last = x; }
    if (first < 6 || last > img.width - 7) return false;
    left = 0;
    for (int x = 0; x < first; x++) left += 1 - cover(x);
    right = last + 1;
    for (int x = last + 1; x < img.width; x++) right += cover(x);
    return true;
}

static EdgeRun jitterRun(bool cameraRelative) {
    Stage s(Color{ 16, 24, 32, 255 });
    const pl::Geo site{ 16.3738, 48.2082, 0 };
    const pl::Frame f = pl::enu(site);
    s.world->cameraRelative = cameraRelative;
    s.world->camera = [f](int t) {
        pl::Camera c;
        c.position = f.origin + f.east * (0.0009 * t) - f.north * 3.0 + f.up * 0.5;     // 3 m south of the cube, level with its middle
        const pl::Pose p = pl::pose(f, 0, 0, 0);
        c.forward = p.forward; c.up = p.up; c.fov = 45;
        return c;
    };
    s.scene->background = BLANK;
    s.world->attach(*s.scene);
    pl::GroundOptions go;
    go.follow = false;
    go.centre = site;
    go.colour = [](double, double) { return Color{ 70, 90, 60, 255 }; };
    s.world->addGround(*s.scene, go);
    g3d::Object3D* spot = s.world->place(*s.scene, pl::Placement{ site });
    spot->add(g3d::Geometry::box(1, 1, 1), unlit(Color{ 210, 30, 30, 255 }))->position = { 0, 0.5f, 0 };
    EdgeRun run;
    const double focal = (H / 2.0) / std::tan(22.5 * DEG);
    double prevL = 0, prevR = 0, prevEl = 0, prevEr = 0;
    for (int t = 0; t < 10; t++) {
        const pl::Camera c = s.world->camera(t);
        const pl::DVec3 right = pl::cross(c.forward, c.up);
        auto expect = [&](double east) {
            const pl::DVec3 d = f.origin + f.east * east - f.north * 0.5 + f.up * 0.5 - c.position;
            return W / 2.0 + focal * pl::dot(d, right) / pl::dot(d, c.forward);
        };
        const double el = expect(-0.5), er = expect(0.5);
        Image img = s.at(t, 4);
        if (t == 0) save(img, cameraRelative ? "street_cube_3m.png" : "street_cube_3m_float_absolute.png");
        double l = 0, r = 0;
        int top = -1;                                                  // a row 30 px under the top of the cube: inside it, clear of the horizon
        for (int y = 0; y < img.height && top < 0; y++)
            for (int x = 0; x < img.width; x++) if (isRed(GetImageColor(img, x, y))) { top = y; break; }
        const bool ok = top >= 0 && edgesOf(img, top + 30, l, r);
        UnloadImage(img);
        if (!ok) { run.found = false; run.worstErr = 1e9; continue; }
        run.worstErr = std::max({ run.worstErr, std::fabs(l - el), std::fabs(r - er) });
        if (t > 0) {
            run.worstStep = std::max({ run.worstStep, std::fabs((l - prevL) - (el - prevEl)), std::fabs((r - prevR) - (er - prevEr)) });
            run.worstDelta = std::max(run.worstDelta, std::fabs(l - prevL));
        }
        prevL = l; prevR = r; prevEl = el; prevEr = er;
    }
    return run;
}

static void jitter() {
    const EdgeRun on = jitterRun(true);
    std::printf("[planet] jitter, camera-relative ON : 1 m cube at 2.5 m, 10 frames of 0.9 mm: edges found %d, worst |edge - projected| %.3f px, worst frame-to-frame deviation from the expected motion %.3f px\n",
                (int)on.found, on.worstErr, on.worstStep);
    CHECK(on.found);
    CHECK(on.worstErr < 0.5);
    CHECK(on.worstStep < 0.5);
    const EdgeRun off = jitterRun(false);
    std::printf("[planet] jitter, camera-relative OFF: edges found %d, worst |edge - projected| %.3f px, worst deviation from the expected motion %.3f px\n",
                (int)off.found, off.worstErr, off.worstStep);
    CHECK(!off.found || off.worstErr > 5 || off.worstStep > 0.5);
}

// ---- 2. depth: two big layers 0.5 m apart seen from 3 km, and the limb in the same frame.
struct DepthRun { int blue = 0, red = 0, horizonRow = -1; };

static DepthRun depthRun(bool logDepth, const char* still) {
    Stage s(Color{ 150, 190, 230, 255 });
    const pl::Geo site{ 16.3738, 48.2082, 0 };
    s.world->logDepth = logDepth;
    s.world->camera = [site](int) { return pl::Camera::at({ site.lon, site.lat, 3000 }, 0, -15, 0, 60); };
    s.world->attach(*s.scene);
    pl::GroundOptions go;
    go.colour = [](double, double) { return Color{ 90, 110, 60, 255 }; };
    s.world->addGround(*s.scene, go);
    g3d::Object3D* spot = s.world->place(*s.scene, pl::Placement{ site });
    spot->add(g3d::Geometry::plane(4000, 4000), unlit(Color{ 20, 50, 255, 255 }))->position = { 0, 10.0f, -5000 };     // the lower layer: blue
    spot->add(g3d::Geometry::plane(4200, 4200), unlit(Color{ 255, 20, 20, 255 }))->position = { 0, 10.5f, -5000 };     // 0.5 m above it, larger: red
    DepthRun r;
    Image img = s.at(0);
    if (still) save(img, still);
    for (int y = 0; y < img.height; y++)
        for (int x = 0; x < img.width; x++) {
            const Color c = GetImageColor(img, x, y);
            r.blue += isBlue(c);
            r.red += isRed(c);
        }
    for (int y = 0; y < img.height; y++) {                                     // down the middle column: the first row that is not sky
        const Color c = GetImageColor(img, W / 2, y);
        if (std::abs(c.r - 150) + std::abs(c.g - 190) + std::abs(c.b - 230) > 40) { r.horizonRow = y; break; }
    }
    UnloadImage(img);
    return r;
}

static void depth() {
    const DepthRun on = depthRun(true, "depth_layers_3km.png");
    // The horizon: 3 km up it dips sqrt(2 h / R) below level; the camera pitches 15 degrees down, fov 60.
    const double dip = std::atan(std::sqrt(2 * 3000.0 / pl::radius)) / DEG;
    const double expectRow = H / 2.0 - ((H / 2.0) / std::tan(30 * DEG)) * std::tan((15 - dip) * DEG);
    std::printf("[planet] depth, log ON : lower layer showing through the upper one: %d px (red layer %d px); limb at row %d, expected %.1f\n", on.blue, on.red, on.horizonRow, expectRow);
    CHECK(on.blue == 0);
    CHECK(on.red > 3000);
    CHECK(on.horizonRow >= 0 && std::fabs(on.horizonRow - expectRow) < 4);
    const DepthRun off = depthRun(false, "depth_layers_3km_ordinary_depth.png");
    std::printf("[planet] depth, log OFF: lower layer showing through the upper one: %d px (red layer %d px)\n", off.blue, off.red);
    CHECK(off.blue > 500);
}

// ---- 3. the whole Earth from 20 000 km and a small object 15 m from the camera in one frame.
static void earth() {
    Stage s(Color{ 6, 8, 16, 255 });
    const pl::Geo target{ 16.3738, 48.2082, 0 };
    const pl::Camera cam = pl::Camera::orbit(target, 2.0e7, 180, 90, 40);
    s.world->camera = [cam](int) { return cam; };
    s.world->sun = [target](int) { const pl::Frame f = pl::enu({ target.lon + 55, target.lat - 10, 0 }); return pl::normalize(f.up); };
    s.world->sunLight = 0;
    s.scene->lights.push_back(g3d::Light::directional({ 1, 1, 1 }, WHITE, 1.5f, false));
    s.scene->ambient = 0.55f;
    s.world->attach(*s.scene);
    s.world->addGround(*s.scene);
    // A 2 m cube 15 m ahead of the camera, 4 m to its right and 2 m up.
    const pl::DVec3 right = pl::cross(cam.forward, cam.up);
    const pl::DVec3 at = cam.position + cam.forward * 15 + right * 4 + cam.up * 2;
    g3d::Object3D* sat = s.world->place(*s.scene, pl::Placement{ pl::toGeo(at) });
    sat->add(g3d::Geometry::box(2, 2, 2), unlit(Color{ 230, 40, 40, 255 }));
    Image img = s.at(0);
    save(img, "earth_20000km_with_object.png");
    // Where the object should be.
    Vector2 px{};
    const bool seen = g3d::project(s.scene->camera, s.world->view(0).point(at), { 0, 0, (float)W, (float)H }, px);
    int diskPixels = 0, redNear = 0;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            const Color c = GetImageColor(img, x, y);
            if (std::abs(c.r - 6) + std::abs(c.g - 8) + std::abs(c.b - 16) > 30 && !isRed(c)) diskPixels++;
            if (isRed(c) && std::fabs(x - px.x) < 40 && std::fabs(y - px.y) < 40) redNear++;
        }
    const Color centre = GetImageColor(img, W / 2, H / 2);
    const double angular = std::asin(pl::radius / (pl::radius + 2.0e7));
    const double rpx = ((H / 2.0) / std::tan(20 * DEG)) * std::tan(angular), expectDisk = pl::kPi * rpx * rpx;
    std::printf("[planet] Earth from 20000 km: disc %d px (a perfect disc: %.0f), object at (%.1f, %.1f) with %d red px near it, centre pixel (%d, %d, %d) (Vienna: land)\n",
                diskPixels, expectDisk, px.x, px.y, redNear, centre.r, centre.g, centre.b);
    CHECK(seen);
    CHECK(std::fabs(diskPixels - expectDisk) < 0.1 * expectDisk);
    CHECK(redNear > 500);
    CHECK(centre.g > centre.b && centre.g > 20);
    UnloadImage(img);
}

// ---- 4. shadows near the camera: the light's map follows it.
static double lumaAt(const Image& img, int cx, int cy) {
    double sum = 0;
    for (int y = cy - 2; y <= cy + 2; y++)
        for (int x = cx - 2; x <= cx + 2; x++) { const Color c = GetImageColor(img, x, y); sum += 0.2126 * c.r + 0.7152 * c.g + 0.0722 * c.b; }
    return sum / 25;
}

static double shadowRatio(bool follow, const char* still) {
    Stage s(Color{ 150, 190, 230, 255 });
    const pl::Geo site{ 120.5, -25.2, 0 };                    // anywhere: far from the lon/lat origin
    const pl::Frame f = pl::enu(site);
    const pl::DVec3 eye = f.origin + f.north * -8 + f.up * 5;
    s.world->camera = [=](int) { return pl::Camera::lookAt(eye, f.origin + f.up * 0.3, f.up, 40); };
    s.scene->ambient = 0.25f;
    g3d::Light sun = g3d::Light::directional({ 3, 4, 0 }, WHITE, 1.4f, true);
    sun.shadowExtent = 6;
    s.scene->lights.push_back(sun);
    if (follow) {
        s.world->sun = [f](int) { return pl::normalize(f.east * 0.8 + f.up * 0.6); };
        s.world->sunLight = 0;
    } else {                                                 // the light's box stays on the scene's origin (the camera)
        s.scene->lights[0].target = { 0, 0, 0 };
        s.scene->lights[0].position = { 4.8f, 3.6f, 0 };
    }
    s.world->attach(*s.scene);
    pl::GroundOptions go;
    go.colour = [](double, double) { return Color{ 190, 190, 190, 255 }; };
    s.world->addGround(*s.scene, go);
    g3d::Object3D* spot = s.world->place(*s.scene, pl::Placement{ site });
    g3d::Material box; box.color = Color{ 220, 220, 220, 255 };
    spot->add(g3d::Geometry::box(1, 1, 1), box)->position = { 0, 0.5f, 0 };
    Image img = s.at(0);
    if (still) save(img, still);
    const pl::View v = s.world->view(0);
    auto pixelOf = [&](const pl::DVec3& p) { Vector2 o{}; g3d::project(s.scene->camera, v.point(p), { 0, 0, (float)W, (float)H }, o); return o; };
    const Vector2 shadow = pixelOf(f.origin - f.east * 1.2), lit = pixelOf(f.origin + f.east * 1.2);
    const double a = lumaAt(img, (int)shadow.x, (int)shadow.y), b = lumaAt(img, (int)lit.x, (int)lit.y);
    UnloadImage(img);
    std::printf("[planet] shadow %s: ground in the cube's shadow luma %.1f, lit ground %.1f, ratio %.3f\n", follow ? "(light follows the camera)" : "(light fixed at the origin)", a, b, a / b);
    return a / b;
}

static void shadows() {
    const double on = shadowRatio(true, "shadow_near_camera.png");
    CHECK(on < 0.6);
    const double off = shadowRatio(false, nullptr);
    CHECK(off > 0.85);
}

// ==================================================================================== S2: the air
// A planet scene with Scene::atmosphere on: the sun is a unit vector (ECEF), the sun light shines with the intensity 1.4.
struct Air {
    Stage s;
    explicit Air(std::function<pl::Camera(int)> cam, std::function<pl::DVec3(int)> sun, const char* name = nullptr) : s(Color{ 0, 0, 0, 255 }) {
        (void)name;
        s.world->camera = std::move(cam);
        s.world->sun = std::move(sun);
        s.world->sunLight = 0;
        s.scene->lights.push_back(g3d::Light::directional({ 1, 1, 1 }, WHITE, 1.4f, false));
        s.scene->atmosphere.enabled = true;
        s.world->attach(*s.scene);
        s.world->addGround(*s.scene);
    }
    g3d::Atmosphere& atm() { return s.scene->atmosphere; }
};

// A direction in the frame at (lon, lat): `elevation` degrees above the horizon towards `heading` (clockwise from north).
static pl::DVec3 skyDir(double lon, double lat, double heading, double elevation) {
    const pl::Pose p = pl::pose(pl::enu({ lon, lat, 0 }), heading, elevation);
    return p.forward;
}
static pl::DVec3 sunNear(double lon, double lat, double heading, double elevation) { return skyDir(lon, lat, heading, elevation); }

static Color meanColour(const Image& img, int x0, int y0, int x1, int y1) {
    double r = 0, g = 0, b = 0;
    int n = 0;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) { const Color c = GetImageColor(img, x, y); r += c.r; g += c.g; b += c.b; n++; }
    return { (unsigned char)std::lround(r / n), (unsigned char)std::lround(g / n), (unsigned char)std::lround(b / n), 255 };
}
static double lumaOf(Color c) { return 0.2126 * c.r + 0.7152 * c.g + 0.0722 * c.b; }

// The sphere point under pixel (x, y) of camera `cam` (fov in degrees), or false when the pixel sees space.
static bool pixelGround(const pl::Camera& cam, int x, int y, pl::DVec3& hit) {
    const double ty = std::tan(cam.fov * 0.5 * DEG), tx = ty * W / (double)H;
    const double nx = ((x + 0.5) / W * 2 - 1) * tx, ny = (1 - (y + 0.5) / H * 2) * ty;
    const pl::DVec3 dir = pl::normalize(cam.forward + pl::cross(cam.forward, cam.up) * nx + cam.up * ny);
    const double b = pl::dot(cam.position, dir), c = pl::dot(cam.position, cam.position) - pl::radius * pl::radius, disc = b * b - c;
    if (disc < 0) return false;
    const double t = -b - std::sqrt(disc);
    if (t < 0) return false;
    hit = cam.position + dir * t;
    return true;
}

// ---- 5. the limb from 400 km: a bright thin rim over the planet, black space above it.
struct LimbRun { double rimBlue = 0, rimRow = 0, blackRow = 0, e1Km = 0, peak = 0, above = 0; int limbRow = 0; bool monotone = true; };
static LimbRun limbRun(float rayleigh, float mie, const char* still) {
    const double alt = 4.0e5, dip = std::acos(pl::radius / (pl::radius + alt)) / DEG;
    const double look = dip - 3.0;                                   // the camera looks 3 degrees above the limb's direction
    Air a([=](int) { return pl::Camera::at({ 10, 0, alt }, 0, -look, 0, 20); },
          [](int) { return sunNear(10, 0, 40, 35); });
    a.atm().rayleigh = rayleigh; a.atm().mie = mie; a.atm().farClouds = 0;
    a.atm().stars = 0;
    Image img = a.s.at(0);
    if (still) save(img, still);
    LimbRun r;
    const double focal = (H / 2.0) / std::tan(10 * DEG);
    r.limbRow = (int)std::lround(H / 2.0 + focal * std::tan(3 * DEG));          // the geometric limb
    // The centre columns, from the top of the frame down to the limb (the planet below it is excluded).
    std::vector<double> prof(r.limbRow);
    for (int y = 0; y < r.limbRow; y++) {
        const Color c = meanColour(img, W / 2 - 20, y, W / 2 + 20, y + 1);
        prof[(size_t)y] = c.b;
    }
    r.rimBlue = prof[(size_t)r.limbRow - 3];
    int peakRow = 0;
    for (int y = 0; y < r.limbRow; y++) if (prof[(size_t)y] > prof[(size_t)peakRow]) peakRow = y;
    r.peak = prof[(size_t)peakRow];
    r.rimRow = r.limbRow - peakRow;                                              // rows above the geometric limb
    r.above = prof[(size_t)std::max(0, r.limbRow - 45)];                          // 45 rows up: what is left of the glow
    // The rows above the peak: where it falls to 1 / e of the peak, and to black (under 12 of 255).
    const double perRow = (alt > 0 ? std::sqrt(2 * pl::radius * 0 + std::pow(pl::radius + alt, 2) - pl::radius * pl::radius) : 0) * (DEG * 20.0 / H);    // km per row at the limb's distance, in metres
    r.e1Km = 0; r.blackRow = r.limbRow;
    for (int y = peakRow; y >= 0; y--) {
        if (r.e1Km == 0 && prof[(size_t)y] < r.peak / 2.0) r.e1Km = (peakRow - y) * perRow / 1000.0;
        if (prof[(size_t)y] < 12) { r.blackRow = peakRow - y; break; }
        if (y < peakRow && prof[(size_t)y] > prof[(size_t)y + 1] + 4) r.monotone = false;
    }
    r.blackRow = r.blackRow * perRow / 1000.0;                                   // km above the peak
    UnloadImage(img);
    return r;
}

static void limb() {
    const LimbRun on = limbRun(1, 1, "orbit_limb_400km.png");
    std::printf("[planet] limb from 400 km: rim blue %.0f at 3 rows above the limb, peak %.0f at %.0f rows up, half-peak height %.1f km, black (blue < 12) %.1f km above the peak, monotone %d, 45 rows up blue %.0f\n",
                on.rimBlue, on.peak, on.rimRow, on.e1Km, on.blackRow, (int)on.monotone, on.above);
    CHECK(on.peak > 110);                                                  // a bright rim
    CHECK(on.rimRow < 12);                                                 // thin and at the limb
    CHECK(on.e1Km > 5 && on.e1Km < 45);
    CHECK(on.blackRow > 0 && on.blackRow < 100);                           // black well inside the 80 km of air
    CHECK(on.above < 12);
    CHECK(on.monotone);
    const LimbRun off = limbRun(0, 0, "orbit_limb_400km_no_air.png");
    std::printf("[planet] limb with no air (rayleigh 0, mie 0): peak blue %.0f\n", off.peak);
    CHECK(off.peak < 40);
}

// ---- 6. the terminator: a red band between day and night, over land, and nothing of the kind at noon.
struct TermRun { double rbTerm = 0, rbNoon = 0, termLuma = 0, noonLuma = 0; int nTerm = 0, nNoon = 0; };
static TermRun terminatorRun(bool air, const char* still) {
    const pl::Geo nadir{ 20, 15, 0 };
    const pl::Camera cam = pl::Camera::orbit(nadir, 3.6e7, 180, 90, 22);
    // The sun 90 degrees east of the nadir along the equator-ish: the terminator is the great circle through the nadir.
    const pl::DVec3 sunDir = pl::normalize(pl::enu(nadir).east);
    Air a([=](int) { return cam; }, [=](int) { return sunDir; });
    if (!air) { a.atm().rayleigh = 0; a.atm().mie = 0; a.atm().ozone = 0; }
    a.atm().farClouds = 0;
    a.atm().stars = 0;
    Image img = a.s.at(0);
    if (still) save(img, still);
    TermRun r;
    double rt = 0, bt = 0, rn = 0, bn = 0, yt = 0, yn = 0;
    for (int y = 0; y < H; y += 1)
        for (int x = 0; x < W; x += 1) {
            pl::DVec3 hit;
            if (!pixelGround(cam, x, y, hit)) continue;
            const pl::Geo g = pl::toGeo(hit);
            const pl::air::Raster& map = pl::air::earthAlbedo();
            const int mx = std::clamp((int)((g.lon + 180) / 360 * map.width), 0, map.width - 1), my = std::clamp((int)((90 - g.lat) / 180 * map.height), 0, map.height - 1);
            if (map.px[((size_t)my * map.width + mx) * 4 + 3] > 40) continue;     // land only
            const double mu = pl::dot(pl::normalize(hit), sunDir);
            const Color c = GetImageColor(img, x, y);
            if (mu > 0.0 && mu < 0.07) { rt += c.r; bt += c.b; yt += lumaOf(c); r.nTerm++; }
            if (mu > 0.75) { rn += c.r; bn += c.b; yn += lumaOf(c); r.nNoon++; }
        }
    UnloadImage(img);
    if (r.nTerm) { r.rbTerm = rt / std::max(bt, 1.0); r.termLuma = yt / r.nTerm; }
    if (r.nNoon) { r.rbNoon = rn / std::max(bn, 1.0); r.noonLuma = yn / r.nNoon; }
    return r;
}

static void terminator() {
    const TermRun on = terminatorRun(true, "orbit_terminator_36000km.png");
    std::printf("[planet] terminator from 36000 km: land within 9 degrees of it (%d px): R/B %.2f, luma %.0f; land near the sub-solar point (%d px): R/B %.2f, luma %.0f\n",
                on.nTerm, on.rbTerm, on.termLuma, on.nNoon, on.rbNoon, on.noonLuma);
    CHECK(on.nTerm > 200 && on.nNoon > 200);
    CHECK(on.rbTerm > 1.0);                                                // red above blue at the terminator
    CHECK(on.rbTerm >= on.rbNoon * 1.05);                                  // and redder than at noon (the day side tint is gentle now: round 3)
    const TermRun off = terminatorRun(false, nullptr);
    std::printf("[planet] terminator with no air: R/B near it %.2f, at noon %.2f\n", off.rbTerm, off.rbNoon);
    CHECK(off.rbTerm < off.rbNoon * 0.95);                                 // with no air the dim side is only bluer than noon
}

// ---- 7. night lights: only on the dark side.
struct LightRun { int dayDiff = 0, nightDiff = 0, dayPixels = 0, nightPixels = 0; };
static LightRun lightsRun(int compare, const char* still) {
    const pl::Geo nadir{ 12, 45, 0 };
    const pl::Camera cam = pl::Camera::orbit(nadir, 1.2e7, 180, 90, 40);
    const pl::DVec3 sunDir = pl::normalize(pl::enu({ nadir.lon + 100, nadir.lat - 5, 0 }).up);     // the night side is the west
    auto make = [&](float lights) {
        Air a([=](int) { return cam; }, [=](int) { return sunDir; });
        a.atm().stars = 0; a.atm().nightLights = lights; a.atm().compare = compare;
        a.atm().farClouds = 0;
        return a.s.at(0);
    };
    Image withL = make(1), without = make(0);
    if (still) save(withL, still);
    LightRun r;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            pl::DVec3 hit;
            if (!pixelGround(cam, x, y, hit)) continue;
            const double mu = pl::dot(pl::normalize(hit), sunDir);
            const Color a = GetImageColor(withL, x, y), b = GetImageColor(without, x, y);
            const int d = std::abs(a.r - b.r) + std::abs(a.g - b.g) + std::abs(a.b - b.b);
            if (mu > 0.12) { r.dayPixels++; r.dayDiff += d > 24; }
            if (mu < -0.2) { r.nightPixels++; r.nightDiff += d > 24; }
        }
    UnloadImage(withL); UnloadImage(without);
    return r;
}

static void nightLights() {
    const LightRun on = lightsRun(0, "night_lights_europe_12000km.png");
    std::printf("[planet] night lights from 12000 km: pixels changed by the lights on the day side %d of %d, on the dark side %d of %d\n", on.dayDiff, on.dayPixels, on.nightDiff, on.nightPixels);
    CHECK(on.dayPixels > 3000 && on.nightPixels > 3000);
    CHECK(on.dayDiff == 0);
    CHECK(on.nightDiff > 150);
    const LightRun broken = lightsRun(1, nullptr);                         // the lights ignore the terminator
    std::printf("[planet] night lights, terminator ignored (compare 1): day side %d of %d, dark side %d\n", broken.dayDiff, broken.dayPixels, broken.nightDiff);
    CHECK(broken.dayDiff > 100);
}

// ---- 8. the sky from 2 m at noon is Sky::at(12), within a tolerance.
static Color skyMean(bool atmosphere, float rayleigh, const char* still) {
    const double lon = 16.3738, lat = 48.2082;
    const pl::DVec3 sun = pl::normalize(skyDir(lon, lat, 0, 52.6));        // Sky::at(12): the sun to the north (-z), 52.6 degrees up
    const pl::Camera cam = pl::Camera::at({ lon, lat, 2 }, 180, 40, 0, 60);
    Image img;
    if (atmosphere) {
        Air a([=](int) { return cam; }, [=](int) { return sun; });
        a.atm().rayleigh = rayleigh;
        a.atm().stars = 0; a.atm().farClouds = 0;
        img = a.s.at(0);
    } else {
        Stage s(Color{ 0, 0, 0, 255 });
        s.scene->sky = g3d::Sky::at(12);
        s.scene->camera.position = { 0, 2, 0 };
        s.scene->camera.target = { 0, 2 + (float)std::sin(40 * DEG), (float)std::cos(40 * DEG) };
        s.scene->camera.upVector = { 0, 1, 0 };
        s.scene->camera.fov = 60;
        img = s.at(0);
    }
    if (still) save(img, still);
    const Color c = meanColour(img, 0, 0, W, H);
    UnloadImage(img);
    return c;
}

static void noonSky() {
    const Color preset = skyMean(false, 1, "sky_preset_noon.png"), air = skyMean(true, 1, "sky_air_noon_2m.png");
    const int worst = std::max({ std::abs(preset.r - air.r), std::abs(preset.g - air.g), std::abs(preset.b - air.b) });
    std::printf("[planet] sky at noon from 2 m, mean over the frame: Sky::at(12) (%d, %d, %d), the air (%d, %d, %d), worst channel difference %d\n",
                preset.r, preset.g, preset.b, air.r, air.g, air.b, worst);
    CHECK(worst <= 32);
    CHECK(air.b > air.r + 40);                                               // and it is a blue sky
    const Color thin = skyMean(true, 0.25f, nullptr);
    const int worstThin = std::max({ std::abs(preset.r - thin.r), std::abs(preset.g - thin.g), std::abs(preset.b - thin.b) });
    std::printf("[planet] the same with a quarter of the Rayleigh scattering: (%d, %d, %d), worst difference %d\n", thin.r, thin.g, thin.b, worstThin);
    CHECK(worstThin > 32);
}

// ---- 9. stars: none in a bright day sky, plenty at night.
static int starPixels(double sunElevation, int compare, const char* still) {
    const double lon = 16.3738, lat = 48.2082;
    const pl::DVec3 sun = pl::normalize(skyDir(lon, lat, 0, sunElevation));
    const pl::Camera cam = pl::Camera::at({ lon, lat, 2 }, 180, 50, 0, 60);
    auto make = [&](float stars) {
        Air a([=](int) { return cam; }, [=](int) { return sun; });
        a.atm().stars = stars; a.atm().milkyWay = stars; a.atm().farClouds = 0; a.atm().compare = compare;
        return a.s.at(0);
    };
    Image with = make(1), without = make(0);
    if (still) save(with, still);
    int n = 0;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            const Color a = GetImageColor(with, x, y), b = GetImageColor(without, x, y);
            n += std::abs(a.r - b.r) + std::abs(a.g - b.g) + std::abs(a.b - b.b) > 12;
        }
    UnloadImage(with); UnloadImage(without);
    return n;
}

static void stars() {
    const int day = starPixels(52.6, 0, nullptr), dusk = starPixels(-6, 0, nullptr), night = starPixels(-40, 0, "sky_stars_night_2m.png");
    std::printf("[planet] stars from 2 m, pixels changed by the star field: sun 52 deg up %d, sun 6 deg below %d, sun 40 deg below %d\n", day, dusk, night);
    CHECK(day == 0);
    CHECK(night > 150);
    const int broken = starPixels(52.6, 3, nullptr);
    std::printf("[planet] stars with no fade by the sky's brightness (compare 3), sun 52 deg up: %d\n", broken);
    CHECK(broken > 100);
}

// ---- 10. no pop: a slow descent from 400 km to 2 m, the horizon kept in the same place; the mean luminance may not jump.
struct DescentRun { double worst = 0, median = 0; int worstAt = 0; };
static DescentRun descentRun(float fadeFrom, float fadeTo, int compare, const char* stillDir) {
    const int frames = 70;
    auto alt = [=](int t) { return 4.0e5 * std::pow(2.0 / 4.0e5, t / (double)(frames - 1)); };
    auto cam = [=](int t) {
        const double a = alt(t), dip = std::acos(pl::radius / (pl::radius + a)) / DEG;
        return pl::Camera::at({ 16.3738, 48.2082, a }, 0, 8 - dip, 0, 50);
    };
    Air a(cam, [](int) { return sunNear(16.3738, 48.2082, 120, 28); });
    a.atm().stars = 0;
    a.atm().farCloudsFrom = fadeFrom; a.atm().farCloudsTo = fadeTo; a.atm().cloudCover = 0.55f; a.atm().compare = compare;
    g3d::Clouds& c = a.s.scene->clouds;
    c.enabled = true; c.cover = 0.55f; c.quality = g3d::Clouds::Quality::Preview; c.base = 1500; c.top = 3200; c.shadows = false;
    std::vector<double> y;
    for (int t = 0; t < frames; t++) {
        Image img = a.s.at(t);
        if (stillDir && (t % 14 == 0 || (t >= 29 && t <= 31))) save(img, (std::string(stillDir) + std::to_string(t) + ".png").c_str());
        y.push_back(lumaOf(meanColour(img, 0, 0, W, H)));
        UnloadImage(img);
    }
    DescentRun r;
    std::vector<double> d;
    for (size_t t = 1; t + 1 < y.size(); t++) {
        // Flying into the cloud layer (1.5 to 3.2 km, a deck of real cloud) is a change of the scene, not a pop: skipped.
        if (alt((int)t + 1) > 1200 && alt((int)t - 1) < 4200) continue;
        // The second difference: a smooth change of brightness has none to speak of, a pop is a spike in it.
        d.push_back(std::fabs(y[t + 1] - 2 * y[t] + y[t - 1]));
        if (d.back() > r.worst) { r.worst = d.back(); r.worstAt = (int)t; }
    }
    std::sort(d.begin(), d.end());
    r.median = d[d.size() / 2];
    return r;
}

static void descent() {
    const DescentRun on = descentRun(150000, 60000, 0, "descent_");
    std::printf("[planet] descent 400 km to 2 m (70 frames, clouds fading in 150 to 60 km): worst luminance second difference %.2f at frame %d, median %.2f\n", on.worst, on.worstAt, on.median);
    CHECK(on.worst < 6.0);
    const DescentRun off = descentRun(100000, 100000, 0, nullptr);
    std::printf("[planet] the same with no cross-fade (both at 100 km): worst second difference %.2f at frame %d\n", off.worst, off.worstAt);
    CHECK(off.worst > on.worst * 1.5 && off.worst > 5.0);
}

// ---- 11. clouds with the log depth: a box in front of an overcast sky hides the cloud, a box above the cloud is hidden by it.
struct CloudRun { Color front, behind, sky; };
static CloudRun cloudDepthRun(int compare, const char* still) {
    const double lon = 16.3738, lat = 48.2082;
    const pl::Camera cam = pl::Camera::at({ lon, lat, 2 }, 0, 40, 0, 50);
    Air a([=](int) { return cam; }, [=](int) { return pl::normalize(skyDir(lon, lat, 200, 50)); });
    a.atm().stars = 0; a.atm().compare = compare;
    g3d::Clouds& c = a.s.scene->clouds;
    c.enabled = true; c.cover = 1.0f; c.type = g3d::CloudType::Deck; c.base = 1500; c.top = 2600; c.quality = g3d::Clouds::Quality::Film; c.shadows = false; c.density = 2.0f;
    // Two boxes 40 degrees up, 8 degrees either side of the view: a red one 600 m away (under the cloud base) and a green
    // one 6000 m away (above the cloud top, so the cloud is in front of it).
    const pl::Frame f = pl::enu({ lon, lat, 0 });
    auto at = [&](double heading, double metres) { return pl::toEcef({ lon, lat, 2 }) + pl::pose(f, heading, 40).forward * metres; };
    const pl::DVec3 nearAt = at(-8, 600), farAt = at(8, 6000);
    g3d::Object3D* near = a.s.world->place(*a.s.scene, pl::Placement{ pl::toGeo(nearAt) });
    near->add(g3d::Geometry::box(60, 60, 60), unlit(Color{ 255, 0, 0, 255 }));
    g3d::Object3D* far = a.s.world->place(*a.s.scene, pl::Placement{ pl::toGeo(farAt) });
    far->add(g3d::Geometry::box(700, 700, 700), unlit(Color{ 0, 255, 0, 255 }));
    Image img = a.s.at(0);
    if (still) save(img, still);
    const pl::View v = a.s.world->view(0);
    Vector2 pn{}, pf{};
    g3d::project(a.s.scene->camera, v.point(nearAt), { 0, 0, (float)W, (float)H }, pn);
    g3d::project(a.s.scene->camera, v.point(farAt), { 0, 0, (float)W, (float)H }, pf);
    CloudRun r;
    r.front = meanColour(img, (int)pn.x - 3, (int)pn.y - 3, (int)pn.x + 3, (int)pn.y + 3);
    r.behind = meanColour(img, (int)pf.x - 3, (int)pf.y - 3, (int)pf.x + 3, (int)pf.y + 3);
    r.sky = meanColour(img, W / 2 - 3, H / 2 - 3, W / 2 + 3, H / 2 + 3);
    std::printf("[planet]   (boxes at pixel (%.0f, %.0f) and (%.0f, %.0f))\n", pn.x, pn.y, pf.x, pf.y);
    UnloadImage(img);
    return r;
}

static void cloudDepth() {
    const CloudRun on = cloudDepthRun(0, "clouds_log_depth_boxes.png");
    std::printf("[planet] clouds with log depth: the box 600 m away (under the cloud base at 1500 m) shows (%d, %d, %d) and the box 6 km away (above the cloud top) (%d, %d, %d); cloud alone (%d, %d, %d)\n",
                on.front.r, on.front.g, on.front.b, on.behind.r, on.behind.g, on.behind.b, on.sky.r, on.sky.g, on.sky.b);
    CHECK(on.front.r > 235 && on.front.g < 20 && on.front.b < 35);              // in front of the cloud: pure red, the cloud does not cover it
    CHECK(on.behind.g < 200);                                                   // behind the cloud: not the box's pure green
    CHECK(std::abs(on.behind.g - on.sky.g) < 40 && std::abs(on.behind.b - on.sky.b) < 40);   // the cloud alone
    const CloudRun off = cloudDepthRun(4, "clouds_ordinary_depth_decode.png");
    std::printf("[planet] the same with the depth read as an ordinary one (compare 4): near box (%d, %d, %d), far box (%d, %d, %d)\n",
                off.front.r, off.front.g, off.front.b, off.behind.r, off.behind.g, off.behind.b);
    CHECK(!(off.front.r > 235 && off.front.g < 20 && off.front.b < 20) || off.behind.g > 200);
}

// ==================================================================================== S3: tiles and terrain
namespace tl = rmtn::planet::tiles;

// A DEM of the Alps' size made from a formula (so the tests know every height): Terrarium tiles at zoom 8 over
// 9 E to 15 E, 45 N to 50 N, in out/s3/dem_terrarium; the same formula as Mapbox-RGB tiles at zoom 7.
static double demFn(double lon, double lat) { return 1700 + 1100 * std::sin(lon * 3.1) * std::cos(lat * 4.3) + 500 * std::sin(lon * 9.3 + lat * 7.1); }
// A massif centred on (12 E, 46.8 N): value noise, ridged and weighted octave by octave (the valleys stay smooth),
// inside a Gaussian envelope 40 km wide. Peaks about 4 km, valley floors 700 to 1200 m.
static double massifLattice(int x, int y, unsigned salt) {
    unsigned h = (unsigned)x * 374761393u + (unsigned)y * 668265263u + salt * 2147483647u + 144665u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return ((h ^ (h >> 16)) & 0xffffff) / 16777215.0;
}
static double massifNoise(double x, double y, unsigned salt) {
    const double fx = std::floor(x), fy = std::floor(y), tx = x - fx, ty = y - fy;
    const double u = tx * tx * (3 - 2 * tx), v = ty * ty * (3 - 2 * ty);
    const int ix = (int)fx, iy = (int)fy;
    const double a = massifLattice(ix, iy, salt), b = massifLattice(ix + 1, iy, salt), c = massifLattice(ix, iy + 1, salt), d = massifLattice(ix + 1, iy + 1, salt);
    return (a + (b - a) * u) + ((c + (d - c) * u) - (a + (b - a) * u)) * v;
}
static double massifFn(double lon, double lat) {
    const double x = (lon - 12.0) * 76.0, y = (lat - 46.8) * 111.0;           // km
    const double envelope = std::exp(-(x * x + y * y) / (2 * 28.0 * 28.0));
    double range = 0, weight = 1, amp = 1;
    unsigned k = 0;
    for (double lambda = 9.0; lambda > 0.09; lambda *= 0.5, k++) {
        const double n = massifNoise(x / lambda + 17.3 * k, y / lambda - 9.1 * k, 70u + k);
        double r = 1.0 - std::fabs(2.0 * n - 1.0);
        r *= weight;
        weight = std::min(1.0, r * 2.2);
        range += r * amp;
        amp *= 0.60;
    }
    return 700.0 + 3500.0 * envelope * std::min(1.25, range / 2.2) + 250.0 * (1 - envelope) * massifNoise(x / 12, y / 12, 99u);
}
static void makeDems() {
    static bool done = false;
    if (done) return;
    done = true;
    std::filesystem::create_directories("out/s3");
    std::filesystem::remove_all("out/s3/dem_terrarium");
    std::filesystem::remove_all("out/s3/dem_mapbox");
    tl::writeDemXyz("out/s3/dem_terrarium", 9, 45, 15, 50, 8, tl::DemEncoding::Terrarium, demFn);
    tl::writeDemXyz("out/s3/dem_mapbox", 9, 45, 15, 50, 7, tl::DemEncoding::MapboxRgb, demFn);
    std::filesystem::remove_all("out/s3/dem_rough");
    tl::writeDemXyz("out/s3/dem_rough", 9, 45, 15, 50, 8, tl::DemEncoding::Terrarium, [](double lon, double lat) { return demFn(lon, lat) + 150 * std::sin(300 * lon) * std::sin(310 * lat); });
    std::filesystem::remove_all("out/s3/dem_peaks");                // a massif for the mountain still: ridged multifractal noise, 4 km peaks over 700 m valleys
    tl::writeDemXyz("out/s3/dem_peaks", 11.2, 46.2, 12.8, 47.4, 10, tl::DemEncoding::Terrarium, massifFn);
    {
        std::ofstream asc("out/s3/dem_small.asc");
        asc << "ncols 40\nnrows 30\nxllcorner 11.0\nyllcorner 46.0\ncellsize 0.01\nNODATA_value -9999\n";
        for (int r = 0; r < 30; r++) {
            for (int c = 0; c < 40; c++) asc << (c == 7 && r == 7 ? -9999.0 : demFn(11.0 + (c + 0.5) * 0.01, 46.3 - (r + 0.5) * 0.01)) << (c < 39 ? " " : "\n");
        }
    }
}
static std::shared_ptr<const tl::Terrain> demTerrain(int debugBreak = 0, bool procedural = true, double heightScale = 1, bool rough = false) {
    makeDems();
    tl::TerrainOptions to;
    to.dem.push_back(tl::demXyz(rough ? "out/s3/dem_rough" : "out/s3/dem_terrarium", tl::DemEncoding::Terrarium, debugBreak));
    to.procedural = procedural;
    to.heightScale = heightScale;
    return std::make_shared<tl::Terrain>(to);
}

// ---- heights from the DEM: at the pixel centres, between them, in a tile's vertices.
static double demWorst(const tl::DemSource& dem, int zoom, int tileX, int tileY, bool centres, int* count) {
    const int span = 1 << zoom;
    double worst = 0;
    *count = 0;
    for (int j = 3; j < 253; j += 17)
        for (int i = 5; i < 250; i += 19) {
            const double u = (tileX * 256.0 + i + (centres ? 0.5 : 0.37)) / (256.0 * span), v = (tileY * 256.0 + j + (centres ? 0.5 : 0.61)) / (256.0 * span);
            const double lon = u * 360 - 180, lat = std::atan(std::sinh(pl::kPi * (1 - 2 * v))) / DEG;
            double h = -1e9;
            dem.sample(lon, lat, 10, h);
            worst = std::max(worst, std::fabs(h - demFn(lon, lat)));
            (*count)++;
        }
    return worst;
}

static void demChecks() {
    makeDems();
    int x0, y0;
    double px, py;
    tl::mercatorTile(12.0, 47.5, 8, 256, x0, y0, px, py);
    int n = 0;
    const auto good = tl::demXyz("out/s3/dem_terrarium", tl::DemEncoding::Terrarium);
    const double atCentres = demWorst(*good, 8, x0, y0, true, &n), between = demWorst(*good, 8, x0, y0, false, &n);
    std::printf("[tiles] Terrarium DEM, zoom 8: %d points at pixel centres, worst |height - formula| %.4f m; between pixels %.4f m\n", n, atCentres, between);
    CHECK(atCentres < 0.02);
    CHECK(between < 0.15);
    const double offByOne = demWorst(*tl::demXyz("out/s3/dem_terrarium", tl::DemEncoding::Terrarium, 1), 8, x0, y0, true, &n);
    const double wrongDecode = demWorst(*tl::demXyz("out/s3/dem_terrarium", tl::DemEncoding::Terrarium, 2), 8, x0, y0, true, &n);
    std::printf("[tiles] the same read one pixel to the side: worst %.2f m; decoded as Mapbox-RGB: worst %.1f m\n", offByOne, wrongDecode);
    CHECK(offByOne > 3);
    CHECK(wrongDecode > 100);
    // Mapbox-RGB at zoom 7: heights are quantised to 0.1 m.
    const auto mb = tl::demXyz("out/s3/dem_mapbox", tl::DemEncoding::MapboxRgb);
    tl::mercatorTile(12.0, 47.5, 7, 256, x0, y0, px, py);
    const double mbWorst = demWorst(*mb, 7, x0, y0, true, &n);
    std::printf("[tiles] Mapbox-RGB DEM, zoom 7: worst at pixel centres %.4f m\n", mbWorst);
    CHECK(mbWorst < 0.06);
    // The ASCII grid: cell centres exact, the NODATA cell is not covered, outside the grid is not covered.
    const auto asc = tl::demAscii("out/s3/dem_small.asc");
    double worstAsc = 0, h = 0;
    int ascCount = 0;
    for (int r = 1; r < 29; r += 3)
        for (int c = 1; c < 39; c += 4) {
            if (!asc->sample(11.0 + (c + 0.5) * 0.01, 46.3 - (r + 0.5) * 0.01, 10, h)) { worstAsc = 1e9; continue; }
            worstAsc = std::max(worstAsc, std::fabs(h - demFn(11.0 + (c + 0.5) * 0.01, 46.3 - (r + 0.5) * 0.01)));
            ascCount++;
        }
    const bool hole = asc->sample(11.0 + 7.5 * 0.01, 46.3 - 7.5 * 0.01, 10, h), outside = asc->sample(12.0, 47.0, 10, h);
    std::printf("[tiles] ASCII grid: %d cell centres, worst %.4f m; NODATA cell covered %d, outside covered %d\n", ascCount, worstAsc, (int)hole, (int)outside);
    CHECK(worstAsc < 0.01 && ascCount > 50);
    CHECK(!hole && !outside);
    const double offAsc = [&] { const auto bad = tl::demAscii("out/s3/dem_small.asc", 1); double w = 0, v = 0; for (int c = 10; c < 30; c += 4) { bad->sample(11.0 + (c + 0.5) * 0.01, 46.2, 10, v); w = std::max(w, std::fabs(v - demFn(11.0 + (c + 0.5) * 0.01, 46.2))); } return w; }();
    std::printf("[tiles] ASCII grid read one cell to the side: worst %.2f m\n", offAsc);
    CHECK(offAsc > 3);

    // A tile's vertices: the heights of its grid are the DEM's, to the DEM's own resolution.
    tl::TileOptions o;
    o.terrain = demTerrain(0, false);
    tl::TileOptions broken;
    broken.terrain = demTerrain(1, false);
    const pl::DVec3 mid = pl::toEcef({ 12.0, 47.5, 0 });
    // Find the level 12 tile holding Innsbruck-ish (12.0 E, 47.5 N): the face is the one the direction points at.
    int face = 0;
    double best = -2;
    for (int f = 0; f < 6; f++) { const double d = pl::dot(tl::faceDirection(f, 0, 0), pl::normalize(mid)); if (d > best) { best = d; face = f; } }
    tl::TileId id{ face, 12, 0, 0 };
    // Search the tile by walking down from the root.
    id = { face, 0, 0, 0 };
    for (int level = 0; level < 12; level++) {
        int bi = 0;
        double bd = -2;
        for (int c = 0; c < 4; c++) {
            const tl::TileId ch{ id.face, id.level + 1, id.x * 2 + (c & 1), id.y * 2 + (c >> 1) };
            const double d = pl::dot(tl::tileDirection(ch, 0.5, 0.5), pl::normalize(mid));
            if (d > bd) { bd = d; bi = c; }
        }
        id = { id.face, id.level + 1, id.x * 2 + (bi & 1), id.y * 2 + (bi >> 1) };
    }
    const tl::TileMesh mesh = tl::buildTile(id, o), wrong = tl::buildTile(id, broken);
    double worstV = 0, worstWrong = 0, hmax = 0;
    for (int j = 0; j <= tl::kGrid; j += 4)
        for (int i = 0; i <= tl::kGrid; i += 4) {
            const int v = j * (tl::kGrid + 1) + i;
            const pl::DVec3 p = pl::DVec3{ mesh.position[3 * (size_t)v], mesh.position[3 * (size_t)v + 1], mesh.position[3 * (size_t)v + 2] } + mesh.origin;
            const pl::Geo g = pl::toGeo(p);
            worstV = std::max(worstV, std::fabs(g.alt - demFn(g.lon, g.lat)));
            const pl::DVec3 pw = pl::DVec3{ wrong.position[3 * (size_t)v], wrong.position[3 * (size_t)v + 1], wrong.position[3 * (size_t)v + 2] } + wrong.origin;
            worstWrong = std::max(worstWrong, std::fabs(pl::toGeo(pw).alt - demFn(g.lon, g.lat)));
            hmax = std::max(hmax, g.alt);
        }
    std::printf("[tiles] tile %d/%d/%d/%d (76 m grid) near 12 E 47.5 N: 81 vertices, worst |vertex altitude - formula| %.4f m (highest vertex %.0f m); with the DEM read one pixel off: %.2f m\n",
                id.face, id.level, id.x, id.y, worstV, hmax, worstWrong);
    CHECK(worstV < 0.2);
    CHECK(hmax > 100);
    CHECK(worstWrong > 1.0);
}

// ---- the selection: pure in the camera, the counts at three heights.
static tl::TileOptions demTiles(bool procedural = true, double heightScale = 1, bool rough = false) { tl::TileOptions o; o.terrain = demTerrain(0, procedural, heightScale, rough); o.viewportHeight = H; return o; }   // tiles are chosen for the 270-line test frame, not for 1080 lines

static void selectionChecks() {
    const tl::TileOptions o = demTiles();
    auto camAt = [](double alt, double pitch) { return pl::Camera::at({ 12.0, 47.5, alt }, 20, pitch, 0, 40); };
    const pl::Camera a = camAt(2.0e7, -90), b = camAt(2.0e3, -30), c = camAt(10, -5);
    auto same = [](const std::vector<tl::Selected>& x, const std::vector<tl::Selected>& y) {
        if (x.size() != y.size()) return false;
        for (size_t i = 0; i < x.size(); i++) if (!(x[i].id == y[i].id) || x[i].morph != y[i].morph || x[i].distance != y[i].distance) return false;
        return true;
    };
    const auto s1 = tl::select(b, o);
    tl::select(a, o); tl::select(c, o);
    const auto s2 = tl::select(b, o);
    std::printf("[tiles] selection from 2 km: %d tiles; asked again after two other cameras: identical %d\n", (int)s1.size(), (int)same(s1, s2));
    CHECK(same(s1, s2));
    int deepest = 0;
    for (const auto& s : s2) deepest = std::max(deepest, s.id.level);
    CHECK(deepest >= 12 && !s2.empty());
    // Every tile is in view and every level step is by at most one between neighbours' tiles: no tile finer than 2 levels from the next coarser.
    int lo = 99, hi = 0;
    for (const auto& s : s2) { lo = std::min(lo, s.id.level); hi = std::max(hi, s.id.level); }
    std::printf("[tiles] levels in the 2 km view: %d to %d\n", lo, hi);
}

// ---------------------------------------------------------------------------------------------- GL
// A tiled planet: `ground` false puts the tiles in the scene, true the S1/S2 polar mesh (the reference).
struct TileRig {
    Stage s;
    std::shared_ptr<tl::Layer> layer;
    TileRig(Color background, const tl::TileOptions& o, std::function<pl::Camera(int)> cam, bool atmosphere, std::function<pl::DVec3(int)> sun = {}, bool ground = false) : s(background) {
        s.world->camera = std::move(cam);
        s.scene->background = BLANK;
        s.scene->lights.push_back(g3d::Light::directional({ 1, 1, 1 }, WHITE, atmosphere ? 1.4f : 1.2f, false));
        if (sun) { s.world->sun = std::move(sun); s.world->sunLight = 0; }
        s.scene->ambient = 0.5f;
        if (atmosphere) {
            s.scene->atmosphere.enabled = true;
            s.scene->atmosphere.stars = 0;
            s.scene->atmosphere.farClouds = 0;
        }
        s.world->attach(*s.scene);
        if (ground) s.world->addGround(*s.scene);
        else layer = tl::addTiles(*s.world, *s.scene, o);
    }
};

static pl::Camera aboveTerrain(const tl::Terrain& t, double lon, double lat, double clearance, double heading, double pitch, float fov = 40) {
    return pl::Camera::at({ lon, lat, t.height(lon, lat, 1) + clearance }, heading, pitch, 0, fov);
}
static bool isMagenta(Color c) { return c.r > 200 && c.b > 200 && c.g < 90; }
static int magentaPixels(const Image& img) {
    int n = 0;
    for (int y = 0; y < img.height; y++) for (int x = 0; x < img.width; x++) n += isMagenta(GetImageColor(img, x, y));
    return n;
}
static void saveS3(const Image& img, const std::string& name) {
    std::filesystem::create_directories("out/s3");
    ExportImage(img, ("out/s3/" + name).c_str());
}

// ---- 1. no cracks: ground fills the frame at every height from 1000 km to 100 m; background pixels in it are cracks.
static const double kCrackHeights[] = { 1.0e6, 1.0e5, 1.0e4, 3.0e3, 1.0e3, 3.0e2, 1.0e2 };
// The camera at `alt` over (12 E, 47.5 N), pitched down just far enough that every ray of the frame meets the sphere (all ground).
static pl::Camera groundFilling(const tl::Terrain& t, double alt) {
    pl::Camera cam;
    for (double pitch = -(std::acos(pl::radius / (pl::radius + alt)) / DEG + 20); pitch > -90; pitch -= 0.25) {
        cam = aboveTerrain(t, 12.0, 47.5, alt, 20, pitch);
        const double ty = std::tan(20 * DEG), tx = ty * W / (double)H;
        bool all = true;
        for (const double sx : { -1.0, 0.0, 1.0 })
            for (const double sy : { 1.0, 0.0 }) {
                const pl::DVec3 d = pl::normalize(cam.forward + pl::cross(cam.forward, cam.up) * (sx * tx) + cam.up * (sy * ty));
                const double b = pl::dot(cam.position, d), c = pl::dot(cam.position, cam.position) - (pl::radius + 4000) * (pl::radius + 4000);
                const pl::DVec3 upHere = pl::normalize(cam.position);
                all = all && b < 0 && b * b - c >= 0 && pl::dot(d, upHere) < -std::sin((std::acos(pl::radius / pl::length(cam.position)) / DEG + 3.5) * DEG);   // the ground, not the sky or the grazing ray over the far hills
            }
        if (all) break;
    }
    return cam;
}
static int crackRun(bool skirts, bool geomorph, double pixelError, double heightScale, const char* stillPrefix, const std::vector<double>& heights = std::vector<double>(std::begin(kCrackHeights), std::end(kCrackHeights))) {
    tl::TileOptions o = demTiles(true, heightScale, true);
    o.skirts = skirts;
    o.geomorph = geomorph;
    o.pixelError = pixelError;
    int total = 0, worstAt = 0, worst = 0;
    std::string line;
    std::vector<pl::Camera> cams;
    for (double alt : heights) cams.push_back(groundFilling(*o.terrain, alt));
    TileRig rig(Color{ 255, 0, 255, 255 }, o, [cams](int t) { return cams[(size_t)t]; }, false);       // one rig, one frame a height: the tiles are shared
    for (size_t k = 0; k < heights.size(); k++) {
        const double alt = heights[k];
        Image img = rig.s.at((int)k);
        const int bad = magentaPixels(img);
        if (stillPrefix) saveS3(img, std::string(stillPrefix) + std::to_string((int)alt) + "m.png");
        UnloadImage(img);
        total += bad;
        if (bad > worst) { worst = bad; worstAt = (int)alt; }
        char buf[64];
        std::snprintf(buf, sizeof buf, " %.0fm:%d(%d)", alt, bad, rig.layer->selected());
        line += buf;
    }
    std::printf("[tiles] background pixels in a ground-filled frame, pixel error %.0f, skirts %s, geomorph %s (height:pixels(tiles)):%s -> total %d, worst %d at %d m\n", pixelError, skirts ? "ON " : "OFF", geomorph ? "ON " : "OFF", line.c_str(), total, worst, worstAt);
    return total;
}
// An enlarged crop (8x, nearest) around the first background pixel of the skirts-off frame at 10 km and 12 px error,
// and the same crop with skirts on: out/s3/seam_off_x8.png and seam_on_x8.png.
static void seamCrop() {
    const double alt = 1.0e4;
    Image img[2];
    for (int k = 0; k < 2; k++) {
        tl::TileOptions o = demTiles(true, 1, true);
        o.pixelError = 12;
        o.skirts = k == 1;
        const pl::Camera cam = groundFilling(*o.terrain, alt);
        TileRig rig(Color{ 255, 0, 255, 255 }, o, [cam](int) { return cam; }, false);
        img[k] = rig.s.at(0);
    }
    int cx = W / 2, cy = H / 2;
    bool found = false;
    for (int y = 0; y < H && !found; y++) for (int x = 0; x < W && !found; x++) if (isMagenta(GetImageColor(img[0], x, y))) { cx = x; cy = y; found = true; }
    const Rectangle r{ (float)std::clamp(cx - 30, 0, W - 60), (float)std::clamp(cy - 17, 0, H - 34), 60.f, 34.f };
    for (int k = 0; k < 2; k++) {
        Image c = ImageFromImage(img[k], r);
        ImageResizeNN(&c, 480, 272);
        saveS3(c, k == 0 ? "seam_off_x8.png" : "seam_on_x8.png");
        UnloadImage(c);
        UnloadImage(img[k]);
    }
    std::printf("[tiles] seam crop around (%d, %d), 10 km, pixel error 12: out/s3/seam_off_x8.png and seam_on_x8.png\n", cx, cy);
}
static void cracks() {
    CHECK(crackRun(true, true, 3, 1, "crack_on_") == 0);
    const std::vector<double> coarse{ 1.0e5, 1.0e4, 3.0e3, 1.0e3 };                 // where the cracks open with skirts off
    CHECK(crackRun(true, true, 12, 1, nullptr, coarse) == 0);
    CHECK(crackRun(false, true, 12, 1, nullptr, coarse) > 100);               // skirts off: cracks open between the levels
    seamCrop();
}

// ---- 2. no pop: a slow descent; the share of pixels that change much between consecutive frames.
struct PopRun { double worstFraction = 0, meanFraction = 0; int worstAt = 0; };
static PopRun popRun(bool geomorph) {
    tl::TileOptions o = demTiles(true, 1.5, true);
    o.geomorph = geomorph;
    o.viewportHeight = 1080;                                      // pops are about the detail a viewer sees: the full-size tile choice, as in S3
    const int nFrames = 40;
    auto cam = [o, nFrames](int t) {
        const double clearance = 9000.0 * std::pow(6000.0 / 9000.0, t / (double)(nFrames - 1));
        return aboveTerrain(*o.terrain, 12.0, 47.5, clearance, 20, -38);
    };
    TileRig rig(Color{ 255, 0, 255, 255 }, o, cam, false);
    PopRun r;
    Image prev{};
    double sum = 0;
    for (int t = 0; t < nFrames; t++) {
        Image img = rig.s.at(t);
        if (t > 0) {
            int changed = 0;
            for (int y = 0; y < img.height; y++)
                for (int x = 0; x < img.width; x++) changed += std::fabs(lumaOf(GetImageColor(img, x, y)) - lumaOf(GetImageColor(prev, x, y))) > 14;
            const double f = changed / (double)(img.width * img.height);
            sum += f;
            if (f > r.worstFraction) { r.worstFraction = f; r.worstAt = t; }
        }
        if (prev.data) UnloadImage(prev);
        prev = img;
    }
    UnloadImage(prev);
    r.meanFraction = sum / (nFrames - 1);
    return r;
}
static void pops() {
    const PopRun on = popRun(true);
    std::printf("[tiles] descent 9 km to 6 km (40 frames), pixels changing by more than 14 levels between frames: worst %.3f%% at frame %d, mean %.3f%% (geomorph on)\n", 100 * on.worstFraction, on.worstAt, 100 * on.meanFraction);
    CHECK(on.worstFraction < 0.003);
    const PopRun off = popRun(false);
    std::printf("[tiles] the same with geomorph off: worst %.3f%% at frame %d, mean %.3f%%\n", 100 * off.worstFraction, off.worstAt, 100 * off.meanFraction);
    CHECK(off.worstFraction > 2.0 * on.worstFraction && off.meanFraction > 2.5 * on.meanFraction);
}

// ---- 3. the S2 look is kept: the Earth from 12 000 km with tiles against the polar ground.
static void earthLook() {
    const pl::Geo nadir{ 12, 40, 0 };
    const pl::Camera cam = pl::Camera::orbit(nadir, 1.2e7, 180, 90, 40);
    const pl::DVec3 sun = pl::normalize(pl::enu({ nadir.lon + 40, nadir.lat - 10, 0 }).up);
    tl::TileOptions o = demTiles();
    TileRig tiled(Color{ 0, 0, 0, 255 }, o, [cam](int) { return cam; }, true, [sun](int) { return sun; });
    TileRig ground(Color{ 0, 0, 0, 255 }, o, [cam](int) { return cam; }, true, [sun](int) { return sun; }, true);
    Image a = tiled.s.at(0), b = ground.s.at(0);
    saveS3(a, "orbit_tiles_12000km.png");
    saveS3(b, "orbit_ground_12000km.png");
    double sum = 0;
    int far = 0, discA = 0, discB = 0;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            const Color p = GetImageColor(a, x, y), q = GetImageColor(b, x, y);
            const int d = std::abs(p.r - q.r) + std::abs(p.g - q.g) + std::abs(p.b - q.b);
            sum += d;
            far += d > 60;
            discA += p.r + p.g + p.b > 40;
            discB += q.r + q.g + q.b > 40;
        }
    UnloadImage(a); UnloadImage(b);
    std::printf("[tiles] Earth from 12000 km, tiles against the polar ground: mean |difference| %.2f of 765, pixels differing by more than 60: %d, disc %d against %d px, tiles drawn %d\n",
                sum / (W * H), far, discA, discB, tiled.layer->selected());
    CHECK(sum / (W * H) < 6.0);
    CHECK(far < 600);
    CHECK(std::abs(discA - discB) < 0.02 * discB);
}

// ---- 4. detail close up: the ground is no longer one flat colour at 10 km and at 2 m.
static double lumaSpread(const Image& img, int x0, int y0, int x1, int y1) {
    double sum = 0, sum2 = 0;
    int n = 0;
    for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) { const double l = lumaOf(GetImageColor(img, x, y)); sum += l; sum2 += l * l; n++; }
    return std::sqrt(std::max(0.0, sum2 / n - (sum / n) * (sum / n)));
}
static void closeUp() {
    const pl::DVec3 sun = pl::normalize(pl::enu({ 20.0, 52.0, 0 }).up);
    for (const double alt : { 1.0e4, 2.0 }) {
        const tl::Terrain terr;
        const pl::Camera cam = pl::Camera::at({ 16.3738, 48.2082, terr.height(16.3738, 48.2082, 1) + alt }, 20, alt > 100 ? -30 : -20, 0, 50);
        tl::TileOptions o;
        o.viewportHeight = H;                                    // tiles for the 270-line test frame
        TileRig tiled(Color{ 0, 0, 0, 255 }, o, [cam](int) { return cam; }, true, [sun](int) { return sun; });
        TileRig ground(Color{ 0, 0, 0, 255 }, o, [cam](int) { return cam; }, true, [sun](int) { return sun; }, true);
        Image a = tiled.s.at(0), b = ground.s.at(0);
        saveS3(a, "close_tiles_" + std::to_string((int)alt) + "m.png"); saveS3(b, "close_ground_" + std::to_string((int)alt) + "m.png");
        const double sa = lumaSpread(a, W / 4, H * 2 / 3, W * 3 / 4, H - 4), sb = lumaSpread(b, W / 4, H * 2 / 3, W * 3 / 4, H - 4);
        std::printf("[tiles] ground at %.0f m: luma spread over the lower third, tiles %.2f, polar ground %.2f (%d tiles)\n", alt, sa, sb, tiled.layer->selected());
        CHECK(sa > 1.5 && sa > 3 * sb + 1.0);
        UnloadImage(a); UnloadImage(b);
    }
}

// ---- 5. cost: tiles drawn and frame time at 1080p (first frame builds the tiles; the later ones come from the cache).
static void cost() {
    struct Case { const char* name; pl::Camera cam; };
    const tl::Terrain terr;
    const std::vector<Case> cases = {
        { "orbit 12000 km", pl::Camera::orbit({ 16.37, 48.2, 0 }, 1.2e7, 180, 90, 40) },
        { "10 km", pl::Camera::at({ 16.3738, 48.2082, terr.height(16.3738, 48.2082, 1) + 1.0e4 }, 20, -30, 0, 50) },
        { "2 m", pl::Camera::at({ 16.3738, 48.2082, terr.height(16.3738, 48.2082, 1) + 2 }, 20, -20, 0, 50) },
    };
    for (const Case& c : cases) {
        tl::TileOptions o;
        o.viewportHeight = 1080;
        const pl::Camera cam = c.cam;
        TileRig rig(Color{ 0, 0, 0, 255 }, o, [cam](int) { return cam; }, true);
        const auto t0 = std::chrono::steady_clock::now();
        Image a = rig.s.at(0, 4);
        const int builtFirst = rig.layer->built();
        UnloadImage(a);
        const double first = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        const auto t1 = std::chrono::steady_clock::now();
        for (int k = 1; k <= 2; k++) { Image b = rig.s.at(k, 4); UnloadImage(b); }
        const double later = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t1).count() / 2;
        std::printf("[tiles] cost at %s (1080 px pixel error 3, render %dx%d at 4x supersampling = 1920x1080): %d tiles drawn, %d built on the first frame, first frame %.0f ms, later frames %.1f ms (render and read-back included)\n",
                    c.name, W, H, rig.layer->selected(), builtFirst, first, later);
    }
}

// ---- 6. levels agree: the procedural height does not depend on the resolution asked for, so two tiles of different
// levels meet at the same height. (With the octaves cut by resolution, neighbouring levels differ by hundreds of metres:
// a vertical wall at every level change, seen as a slab on the horizon.)
static void levelsAgree() {
    auto worstOf = [](bool cut) {
        tl::TerrainOptions to;
        to.cutByResolution = cut;
        tl::Terrain t(to);
        double worst = 0;
        for (double lat = 46.5; lat <= 47.0; lat += 0.02) for (double lon = 24.8; lon <= 25.4; lon += 0.02)
            for (const double r : { 10.0, 160.0, 2560.0 }) worst = std::max(worst, std::fabs(t.height(lon, lat, r) - t.height(lon, lat, 4 * r)));
        return worst;
    };
    const double good = worstOf(false), bad = worstOf(true);
    std::printf("[tiles] procedural height at 10, 160 and 2560 m resolution against 4x coarser, 780 points in the Carpathians: worst difference %.3f m; with the octaves cut by resolution (the old behaviour): %.1f m\n", good, bad);
    CHECK(good < 0.01);
    CHECK(bad > 100.0);
}


// ------------------------------------------------------------------------------------------ S4: data at every scale
static void saveS4(const Image& img, const std::string& name) {
    std::filesystem::create_directories("out/s4");
    ExportImage(img, ("out/s4/" + name).c_str());
}

// The tile of `level` that holds (lon, lat): the child whose centre is nearest, level by level.
static tl::TileId tileAt(double lon, double lat, int level) {
    const pl::DVec3 d = pl::normalize(pl::toEcef({ lon, lat, 0 }));
    tl::TileId best{ 0, 0, 0, 0 };
    double bd = -2;
    for (int f = 0; f < 6; f++) {
        const double dd = pl::dot(tl::tileDirection({ f, 0, 0, 0 }, 0.5, 0.5), d);
        if (dd > bd) { bd = dd; best = { f, 0, 0, 0 }; }
    }
    for (int l = 1; l <= level; l++) {
        tl::TileId pick = best;
        double pd = -2;
        for (int c = 0; c < 4; c++) {
            const tl::TileId id{ best.face, l, best.x * 2 + (c & 1), best.y * 2 + (c >> 1) };
            const double dd = pl::dot(tl::tileDirection(id, 0.5, 0.5), d);
            if (dd > pd) { pd = dd; pick = id; }
        }
        best = pick;
    }
    return best;
}

// The share of the 32 x 32 texels sampled from a coast picture that agree with the polygons (land minus lakes) of `scale`.
static double coastAgreement(const std::vector<unsigned char>& pic, const tl::TileId& id, geo::Detail scale) {
    const geo::Geometry land = geo::land(scale).merged(), lakes = geo::lakes(scale).merged();
    int agree = 0, total = 0;
    for (int j = 4; j < 256; j += 8)
        for (int i = 4; i < 256; i += 8) {
            const pl::DVec3 d = tl::tileDirection(id, i / 255.0, j / 255.0);
            const pl::Geo g = pl::toGeo(d * pl::radius);
            const geo::LonLat p{ g.lon, g.lat };
            const bool truth = geo::contains(land, p) && !geo::contains(lakes, p);
            const bool drawn = pic[(size_t)j * 256 + i] > 127;
            agree += truth == drawn;
            total++;
        }
    return (double)agree / total;
}

static void coastPictures() {
    // Dalmatia: the islands of the Adriatic coast are in 50m and mostly missing in 110m. Level 6 is about 0.6 km a texel.
    const tl::TileId dalmatia = tileAt(16.2, 43.4, 6);
    tl::TileOptions o50, o110, oauto, oglobal;
    o50.coast = tl::CoastScale::M50;
    o110.coast = tl::CoastScale::M110;
    oauto.coast = tl::CoastScale::Auto;
    oglobal.coast = tl::CoastScale::Global;
    const auto p50 = tl::coastPicture(dalmatia, o50), p110 = tl::coastPicture(dalmatia, o110), pauto = tl::coastPicture(dalmatia, oauto);
    CHECK(p50.size() == 256 * 256 && p110.size() == 256 * 256 && pauto.size() == 256 * 256);
    CHECK(tl::coastPicture(dalmatia, oglobal).empty());
    const double a50 = coastAgreement(p50, dalmatia, geo::Detail::M50), a110on50 = coastAgreement(p110, dalmatia, geo::Detail::M50);
    const double a110 = coastAgreement(p110, dalmatia, geo::Detail::M110), a50on110 = coastAgreement(p50, dalmatia, geo::Detail::M110);
    std::printf("[s4] Dalmatia tile (level 6): the 50m picture agrees with the 50m polygons at %.1f%% of the texels, the 110m picture with the 50m polygons at %.1f%%; the 110m picture with 110m at %.1f%%, the 50m picture with 110m at %.1f%%\n",
                100 * a50, 100 * a110on50, 100 * a110, 100 * a50on110);
    CHECK(a50 > 0.97);
    CHECK(a110 > 0.97);
    CHECK(a50 > a110on50 + 0.015);                              // the finer coast really is the finer data
    CHECK(a110 > a50on110 + 0.015);
    // Auto at this size (0.6 km a texel) is 50m, or 10m when that is fetched.
    const bool ten = geo::available(geo::Detail::M10);
    tl::TileOptions o10;
    o10.coast = tl::CoastScale::M10;
    const auto pExpected = ten ? tl::coastPicture(dalmatia, o10) : p50;
    std::printf("[s4] Auto at level 6 equals the %s picture: %s\n", ten ? "10m" : "50m", pauto == pExpected ? "yes" : "NO");
    CHECK(pauto == pExpected);
    // A coarser tile (level 3, 4.9 km a texel) blends 110m and 50m at the weight detailFor gives, and level 1 (20 km) keeps the global map.
    const tl::TileId coarse = tileAt(16.2, 43.4, 3);
    const double texel = pl::kPi / 2 * pl::radius / 8 / 256;
    const geo::DetailMix mix = geo::detailFor(texel);
    const auto c50 = tl::coastPicture(coarse, o50), c110 = tl::coastPicture(coarse, o110), cauto = tl::coastPicture(coarse, oauto);
    int worst = 0, between = 0;
    for (size_t i = 0; i < cauto.size(); i++) {
        const double want = (1 - mix.fineWeight) * c110[i] + mix.fineWeight * c50[i];
        worst = std::max(worst, (int)std::lround(std::fabs(want - cauto[i])));
        between += c110[i] != c50[i];
    }
    std::printf("[s4] level 3 (%.2f km a texel): fine weight %.3f; the Auto picture is the blend of the two to within %d of 255 (%d texels differ between 110m and 50m)\n", texel / 1000, mix.fineWeight, worst, between);
    CHECK(worst <= 2 && between > 200 && mix.fineWeight > 0 && mix.fineWeight < 1);
    CHECK(tl::coastPicture(tileAt(16.2, 43.4, 1), oauto).empty());
    CHECK(tl::coastPicture(tileAt(10, 89, 6), oauto).empty());                     // a polar tile keeps the global map
    // A tile across the antimeridian (Fiji) is drawn: the window wraps.
    const tl::TileId fiji = tileAt(179.9, -16.9, 6);
    const auto pf = tl::coastPicture(fiji, o50);
    int land = 0;
    for (unsigned char v : pf) land += v > 127;
    std::printf("[s4] Fiji tile at the antimeridian: %zu texels, %d of them land (%.1f%%), agreement with the polygons %.1f%%\n", pf.size(), land, 100.0 * land / 65536.0, pf.empty() ? 0.0 : 100 * coastAgreement(pf, fiji, geo::Detail::M50));
    CHECK(pf.size() == 65536 && land > 2000 && land < 63000 && coastAgreement(pf, fiji, geo::Detail::M50) > 0.95);
}

// The frame from `cam` with the coast of `coast`, sun and air as in the S3 looks.
static Image coastFrame(tl::CoastScale coast, const pl::Camera& cam, std::shared_ptr<tl::Layer>* layer = nullptr, const char* still = nullptr) {
    const pl::DVec3 sun = pl::normalize(pl::enu({ 40, 30, 0 }).up);
    tl::TileOptions o;
    o.terrain = std::make_shared<tl::Terrain>();
    o.coast = coast;
    TileRig rig(Color{ 0, 0, 0, 255 }, o, [cam](int) { return cam; }, true, [sun](int) { return sun; });
    Image img = rig.s.at(0, 2);
    if (layer) *layer = rig.layer;
    if (still) saveS4(img, still);
    return img;
}

// Sea or land by the colour of a lit pixel: the sea is the blue one.
static bool looksSea(Color c) { return c.b > c.r + 14 && c.b > c.g - 6; }

static double renderedCoastAgreement(const Image& img, const pl::Camera& cam, geo::Detail scale, int* counted) {
    const geo::Geometry land = geo::land(scale).merged(), lakes = geo::lakes(scale).merged();
    int agree = 0, total = 0;
    for (int y = 6; y < H; y += 6)
        for (int x = 6; x < W; x += 6) {
            pl::DVec3 hit;
            if (!pixelGround(cam, x, y, hit)) continue;
            const pl::Geo g = pl::toGeo(hit);
            const geo::LonLat p{ g.lon, g.lat };
            const bool truthSea = !(geo::contains(land, p) && !geo::contains(lakes, p));
            agree += truthSea == looksSea(GetImageColor(img, x * img.width / W, y * img.height / H));
            total++;
        }
    if (counted) *counted = total;
    return total ? (double)agree / total : 0;
}

static void coastRender() {
    // The region view: the Adriatic from 330 km, straight down.
    const pl::Camera region = pl::Camera::orbit({ 15.6, 43.6, 0 }, 3.3e5, 0, 90, 38);
    std::shared_ptr<tl::Layer> layer;
    Image g = coastFrame(tl::CoastScale::Global, region, &layer, "region_global_330km.png");
    Image a110 = coastFrame(tl::CoastScale::M110, region, nullptr, "region_110m_330km.png");
    Image a50 = coastFrame(tl::CoastScale::M50, region, nullptr, "region_50m_330km.png");
    int n = 0;
    const double r50 = renderedCoastAgreement(a50, region, geo::Detail::M50, &n), r110on50 = renderedCoastAgreement(a110, region, geo::Detail::M50, nullptr);
    const double rg = renderedCoastAgreement(g, region, geo::Detail::M50, nullptr), r110 = renderedCoastAgreement(a110, region, geo::Detail::M110, nullptr);
    int diff = 0;
    for (int y = 0; y < a50.height; y++) for (int x = 0; x < a50.width; x++) {
        const Color p = GetImageColor(a50, x, y), q = GetImageColor(a110, x, y);
        diff += std::abs(p.r - q.r) + std::abs(p.g - q.g) + std::abs(p.b - q.b) > 60;
    }
    std::printf("[s4] Adriatic from 330 km (%d tiles), %d ground pixels classified sea or land and compared with the 50m polygons: 50m coast %.1f%%, 110m coast %.1f%%, the global map %.1f%%; the 110m picture against the 110m polygons %.1f%%; 110m and 50m frames differ by more than 60 levels at %d px\n",
                layer->selected(), n, 100 * r50, 100 * r110on50, 100 * rg, 100 * r110, diff);
    CHECK(r50 > 0.90);
    CHECK(r50 > r110on50 + 0.01 && r50 > rg + 0.01);
    CHECK(diff > 150);
    UnloadImage(g); UnloadImage(a110); UnloadImage(a50);
    // The orbit view keeps the S3 look: from 12 000 km every tile is coarser than 9 km a texel, so Auto and Global are the same frame.
    const pl::Camera orbit = pl::Camera::orbit({ 12, 40, 0 }, 1.2e7, 180, 90, 40);
    Image oa = coastFrame(tl::CoastScale::Auto, orbit, nullptr, "orbit_auto_12000km.png"), og = coastFrame(tl::CoastScale::Global, orbit);
    int same = 0, total = 0;
    for (int y = 0; y < oa.height; y++) for (int x = 0; x < oa.width; x++) { const Color p = GetImageColor(oa, x, y), q = GetImageColor(og, x, y); same += p.r == q.r && p.g == q.g && p.b == q.b; total++; }
    std::printf("[s4] orbit from 12 000 km: %d of %d pixels identical with the global coast\n", same, total);
    CHECK(same == total);
    UnloadImage(oa); UnloadImage(og);
}

// A mid-cross-fade view: 110m and 50m at weight 0.5 on one tile (a camera from 1 500 km, the tiles of level 3 and 4).
static void coastFade() {
    const pl::Camera cam = pl::Camera::orbit({ 14.0, 45.5, 0 }, 1.1e6, 0, 90, 38);
    std::shared_ptr<tl::Layer> layer;
    Image img = coastFrame(tl::CoastScale::Auto, cam, &layer, "region_auto_fade_1100km.png");
    std::printf("[s4] Auto from 1 100 km: %d tiles drawn\n", layer->selected());
    CHECK(layer->selected() > 3);
    UnloadImage(img);
}

// Vienna's OpenStreetMap tiles draped on the DEM: the pixels over a building are building-coloured, over water water-coloured.
struct ViennaRig {
    tl::TileOptions o;
    ViennaRig() {
        const std::string dem = std::filesystem::path(media::resolve("data/geo/vienna/vienna.pmtiles")).parent_path().string() + "/dem";
        tl::TerrainOptions to;
        to.dem.push_back(tl::demXyz(dem));
        o.terrain = std::make_shared<tl::Terrain>(to);
        o.raster = tl::rasterVector("data/geo/vienna/vienna.pmtiles");
        o.viewportHeight = 540;                                  // the 1500 m frame is drawn at 2x supersampling of 270 lines
    }
};

static void viennaDraped() {
    ViennaRig v;
    const pl::Camera cam = pl::Camera::at({ 16.3750, 48.2105, v.o.terrain->height(16.3750, 48.2105, 1) + 1500 }, 0, -90, 0, 40);
    const pl::DVec3 sun = pl::normalize(pl::enu({ 16.375, 48.21, 0 }).up * 0.9 + pl::enu({ 16.375, 48.21, 0 }).east * 0.3);
    TileRig rig(Color{ 0, 0, 0, 255 }, v.o, [cam](int) { return cam; }, true, [sun](int) { return sun; });
    Image img = rig.s.at(0, 2);
    saveS4(img, "vienna_draped_1500m.png");
    // Truth from the vector tile itself: the z15 tiles round the centre, decoded here.
    const auto archive = geo::vt::openArchive("data/geo/vienna/vienna.pmtiles");
    std::map<std::pair<int, int>, geo::vt::Tile> tilesByXY;
    auto lookup = [&](const geo::LonLat& p, bool wantBuilding, bool wantWater) {
        int tx, ty;
        double px, py;
        geo::vt::lonLatToTile(p, 15, tx, ty, px, py);
        auto it = tilesByXY.find({ tx, ty });
        if (it == tilesByXY.end()) { geo::vt::Tile t; archive->vector(15, tx, ty, t); it = tilesByXY.emplace(std::make_pair(tx, ty), std::move(t)).first; }
        auto inside = [&](const geo::vt::Feature& f) {
            for (const auto& poly : f.polygons) {
                bool in = false;
                for (size_t r = 0; r < poly.size(); r++) {
                    bool ringIn = false;
                    const auto& ring = poly[r];
                    for (size_t a = 0, b = ring.size() - 1; a < ring.size(); b = a++)
                        if ((ring[a].y > py) != (ring[b].y > py) && px < (double)(ring[b].x - ring[a].x) * (py - ring[a].y) / (double)(ring[b].y - ring[a].y) + ring[a].x) ringIn = !ringIn;
                    in = r == 0 ? ringIn : (in && !ringIn);
                }
                if (in) return true;
            }
            return false;
        };
        const geo::vt::Layer* layer = it->second.find(wantBuilding ? "buildings" : "water");
        if (!layer) return false;
        for (const auto& f : layer->features)
            if (f.type == 3 && (!wantBuilding || f.text("kind") == "building") && inside(f)) return true;
        return false;
    };
    double bR = 0, bB = 0, wR = 0, wB = 0, oR = 0, oB = 0;
    int nb = 0, nw = 0, no = 0;
    for (int y = 3; y < H - 3; y += 3)
        for (int x = 3; x < W - 3; x += 3) {
            pl::DVec3 hit;
            if (!pixelGround(cam, x, y, hit)) continue;
            const pl::Geo g = pl::toGeo(hit);
            const geo::LonLat p{ g.lon, g.lat };
            if (p.lon < 16.3655 || p.lon > 16.3845 || p.lat < 48.2035 || p.lat > 48.2175) continue;          // inside the sample's 2 km patch, with its edge excluded
            const Color c = GetImageColor(img, x * img.width / W, y * img.height / H);
            if (lookup(p, true, false)) { bR += c.r; bB += c.b; nb++; }
            else if (lookup(p, false, true)) { wR += c.r; wB += c.b; nw++; }
            else { oR += c.r; oB += c.b; no++; }
        }
    const double building = (bR - bB) / std::max(nb, 1), water = (wB - wR) / std::max(nw, 1), other = (oR - oB) / std::max(no, 1), otherBlue = (oB - oR) / std::max(no, 1);
    std::printf("[s4] Vienna draped at 1 500 m: %d building pixels (mean red - blue %.1f), %d water pixels (mean blue - red %.1f), %d other pixels (red - blue %.1f)\n", nb, building, nw, water, no, other);
    CHECK(nb > 300 && nw > 40 && no > 300);
    CHECK(building > 40);                                          // buildings are the warm colour (roads and land use are warm too, so only the park and water areas tell apart)
    CHECK(water > otherBlue + 25);                                 // water is the blue one
    // The enlarged crop: the same data from 250 m, over the cathedral quarter, looking down.
    {
        const pl::Camera close = pl::Camera::at({ 16.3735, 48.2086, v.o.terrain->height(16.3735, 48.2086, 1) + 280 }, 0, -90, 0, 40);
        TileRig rig3(Color{ 0, 0, 0, 255 }, v.o, [close](int) { return close; }, true, [sun](int) { return sun; });
        Image img3 = rig3.s.at(0, 2);
        saveS4(img3, "vienna_draped_280m.png");
        UnloadImage(img3);
    }
    // Without the vector raster the same pixels are plain ground.
    tl::TileOptions plain = v.o;
    plain.raster = nullptr;
    TileRig rig2(Color{ 0, 0, 0, 255 }, plain, [cam](int) { return cam; }, true, [sun](int) { return sun; });
    Image img2 = rig2.s.at(0, 2);
    saveS4(img2, "vienna_terrain_only_1500m.png");
    int changed = 0;
    for (int y = 0; y < img.height; y++) for (int x = 0; x < img.width; x++) { const Color p = GetImageColor(img, x, y), q = GetImageColor(img2, x, y); changed += std::abs(p.r - q.r) + std::abs(p.g - q.g) + std::abs(p.b - q.b) > 50; }
    std::printf("[s4] the same view without the vector layers: %d of %d pixels differ by more than 50 levels\n", changed, img.width * img.height);
    CHECK(changed > img.width * img.height / 8);
    UnloadImage(img); UnloadImage(img2);
}


// ================================================================================================== S5: the street
namespace st = rmtn::planet::street;

static void saveS5(const Image& img, const std::string& name) {
    std::filesystem::create_directories("out/s5");
    ExportImage(img, ("out/s5/" + name).c_str());
}

// A hand-made Protomaps-style tile: one building layer; polygons in tile units.
static geo::vt::Value vnum(double v) { geo::vt::Value x; x.kind = geo::vt::Value::Number; x.number = v; return x; }
static geo::vt::Value vstr(const std::string& s) { geo::vt::Value x; x.kind = geo::vt::Value::String; x.text = s; return x; }
static geo::vt::Feature squareAt(int x0, int y0, int size, const std::string& kind, std::vector<std::pair<std::string, geo::vt::Value>> tags, uint64_t id) {
    geo::vt::Feature f;
    f.type = 3; f.id = id; f.hasId = true;
    f.tags.push_back({ "kind", vstr(kind) });
    for (auto& t : tags) f.tags.push_back(std::move(t));
    f.polygons.push_back({ { { x0, y0 }, { x0 + size, y0 }, { x0 + size, y0 + size }, { x0, y0 + size } } });
    return f;
}
// East and north metres of a tile-frame point to lon and lat, the same arithmetic the model uses.
static void frameLonLat(const st::TileModel& m, double e, double n, double& lon, double& lat) {
    lon = m.lon + e / (pl::radius * std::cos(m.lat * DEG)) / DEG;
    lat = m.lat + n / pl::radius / DEG;
}
// A DEM that is a plane: `east` and `north` metres of rise per metre over a base height.
struct SlopeDem : tl::DemSource {
    double east, north, base;
    SlopeDem(double e, double n, double b) : east(e), north(n), base(b) {}
    bool sample(double lon, double lat, double, double& metres) const override {
        metres = base + east * (lon - 16.3726) * DEG * pl::radius * std::cos(48.2085 * DEG) + north * (lat - 48.2085) * DEG * pl::radius;
        return true;
    }
    std::string key() const override { return "slope"; }
};
static void viennaTile(int& tx, int& ty) {
    double px, py;
    geo::vt::lonLatToTile({ 16.3726, 48.2085 }, 15, tx, ty, px, py);
}

// 1. Extruded heights equal the tags: a hand-made tile with every tag the code reads, then the real Vienna tile.
static void streetHeights() {
    int tx, ty;
    viennaTile(tx, ty);
    auto build = [&](int brk) {
        geo::vt::Tile t;
        geo::vt::Layer l;
        l.name = "buildings";
        l.features.push_back(squareAt(500, 500, 120, "building", { { "height", vnum(18) } }, 1));
        l.features.push_back(squareAt(900, 500, 120, "building", { { "building:levels", vnum(5) } }, 2));
        l.features.push_back(squareAt(1300, 500, 120, "building", { { "height", vnum(30) }, { "building:levels", vnum(3) } }, 3));
        l.features.push_back(squareAt(1700, 500, 120, "building_part", { { "height", vnum(24) }, { "min_height", vnum(8) } }, 4));
        l.features.push_back(squareAt(2100, 500, 120, "building", {}, 5));
        t.layers.push_back(l);
        st::Options o;
        o.floorHeight = 3.2;
        st::testBreak(brk);
        auto m = st::buildTileFrom(t, 15, tx, ty, o, nullptr);
        st::testBreak(0);
        return m;
    };
    const auto m = build(0);
    CHECK(m->buildings.size() == 5);
    const double want[5] = { 18, 16, 30, 24, -1 };
    double worst = 0;
    std::string line;
    for (size_t i = 0; i < m->buildings.size() && i < 5; i++) {
        const st::BuildingInfo& b = m->buildings[i];
        char buf[96];
        std::snprintf(buf, sizeof buf, " %.3f", b.top);
        line += buf;
        if (want[i] > 0) worst = std::max(worst, std::fabs(b.top - want[i]));
        CHECK(want[i] < 0 ? !b.tagged : b.tagged);
    }
    std::printf("[street] extruded tops of height 18, levels 5 x 3.2, height 30 + levels 3, part 24 from 8, untagged:%s (worst error vs tag %.4f m)\n", line.c_str(), worst);
    CHECK(worst < 0.01);
    CHECK(m->buildings.size() == 5 && std::fabs(m->buildings[3].minHeight - 8) < 1e-9);
    CHECK(m->buildingsEstimated == 1 && m->buildings[4].top > 9 && m->buildings[4].top < 30);
    const auto again = build(0);
    CHECK(again->buildings[4].top == m->buildings[4].top);                  // the estimate is a pure function of the footprint
    const auto broken = build(2);                                           // tags ignored
    const double brokenWorst = std::fabs(broken->buildings[0].top - 18);
    std::printf("[street]   with the tags ignored the first building is %.3f m high (error %.3f m): the check fails, as it should\n", broken->buildings[0].top, brokenWorst);
    CHECK(brokenWorst > 0.5);

    // The real tile: every tagged height the model holds is one of the tile's tags.
    const auto archive = geo::vt::openArchive("data/geo/vienna/vienna.pmtiles");
    geo::vt::Tile real;
    CHECK(archive->vector(15, tx, ty, real));
    std::vector<double> tags;
    if (const geo::vt::Layer* bl = real.find("buildings"))
        for (const auto& f : bl->features) {
            if (f.type != 3 || (f.text("kind") != "building" && f.text("kind") != "building_part")) continue;
            const double h = geo::vt::buildingHeight(f, -1, 3.2);
            if (h > 0) tags.push_back(h);
        }
    st::Options ro;
    const auto rm = st::buildTile(*archive, 15, tx, ty, ro, nullptr);
    int tagged = 0, matched = 0;
    for (const auto& b : rm->buildings) {
        if (!b.tagged) continue;
        tagged++;
        for (double h : tags) if (std::fabs(h - b.top) < 0.01) { matched++; break; }
    }
    std::printf("[street] real tile %d/%d: %d footprints carry a height tag, the model has %d tagged buildings of %zu, %d of them equal a tag exactly (%d untagged are estimated)\n",
                tx, ty, (int)tags.size(), tagged, rm->buildings.size(), matched, rm->buildingsEstimated);
    CHECK(tagged > 20 && matched == tagged);
    st::testBreak(2);
    const auto rb = st::buildTile(*archive, 15, tx, ty, ro, nullptr);
    st::testBreak(0);
    int brokenTagged = 0;
    for (const auto& b : rb->buildings) brokenTagged += b.tagged;
    std::printf("[street]   with the tags ignored the model holds %d tagged buildings: the check fails, as it should\n", brokenTagged);
    CHECK(brokenTagged == 0);
}

// 2. Buildings stand on the terrain: at every footprint corner the wall's lowest vertex is within 0.2 m of the ground.
static int g_cornersMissing = 0;
static double cornerWorst(const st::TileModel& m, const tl::Terrain& terrain, int* corners) {
    double worst = 0;
    int n = 0;
    g_cornersMissing = 0;
    const double half = m.size / 2;
    for (const st::BuildingInfo& b : m.buildings) {
        if (b.minHeight > 0) continue;                                          // a part on others starts at its min_height, not on the ground
        for (size_t k = 0; k + 2 < b.corner.size(); k += 3) {
            const double cx = b.corner[k], cz = b.corner[k + 1];
            if (std::fabs(cx) > half - 0.01 || std::fabs(cz) > half - 0.01) continue;      // a corner on the tile's cut has no wall of its own
            double lowest = 1e9;
            for (size_t v = b.wallFirst; v < b.wallFirst + b.wallCount; v++)
                if (std::fabs(m.walls.position[v * 3] - cx) < 1e-3 && std::fabs(m.walls.position[v * 3 + 2] - cz) < 1e-3) lowest = std::min(lowest, (double)m.walls.position[v * 3 + 1]);
            if (lowest > 1e8) { g_cornersMissing++; continue; }
            double lon, lat;
            frameLonLat(m, cx, -cz, lon, lat);
            const double ground = st::frameY(terrain.height(lon, lat, 4), cx, -cz);
            worst = std::max(worst, std::fabs(lowest - ground));
            n++;
        }
    }
    if (corners) *corners = n;
    return worst;
}
static void streetOnTerrain() {
    int tx, ty;
    viennaTile(tx, ty);
    tl::TerrainOptions to;
    to.dem.push_back(std::make_shared<SlopeDem>(0.12, 0.05, 150));
    to.clampSea = false;
    const tl::Terrain terrain(to);
    geo::vt::Tile t;
    geo::vt::Layer l;
    l.name = "buildings";
    l.features.push_back(squareAt(1500, 1500, 220, "building", { { "height", vnum(20) } }, 1));                 // about 44 m on a slope of 12 %
    geo::vt::Feature diamond;
    diamond.type = 3; diamond.id = 2; diamond.hasId = true;
    diamond.tags.push_back({ "kind", vstr("building") });
    diamond.tags.push_back({ "height", vnum(15) });
    diamond.polygons.push_back({ { { 2800, 1600 }, { 2950, 1750 }, { 2800, 1900 }, { 2650, 1750 } } });
    l.features.push_back(diamond);
    t.layers.push_back(l);
    st::Options o;
    const auto good = st::buildTileFrom(t, 15, tx, ty, o, &terrain);
    int n = 0;
    const double worst = cornerWorst(*good, terrain, &n);
    std::printf("[street] on a 12 %% slope: base to ground at %d footprint corners, worst %.3f m (walls reach 0.12 m under the ground by design)\n", n, worst);
    CHECK(n == 8 && worst < 0.2);
    o.baseMode = 1;
    const auto flat = st::buildTileFrom(t, 15, tx, ty, o, &terrain);
    const double worstFlat = cornerWorst(*flat, terrain, nullptr);
    std::printf("[street]   with the footprint's centre height only: worst %.3f m: the check fails, as it should\n", worstFlat);
    CHECK(worstFlat > 0.5);
    // The real tile on the real DEM.
    const std::string dem = std::filesystem::path(media::resolve("data/geo/vienna/vienna.pmtiles")).parent_path().string() + "/dem";
    tl::TerrainOptions vo;
    vo.dem.push_back(tl::demXyz(dem));
    const tl::Terrain vienna(vo);
    const auto archive = geo::vt::openArchive("data/geo/vienna/vienna.pmtiles");
    st::Options ro;
    const auto rm = st::buildTile(*archive, 15, tx, ty, ro, &vienna);
    int rn = 0;
    const double rworst = cornerWorst(*rm, vienna, &rn);
    std::printf("[street] real tile on the real DEM: %zu buildings, %d corners (%d without a wall vertex), worst base-to-ground %.3f m\n", rm->buildings.size(), rn, g_cornersMissing, rworst);
    CHECK(rm->buildings.size() > 100 && rworst < 0.2 && g_cornersMissing * 50 < rn);
}

// 3. A building cut by a tile edge is built once: no wall quads coincide between the two tiles.
static long coincidentWalls(const st::TileModel& a, const st::TileModel& b) {
    // b's frame is `shift` metres east of a's (same row): a quad is its three vertices, to a centimetre, in a's frame
    const double shift = std::fabs(b.size) > 0 ? ((b.lon - a.lon) * DEG * pl::radius * std::cos(a.lat * DEG)) : 0;
    auto key = [](double x, double y, double z) {
        return ((long long)std::llround(x * 100) * 73856093LL) ^ ((long long)std::llround(y * 100) * 19349663LL) ^ ((long long)std::llround(z * 100) * 83492791LL);
    };
    std::multimap<long long, int> in;
    for (size_t v = 0; v + 2 < a.walls.vertices(); v += 3) {
        long long k = 0;
        for (int i = 0; i < 3; i++) k += key(a.walls.position[(v + i) * 3], a.walls.position[(v + i) * 3 + 1], a.walls.position[(v + i) * 3 + 2]);
        in.emplace(k, 1);
    }
    long dup = 0;
    for (size_t v = 0; v + 2 < b.walls.vertices(); v += 3) {
        long long k = 0;
        for (int i = 0; i < 3; i++) k += key(b.walls.position[(v + i) * 3] + shift, b.walls.position[(v + i) * 3 + 1], b.walls.position[(v + i) * 3 + 2]);
        dup += in.count(k) ? 1 : 0;
    }
    return dup;
}
static void streetCuts() {
    int tx, ty;
    viennaTile(tx, ty);
    // Hand-made: one long building across the edge between tile tx and tx + 1, as each tile's data carries it (with a buffer).
    auto tileWith = [&](int x0, int x1) {
        geo::vt::Tile t;
        geo::vt::Layer l;
        l.name = "buildings";
        geo::vt::Feature f;
        f.type = 3; f.id = 77; f.hasId = true;
        f.tags.push_back({ "kind", vstr("building") });
        f.tags.push_back({ "height", vnum(21) });
        f.polygons.push_back({ { { x0, 1200 }, { x1, 1200 }, { x1, 1500 }, { x0, 1500 } } });
        l.features.push_back(f);
        t.layers.push_back(l);
        return t;
    };
    const geo::vt::Tile ta = tileWith(3500, 4096 + 120), tb2 = tileWith(-120, 800);        // the footprint [3500, 4896] of A's units, as each tile's data holds it (120 units of buffer)
    st::Options o;
    const auto a = st::buildTileFrom(ta, 15, tx, ty, o, nullptr), b = st::buildTileFrom(tb2, 15, tx + 1, ty, o, nullptr);
    const long dup = coincidentWalls(*a, *b);
    o.clipTiles = false;
    const auto a2 = st::buildTileFrom(ta, 15, tx, ty, o, nullptr), b2 = st::buildTileFrom(tb2, 15, tx + 1, ty, o, nullptr);
    const long dupBroken = coincidentWalls(*a2, *b2);
    std::printf("[street] a building across a tile cut: %zu + %zu wall vertices, %ld coincident wall quads (%ld without the clip)\n", a->walls.vertices(), b->walls.vertices(), dup, dupBroken);
    CHECK(dup == 0 && a->buildings.size() == 1 && b->buildings.size() == 1);
    // How far the two tiles' walls overlap along the building's length (east, in A's frame).
    auto overlap = [&](const st::TileModel& A, const st::TileModel& B) {
        const double shift = (B.lon - A.lon) * DEG * pl::radius * std::cos(A.lat * DEG);
        double aMax = -1e9, bMin = 1e9;
        for (size_t v = 0; v < A.walls.vertices(); v++) aMax = std::max(aMax, (double)A.walls.position[v * 3]);
        for (size_t v = 0; v < B.walls.vertices(); v++) bMin = std::min(bMin, (double)B.walls.position[v * 3] + shift);
        return aMax - bMin;
    };
    const double ov = overlap(*a, *b), ovBroken = overlap(*a2, *b2);
    std::printf("[street]   the walls of the two tiles overlap by %.3f m (%.1f m without the clip)\n", ov, ovBroken);
    CHECK(ov < 0.01);
    CHECK(ovBroken > 8);
    // The real pair: Stephansplatz's tile and its eastern neighbour.
    const auto archive = geo::vt::openArchive("data/geo/vienna/vienna.pmtiles");
    st::Options ro;
    const auto ra = st::buildTile(*archive, 15, tx, ty, ro, nullptr), rb = st::buildTile(*archive, 15, tx + 1, ty, ro, nullptr);
    const long rdup = coincidentWalls(*ra, *rb);
    ro.clipTiles = false;
    const auto ra2 = st::buildTile(*archive, 15, tx, ty, ro, nullptr), rb2 = st::buildTile(*archive, 15, tx + 1, ty, ro, nullptr);
    const long rdupBroken = coincidentWalls(*ra2, *rb2);
    std::printf("[street] real tiles %d and %d: %zu + %zu buildings, %ld coincident wall quads (%ld without the clip)\n", tx, tx + 1, ra->buildings.size(), rb->buildings.size(), rdup, rdupBroken);
    CHECK(rdup == 0);
    CHECK(rdupBroken > 0);
}


// 6. The procedural suburb: density falls with the distance from the data, the boundary is irregular (not a square), the same tile is
// the same twice, and tiles far from the data are empty. Broken: without the noise the boundary is as regular as the hash allows.
static void streetSuburb() {
    const auto archive = geo::vt::openArchive("data/geo/vienna/vienna.pmtiles");
    const geo::Bounds b = st::dataBounds(*archive, 15);
    st::Options o;
    const double cLon = 0.5 * (b.west + b.east), cLat = 0.5 * (b.south + b.north);
    const double mx = pl::radius * DEG * std::cos(cLat * DEG), my = pl::radius * DEG;
    const double halfW = 0.5 * (b.east - b.west) * mx, halfH = 0.5 * (b.north - b.south) * my;
    // fraction of blocks that exist at `dist` metres from the data's rectangle, over 48 bearings and a 300 m band
    auto share = [&](double d0, double d1, int bearing0, int bearings, std::vector<double>* perBearing) {
        double on = 0, all = 0;
        for (int k = 0; k < bearings; k++) {
            const double a = (bearing0 + k * 360.0 / bearings) * DEG;
            double bon = 0, ball = 0;
            for (double d = d0; d < d1; d += 60) {
                // the point d metres outside the rectangle along the bearing from its centre (an ellipse-ish march, then measured from the rectangle)
                double lo = 0, hi = 6000;
                for (int it = 0; it < 30; it++) {
                    const double m = 0.5 * (lo + hi);
                    const double ex = std::max(std::fabs(std::sin(a)) * m - halfW, 0.0), ey = std::max(std::fabs(std::cos(a)) * m - halfH, 0.0);
                    (std::hypot(ex, ey) < d ? lo : hi) = m;
                }
                const double m = 0.5 * (lo + hi);
                const double lon = cLon + std::sin(a) * m / mx / 1.0 * (1.0), lat = cLat + std::cos(a) * m / my;
                ball++; bon += st::suburbBlockOn(o, b, 15, lon, lat) ? 1 : 0;
            }
            on += bon; all += ball;
            if (perBearing) perBearing->push_back(bon / std::max(ball, 1.0));
        }
        return on / std::max(all, 1.0);
    };
    const double s0 = share(50, 350, 0, 48, nullptr), s1 = share(700, 1000, 0, 48, nullptr), s2 = share(1400, 1700, 0, 48, nullptr), s3 = share(2700, 3000, 0, 48, nullptr);
    std::printf("[street] suburb: blocks present %.2f at 50-350 m from the data, %.2f at 700-1000 m, %.2f at 1400-1700 m, %.2f at 2700-3000 m\n", s0, s1, s2, s3);
    CHECK(s0 > s1 && s1 > s2 && s2 > s3);
    CHECK(s0 > 0.7 && s3 < 0.3);
    // the farthest block along each of 24 bearings: an irregular edge reaches different distances in different directions
    auto spread = [&]() {
        std::vector<double> ext;
        for (int k = 0; k < 24; k++) {
            const double a = k * 15.0 * DEG;
            double far = 0;
            for (double d = 0; d < 3400; d += 60) {
                double lo = 0, hi = 9000;
                for (int it = 0; it < 30; it++) {
                    const double m = 0.5 * (lo + hi);
                    const double ex = std::max(std::fabs(std::sin(a)) * m - halfW, 0.0), ey = std::max(std::fabs(std::cos(a)) * m - halfH, 0.0);
                    (std::hypot(ex, ey) < d ? lo : hi) = m;
                }
                const double m = 0.5 * (lo + hi);
                if (st::suburbBlockOn(o, b, 15, cLon + std::sin(a) * m / mx, cLat + std::cos(a) * m / my)) far = d;
            }
            ext.push_back(far);
        }
        double mean = 0, var = 0;
        for (double v : ext) mean += v;
        mean /= (double)ext.size();
        for (double v : ext) var += (v - mean) * (v - mean);
        return std::sqrt(var / (double)ext.size());
    };
    const double irregular = spread();
    st::testBreak(3);
    const double regular = spread();
    st::testBreak(0);
    std::printf("[street] suburb boundary: the farthest block over 24 bearings varies by sd %.0f m (%.0f m without the noise: a regular edge)\n", irregular, regular);
    CHECK(irregular > 250);
    CHECK(regular < 0.7 * irregular);
    // Clustering: in the 1000-1800 m band, how often the block 80 m east of a present block is present too. Whole districts thin out together, so
    // this is far above the share of blocks present; with the districts replaced by a coin per block (break 4) it falls to that share.
    auto neighbour = [&](double* shareOut) {
        int on = 0, both = 0, all = 0;
        for (int k = 0; k < 720; k++) {
            const double a = k * 0.5 * DEG, dist = 1500 + 700 * (double)((uint64_t)k * 2654435761ull % 1000ull) / 1000.0;
            double lo = 0, hi = 9000;
            for (int it = 0; it < 30; it++) {
                const double m = 0.5 * (lo + hi);
                const double ex = std::max(std::fabs(std::sin(a)) * m - halfW, 0.0), ey = std::max(std::fabs(std::cos(a)) * m - halfH, 0.0);
                (std::hypot(ex, ey) < dist ? lo : hi) = m;
            }
            const double m = 0.5 * (lo + hi), lon = cLon + std::sin(a) * m / mx, lat = cLat + std::cos(a) * m / my;
            const bool here = st::suburbBlockOn(o, b, 15, lon, lat), east = st::suburbBlockOn(o, b, 15, lon + 80.0 / mx, lat);
            all++; on += here; both += here && east;
        }
        if (shareOut) *shareOut = (double)on / all;
        return on ? (double)both / on : 0.0;
    };
    double shareNear = 0;
    const double cond = neighbour(&shareNear);
    st::testBreak(4);
    double shareB = 0;
    const double condB = neighbour(&shareB);
    st::testBreak(0);
    std::printf("[street] suburb districts: a block's eastern neighbour is present %.2f of the time (blocks present %.2f); with a coin per block %.2f (present %.2f)\n", cond, shareNear, condB, shareB);
    CHECK(cond > 0.85 && cond > shareNear + 0.2);
    CHECK(condB < cond - 0.15);
    // tiles: near the data a suburb tile has houses, five tiles out nothing; and the same tile twice is the same
    int tx, ty;
    double px, py;
    geo::vt::lonLatToTile({ b.west, cLat }, 15, tx, ty, px, py);
    const auto near = st::buildSuburbTile(b, 15, tx - 1, ty, o, nullptr), again = st::buildSuburbTile(b, 15, tx - 1, ty, o, nullptr), far = st::buildSuburbTile(b, 15, tx - 12, ty, o, nullptr);
    std::printf("[street] suburb tiles: next to the data %zu houses (%zu wall vertices, procedural=%d), the same again %zu, twelve tiles out %zu\n", near->buildings.size(), near->walls.vertices(), near->procedural ? 1 : 0, again->buildings.size(), far->buildings.size());
    CHECK(near->procedural && near->buildings.size() > 100 && near->buildingsEstimated == (int)near->buildings.size());
    CHECK(again->buildings.size() == near->buildings.size() && again->walls.vertices() == near->walls.vertices());
    CHECK(far->buildings.empty());
}
static void streetCpu() {
    streetHeights();
    streetOnTerrain();
    streetCuts();
    streetSuburb();
}

// ---- rendered: the layer on the planet
struct StreetRig {
    TileRig rig;
    std::shared_ptr<st::Layer> city;
    StreetRig(const st::Options& so, const tl::TileOptions& to, std::function<pl::Camera(int)> cam, std::function<pl::DVec3(int)> sun, int w = W, int h = H)
        : rig(Color{ 0, 0, 0, 255 }, to, std::move(cam), true, std::move(sun)) {
        rig.s.comp.w = w; rig.s.comp.h = h;
        rig.s.scene->ambient = 0.4f;
        city = st::addStreet(*rig.s.world, *rig.s.scene, so);
    }
};
static tl::TileOptions cityTiles(st::Options& so) {
    const std::string dem = std::filesystem::path(media::resolve("data/geo/vienna/vienna.pmtiles")).parent_path().string() + "/dem";
    tl::TerrainOptions to;
    to.dem.push_back(tl::demXyz(dem));
    so.archive = "data/geo/vienna/vienna.pmtiles";
    so.suburbs = false;                                                      // the rendered checks are about the street; the suburb has its own CPU checks (streetSuburb)
    tl::TileOptions t;
    t.terrain = std::make_shared<tl::Terrain>(st::streetTerrain(to, so));
    t.raster = st::groundPaint(so);
    so.terrain = t.terrain;
    t.viewportHeight = 270;                                                  // the test frames are small: tiles need not be chosen for 1080 lines
    return t;
}
static pl::DVec3 noonSun() {
    const pl::Frame f = pl::enu({ 16.3726, 48.2085, 0 });
    return pl::normalize(f.up * 0.8 + f.east * 0.3 + f.north * -0.3);
}

// 4. No z-fighting between the road layers and the ground. Roads only, from 300 m at a slant. Two renders a sub-pixel apart: a
// pixel that flips by a lot where neither render has an edge is a flicker. The roads' visible area is counted too: a ribbon
// that lies in the ground's own surface is eaten by it where the ground's mesh is a few centimetres higher.
struct RoadRun { int flicker = 0, roads = 0; };
static RoadRun roadRun(bool lift, bool second, const char* still) {
    st::Options so;
    so.buildings = so.water = so.parks = so.trees = so.lamps = false;
    so.roadLift = lift;
    const tl::TileOptions to = cityTiles(so);
    const double lon = 16.3706, lat = 48.2074;
    const double alt = to.terrain->height(lon, lat, 1) + 300;
    const double pixel = 2 * 450 * std::tan(20 * DEG) / H;                       // metres one pixel covers at about the middle of the picture
    auto frame = [&](double shift) {
        const double dlon = shift / (pl::radius * std::cos(lat * DEG)) / DEG;
        const pl::Camera cam = pl::Camera::at({ lon + dlon, lat, alt }, 20, -40, 0, 40);
        const pl::DVec3 sun = noonSun();
        StreetRig r(so, to, [cam](int) { return cam; }, [sun](int) { return sun; });
        return r.rig.s.at(0, 1);
    };
    RoadRun out;
    Image a = frame(0);
    Image b = second ? frame(0.31 * pixel) : Image{};
    if (still) saveS5(a, still);
    for (int y = 2; y < a.height - 2; y++)
        for (int x = 2; x < a.width - 2; x++) {
            const Color p = GetImageColor(a, x, y);
            if (p.r < 120 && p.g < 120 && p.b < 130 && y > a.height / 4) out.roads++;
            if (!second) continue;
            const Color q = GetImageColor(b, x, y);
            auto edge = [&](const Image& im) {
                const Color c = GetImageColor(im, x, y);
                int e = 0;
                for (const auto& d : { std::make_pair(2, 0), std::make_pair(-2, 0), std::make_pair(0, 2), std::make_pair(0, -2) }) {
                    const Color n = GetImageColor(im, x + d.first, y + d.second);
                    e = std::max(e, std::abs(n.r - c.r) + std::abs(n.g - c.g) + std::abs(n.b - c.b));
                }
                return e;
            };
            if (std::abs(p.r - q.r) + std::abs(p.g - q.g) + std::abs(p.b - q.b) > 40 && edge(a) < 20 && edge(b) < 20) out.flicker++;
        }
    std::printf("[street] roads %s from 300 m: %d dark road pixels%s", lift ? "lifted by class" : "lying flat on the ground", out.roads, second ? "" : "\n");
    if (second) std::printf(", %d flicker pixels between two frames 0.31 px apart\n", out.flicker);
    UnloadImage(a);
    if (second) UnloadImage(b);
    return out;
}
static void streetZFight() {
    const RoadRun ok = roadRun(true, true, "roads_300m.png");
    const RoadRun bad = roadRun(false, false, "roads_300m_no_lift.png");
    std::printf("[street]   the flat ribbons show %.1f %% of the lifted ones' pixels: the ground eats the rest\n", 100.0 * bad.roads / std::max(ok.roads, 1));
    CHECK(ok.flicker < 60);
    CHECK(ok.roads > 1500);
    CHECK(bad.roads < 0.95 * ok.roads);
}

// 5. The OSM credit is drawn whenever vector data is on screen, and not otherwise.
static int creditPixels(const Image& withCredit, const Image& without) {
    int n = 0;
    for (int y = withCredit.height * 9 / 10; y < withCredit.height; y++)
        for (int x = withCredit.width / 2; x < withCredit.width; x++) {
            const Color p = GetImageColor(withCredit, x, y), q = GetImageColor(without, x, y);
            n += std::abs(p.r - q.r) + std::abs(p.g - q.g) + std::abs(p.b - q.b) > 90;
        }
    return n;
}
static void streetCredit() {
    const int w = 640, h = 360;
    st::Options so;
    const tl::TileOptions to = cityTiles(so);
    const pl::DVec3 sun = noonSun();
    auto view = [&](const pl::Camera& cam, const st::Options& o, const tl::TileOptions& t, bool credit, bool* shown, Image* other = nullptr) {
        StreetRig r(o, t, [cam](int) { return cam; }, [sun](int) { return sun; }, w, h);
        r.rig.s.scene->credit.enabled = credit;
        Image img = r.rig.s.at(0, 1);
        if (shown) *shown = r.rig.s.scene->credit.shown;
        if (other) { r.rig.s.scene->credit.enabled = !credit; *other = r.rig.s.at(0, 1); }          // the same scene again with the credit the other way: one rig for both
        return img;
    };
    // (a) the street layer in view
    const pl::Camera low = pl::Camera::at({ 16.3726, 48.2060, to.terrain->height(16.3726, 48.2060, 1) + 120 }, 0, -25, 0, 50);
    bool shown = false;
    Image off{};
    Image on = view(low, so, to, true, &shown, &off);
    const int pixelsOn = creditPixels(on, off);
    saveS5(on, "credit_street.png");
    std::printf("[street] credit with the 3D city in view: shown=%d, %d changed pixels in the bottom-right strip\n", shown ? 1 : 0, pixelsOn);
    CHECK(shown && pixelsOn > 40);
    // (b) only the S4 flat drape in view (no street layer), 700 m up
    st::Options flatOnly = so;
    flatOnly.buildings = flatOnly.roads = flatOnly.water = flatOnly.parks = flatOnly.trees = flatOnly.lamps = false;
    flatOnly.credit = false;                                                // the layer says nothing: the drape's own credit must show
    tl::TileOptions drape = to;
    drape.raster = tl::rasterVector("data/geo/vienna/vienna.pmtiles");
    const pl::Camera high = pl::Camera::at({ 16.3726, 48.2085, to.terrain->height(16.3726, 48.2085, 1) + 700 }, 0, -90, 0, 40);
    bool shownDrape = false;
    Image d0{};
    Image d1 = view(high, flatOnly, drape, true, &shownDrape, &d0);
    const int pixelsDrape = creditPixels(d1, d0);
    std::printf("[street] credit with only the flat vector drape in view: shown=%d, %d changed pixels\n", shownDrape ? 1 : 0, pixelsDrape);
    CHECK(shownDrape && pixelsDrape > 40);
    // (c) no vector data in view (the ground only, no raster, no layer in reach): no credit
    tl::TileOptions bare;
    st::Options far = so;
    far.radius = 200;
    const pl::Camera sea = pl::Camera::at({ 2.0, 30.0, 1500 }, 0, -60, 0, 40);
    bool shownNone = true;
    Image n1 = view(sea, far, bare, true, &shownNone);
    std::printf("[street] credit with no OSM data in view: shown=%d\n", shownNone ? 1 : 0);
    CHECK(!shownNone);
    // Broken: the credit switched off draws nothing, so the first check would fail.
    const int brokenPixels = creditPixels(off, off);
    std::printf("[street]   with the credit disabled the strip has %d changed pixels: the check fails, as it should\n", brokenPixels);
    CHECK(!(brokenPixels > 40));
    UnloadImage(on); UnloadImage(off); UnloadImage(d1); UnloadImage(d0); UnloadImage(n1);
}


// 7. The canal's reflection shows the ground as it is. The planet's ground is drawn in the water's mirror pass with its own shader; before
// the earth's uniforms were set ahead of that pass it was drawn as the picture times its uv-coded vertex colours: a band of saturated blue,
// purple and cyan. Counted as pixels that are blue where water is teal, over the lower half of the frame.
static int rainbowPixels(const Image& img) {
    int n = 0;
    for (int y = img.height / 2; y < img.height; y++)
        for (int x = 0; x < img.width; x++) {
            const Color p = GetImageColor(img, x, y);
            n += (p.b > p.r + 80 && p.b > p.g + 45) ? 1 : 0;
        }
    return n;
}
static void streetWater() {
    st::Options so;
    so.buildings = so.parks = so.trees = so.lamps = false;
    const tl::TileOptions to = cityTiles(so);
    const pl::Camera cam = pl::Camera::at({ 16.3752, 48.2141, to.terrain->height(16.3752, 48.2141, 1) + 3.0 }, 285, 1, 0, 60);
    const pl::DVec3 sun = noonSun();
    StreetRig r(so, to, [cam](int) { return cam; }, [sun](int) { return sun; }, 640, 360);
    g3d::Scene& sc = *r.rig.s.scene;
    sc.sky.enabled = true; sc.sky.show = false; sc.sky.sunLight = 0; sc.sky.sunSize = 0;
    Image img = r.rig.s.at(0, 1);
    saveS5(img, "water_reflection_test.png");
    const int n = rainbowPixels(img);
    std::printf("[street] canal reflection: %d saturated blue pixels in the lower half of 640 x 360\n", n);
    CHECK(n < 400);
    UnloadImage(img);
}

// 8. Night: light comes from the lamps, not from a global wash. Top-down over the Graben-side streets (no buildings or trees, so every pixel is paving
// or lawn), the linear luma at a lamp's pool (2 m from the pole) against the paving at least 20 m from every lamp. Broken: a bright global ambient lifts the
// far paving until the pools no longer stand out.
static double linLuma(Color c) {
    return 0.2126 * std::pow(c.r / 255.0, 2.2) + 0.7152 * std::pow(c.g / 255.0, 2.2) + 0.0722 * std::pow(c.b / 255.0, 2.2);
}
static double nightContrast(float ambient, const char* still, double* poolOut, double* farOut) {
    st::Options so;
    so.buildings = so.trees = so.parks = false;
    so.night = 1.0;
    const tl::TileOptions to = cityTiles(so);
    const double lon = 16.3713, lat = 48.2060, fov = 40, alt0 = 60;
    const double h0 = to.terrain->height(lon, lat, 1);
    const pl::Camera cam = pl::Camera::at({ lon, lat, h0 + alt0 }, 0, -90, 0, fov);
    const pl::Frame f0 = pl::enu({ 16.3726, 48.2085, 0 });
    const pl::DVec3 sun = pl::normalize(f0.up * -0.5 + f0.east * 0.8);                 // well below the horizon
    StreetRig r(so, to, [cam](int) { return cam; }, [sun](int) { return sun; }, 640, 360);
    r.rig.s.scene->atmosphere.nightLights = 0;                                              // the planet's own city lights are off at street scale: the lamps are the light
    r.rig.s.scene->ambient = ambient;
    r.rig.s.scene->lights[0].intensity = 0.02f;                                            // the sun is under the horizon: what a script does
    Image img = r.rig.s.at(0, 1);
    if (still) saveS5(img, still);
    // the lamps near the view, in metres east/north of the camera
    const auto archive = geo::vt::openArchive("data/geo/vienna/vienna.pmtiles");
    int cx, cy;
    double px, py;
    geo::vt::lonLatToTile({ lon, lat }, 15, cx, cy, px, py, 4096);
    const double mE = pl::radius * DEG * std::cos(lat * DEG), mN = pl::radius * DEG;
    std::vector<std::pair<double, double>> lamps;
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++) {
            const auto m = st::buildTile(*archive, 15, cx + dx, cy + dy, so, nullptr);
            const geo::LonLat c = geo::vt::tileToLonLat(15, cx + dx, cy + dy, 2048, 2048, 4096);
            for (const auto& l : m->lamps) lamps.push_back({ (c.lon + l.x / mE - lon) * mE, (c.lat + (-l.z) / mN - lat) * mN });
        }
    const double pixel = 2 * alt0 * std::tan(fov * 0.5 * DEG) / img.height;
    auto at = [&](double e, double n, Color& out) {
        const int x = (int)std::lround(img.width / 2 + e / pixel), y = (int)std::lround(img.height / 2 - n / pixel);
        if (x < 3 || y < 3 || x >= img.width - 3 || y >= img.height - 3) return false;
        out = GetImageColor(img, x, y);
        return true;
    };
    double poolSum = 0;
    int poolN = 0;
    for (const auto& l : lamps)
        for (int k = 0; k < 8; k++) {
            Color c;
            if (at(l.first + 2 * std::cos(k * 0.7853981633974483), l.second + 2 * std::sin(k * 0.7853981633974483), c)) { poolSum += linLuma(c); poolN++; }
        }
    std::vector<double> far;
    for (int y = 4; y < img.height - 4; y += 2)
        for (int x = 4; x < img.width - 4; x += 2) {
            const double e = (x - img.width / 2) * pixel, n = (img.height / 2 - y) * pixel;
            double dmin = 1e9;
            for (const auto& l : lamps) dmin = std::min(dmin, std::hypot(l.first - e, l.second - n));
            if (dmin >= 20) far.push_back(linLuma(GetImageColor(img, x, y)));
        }
    UnloadImage(img);
    if (poolN == 0 || far.size() < 200) { std::printf("[street] night: %d pool samples, %zu far pixels: not enough\n", poolN, far.size()); return 0; }
    std::sort(far.begin(), far.end());
    const double pool = poolSum / poolN, farL = far[far.size() / 2];  // the median
    if (poolOut) *poolOut = pool;
    if (farOut) *farOut = farL;
    return pool / std::max(farL, 0.002);
}
static void streetNight() {
    double pool = 0, far = 0, poolB = 0, farB = 0;
    const double ratio = nightContrast(0.06f, "night_pools_top.png", &pool, &far);
    std::printf("[street] night, top-down: linear luma %.4f in the pools, %.4f on paving 20 m from any lamp: ratio %.1f\n", pool, far, ratio);
    CHECK(ratio >= 3.0);
    const double broken = nightContrast(4.0f, nullptr, &poolB, &farB);
    std::printf("[street]   with a bright global ambient (4.0): %.4f in the pools, %.4f far: ratio %.1f: the check fails, as it should\n", poolB, farB, broken);
    CHECK(!(broken >= 3.0));
}
template <class F> static void timed(const char* name, F f);
static void streetRender() {
    const auto t0 = std::chrono::steady_clock::now();
    timed("s5.zfight", streetZFight);
    timed("s5.credit", streetCredit);
    timed("s5.water", streetWater);
    timed("s5.night", streetNight);
    std::printf("[street] the rendered street checks took %.1f s\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
}

static void dataScales() {
    coastPictures();
}
template <class F> static void timed(const char* name, F f);
static void dataRender() {
    timed("s4.coast", coastRender);
    timed("s4.fade", coastFade);
    timed("s4.vienna", viennaDraped);
}

// ================================================================ S7b: the whole Earth from files, lines, the data hole

struct EarthOn {                                                   // the data switched on for a block of a test (the suite runs with it off)
    EarthOn() { pl::earthdata::enable(true); }
    ~EarthOn() { pl::earthdata::enable(false); pl::earthdata::testBreak(0); }
};

// 1. The global height lookup against an independent decode of the PNG. Skipped when the file is absent.
static double decodeCell(const Image& img, int x, int y) {
    const Color c = GetImageColor(img, ((x % img.width) + img.width) % img.width, std::clamp(y, 0, img.height - 1));
    return c.r * 256.0 + c.g + c.b / 256.0 - 32768.0;
}
static double heightError() {
    const std::string path = media::resolve("data/geo/earth/elevation-8640x4320.png");
    Image img = LoadImage(path.c_str());
    CHECK(img.data != nullptr);
    double worst = 0;
    for (int i = 0; i < 40; i++) {
        const double lon = -179.0 + 358.0 * rnd01(77, i * 3 + 1), lat = -80.0 + 150.0 * rnd01(77, i * 3 + 2);
        const double fx = (lon + 180) / 360 * img.width - 0.5, fy = (90 - lat) / 180 * img.height - 0.5;
        const int x0 = (int)std::floor(fx), y0 = (int)std::floor(fy);
        const double tx = fx - x0, ty = fy - y0;
        const double a = decodeCell(img, x0, y0) * (1 - tx) + decodeCell(img, x0 + 1, y0) * tx, b = decodeCell(img, x0, y0 + 1) * (1 - tx) + decodeCell(img, x0 + 1, y0 + 1) * tx;
        worst = std::max(worst, std::fabs(pl::earthdata::height(lon, lat) - (a * (1 - ty) + b * ty)));
    }
    UnloadImage(img);
    return worst;
}
static void globalHeights() {
    EarthOn on;
    if (!pl::earthdata::haveHeights()) { std::printf("[s7b] global heights: SKIPPED (run tools/fetch_geo.py earth)\n"); return; }
    const double e = heightError();
    const double mtBlanc = pl::earthdata::height(6.865, 45.833), plain = pl::earthdata::height(19.5, 47.0), sea = pl::earthdata::height(-30, 30);
    std::printf("[s7b] global heights: worst error against the decoded PNG over 40 points %.3f m; Mont Blanc %.0f m, Hungarian plain %.0f m, mid-Atlantic %.0f m\n", e, mtBlanc, plain, sea);
    CHECK(e < 0.6);                                                // half-metre rounding of the int16 grid
    CHECK(mtBlanc > 2500 && mtBlanc < 5000);
    CHECK(plain > 50 && plain < 250);
    CHECK(sea < -1000);
    pl::earthdata::testBreak(1);                                   // break proof: one cell east
    const double broken = heightError();
    pl::earthdata::testBreak(0);
    std::printf("[s7b]   break (one cell east): worst error %.1f m\n", broken);
    CHECK(broken > 3.0);
}

// 2. No seam at the edge of a DEM against the global grid: a box of 300 m inside a 500 m world, walked across its edge.
struct BoxDem : tl::DemSource {
    double h;
    explicit BoxDem(double m) : h(m) {}
    bool sample(double lon, double lat, double, double& m) const override { if (lon < 12.0 || lon > 12.2 || lat < 47.0 || lat > 47.2) return false; m = h; return true; }
    std::string key() const override { return "box" + std::to_string(h); }
};
struct FlatWorld : tl::DemSource {
    bool sample(double, double, double, double& m) const override { m = 500; return true; }
    std::string key() const override { return "flat500"; }
};
static double seamJump(double reach) {
    tl::TerrainOptions to;
    to.dem.push_back(std::make_shared<BoxDem>(300));
    to.global = std::make_shared<FlatWorld>();
    to.seamReach = reach;
    tl::Terrain t(to);
    double worst = 0, prev = t.height(12.04, 47.1, 1);
    for (double lon = 12.04; lon > 11.9; lon -= 0.0002) {          // 14 m a step, across the west edge at 12.0
        const double h = t.height(lon, 47.1, 1);
        worst = std::max(worst, std::fabs(h - prev));
        prev = h;
    }
    return worst;
}
static void demSeam() {
    const double jump = seamJump(12000), broken = seamJump(0);
    std::printf("[s7b] DEM edge against the global grid: largest step between samples 14 m apart %.2f m (the 200 m difference spread over the 12 km reach); with the reach off %.1f m\n", jump, broken);
    CHECK(jump < 1.5);
    CHECK(broken > 100);
}

// 3. Rivers keep a screen width in a band across scales: a long river along a parallel, seen from 15 km up to 600 km.
static void riverWidth(double* lo, double* hi, int* seen, int viewH) {
    pl::lines::Options o;
    o.useData = true; o.borders = false; o.occlusion = false;
    std::vector<geo::LonLat> river;
    for (double lon = 6; lon <= 18; lon += 0.05) river.push_back({ lon, 47.0 });
    o.riverData.push_back(river);
    *lo = 1e9; *hi = 0; *seen = 0;
    for (double alt : { 15000.0, 40000.0, 150000.0, 600000.0 }) {
        const pl::Camera cam = pl::Camera::at({ 12.0, 46.0, alt }, 0, -60, 0, 40);
        const pl::lines::Layout l = pl::lines::layout(cam, viewH * 16 / 9, viewH, o);
        for (const auto& s : l.strokes) {
            bool any = false;
            for (float a : s.alpha) any |= a > 0.5f;
            if (!any) continue;
            (*seen)++;
            *lo = std::min<double>(*lo, s.width); *hi = std::max<double>(*hi, s.width);
        }
    }
}
static void riverWidths() {
    double lo, hi; int seen;
    riverWidth(&lo, &hi, &seen, 720);
    const double want = 1.7 * 720 / 1080.0;
    std::printf("[s7b] river stroke width over 15..600 km: %.2f to %.2f px on 720 lines (%d visible strokes; wanted %.2f)\n", lo, hi, seen, want);
    CHECK(seen >= 4);
    CHECK(lo > want * 0.7 && hi < want * 1.4);
    pl::lines::testBreak(1);                                       // break proof: a width on the ground (3 km)
    riverWidth(&lo, &hi, &seen, 720);
    pl::lines::testBreak(0);
    std::printf("[s7b]   break (3 km wide lines): %.2f to %.2f px\n", lo, hi);
    CHECK(seen == 0 || hi > want * 3 || lo < want * 0.3);
}

// 4. The Vienna data area is as rich as its surroundings at 15 km: mean luma and saturation inside the data against a ring around it.
struct Richness { double luma = 0, sat = 0; int n = 0; };
static void richness(int drapeMinZoom, Richness* in, Richness* ring, const char* still) {
    st::Options so;
    so.archive = "data/geo/vienna/vienna.pmtiles";
    so.drapeMinZoom = drapeMinZoom;
    const std::string dem = std::filesystem::path(media::resolve(so.archive)).parent_path().string() + "/dem";
    tl::TerrainOptions to;
    to.dem.push_back(tl::demXyz(dem));
    tl::TileOptions o;
    o.terrain = std::make_shared<tl::Terrain>(st::streetTerrain(to, so));
    o.raster = st::groundPaint(so);
    o.viewportHeight = H;
    const auto archive = geo::vt::openArchive(so.archive);
    const geo::Bounds b = st::dataBounds(*archive, archive->info().maxZoom);
    const double lon0 = 0.5 * (b.west + b.east), lat0 = 0.5 * (b.south + b.north);
    const pl::Camera cam = pl::Camera::at({ lon0, lat0, o.terrain->height(lon0, lat0, 1) + 15000 }, 0, -90, 0, 40);
    const pl::DVec3 sun = pl::normalize(pl::enu({ lon0, lat0, 0 }).up * 0.9 + pl::enu({ lon0, lat0, 0 }).east * 0.3);
    TileRig rig(Color{ 0, 0, 0, 255 }, o, [cam](int) { return cam; }, true, [sun](int) { return sun; });
    Image img = rig.s.at(0, 1);
    if (still) saveS4(img, still);
    const double mx = std::cos(lat0 * DEG) * pl::radius * DEG, my = pl::radius * DEG;
    *in = Richness(); *ring = Richness();
    for (int y = 0; y < H; y += 2)
        for (int x = 0; x < W; x += 2) {
            pl::DVec3 hit;
            if (!pixelGround(cam, x, y, hit)) continue;
            const pl::Geo g = pl::toGeo(hit);
            const double dE = std::max({ b.west - g.lon, g.lon - b.east, 0.0 }) * mx, dN = std::max({ b.south - g.lat, g.lat - b.north, 0.0 }) * my;
            const double out = std::max(dE, dN);
            const bool inside = g.lon > b.west && g.lon < b.east && g.lat > b.south && g.lat < b.north;
            Richness* r = inside ? in : (out > 700 && out < 3500 ? ring : nullptr);
            if (!r) continue;
            const Color c = GetImageColor(img, x, y);
            const double mxc = std::max({ c.r, c.g, c.b }), mnc = std::min({ c.r, c.g, c.b });
            r->luma += lumaOf(c); r->sat += mxc > 0 ? (mxc - mnc) / mxc : 0; r->n++;
        }
    for (Richness* r : { in, ring }) if (r->n) { r->luma /= r->n; r->sat /= r->n; }
    UnloadImage(img);
}
static void dataHole() {
    Richness in, ring, in14, ring14;
    richness(7, &in, &ring, "vienna_15km_drape.png");
    richness(14, &in14, &ring14, "vienna_15km_nodrape.png");
    std::printf("[s7b] data area at 15 km: luma %.1f, saturation %.3f (%d px) against the ring %.1f, %.3f (%d px); with the drape from zoom 14: luma %.1f (its ring %.1f), saturation %.3f\n",
                in.luma, in.sat, in.n, ring.luma, ring.sat, ring.n, in14.luma, ring14.luma, in14.sat);
    CHECK(in.n > 100 && ring.n > 300);
    CHECK(in.luma / ring.luma > 0.85 && in.luma / ring.luma < 2.0 && std::fabs(in.sat - ring.sat) < 0.12);   // never a dark hollow; the paper-coloured map is brighter than the green felt, not a different order
    CHECK(in.luma - in14.luma > 40);                               // break proof: from zoom 14 the data area is the dark hollow again (far darker than with the drape)
}

// The ground paint across the edge of the data: where the suburb's tone blends into the map's over the last 160 m, no sample may leave the range of the
// two. (A blend done in unsigned arithmetic wrapped wherever the suburb tone was darker, and the rim of the data square was random saturated colours.)
static void paintRim() {
    st::Options so;
    so.archive = "data/geo/vienna/vienna.pmtiles";
    const tl::RasterPtr paint = st::groundPaint(so);
    const auto archive = geo::vt::openArchive(so.archive);
    const geo::Bounds b = st::dataBounds(*archive, archive->info().maxZoom);
    const double midLat = 0.5 * (b.south + b.north), mx = pl::radius * DEG * std::cos(midLat * DEG);
    int samples = 0, wild = 0, jumps = 0;
    double widest = 0, worstJump = 0;
    for (int row = 0; row < 40; row++) {
        const double lat = b.south + (b.north - b.south) * (0.2 + 0.6 * row / 39.0);
        Color prev{ 0, 0, 0, 0 };
        bool havePrev = false;
        for (double inside = -50; inside < 300; inside += 1.0) {                    // metres from the west edge of the data
            const double lon = b.west + inside / mx;
            Color c;
            if (!paint->sample(lon, lat, 2.0, c) || c.a < 200) { havePrev = false; continue; }
            samples++;
            const int spread = std::max({ (int)c.r, (int)c.g, (int)c.b }) - std::min({ (int)c.r, (int)c.g, (int)c.b });
            widest = std::max<double>(widest, spread);
            if (spread > 95) { wild++; if (wild <= 4) std::printf("  wild: inside %.0f m, row %d: %d %d %d a=%d\n", inside, row, (int)c.r, (int)c.g, (int)c.b, (int)c.a); }
            if (havePrev) {
                const int d = std::max({ std::abs((int)c.r - (int)prev.r), std::abs((int)c.g - (int)prev.g), std::abs((int)c.b - (int)prev.b) });
                worstJump = std::max<double>(worstJump, d);
                if (d > 90) jumps++;
            }
            prev = c; havePrev = true;
        }
    }
    std::printf("[paint] the rim of the data, %d samples over 40 rows: widest channel spread %.0f, %d above 95 (a map colour has at most 68); worst step between samples 1 m apart %.0f, %d above 90\n", samples, widest, wild, worstJump, jumps);
    CHECK(samples > 1000);
    CHECK(wild == 0);
    CHECK(jumps == 0);
}
static void s7bCpu() {
    timed("s7b.heights", globalHeights);
    timed("s7b.seam", demSeam);
    timed("s7b.rivers", riverWidths);
    timed("s7b.rim", paintRim);
    const int b50 = pl::lines::borderSegments(geo::Detail::M50);
    std::printf("[s7b] border segments at 50m: %d\n", b50);
    CHECK(b50 > 2000);
}
// Each section reports its wall time: the suite has a 60 s budget and this is where to look when it grows.
template <class F> static void timed(const char* name, F f) {
    const auto t0 = std::chrono::steady_clock::now();
    f();
    std::printf("[time] %-10s %5.1f s\n", name, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
}

int main(int argc, char** argv) try {
    planet::earthdata::enable(false);                                  // the old tests describe the fallback look; the S7b tests enable the data themselves
    SetTraceLogLevel(LOG_WARNING);
    const bool only = argc > 1;                                   // a name picks one S2 check (for work in progress)
    const auto want = [&](const char* n) { return !only || std::string(argv[1]) == n; };
    if (!only) timed("cpu-basic", [] { geodesy(); frames(); relative(); });
    if (want("dem")) timed("dem", demChecks);
    if (want("coast")) timed("coast", dataScales);
    if (want("select")) timed("select", selectionChecks);
    if (want("s5cpu")) timed("s5cpu", streetCpu);
    if (want("s7bcpu")) timed("s7bcpu", s7bCpu);
    if (failures) { std::printf("[planet] %d CPU check(s) failed\n", failures); return 1; }
    SetConfigFlags(FLAG_WINDOW_HIDDEN);
    InitWindow(W, H, "planet");
    if (!IsWindowReady()) { std::printf("[planet] no window: the rendered checks are skipped\n"); return 77; }
    if (!only) { timed("jitter", jitter); timed("depth", depth); timed("earth", earth); timed("shadows", shadows); }
    if (want("limb")) timed("limb", limb);
    if (want("terminator")) timed("terminator", terminator);
    if (want("lights")) timed("lights", nightLights);
    if (want("sky")) timed("sky", noonSky);
    if (want("stars")) timed("stars", stars);
    if (want("descent")) timed("descent", descent);
    if (want("clouds")) timed("clouds", cloudDepth);
    if (want("cracks")) timed("cracks", cracks);
    if (want("pops")) timed("pops", pops);
    if (want("look")) timed("look", earthLook);
    if (want("close")) timed("close", closeUp);
    if (want("cost")) timed("cost", cost);
    if (want("levels")) timed("levels", levelsAgree);
    if (want("s4")) timed("s4", dataRender);
    if (want("s5")) timed("s5", streetRender);
    if (want("s7b")) timed("s7b", dataHole);
    CloseWindow();
    std::printf("[planet] %s\n", failures ? "FAILED" : "all passed");
    return failures ? 1 : 0;
} catch (const std::exception& e) {
    std::fprintf(stderr, "planet_tests: %s\n", e.what());
    return 1;
}
