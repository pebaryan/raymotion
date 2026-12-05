// planet.cpp -- planet:: double-precision geodesy, the camera-relative render frame, anchors and the
// test ground. See include/rmtn/planet.hpp and docs/planet.md.
#include "rmtn/planet.hpp"
#include "rmtn/geo.hpp"
#include "rmtn/globe.hpp"
#include <algorithm>
#include <cstring>
#include <map>
#include <stdexcept>

namespace rmtn {
namespace planet {

namespace {
constexpr double DEG = kPi / 180, RAD = 180 / kPi;
constexpr double e2 = wgs84F * (2 - wgs84F);          // the ellipsoid's first eccentricity squared
double sq(double x) { return x * x; }
} // namespace

// ---------------------------------------------------------------- geodesy
DVec3 toEcef(const Geo& g, Shape shape) {
    const double lon = g.lon * DEG, lat = g.lat * DEG, cl = std::cos(lat), sl = std::sin(lat);
    if (shape == Shape::Sphere) {
        const double r = radius + g.alt;
        return { r * cl * std::cos(lon), r * cl * std::sin(lon), r * sl };
    }
    const double n = wgs84A / std::sqrt(1 - e2 * sl * sl);
    return { (n + g.alt) * cl * std::cos(lon), (n + g.alt) * cl * std::sin(lon), (n * (1 - e2) + g.alt) * sl };
}

Geo toGeo(const DVec3& p, Shape shape) {
    const double q = std::hypot(p.x, p.y);
    Geo g;
    g.lon = std::atan2(p.y, p.x) * RAD;
    if (shape == Shape::Sphere) {
        g.lat = std::atan2(p.z, q) * RAD;
        g.alt = std::sqrt(q * q + p.z * p.z) - radius;
        return g;
    }
    double lat = std::atan2(p.z, q * (1 - e2)), alt = 0;
    for (int i = 0; i < 8; i++) {                       // converges to well under a micrometre in a few rounds
        const double sl = std::sin(lat), n = wgs84A / std::sqrt(1 - e2 * sl * sl);
        alt = std::fabs(lat) < 1.2 ? q / std::cos(lat) - n : p.z / sl - n * (1 - e2);
        lat = std::atan2(p.z, q * (1 - e2 * n / (n + alt)));
    }
    g.lat = lat * RAD;
    g.alt = alt;
    return g;
}

Frame enu(const Geo& g, Shape shape) {
    const double lon = g.lon * DEG, lat = g.lat * DEG;
    const double sl = std::sin(lat), cl = std::cos(lat), so = std::sin(lon), co = std::cos(lon);
    Frame f;
    f.origin = toEcef(g, shape);
    f.east = { -so, co, 0 };
    f.north = { -sl * co, -sl * so, cl };
    f.up = { cl * co, cl * so, sl };
    return f;
}

Pose pose(const Frame& f, double heading, double pitch, double roll) {
    const double h = heading * DEG, p = pitch * DEG, r = roll * DEG;
    const DVec3 level = f.east * std::sin(h) + f.north * std::cos(h);
    const DVec3 forward = level * std::cos(p) + f.up * std::sin(p);
    const DVec3 up0 = f.up * std::cos(p) - level * std::sin(p);
    const DVec3 right = cross(forward, up0);
    return { forward, normalize(up0 * std::cos(r) + right * std::sin(r)) };
}

// ---------------------------------------------------------------- the camera
Camera Camera::at(const Geo& g, double heading, double pitch, double roll, float fov, Shape shape) {
    const Frame f = enu(g, shape);
    const Pose p = pose(f, heading, pitch, roll);
    Camera c;
    c.position = f.origin;
    c.forward = p.forward;
    c.up = p.up;
    c.fov = fov;
    return c;
}

Camera Camera::lookAt(const DVec3& eye, const DVec3& target, const DVec3& upHint, float fov) {
    Camera c;
    c.position = eye;
    c.forward = normalize(target - eye);
    DVec3 u = upHint - c.forward * dot(upHint, c.forward);
    if (length(u) < 1e-9) u = std::fabs(c.forward.z) < 0.9 ? DVec3{ 0, 0, 1 } - c.forward * c.forward.z : DVec3{ 1, 0, 0 } - c.forward * c.forward.x;
    c.up = normalize(u);
    c.fov = fov;
    return c;
}

Camera Camera::orbit(const Geo& target, double distance, double heading, double elevation, float fov, Shape shape) {
    const Frame f = enu(target, shape);
    const double h = heading * DEG, el = elevation * DEG;
    const DVec3 level = f.east * std::sin(h) + f.north * std::cos(h);
    const DVec3 away = level * std::cos(el) + f.up * std::sin(el);        // from the target to the camera
    Camera c;
    c.position = f.origin + away * distance;
    c.forward = -away;
    c.up = normalize(f.up * std::cos(el) - level * std::sin(el));          // the part of "up" across the line of sight
    c.fov = fov;
    return c;
}

Planes planes(const Camera& c, double nearest, double reach) {
    const double nearPlane = std::max(nearest, 1e-3);
    const double far = std::max(c.horizon() * 1.02 + 100.0, reach * 1.01);
    return { (float)nearPlane, (float)std::max(far, nearPlane * 10) };
}

// ---------------------------------------------------------------- the render frame
View viewOf(const Camera& c, Shape shape, bool cameraRelative) {
    View v;
    v.camera = c;
    const Geo g = toGeo(c.position, shape);
    v.altitude = g.alt;
    if (cameraRelative) {
        const Frame f = enu({ g.lon, g.lat, 0 }, shape);
        v.origin = c.position;
        v.east = f.east;
        v.up = f.up;
        v.south = -f.north;
    } else {
        v.east = { 1, 0, 0 };
        v.up = { 0, 1, 0 };
        v.south = { 0, 0, 1 };
    }
    return v;
}

DVec3 View::local(const DVec3& p) const {
    const DVec3 d = p - origin;                         // in double: the only place the big numbers meet
    return { dot(d, east), dot(d, up), dot(d, south) };
}
Vector3 View::point(const DVec3& p) const {
    const DVec3 l = local(p);
    return { (float)l.x, (float)l.y, (float)l.z };
}
Vector3 View::direction(const DVec3& d) const {
    return { (float)dot(d, east), (float)dot(d, up), (float)dot(d, south) };
}
DVec3 View::toEcef(Vector3 l) const {
    return origin + east * (double)l.x + up * (double)l.y + south * (double)l.z;
}

Vector3 eulerFor(Vector3 forward, Vector3 up) { return g3d::lookRotation(forward, up); }

// ---------------------------------------------------------------- the ground
std::vector<double> groundRings(double inner, double growth) {
    std::vector<double> th{ 0 };
    growth = std::max(growth, 1.02);
    for (double a = std::max(inner, 0.01) / radius; a < kPi * 0.9999; a *= growth) th.push_back(a);
    th.push_back(kPi);
    return th;
}

GroundOptions::GroundOptions() { material.roughness = 0.95f; }

namespace {

// Natural Earth land and sea as an equirectangular map, painted on first use (CPU only).
Color earthColour(double lon, double lat) {
    static const std::shared_ptr<globe::Map> map = [] {
        auto m = std::make_shared<globe::Map>(2048, Color{ 24, 66, 128, 255 });
        try { m->fill(geo::land().merged(), Color{ 86, 128, 70, 255 }); } catch (const std::exception&) {}
        return m;
    }();
    Color c = map->at({ lon, lat });
    const double ice = std::clamp((std::fabs(lat) - (lat > 0 ? 72.0 : 66.0)) / 6.0, 0.0, 1.0);
    if (ice > 0) {
        const auto mix = [ice](unsigned char a, int b) { return (unsigned char)std::lround(a + (b - a) * ice); };
        c = { mix(c.r, 236), mix(c.g, 240), mix(c.b, 245), 255 };
    }
    return c;
}

struct RingGrid {
    std::vector<double> theta;
    int segments;
    int vertices() const { return (int)theta.size() * segments; }
};
RingGrid gridFor(const GroundOptions& o) {
    RingGrid g{ groundRings(o.inner, o.growth), std::max(8, o.segments) };
    while (g.vertices() > 65000 && g.segments > 8) g.segments--;         // 16-bit indices
    return g;
}

// The colours of the grid's vertices for a centre (lon, lat).
void paint(Mesh& m, const GroundOptions& o, const RingGrid& g, double lon, double lat) {
    const Frame f = enu({ lon, lat, 0 });
    const auto colour = o.colour ? o.colour : std::function<Color(double, double)>(earthColour);
    for (size_t j = 0; j < g.theta.size(); j++)
        for (int k = 0; k < g.segments; k++) {
            const double phi = 2 * kPi * k / g.segments, th = g.theta[j];
            const DVec3 u = f.up * std::cos(th) + (f.east * std::sin(phi) + f.north * std::cos(phi)) * std::sin(th);
            const Color c = colour(std::atan2(u.y, u.x) * RAD, std::atan2(u.z, std::hypot(u.x, u.y)) * RAD);
            std::memcpy(m.colors + 4 * (j * g.segments + k), &c, 4);
        }
}

Mesh buildGround(const GroundOptions& o, double lon, double lat) {
    const RingGrid g = gridFor(o);
    const int N = g.segments, M = (int)g.theta.size() - 1, count = g.vertices();
    Mesh m{};
    m.vertexCount = count;
    m.triangleCount = M * N * 2;
    m.vertices = (float*)MemAlloc((unsigned)(count * 3 * sizeof(float)));
    m.normals = (float*)MemAlloc((unsigned)(count * 3 * sizeof(float)));
    m.texcoords = (float*)MemAlloc((unsigned)(count * 2 * sizeof(float)));
    m.colors = (unsigned char*)MemAlloc((unsigned)(count * 4));
    m.indices = (unsigned short*)MemAlloc((unsigned)(m.triangleCount * 3 * sizeof(unsigned short)));
    for (int j = 0; j <= M; j++)
        for (int k = 0; k < N; k++) {
            const double phi = 2 * kPi * k / N, th = g.theta[(size_t)j];
            const double s = std::sin(th), c = std::cos(th), se = std::sin(phi), cn = std::cos(phi);
            const int i = j * N + k;
            // In the centre's frame: x east, y up, z south. The sphere's point at angle th, azimuth phi
            // (clockwise from north), relative to the centre point, computed in double.
            m.vertices[3 * i] = (float)(radius * s * se);
            m.vertices[3 * i + 1] = (float)(radius * (c - 1));
            m.vertices[3 * i + 2] = (float)(-radius * s * cn);
            m.normals[3 * i] = (float)(s * se);
            m.normals[3 * i + 1] = (float)c;
            m.normals[3 * i + 2] = (float)(-s * cn);
            m.texcoords[2 * i] = (float)(phi / (2 * kPi));
            m.texcoords[2 * i + 1] = (float)(th / kPi);
        }
    int t = 0;
    for (int j = 0; j < M; j++)
        for (int k = 0; k < N; k++) {
            const int a = j * N + k, b = j * N + (k + 1) % N, c = (j + 1) * N + k, d = (j + 1) * N + (k + 1) % N;
            m.indices[t++] = (unsigned short)a; m.indices[t++] = (unsigned short)b; m.indices[t++] = (unsigned short)c;
            m.indices[t++] = (unsigned short)b; m.indices[t++] = (unsigned short)d; m.indices[t++] = (unsigned short)c;
        }
    paint(m, o, g, lon, lat);
    UploadMesh(&m, false);
    return m;
}
} // namespace

// What the ground remembers: its geometry and the centre its colours were last painted for.
struct World::GroundState {
    GroundOptions options;
    g3d::GeometryPtr geometry;
    double lon = 1e9, lat = 1e9;               // painted for (1e9: nothing yet)
    size_t anchor = 0;
};

// ---------------------------------------------------------------- the world
void World::attach(g3d::Scene& scene) {
    scene.logDepth = logDepth;
    const std::shared_ptr<World> self = shared_from_this();
    scene.relative = [self](int t, g3d::Scene& s, g3d::Camera& cam) { self->frame(t, s, cam); };
}

g3d::Object3D* World::place(g3d::Scene& scene, const Placement& at, double bound) {
    g3d::Object3D* o = scene.add();
    anchors_.push_back({ o, {}, bound, at, true });
    return o;
}

g3d::Object3D* World::place(g3d::Scene& scene, std::function<Placement(int t)> at, double bound) {
    g3d::Object3D* o = scene.add();
    anchors_.push_back({ o, std::move(at), bound, {}, false });
    return o;
}

void World::move(g3d::Object3D* anchor, const Placement& at) {
    for (Anchor& a : anchors_)
        if (a.object == anchor) { a.fixed = at; a.isFixed = true; a.at = {}; return; }
    throw std::invalid_argument("planet::World::move: not an anchor of this world");
}

g3d::Object3D* World::addGround(g3d::Scene& scene, const GroundOptions& options) {
    auto state = std::make_shared<GroundState>();
    state->options = options;
    const GroundOptions o = options;
    const Geo start = o.centre;
    // A scene rebuilt every frame (a script's draw) asks for the same ground each time: with the default colours
    // the geometry is shared, so the GPU holds one mesh, not one per frame.
    static std::map<std::string, g3d::GeometryPtr> shared;
    const bool share = !options.colour;
    const std::string key = std::to_string(o.segments) + "/" + std::to_string(o.inner) + "/" + std::to_string(o.growth) + "/" +
                            (o.follow ? std::string("follow") : std::to_string(start.lon) + "," + std::to_string(start.lat));
    if (share && shared.count(key)) state->geometry = shared[key];
    else {
        state->geometry = std::make_shared<g3d::Geometry>([o, start] { return buildGround(o, start.lon, start.lat); });
        if (share) shared[key] = state->geometry;
    }
    state->lon = start.lon;                     // the mesh is made painted for this centre
    state->lat = start.lat;
    g3d::Object3D* obj = scene.add(state->geometry, options.material);
    obj->name = "planet ground";
    obj->material.castShadow = false;
    state->anchor = anchors_.size();
    Placement p;
    p.geo = { start.lon, start.lat, 0 };
    anchors_.push_back({ obj, {}, 0, p, true });
    if (options.follow) state->lon = state->lat = 1e9;       // the first frame repaints for the camera's nadir
    grounds_.push_back(state);
    return obj;
}

namespace {
void setPlacement(g3d::Object3D& o, const View& v, const Placement& p, Shape shape) {
    const Frame f = enu(p.geo, shape);
    const Pose ps = pose(f, p.heading, p.pitch, p.roll);       // forward is the object's -z
    o.position = v.point(f.origin);
    o.rotation = eulerFor(v.direction(-ps.forward), v.direction(ps.up));
}
} // namespace

void World::frame(int t, g3d::Scene& scene, g3d::Camera& cam) {
    if (!camera) throw std::runtime_error("planet::World: set World::camera before rendering");
    const Camera c = camera(t);
    const View v = viewOf(c, shape, cameraRelative);
    const Geo nadir = toGeo(c.position, shape);

    // The ground following the camera is centred under it; the others keep their place.
    for (const auto& gs : grounds_) {
        Anchor& a = anchors_[gs->anchor];
        if (!gs->options.follow) continue;
        a.fixed.geo = { nadir.lon, nadir.lat, 0 };
        if (gs->lon != nadir.lon || gs->lat != nadir.lat) {
            gs->lon = nadir.lon;
            gs->lat = nadir.lat;
            const GroundOptions o = gs->options;
            const double lon = nadir.lon, lat = nadir.lat;
            gs->geometry->update([o, lon, lat](Mesh& m) { paint(m, o, gridFor(o), lon, lat); }, g3d::Geometry::ColorBuffer);
        }
    }

    double reach = 0;
    for (const Anchor& a : anchors_) {
        const Placement p = a.isFixed ? a.fixed : a.at(t);
        setPlacement(*a.object, v, p, shape);
        reach = std::max(reach, length(toEcef(p.geo, shape) - c.position) + a.bound);
    }

    const Planes pl = planes(c, nearest, reach);
    cam.position = v.point(c.position);                 // the origin, unless cameraRelative is off
    const Vector3 look = v.direction(c.forward);
    cam.target = { cam.position.x + look.x, cam.position.y + look.y, cam.position.z + look.z };
    cam.upVector = v.direction(c.up);
    cam.fov = c.fov;
    cam.orthographic = false;
    cam.nearPlane = pl.nearPlane;
    cam.farPlane = pl.farPlane;
    scene.logDepth = logDepth;

    if (sun && sunLight >= 0 && sunLight < (int)scene.lights.size()) {
        g3d::Light& l = scene.lights[(size_t)sunLight];
        // The shadow map follows the camera: its box is centred where the camera looks if that is the
        // ground within 8 shadow extents, else on the ground under the camera (all in the render frame).
        const DVec3 centre = -c.position;                          // the planet's centre seen from the camera
        const double b = dot(c.forward, centre), disc = b * b - (dot(centre, centre) - radius * radius);
        const double reachMax = 8.0 * std::max(l.shadowExtent, 1.f);
        DVec3 focus = normalize(centre) * (length(centre) - radius);
        if (disc >= 0) {
            const double hit = b - std::sqrt(disc);
            if (hit > 0 && hit < reachMax) focus = c.forward * hit;
        }
        const Vector3 toSun = v.direction(normalize(sun(t)));
        const float dist = std::max(10.f, 4 * l.shadowExtent);
        l.target = v.point(c.position + focus);
        l.position = { l.target.x + toSun.x * dist, l.target.y + toSun.y * dist, l.target.z + toSun.z * dist };
    }
}

} } // rmtn::planet
