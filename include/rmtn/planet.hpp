// rmtn/planet.hpp -- planet:: a whole Earth and a street in one scene (docs/planet.md).
//
//     auto world = planet::World::create();
//     world->camera = [](int t) {                               // pure in t, in double precision
//         return planet::Camera::at({ 16.37, 48.21, 3 }, 90, -5);   // lon, lat, metres; heading, pitch
//     };
//     auto scene = std::make_shared<g3d::Scene>();
//     world->attach(*scene);                                    // camera-relative rendering + logarithmic depth
//     world->addGround(*scene);                                 // the Earth at its true size
//     g3d::Object3D* spot = world->place(*scene, { 16.37, 48.21, 0 });
//     spot->add(g3d::Geometry::box(1, 1, 1), {})->position = { 0, 0.5f, 0 };   // a 1 m cube on the ground
//
// The problem: a float holds 7 digits. A planet is 6.4e6 m across, so a float position on it is
// good to 0.5 m, and the ordinary depth buffer cannot hold 0.05 m and 10 000 km together. So:
//   - Positions are double (DVec3, Geo) in ECEF: the origin at the planet's centre, x through
//     lon 0 lat 0, y through lon 90, z through the north pole, metres.
//   - Every frame the camera's position is subtracted IN DOUBLE, and only the difference goes to
//     the GPU as a float: the g3d camera sits at the origin, an object 3 m away is at 3 m.
//   - The scene's axes are those of the place under the camera: +x east, +y up, -z north (the
//     ordinary g3d world, so lights, hemisphere ambient, `sky` and fog still mean what they do).
//   - Scene::logDepth writes a logarithmic depth.
// Everything is a pure function of t: the camera is a function, the anchors are functions.
#pragma once
#include <cmath>
#include <functional>
#include <memory>
#include <vector>
#include "scene3d.hpp"

