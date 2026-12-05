// planet_tests.cpp -- planet:: S1 of 0.16: a whole Earth and a 1 m cube in one scene.
// The first half needs no window (geodesy, frames, the camera-relative subtraction); the second renders
// (needs OpenGL 3.3, skips with 77 when there is none): a 1 m cube viewed from 3 m on the surface of a
// 6 371 km planet must not jitter, two layers 0.5 m apart seen from 3 km must not z-fight with the planet's
// limb in the same frame, the Earth from 20 000 km and a small object near the camera share a frame, and a
// shadow falls on the ground near the camera. Each GL check is run again with its feature switched off and
// must then FAIL, so the numbers are shown to measure the defect. Stills go to out/planet/.
#include "rmtn/raymotion.hpp"
#include <raymath.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>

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
        comp.w = W; comp.h = H; comp.fps = 30; comp.duration = 60; comp.background = background;
        addRoot(comp.roots, 0, 60)->fn = g3d::draw(scene);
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

int main() try {
    SetTraceLogLevel(LOG_WARNING);
    geodesy();
    frames();
    relative();
    if (failures) { std::printf("[planet] %d CPU check(s) failed\n", failures); return 1; }
    SetConfigFlags(FLAG_WINDOW_HIDDEN);
    InitWindow(W, H, "planet");
    if (!IsWindowReady()) { std::printf("[planet] no window: the rendered checks are skipped\n"); return 77; }
    jitter();
    depth();
    earth();
    shadows();
    CloseWindow();
    std::printf("[planet] %s\n", failures ? "FAILED" : "all passed");
    return failures ? 1 : 0;
} catch (const std::exception& e) {
    std::fprintf(stderr, "planet_tests: %s\n", e.what());
    return 1;
}
