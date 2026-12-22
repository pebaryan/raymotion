// rmtn/planet_flight.hpp -- planet:: S7 of 0.16: the flight, one camera move from orbit to the street (docs/planet.md, "S7").
//
//     planet::Waypoint orbit{ { 16.37, 48.2, 0 }, 9.0e6, 0, -90 }, street{ { 16.3715, 48.2063, 0 }, 45, 198, -3.5 };
//     planet::FlightOptions o;  o.terrain = terrain;  o.seconds = 24;
//     planet::Flight flight({ orbit, region, city, street }, o);
//     world->camera = [flight](int t) { return flight.camera(t / 719.0); };      // u in 0..1 is film time: pure in u
//
// The path (van Wijk and Nuij, "Smooth and efficient zooming and panning", 2003):
//   - A waypoint is a point on the ground that the camera looks at, the distance to it, and the direction of view. The
//     camera is always `distance` metres back along that direction, so a zoom is a move along the line of sight.
//   - Between two waypoints the point looked at travels along a great circle and the distance changes along the curve that
//     van Wijk and Nuij derive: it is the shortest path in a metric where the cost of a step is the change of the picture,
//     so the perceived speed (the pan in screen widths a second plus the zoom in nepers a second) is constant. A pure
//     zoom is exponential in the distance; a pan over a long way first backs out so that the two ends are in view together.
//     `rho` trades zoom against pan (1.414 is the paper's choice; below 1 it zooms out less, above it more).
//   - The length of each leg in that metric is the time it takes at constant perceived speed, so a list of waypoints
//     (orbit, region, city, street) gets its timing from the legs themselves and the speed carries through the joins.
//     The join is rounded by averaging the path over a short window that shrinks to nothing at the two ends.
//   - The direction of view is a quaternion slerp (shortest way, no gimbal) of the waypoints' orientations in the local
//     frame of the point looked at, so looking down from space turns smoothly to the horizon as the distance falls.
//   - The camera never sinks below the ground, nor below a roof: a clearance from the terrain (and from `obstacle`, the
//     buildings) round it is added with a smooth maximum, which is never below either term.
//   - Feel: a bank (roll) from the lateral acceleration of the path, a small shake in cloud, and a wind level from the air's
//     density and the speed (windTrack synthesises it). All pure in u.
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "planet_tiles.hpp"

namespace rmtn {
namespace planet {

// Where the camera looks, from how far, and along which direction.
struct Waypoint {
    Geo target;                  // the point looked at: lon, lat, alt = metres above the ground there (0: on it)
    double distance = 1.0e6;     // metres from the camera to it
    double heading = 0;          // the compass bearing the camera looks toward, degrees clockwise from north
    double pitch = -90;          // degrees up from the horizon: -90 looks straight down, -4 almost along the ground
    float fov = 40;              // vertical, degrees
};

struct FlightOptions {
    double rho = 1.41421356237;  // van Wijk's zoom / pan trade-off (sqrt 2); 0.3 .. 6
    double seconds = 24;         // the film time of u = 0 .. 1; only physical rates (m/s, bank, wind) read it
    double ease = 0.06;          // the share of u at each end over which the speed ramps up (smoothstep): 0 starts at full speed
    double smoothing = 0.03;     // the join-rounding window, as a share of the path's length (0: corners stay)
    std::shared_ptr<const tiles::Terrain> terrain;   // the ground for the clearance and for waypoints' heights (null: the sphere)
    std::function<double(double lon, double lat)> obstacle;   // the top of anything standing there, metres above the sphere; below -1e20 for none
    double obstacleBelow = 2500;   // metres of altitude below which `obstacle` is asked (above it the roofs are far under the camera)
    double minClearance = 1.2;   // metres above the ground at street level
    double clearanceFraction = 0.05;   // plus this share of the height above the ground, so the margin grows with altitude
    double bankGain = 1.0, maxBank = 12;   // degrees: bank = maxBank x tanh(gain x lateral acceleration / 2 g); 0 for no bank
    double bankAbove = 120000, bankFull = 20000;   // no bank above `bankAbove` metres of altitude (no air to bank in), the whole of it below `bankFull`
    double cloudBase = 1500, cloudTop = 3200, cloudCover = 0.5;   // the layer that shakes the camera (Scene::clouds' defaults)
    // For tests: 1 interpolates the distance linearly instead of along van Wijk's curve; 2 interpolates heading and pitch as
    // numbers instead of by quaternion; 3 switches the clearance off; 4 takes the bank from the whole acceleration, not
    // the lateral part; 5 flips the bank's sign; 6 lets each frame lean on the last one asked (history). 0 restores.
    int debugBreak = 0;
};

// One moment of the flight.
struct FlightState {
    Camera camera;               // the pose, with the bank, without the shake
    double u = 0;                // the film time it was asked at
    double distance = 0;         // metres to the point looked at (van Wijk's scale)
    double altitude = 0;         // of the camera above the sphere
    double ground = 0;           // the terrain (and obstacle) envelope under the camera, metres above the sphere; -1e30 above 100 km
    double agl = 0;              // altitude - ground
    double speed = 0;            // metres a second at FlightOptions::seconds
    double bank = 0;             // degrees applied (positive: right side down, into a right turn)
    double cloud = 0;            // 0..1: how much of the cloud layer the camera is in (drives the shake)
    double air = 0;              // the air's density at the camera relative to the surface (exp(-h / 8 km))
    double perceived = 0;        // van Wijk's metric speed: the same number everywhere along the flat of the path
};

class Flight {
public:
    // At least two waypoints. Waypoint heights are above the terrain's ground, which is sampled once here.
    explicit Flight(std::vector<Waypoint> keys, FlightOptions options = {});

