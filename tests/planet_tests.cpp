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

int main(int argc, char** argv) try {
    SetTraceLogLevel(LOG_WARNING);
    const bool only = argc > 1;                                   // a name picks one S2 check (for work in progress)
    const auto want = [&](const char* n) { return !only || std::string(argv[1]) == n; };
    if (!only) { geodesy(); frames(); relative(); }
    if (failures) { std::printf("[planet] %d CPU check(s) failed\n", failures); return 1; }
    SetConfigFlags(FLAG_WINDOW_HIDDEN);
    InitWindow(W, H, "planet");
    if (!IsWindowReady()) { std::printf("[planet] no window: the rendered checks are skipped\n"); return 77; }
    if (!only) { jitter(); depth(); earth(); shadows(); }
    if (want("limb")) limb();
    if (want("terminator")) terminator();
    if (want("lights")) nightLights();
    if (want("sky")) noonSky();
    if (want("stars")) stars();
    if (want("descent")) descent();
    if (want("clouds")) cloudDepth();
    CloseWindow();
    std::printf("[planet] %s\n", failures ? "FAILED" : "all passed");
    return failures ? 1 : 0;
} catch (const std::exception& e) {
    std::fprintf(stderr, "planet_tests: %s\n", e.what());
    return 1;
}