namespace rmtn {
namespace planet {

constexpr double radius = 6371000.0;               // the sphere's radius, metres (the clouds' and the sea's too)
constexpr double wgs84A = 6378137.0;               // the ellipsoid's equatorial radius
constexpr double wgs84F = 1.0 / 298.257223563;     // and its flattening
constexpr double kPi = 3.14159265358979323846;
static_assert((double)g3d::Clouds::kPlanetRadius == radius && (double)g3d::Water::kPlanetRadius == radius,
              "planet::radius is the 0.14 weather's planet radius");

struct DVec3 { double x = 0, y = 0, z = 0; };
inline DVec3 operator+(DVec3 a, DVec3 b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
inline DVec3 operator-(DVec3 a, DVec3 b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
inline DVec3 operator*(DVec3 a, double s) { return { a.x * s, a.y * s, a.z * s }; }
inline DVec3 operator*(double s, DVec3 a) { return a * s; }
inline DVec3 operator-(DVec3 a) { return { -a.x, -a.y, -a.z }; }
inline double dot(DVec3 a, DVec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline DVec3 cross(DVec3 a, DVec3 b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
inline double length(DVec3 a) { return std::sqrt(dot(a, a)); }
inline DVec3 normalize(DVec3 a) { const double l = length(a); return l > 0 ? a * (1 / l) : a; }

// A place: longitude east and latitude north in degrees, altitude in metres above the surface.
struct Geo { double lon = 0, lat = 0, alt = 0; };

// The surface the altitude is measured from: a sphere of `planet::radius` (the default, and what the
// weather uses), or the WGS84 ellipsoid (geodetic latitude, altitude above the ellipsoid).
enum class Shape { Sphere, WGS84 };

DVec3 toEcef(const Geo& g, Shape shape = Shape::Sphere);
Geo toGeo(const DVec3& p, Shape shape = Shape::Sphere);

// The local frame at a place: unit vectors east, north and up (the surface normal), and the
// place's ECEF position.
struct Frame { DVec3 origin, east, north, up; };
Frame enu(const Geo& g, Shape shape = Shape::Sphere);

// Where a pose looks: `heading` degrees clockwise from north, `pitch` up from the horizon, `roll` about the
// line of sight (positive: the right side down). Unit vectors in ECEF.
struct Pose { DVec3 forward, up; };
Pose pose(const Frame& f, double heading, double pitch = 0, double roll = 0);

// ---- the camera

// Where the near and far planes go (float, as the GPU takes them).
struct Planes { float nearPlane, farPlane; };

struct Camera {
    DVec3 position{ radius + 1000, 0, 0 };     // ECEF, metres
    DVec3 forward{ -1, 0, 0 }, up{ 0, 0, 1 };  // unit vectors
    float fov = 45;                            // vertical, degrees

    // At a place, looking along a heading and pitch (degrees, as pose()).
    static Camera at(const Geo& g, double heading = 0, double pitch = 0, double roll = 0, float fov = 45, Shape shape = Shape::Sphere);
    // At `eye` (ECEF), looking at `target` with `up` as the hint for the top of the frame.
    static Camera lookAt(const DVec3& eye, const DVec3& target, const DVec3& up, float fov = 45);
    // `distance` metres from the surface point `target` (alt = its height), looking at it from
    // `heading` (the side the camera is on, degrees clockwise from north: 180 = south of it) and
    // `elevation` degrees above its horizon: 90 looks straight down.
    static Camera orbit(const Geo& target, double distance, double heading, double elevation, float fov = 45, Shape shape = Shape::Sphere);

    double altitude(Shape shape = Shape::Sphere) const { return toGeo(position, shape).alt; }
    // The distance to the horizon of the sphere (0 below its surface).
    double horizon() const { return std::sqrt(std::max(0.0, dot(position, position) - radius * radius)); }
};

// The planes for a camera that must show things as near as `nearest` metres and the planet's whole
// visible surface: the far plane is the horizon (the surface beyond it is hidden) with a margin, or
// `reach` (the farthest thing you place, in metres from the camera) if that is farther.
Planes planes(const Camera& c, double nearest = 0.05, double reach = 0);

// ---- the render frame of one frame

// The frame the scene is drawn in at one moment: origin at the camera, axes of the place below it.
struct View {
    Camera camera;
    DVec3 origin;                              // subtracted (in double) from every point: the camera's position
    DVec3 east, up, south;                     // ECEF unit vectors that are the scene's +x, +y, +z
    double altitude = 0;                       // of the camera over the sphere
    DVec3 local(const DVec3& ecef) const;      // an ECEF point in the scene's frame, in double
    Vector3 point(const DVec3& ecef) const;    // the same as the GPU gets it: double subtraction, then float
    Vector3 direction(const DVec3& ecefDir) const;
    DVec3 toEcef(Vector3 local) const;         // the way back
    Vector3 centre() const { return point({ 0, 0, 0 }); }   // the planet's centre: (0, -(R + altitude), 0)
};
// The frame for camera `c`. With cameraRelative false (a diagnostic: what rendering without this module
// does) the origin is the planet's centre and the axes are ECEF's, so every position goes to the GPU as a
// float of its absolute coordinates.
View viewOf(const Camera& c, Shape shape = Shape::Sphere, bool cameraRelative = true);

// ---- the world: ties a camera path, anchored objects and the ground to one g3d scene

// Where an anchor stands at a frame: a place and a heading (the anchor's -z points there, clockwise from
// north), pitch (nose up) and roll (right side down), degrees. An object's own axes are then the render
// frame's: x east, y up, -z north at heading 0.
struct Placement { Geo geo; double heading = 0, pitch = 0, roll = 0; };

// The test planet: a sphere at true size drawn as one polar mesh of rings round a centre, each ring
// `growth` times wider than the last, from `inner` metres out to the antipode (11 000 vertices). Vertices
// are floats relative to the centre, so the ground under the camera has no jitter; the centre follows the
// camera or stays at a chosen place. Vertex colours from `colour`. Tiles with their own origins, terrain
// and imagery are S3; this is what S1 needs to stand things on. Sphere only.
struct GroundOptions {
    bool follow = true;                         // the centre is the point under the camera
    Geo centre;                                 // else here (alt ignored)
    int segments = 72;                          // round the centre
    double inner = 0.5;                         // metres: the first ring
    double growth = 1.12;
    std::function<Color(double lon, double lat)> colour;   // empty: Natural Earth 110m land and sea, ice at the poles
    g3d::Material material;                     // multiplied with the vertex colours
    // With Scene::atmosphere enabled and no `colour` of your own: colour, sea shine, night lights and cloud shadows
    // per pixel from the planet's maps and the sphere's true normal (Material::earth), not from the vertex colours.
    bool earth = true;
    GroundOptions();
};

class World : public std::enable_shared_from_this<World> {
public:
    static std::shared_ptr<World> create(Shape shape = Shape::Sphere) { auto w = std::shared_ptr<World>(new World); w->shape = shape; return w; }

    Shape shape = Shape::Sphere;
    std::function<Camera(int t)> camera;        // the camera path: required, pure in t
    double nearest = 0.05;                      // metres: the nearest thing that must draw (the near plane)
    bool logDepth = true;                       // set Scene::logDepth in attach()
    bool cameraRelative = true;                 // false: float absolute positions, as without this module (tests only)
    // The sun: the unit vector (ECEF) towards it at frame t. With `sunLight` >= 0 that scene light shines
    // from there, and (if it casts shadows) its shadow map follows the camera: it is centred on the point
    // the camera looks at when that is on the ground within 8 x shadowExtent, else on the ground under it.
    std::function<DVec3(int t)> sun;
    int sunLight = -1;
    // The Moon: the unit vector (ECEF) towards it at frame t. Drawn when Scene::atmosphere.moon is on.
    std::function<DVec3(int t)> moon;

    // For scripts and tests that assign the camera or the sun from values each frame.
    void fixCamera(const Camera& c) { camera = [c](int) { return c; }; }
    void fixSun(const DVec3& towardsSun, int light) { sun = [towardsSun](int) { return towardsSun; }; sunLight = light; }

    // Takes over the scene's camera and puts every anchor where it lies this frame (Scene::relative). Call once.
    void attach(g3d::Scene& scene);
    // A group at a place, re-placed every frame camera-relative: add the things that stand there to the
    // returned object, in metres (x east, y up, -z north at heading 0). `bound` is a radius in metres that holds
    // everything on it: it only widens the far plane when the anchor is farther than the horizon.
    g3d::Object3D* place(g3d::Scene& scene, const Placement& at, double bound = 0);
    g3d::Object3D* place(g3d::Scene& scene, std::function<Placement(int t)> at, double bound = 0);
    // Moves a static anchor (an `up` callback may call this each frame: it assigns, it does not add).
    void move(g3d::Object3D* anchor, const Placement& at);
    // The ground: see GroundOptions. Returns its anchor.
    g3d::Object3D* addGround(g3d::Scene& scene, const GroundOptions& options = {});

    // A function run every frame by frame(), after the anchors are placed and before the planes are set: it puts
    // things in `scene` for this camera (tiles::addTiles uses it). It returns how far from the camera it draws, in
    // metres (0: nothing beyond the horizon), which the far plane covers.
    using Hook = std::function<double(int t, g3d::Scene& scene, const View& view, const Camera& camera)>;
    void addHook(Hook hook) { hooks_.push_back(std::move(hook)); }

    // The scene's frame at t (the camera's position is subtracted here, in double).
    View view(int t) const { return viewOf(camera(t), shape, cameraRelative); }

    // The hook itself, public so a test can drive it: sets `cam`, the anchors and the sun for frame t.
    void frame(int t, g3d::Scene& scene, g3d::Camera& cam);
    // Fills Scene::atmosphere.frame (and feeds an enabled Sky from the same air): called by frame().
    void feedAtmosphere(int t, g3d::Scene& scene, const View& v, const Camera& c, const Geo& nadir);

private:
    World() = default;
    struct Anchor { g3d::Object3D* object; std::function<Placement(int)> at; double bound; Placement fixed; bool isFixed; };
    std::vector<Anchor> anchors_;
    std::vector<Hook> hooks_;
    struct GroundState;
    std::vector<std::shared_ptr<GroundState>> grounds_;
};

// ---- the air (S2): the model behind Scene::atmosphere, on the CPU
// The same single-scattering model the shader integrates: Rayleigh (8 km scale height), Mie (1.2 km) and an
// ozone layer, from the planet's surface to `top` metres up. Used to bake the transmittance table the shader
// reads, to colour the Sky and the volumetric clouds' light from the same air, and by the tests.
namespace air {
struct Rgb { double r = 0, g = 0, b = 0; };
inline Rgb operator*(Rgb a, double s) { return { a.r * s, a.g * s, a.b * s }; }
inline Rgb operator*(Rgb a, Rgb b) { return { a.r * b.r, a.g * b.g, a.b * b.b }; }
inline Rgb operator+(Rgb a, Rgb b) { return { a.r + b.r, a.g + b.g, a.b + b.b }; }

constexpr double kRayleighHeight = 8000, kMieHeight = 1200;
constexpr double kSkyGain = 6.0;            // the sky's gain before tone mapping (1 - exp(-gain x exposure x tint x L)), set against Sky::at(12)
constexpr Rgb kSkyTint{ 1.0, 1.0, 1.55 };   // and its tint: the preset sky is bluer than single scattering alone

// Coefficients per metre at the surface (Hillaire 2020), scaled by the Atmosphere's rayleigh, mie and ozone.
struct Optics {
    Rgb rayleigh, mieScatter, mieExtinction, ozone;
    double top = 80000;                 // metres above the surface where the air ends
    double mieG = 0.76;
    static Optics of(const g3d::Atmosphere& a);
};

// exp(-optical depth) from `altitude` along a ray at cosine `mu` from the local vertical, to the top of the air.
// A ray that meets the planet first is not stopped here (the caller decides what the ground blocks).
Rgb transmittance(const Optics& o, double altitude, double mu);

// The transmittance table the shader reads, 256 x 64 RGBA32F, baked by direct integration. Rows follow
// Bruneton's parametrisation (the distance to the top of the air between its smallest and largest value at
// the radius), so the sharp change at the horizon gets its own texels.
struct Table { int width = 256, height = 64; std::vector<float> rgba; };
Table transmittanceTable(const Optics& o);
// Where (r, mu) lies in that table (texture coordinates in 0..1, half-texel inset).
void tableUv(const Optics& o, double r, double mu, double& u, double& v);

// Radiance scattered into a ray from a viewer at `altitude`, whose direction is `mu` from the vertical and `cosSun`
// from the sun, with the sun at `sunMu` from the vertical, in units of the scene's sun light (colour x intensity, as a
// surface lit by it at normal incidence returns albedo x 1). The ray ends at the ground if it meets it, else at the top
// of the air. `transmit` receives the ray's transmittance. Linear, before tone mapping.
Rgb scattered(const Optics& o, double altitude, double mu, double sunMu, double cosSun, Rgb* transmit = nullptr);

// ---- maps painted on the CPU at first use (equirectangular, row 0 = north, column 0 = longitude -180)
struct Raster { int width = 0, height = 0, channels = 0; std::vector<unsigned char> px; };
// The surface: RGB colour (sRGB) by biome from latitude and noise over Natural Earth land and shelf-tinted sea;
// A = 255 on the sea, 0 on land. `width` x width / 2. Cached.
const Raster& earthAlbedo(int width = 4096);
// The night lights: one channel, 0..255. The Natural Earth populated places by population, each with a bright
// core and a scatter of towns round it (deterministic), land only. `image` (a path) replaces them with its luminance.
Raster nightLights(int width, const std::string& image = "");
// Cloud cover as the share it is under: one channel, rank-equalised so that "cover c" means the share c of the
// globe lies above 1 - c; made from noise on the sphere (no seam) with more cloud near the equator and the storm tracks.
Raster cloudCover(int width, unsigned seed);
} // namespace air

// ---- the whole Earth, from files (0.16 S7b). `python tools/fetch_geo.py earth` writes two pictures into
// assets/data/geo/earth/ (gitignored, not bundled); the engine uses them when they are there and falls back to
// the procedural look when they are not:
//   colour-8192x4096.jpg      equirectangular colour (Natural Earth I, public domain): tints the surface at orbit and
//                             region scale, fading into the procedural detail near the ground;
//   elevation-8640x4320.png   equirectangular heights, Terrarium-encoded (R * 256 + G + B / 256 - 32768 m), 0.0417 degrees:
//                             the terrain's height wherever no local DEM covers (DEM > global grid > procedural).
namespace earthdata {
// A process-wide switch (default on). Off: the files are ignored, so a test can compare with the procedural look. It is read
// when a Terrain is made and each frame by the surface shader.
bool enabled();
void enable(bool on);
bool haveHeights();                          // the elevation file is there (and decodes)
bool haveColour();                           // the colour file is there
// Metres above the sphere at (lon, lat): bilinear between the grid's cell centres, longitude wrapping; NaN when absent or
// disabled. Bathymetry is negative.
double height(double lon, double lat);
// The grid's own size and the raw value of cell (x, y), row 0 at the north (tests compare it with an independent decode).
int heightWidth();
int heightHeight();
double heightCell(int x, int y);
// The colour picture as RGBA8, 8192 x 4096 (empty when absent). Made on each call: the caller keeps what it needs.
air::Raster colourPicture();
// Tests only: 1 reads every height one cell to the east, 0 restores.
void testBreak(int what);
} // namespace earthdata

// ---- helpers shared with the tests

// The Euler rotation (degrees, Object3D::rotation) that turns an object's +z to `forward` and its +y to `up`
// as the scene sees them: what an anchor gets.
Vector3 eulerFor(Vector3 forward, Vector3 up);
// The polar ring angles of GroundOptions (radians from the centre, 0 first, pi last).
std::vector<double> groundRings(double inner, double growth);

} } // rmtn::planet