    // The pose and the numbers at film time u (0..1, clamped). A pure function of u and the construction arguments.
    FlightState at(double u) const;
    Camera camera(double u) const { return at(u).camera; }
    // The camera without the clearance and the bank: the path as the maths gives it (u is the film time).
    Camera ideal(double u) const;
    // The legs' lengths in van Wijk's metric and their sum: the time each takes at constant perceived speed.
    const std::vector<double>& legs() const { return legs_; }
    double length() const { return total_; }
    // The film time u at which waypoint `i` is reached (the ease is accounted for).
    double keyTime(int i) const;
    // The share of the path (0..1) that film time u has covered: speed ramps over `ease`, constant between.
    double pathFraction(double u) const;
    const std::vector<Waypoint>& keys() const { return keys_; }
    const FlightOptions& options() const { return options_; }

private:
    struct Impl;
    std::shared_ptr<const Impl> impl_;
    std::vector<Waypoint> keys_;
    FlightOptions options_;
    std::vector<double> legs_, cumulative_;
    mutable DVec3 history_;       // only debugBreak 6 reads it
    double total_ = 0;
};

// A camera that goes from one waypoint to another: a pure function of u (0..1).
Camera flyTo(const Waypoint& from, const Waypoint& to, double u, const FlightOptions& options = {});

// Van Wijk and Nuij's curve for one leg: the fraction of the pan done and the scale (width) at path length s, 0 <= s <= S.
// `d` is the pan distance and w0, w1 the widths at the ends (same units); rho as above.
struct Leg {
    double length = 0;           // S
    double pan(double s) const;  // 0..1
    double width(double s) const;
    double d = 0, w0 = 1, w1 = 1, rho = 1.41421356237;
    double r0 = 0, r1 = 0;
    bool zoomOnly = false;
};
Leg makeLeg(double d, double w0, double w1, double rho);

// ---- the space-to-street journey: waypoints for a place

struct JourneyOptions {
    double startDistance = 1.6e7;      // metres from the camera to the point looked at at the start: the whole globe in frame at 40 degrees
    double offsetLon = -18, offsetLat = -8;   // where the start looks, relative to the place, so the first part of the move is a pan too
    double heading = -1000;            // the street's compass bearing, degrees; below -360: the place's own (Vienna 198) or 200
    double startHeading = -1000;       // the compass bearing the camera looks toward from orbit and over the region; below -360: 0, north up (the picture does not turn there)
    double cityHeading = -1000;        // the bearing at the city waypoint (9 km); below -360: the start heading, so the turn to the street's bearing happens in the last two legs (city to block, block to street)
    double eye = 1.8;                  // metres: the camera's height above the ground at the end
    double ahead = 30;                 // metres from the camera to the point looked at at the end
    double regionDistance = 6.0e5, cityDistance = 9000, blockDistance = 420;   // the legs between
    float fov = 40;
    bool bundled = true;               // use the data shipped in assets/data/geo when the place is covered
};
struct Journey {
    std::string name;                  // as found ("Vienna"), or "lon, lat"
    double lon = 0, lat = 0;           // the place
    Geo street;                        // where the camera ends (lon, lat; alt = eye height above the ground)
    double heading = 0;                // the street's bearing at the end
    std::string archive, dem;          // the bundled vector tiles and DEM folder that cover the place ("" none), absolute paths
    bool covered = false;              // the place is inside the data
    std::vector<Waypoint> keys;        // orbit, region, city, block, street
};
// The journey for a place named in the bundled Natural Earth 1:50m populated places (case-insensitive; "Wien" for Vienna) or at
// (lon, lat) if `place` is empty. Throws std::runtime_error when the name is not found. Pure.
Journey spaceToStreet(const std::string& place, double lon, double lat, const JourneyOptions& options = {});
// The cloud seed (1..24) whose far cloud shell is thinnest within a few hundred km of (lon, lat) at this cover, so the descent
// is not into a solid white sheet (cover is a share of the whole globe; some places sit in the cloudy part of every seed). Pure, cached.
unsigned clearCloudSeed(double lon, double lat, double cover);

// ---- feel

// Cloud density at an altitude: a smooth bump over [base, top] times the cover (0..1).
double cloudDensity(double altitude, double base, double top, double cover);
// The camera shaken by `amount` (0..1) at film time `seconds`: a deterministic noise of angles (degrees) and metres, so a pure
// function of its arguments. `amount` 1 is about 0.35 degrees at its largest.
Camera shake(const Camera& c, double seconds, double amount, unsigned seed = 1);
// The wind level, 0..1: the air's relative density times how fast the camera moves through it (tanh of speed / 250 m/s).
double windLevel(double air, double speed);
// Mono samples (-1..1) of the wind of a flight, `seconds` long: filtered noise whose level and brightness follow windLevel.
std::vector<float> windTrack(const Flight& flight, int rate = 44100);
// Writes it as a mono 16-bit WAV. Returns false if the file cannot be written.
bool writeWind(const Flight& flight, const std::string& path, int rate = 44100);

// One frame of a flight as a film wants it: the flight's pose with a shake in cloud (`shakeAmount` times how deep in the layer the
// camera is; 0 for none) and the strength of the speed lines (0..1: the wind level to the power 1.3, times `lines`).
struct FlightShot {
    Camera camera;
    FlightState state;
    double lines = 0;
    double wind = 0;                   // windLevel
};
FlightShot shoot(const Flight& flight, double u, double shakeAmount = 1, double lines = 1);

// Speed lines: thin streaks that radiate from the middle of `viewport`, more and longer with `amount` (0..1), re-drawn every other frame
// from a hash of the frame and the line, so a frame is the same alone or in a sequence. Needs a window.
void drawSpeedLines(const Ctx& c, Rectangle viewport, double amount, int frame);
// Puts them over the picture of `scene` (after anything the scene's overlay already draws).
void addSpeedLines(g3d::Scene& scene, double amount);

// ---- a chase camera over terrain

struct ChaseOptions {
    double agl = 300;            // metres above the ground the aircraft flies
    double behind = 60, above = 14;   // the chase camera sits this far behind and above it
    double lookAhead = 40;       // and looks at the point this far ahead of the aircraft (0: along its heading)
    bool cockpit = false;        // the camera is at the aircraft's nose, looking along it
    double maxBank = 25;         // degrees, from the track's curvature at `speed`
    double speed = 70;           // m/s, for the bank
    float fov = 55;
};
struct ChaseShot {
    Placement aircraft;          // for World::place: heading, pitch (nose up), roll
    Camera camera;
    double ground = 0;           // terrain under the aircraft, metres above the sphere
};
// The aircraft at fraction u (0..1) of a track (lon, lat points, joined by a smooth curve at constant ground speed), `agl`
// metres above the terrain (with the same envelope as the flight's clearance), and the camera that follows it. Pure in u.
ChaseShot chase(const std::vector<Geo>& track, double u, const std::shared_ptr<const tiles::Terrain>& terrain, const ChaseOptions& options = {});

} } // rmtn::planet
