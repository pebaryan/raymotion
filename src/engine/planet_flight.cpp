// planet_flight.cpp -- planet:: S7 of 0.16: the flight. Van Wijk and Nuij's zoom-and-pan curve between waypoints that look at a
// point on the ground, a quaternion orientation, clearance from the terrain and the roofs, bank, shake and wind. No GL here.
// See include/rmtn/planet_flight.hpp and docs/planet.md ("S7").
#include "rmtn/planet_flight.hpp"
#include "rmtn/synth.hpp"
#include "rmtn/geo.hpp"
#include "rmtn/media.hpp"
#include "rmtn/planet_street.hpp"
#include "rmtn/draw.hpp"
#include <rlgl.h>
#include <algorithm>
#include <cmath>
#include <array>
#include <filesystem>
#include <map>
#include <stdexcept>

namespace rmtn {
namespace planet {

namespace {
constexpr double DEG = kPi / 180, RAD = 180 / kPi;
constexpr double kG = 9.81;
double sq(double x) { return x * x; }
double smooth01(double a, double b, double x) { const double t = std::clamp((x - a) / (b - a), 0.0, 1.0); return t * t * (3 - 2 * t); }
double lerp(double a, double b, double t) { return a + (b - a) * t; }

// ---------------------------------------------------------------- quaternions (w, x, y, z), unit
struct Quat { double w = 1, x = 0, y = 0, z = 0; };
double dotq(const Quat& a, const Quat& b) { return a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z; }
Quat normq(Quat q) { const double l = std::sqrt(dotq(q, q)); if (l < 1e-300) return {}; return { q.w / l, q.x / l, q.y / l, q.z / l }; }
// The unit quaternion of the rotation matrix whose columns are a, b, c (a right-handed orthonormal frame).
Quat fromColumns(const DVec3& a, const DVec3& b, const DVec3& c) {
    const double m00 = a.x, m10 = a.y, m20 = a.z, m01 = b.x, m11 = b.y, m21 = b.z, m02 = c.x, m12 = c.y, m22 = c.z;
    const double tr = m00 + m11 + m22;
    Quat q;
    if (tr > 0) { const double s = std::sqrt(tr + 1) * 2; q = { 0.25 * s, (m21 - m12) / s, (m02 - m20) / s, (m10 - m01) / s }; }
    else if (m00 > m11 && m00 > m22) { const double s = std::sqrt(1 + m00 - m11 - m22) * 2; q = { (m21 - m12) / s, 0.25 * s, (m01 + m10) / s, (m02 + m20) / s }; }
    else if (m11 > m22) { const double s = std::sqrt(1 + m11 - m00 - m22) * 2; q = { (m02 - m20) / s, (m01 + m10) / s, 0.25 * s, (m12 + m21) / s }; }
    else { const double s = std::sqrt(1 + m22 - m00 - m11) * 2; q = { (m10 - m01) / s, (m02 + m20) / s, (m12 + m21) / s, 0.25 * s }; }
    return normq(q);
}
// The columns of the rotation matrix of q.
void toColumns(const Quat& q, DVec3& a, DVec3& b, DVec3& c) {
    const double w = q.w, x = q.x, y = q.y, z = q.z;
    a = { 1 - 2 * (y * y + z * z), 2 * (x * y + w * z), 2 * (x * z - w * y) };
    b = { 2 * (x * y - w * z), 1 - 2 * (x * x + z * z), 2 * (y * z + w * x) };
    c = { 2 * (x * z + w * y), 2 * (y * z - w * x), 1 - 2 * (x * x + y * y) };
}
// The shortest way from a to b (the sign of b is flipped when that is shorter).
Quat slerp(const Quat& a, Quat b, double t) {
    double d = dotq(a, b);
    if (d < 0) { b = { -b.w, -b.x, -b.y, -b.z }; d = -d; }
    if (d > 1 - 1e-9) return normq({ lerp(a.w, b.w, t), lerp(a.x, b.x, t), lerp(a.y, b.y, t), lerp(a.z, b.z, t) });
    const double th = std::acos(std::min(d, 1.0)), s = std::sin(th), ka = std::sin((1 - t) * th) / s, kb = std::sin(t * th) / s;
    return { ka * a.w + kb * b.w, ka * a.x + kb * b.x, ka * a.y + kb * b.y, ka * a.z + kb * b.z };
}

// The camera's frame in the local east-north-up axes: forward along `heading` (clockwise from north), `pitch` up from the horizon,
// up as pose() gives it. Columns (right, up, back).
Quat orientation(double heading, double pitch) {
    const double h = heading * DEG, p = pitch * DEG;
    const DVec3 level{ std::sin(h), std::cos(h), 0 };
    const DVec3 fwd = level * std::cos(p) + DVec3{ 0, 0, 1 } * std::sin(p);
    const DVec3 up = DVec3{ 0, 0, 1 } * std::cos(p) - level * std::sin(p);
    return fromColumns(cross(fwd, up), up, -fwd);
}

DVec3 unitOf(double lon, double lat) { return enu({ lon, lat, 0 }).up; }
void lonLatOf(const DVec3& n, double& lon, double& lat) { lon = std::atan2(n.y, n.x) * RAD; lat = std::atan2(n.z, std::hypot(n.x, n.y)) * RAD; }

// Rotates v about the unit axis a by `deg` degrees.
DVec3 rotate(const DVec3& v, const DVec3& a, double deg) {
    const double c = std::cos(deg * DEG), s = std::sin(deg * DEG);
    return v * c + cross(a, v) * s + a * (dot(a, v) * (1 - c));
}
} // namespace

// ---------------------------------------------------------------- van Wijk and Nuij's curve
Leg makeLeg(double d, double w0, double w1, double rho) {
    Leg l;
    l.d = d; l.w0 = std::max(w0, 1e-12); l.w1 = std::max(w1, 1e-12); l.rho = rho;
    if (d <= 1e-9 * std::max(l.w0, l.w1)) {                 // no pan: a pure zoom, exponential in the width
        l.zoomOnly = true;
        l.length = std::fabs(std::log(l.w1 / l.w0)) / rho;
        return l;
    }
    const double r2 = rho * rho, r4 = r2 * r2;
    auto b = [&](int i) { return (l.w1 * l.w1 - l.w0 * l.w0 + (i == 0 ? 1.0 : -1.0) * r4 * d * d) / (2 * (i == 0 ? l.w0 : l.w1) * r2 * d); };
    auto r = [&](double bi) { return -std::asinh(bi); };   // ln(-b + sqrt(b^2 + 1)), without the cancellation for large b
    l.r0 = r(b(0)); l.r1 = r(b(1));
    l.length = (l.r1 - l.r0) / rho;
    return l;
}
double Leg::pan(double s) const {
    if (zoomOnly || d <= 0) return 0;
    s = std::clamp(s, 0.0, length);
    const double u = (w0 / (rho * rho)) * (std::cosh(r0) * std::tanh(rho * s + r0) - std::sinh(r0));
    return std::clamp(u / d, 0.0, 1.0);
}
double Leg::width(double s) const {
    s = std::clamp(s, 0.0, length);
    if (zoomOnly) return w0 * std::exp((w1 < w0 ? -1.0 : 1.0) * rho * s);
    return w0 * std::cosh(r0) / std::cosh(rho * s + r0);
}

// ---------------------------------------------------------------- the flight
namespace {
// What a point of the path is before the camera is made from it.
struct Raw {
    DVec3 n;                   // the unit vector of the point looked at
    double th = 0;             // its height above the sphere
    double lnD = 0;            // ln of the distance to it
    Quat q;                    // the orientation in the east-north-up axes there
    double fov = 40;
};
struct KeyData { DVec3 n; double th = 0; double lnD = 0; Quat q; double fov = 40; double heading = 0, pitch = 0, distance = 0; };
} // namespace

struct Flight::Impl {
    std::vector<KeyData> k;
    std::vector<Leg> leg;
    std::vector<double> cum, span;     // the legs' start and length in the flight's metric (span >= the curve's own length)
    double total = 0;
    FlightOptions o;

    Raw rawAt(double sigma) const {
        sigma = std::clamp(sigma, 0.0, total);
        size_t i = 0;
        while (i + 1 < leg.size() && sigma > cum[i + 1]) i++;
        const KeyData& a = k[i];
        const KeyData& b = k[i + 1];
        const Leg& L = leg[i];
        const double len = span[i], s = sigma - cum[i], xi = len > 0 ? std::clamp(s / len, 0.0, 1.0) : 0.0, sv = xi * L.length;
        double f, lnD;
        if (o.debugBreak == 1) { f = xi; lnD = std::log(lerp(a.distance, b.distance, xi)); }       // the distance linear in time: the defect
        else { f = L.pan(sv); lnD = std::log(L.width(sv)); }
        Raw r;
        const double cosO = std::clamp(dot(a.n, b.n), -1.0, 1.0), om = std::acos(cosO);
        if (om < 1e-9) r.n = a.n;
        else r.n = normalize(a.n * (std::sin((1 - f) * om) / std::sin(om)) + b.n * (std::sin(f * om) / std::sin(om)));
        r.th = lerp(a.th, b.th, f);
        r.lnD = lnD;
        r.fov = lerp(a.fov, b.fov, xi);
        if (o.debugBreak == 2) r.q = orientation(lerp(a.heading, b.heading, xi), lerp(a.pitch, b.pitch, xi));   // Euler: heading and pitch as numbers
        else r.q = slerp(a.q, b.q, xi);
        return r;
    }
    // The path rounded at the joins: a weighted average over a window that narrows to nothing at the ends.
    Raw smoothAt(double sigma) const {
        const double room = std::min(sigma, total - sigma), half = std::min(o.smoothing * total, room);
        if (half <= 0) return rawAt(sigma);
        // A raised-cosine (Hann) kernel on 33 taps. A kink in the legs (the orientation's rate changes at a waypoint) is spread over
        // the window as 33 small ones, so the acceleration the bank reads is smooth to a fraction of a degree.
        constexpr int taps = 33;
        const Raw mid = rawAt(sigma);
        Raw out;
        DVec3 n; Quat q{ 0, 0, 0, 0 };
        double wsum = 0, th = 0, lnD = 0, fov = 0;
        for (int j = 0; j < taps; j++) {
            const double x = (2.0 * j / (taps - 1)) - 1.0, w = 0.5 * (1 + std::cos(kPi * x));
            if (w <= 0) continue;
            const Raw r = j == taps / 2 ? mid : rawAt(sigma + x * half);
            n = n + r.n * w; th += r.th * w; lnD += r.lnD * w; fov += r.fov * w; wsum += w;
            const double sg = dotq(r.q, mid.q) < 0 ? -1.0 : 1.0;
            q = { q.w + sg * r.q.w * w, q.x + sg * r.q.x * w, q.y + sg * r.q.y * w, q.z + sg * r.q.z * w };
        }
        out.n = normalize(n); out.th = th / wsum; out.lnD = lnD / wsum; out.fov = fov / wsum; out.q = normq(q);
        return out;
    }
    Camera cameraOf(const Raw& r) const {
        double lon, lat;
        lonLatOf(r.n, lon, lat);
        const Frame f = enu({ lon, lat, 0 });
        DVec3 right, up, back;
        toColumns(r.q, right, up, back);
        auto world = [&](const DVec3& v) { return f.east * v.x + f.north * v.y + f.up * v.z; };
        Camera c;
        c.forward = normalize(-world(back));
        c.up = normalize(world(up));
        c.position = r.n * (radius + r.th) - c.forward * std::exp(r.lnD);
        c.fov = (float)r.fov;
        return c;
    }
};

namespace {
// The ground and what stands on it at (lon, lat), metres above the sphere.
double groundAt(const FlightOptions& o, double lon, double lat, double res, bool obstacles = true) {
    double g = o.terrain ? o.terrain->height(lon, lat, res) : 0.0;
    if (obstacles && o.obstacle) g = std::max(g, o.obstacle(lon, lat));
    return g;
}
// The envelope round a point: the smooth maximum of the ground on a ring of `r` metres and at the centre (never below the maximum).
double envelope(const FlightOptions& o, double lon, double lat, double r, double temperature, double res, bool obstacles = true) {
    double g[9];
    g[0] = groundAt(o, lon, lat, res, obstacles);
    int count = 1;
    if (r > 0.5) {
        const double dlat = r / radius * RAD, dlon = r / (radius * std::max(std::cos(lat * DEG), 1e-6)) * RAD;
        for (int i = 0; i < 8; i++) {
            const double a = i * kPi / 4;
            g[count++] = groundAt(o, lon + dlon * std::sin(a), lat + dlat * std::cos(a), res, obstacles);
        }
    }
    double m = g[0];
    for (int i = 1; i < count; i++) m = std::max(m, g[i]);
    double sum = 0;
    for (int i = 0; i < count; i++) sum += std::exp((g[i] - m) / temperature);
    return m + temperature * std::log(sum);
}
} // namespace

Flight::Flight(std::vector<Waypoint> keys, FlightOptions options) : keys_(std::move(keys)), options_(std::move(options)) {
    if (keys_.size() < 2) throw std::invalid_argument("a flight needs at least two waypoints");
    if (!(options_.rho > 0.05 && options_.rho < 20)) throw std::invalid_argument("rho must be between 0.05 and 20");
    auto impl = std::make_shared<Impl>();
    impl->o = options_;
    for (const Waypoint& w : keys_) {
        if (!(w.distance > 0) || !std::isfinite(w.distance)) throw std::invalid_argument("a waypoint's distance must be positive");
        KeyData d;
        d.n = unitOf(w.target.lon, w.target.lat);
        const double ground = options_.terrain ? options_.terrain->height(w.target.lon, w.target.lat, std::clamp(w.distance * 0.01, 2.0, 5000.0)) : 0.0;
        d.th = ground + w.target.alt;
        d.distance = w.distance;
        d.lnD = std::log(w.distance);
        d.heading = w.heading; d.pitch = w.pitch; d.fov = w.fov;
        d.q = orientation(w.heading, w.pitch);
        impl->k.push_back(d);
    }
    impl->cum.push_back(0);
    for (size_t i = 0; i + 1 < impl->k.size(); i++) {
        const double om = std::acos(std::clamp(dot(impl->k[i].n, impl->k[i + 1].n), -1.0, 1.0));
        const Leg L = makeLeg(om * radius, impl->k[i].distance, impl->k[i + 1].distance, options_.rho);
        // A leg that mostly turns (little zoom or pan) still takes time: turning the view by theta is as much change of picture as
        // panning theta / fov screen widths, which costs rho x that in the metric.
        const double theta = 2 * std::acos(std::min(1.0, std::fabs(dotq(impl->k[i].q, impl->k[i + 1].q)))), fovRad = 0.5 * (impl->k[i].fov + impl->k[i + 1].fov) * DEG;
        const double len = std::max(L.length, options_.rho * theta / fovRad);
        impl->leg.push_back(L);
        impl->span.push_back(len);
        impl->cum.push_back(impl->cum.back() + len);
        legs_.push_back(len);
    }
    impl->total = impl->cum.back();
    total_ = impl->total;
    cumulative_ = impl->cum;
    impl_ = impl;
}

double Flight::pathFraction(double u) const {
    u = std::clamp(u, 0.0, 1.0);
    const double e = std::clamp(options_.ease, 0.0, 0.49);
    if (e <= 0) return u;
    const double vmax = 1 / (1 - e);
    auto ramp = [&](double x) { return vmax * e * (x * x * x - 0.5 * x * x * x * x); };   // the integral of a smoothstep over x = t / e
    if (u < e) return ramp(u / e);
    if (u > 1 - e) return 1 - ramp((1 - u) / e);
    return vmax * (0.5 * e + (u - e));
}

double Flight::keyTime(int i) const {
    i = std::clamp(i, 0, (int)keys_.size() - 1);
    const double target = total_ > 0 ? cumulative_[(size_t)i] / total_ : 0.0;
    double lo = 0, hi = 1;
    for (int it = 0; it < 60; it++) { const double mid = 0.5 * (lo + hi); if (pathFraction(mid) < target) lo = mid; else hi = mid; }
    return 0.5 * (lo + hi);
}

Camera Flight::ideal(double u) const { return impl_->cameraOf(impl_->smoothAt(pathFraction(u) * total_)); }

FlightState Flight::at(double u) const {
    const Impl& I = *impl_;
    const FlightOptions& o = options_;
    u = std::clamp(u, 0.0, 1.0);
    const double sigma = pathFraction(u) * total_;
    const Raw raw = I.smoothAt(sigma);
    Camera cam = I.cameraOf(raw);
    FlightState st;
    st.u = u;
    st.distance = std::exp(raw.lnD);

    // The motion of the ideal path: velocity and acceleration from three samples a few hundredths of a second apart.
    const double dt = 0.05, du = std::min(dt / std::max(o.seconds, 1e-3), 0.25);
    const double uc = std::clamp(u, du, 1 - du);
    const DVec3 pm = I.cameraOf(I.smoothAt(pathFraction(uc - du) * total_)).position, p0 = I.cameraOf(I.smoothAt(pathFraction(uc) * total_)).position,
                pp = I.cameraOf(I.smoothAt(pathFraction(uc + du) * total_)).position;
    const DVec3 vel = (pp - pm) * (1 / (2 * dt)), acc = (pp - p0 * 2 + pm) * (1 / (dt * dt));
    st.speed = planet::length(vel);
    st.perceived = total_ * (pathFraction(std::min(u + 0.001, 1.0)) - pathFraction(std::max(u - 0.001, 0.0))) / (std::min(u + 0.001, 1.0) - std::max(u - 0.001, 0.0)) / std::max(o.seconds, 1e-3);

    // The ground: terrain and roofs under the camera, and the clearance as a smooth maximum that is never below either term.
    Geo g = toGeo(cam.position);
    st.ground = -1e30;
    if ((o.terrain || o.obstacle) && o.debugBreak != 3 && g.alt < 100000) {
        const double res0 = std::clamp(std::max(g.alt, 0.0) * 0.02, 2.0, 3000.0);
        const bool obs = g.alt < o.obstacleBelow;
        const double g0 = groundAt(o, g.lon, g.lat, res0, obs);
        const double a = std::max(g.alt - g0, 0.0);
        const double ground = envelope(o, g.lon, g.lat, std::clamp(0.6 * a, 0.0, 250.0), 0.05 + 0.02 * a, res0, obs);
        double need = ground + o.minClearance + o.clearanceFraction * a;
        if (o.obstacle && o.debugBreak != 7 && g.alt < 3 * o.obstacleBelow) {
            // Roofs make the ground a field of cliffs: where the camera's path crosses a footprint the need for clearance steps by the building's
            // height in one frame, and the camera jumped. The need is therefore taken over a window of the film's own time: the highest need within
            // `reach` seconds either side (so the camera starts to rise before the roof and stays over it after), then averaged over a narrower
            // window with a Hann weight so that it is continuous. The narrower window lies inside the wider, so the result is never below the need
            // at this moment. All of it is a function of u: nothing carries from frame to frame.
            const double frame = 1.0 / (30.0 * std::max(o.seconds, 1e-3)), reach = 10 * frame, blur = 14;
            auto needAt = [&](double uu) {
                const Camera c = I.cameraOf(I.smoothAt(pathFraction(std::clamp(uu, 0.0, 1.0)) * total_));
                const Geo q = toGeo(c.position);
                if (q.alt >= 3 * o.obstacleBelow) return -1e30;
                const double r0 = std::clamp(std::max(q.alt, 0.0) * 0.02, 2.0, 3000.0);
                const bool ob = q.alt < o.obstacleBelow;
                const double gt = groundAt(o, q.lon, q.lat, r0, false);                  // the radius and the clearance share follow the height above the terrain, which has no cliffs
                const double aa = std::max(q.alt - gt, 0.0);
                const double gr = envelope(o, q.lon, q.lat, std::clamp(0.6 * aa, 0.0, 250.0), 0.05 + 0.02 * aa, r0, ob);
                return gr + o.minClearance + o.clearanceFraction * aa;
            };
            const int W = (int)std::lround(reach / frame), B = (int)blur;
            std::vector<double> n((size_t)(2 * (W + B) + 1));
            for (int i = -(W + B); i <= W + B; i++) n[(size_t)(i + W + B)] = needAt(u + i * frame);
            double sum = 0, wsum = 0;
            for (int j = -B; j <= B; j++) {
                double m = -1e30;
                for (int i = -W; i <= W; i++) m = std::max(m, n[(size_t)(j + i + W + B)]);
                const double w = 0.5 * (1 + std::cos(kPi * j / (B + 1)));
                sum += w * m; wsum += w;
            }
            need = sum / wsum;
        }
        const double k = 0.2 + 0.01 * a;
        const double alt = 0.5 * (g.alt + need + std::sqrt(sq(g.alt - need) + k * k));
        if (alt > g.alt) cam.position = cam.position + enu({ g.lon, g.lat, 0 }).up * (alt - g.alt);
        g.alt = std::max(alt, g.alt);
        st.ground = ground;
    }
    st.altitude = g.alt;
    st.agl = st.ground > -1e29 ? g.alt - st.ground : g.alt;
    st.air = std::exp(-std::max(g.alt, 0.0) / air::kRayleighHeight);
    st.cloud = cloudDensity(g.alt, o.cloudBase, o.cloudTop, o.cloudCover);

    // Bank, from the lateral acceleration (to the left of the horizontal motion), normalised by gravity or by the scale of the view,
    // whichever is greater, so a fast move near the ground and a slow one agree on what "sharp" is. No bank where there is no air.
    const DVec3 up = normalize(p0);
    const DVec3 vh = vel - up * dot(vel, up);
    double bank = 0;
    if (o.debugBreak == 4) {
        bank = o.maxBank * std::tanh(o.bankGain * planet::length(acc) / (2 * kG));          // the whole acceleration: banks on a straight run too
    } else if (planet::length(vh) > 1e-6) {
        const double aLat = dot(acc, cross(up, normalize(vh))), aRef = std::sqrt(kG * kG + sq(0.5 * st.speed * st.speed / st.distance));
        bank = -o.maxBank * std::tanh(o.bankGain * aLat / aRef);
    }
    bank *= smooth01(o.bankAbove, o.bankFull, g.alt) * (o.debugBreak == 5 ? -1.0 : 1.0);
    st.bank = bank;
    if (std::fabs(bank) > 0) cam.up = normalize(rotate(cam.up, cam.forward, bank));      // positive bank: the right side down (the up vector leans right)
    if (o.debugBreak == 6) { if (history_.x != 0 || history_.y != 0 || history_.z != 0) cam.position = cam.position * 0.9 + history_ * 0.1; history_ = cam.position; }
    st.camera = cam;
    return st;
}

Camera flyTo(const Waypoint& from, const Waypoint& to, double u, const FlightOptions& options) {
    return Flight({ from, to }, options).camera(u);
}

// ---------------------------------------------------------------- the journey for a place
namespace {
Geo offsetBy(double lon, double lat, double heading, double metres) {
    const double h = heading * DEG;
    return { lon + metres * std::sin(h) / (radius * std::cos(lat * DEG)) * RAD, lat + metres * std::cos(h) / radius * RAD, 0 };
}
std::string lower(std::string s) { for (char& c : s) c = (char)std::tolower((unsigned char)c); return s; }
} // namespace

// The cloud seed (of 1..24) whose far cover is thinnest round (lon, lat), so the descent is not into a solid white sheet. The
// pattern is a function of the seed alone, so this is pure; the rasters are made small and the answer is cached.
unsigned clearCloudSeed(double lon, double lat, double cover) {
    static std::map<std::array<long long, 3>, unsigned> cache;
    const std::array<long long, 3> key{std::llround(lon * 100), std::llround(lat * 100), std::llround(cover * 1000)};
    if (auto it = cache.find(key); it != cache.end()) return it->second;
    unsigned best = 1;
    double bestScore = 1e9;
    const double edge = 1.0 - cover;
    for (unsigned seed = 1; seed <= 24; seed++) {
        const air::Raster r = air::cloudCover(512, seed);
        double sum = 0;
        int n = 0;
        for (int y = 0; y < r.height; y++) {
            const double la = 90 - (y + 0.5) / r.height * 180;
            if (std::fabs(la - lat) > 4) continue;
            for (int x = 0; x < r.width; x++) {
                double dl = (x + 0.5) / r.width * 360 - 180 - lon;
                dl = std::fmod(dl + 540, 360) - 180;
                if (std::fabs(dl * std::cos(lat * 3.14159265 / 180)) > 6) continue;
                const double c = r.px[(size_t)y * r.width + x] / 255.0, t = std::clamp((c - (edge - 0.06)) / 0.26, 0.0, 1.0);
                sum += t * t * (3 - 2 * t);
                n++;
            }
        }
        const double score = n ? sum / n : 1;
        if (score < bestScore) { bestScore = score; best = seed; }
    }
    return cache[key] = best;
}

Journey spaceToStreet(const std::string& place, double lon, double lat, const JourneyOptions& o) {
    Journey j;
    if (!place.empty()) {
        std::string key = place;
        if (lower(place) == "wien") key = "Vienna";
        const geo::Feature* f = geo::cities(geo::Detail::M50).find(key);
        if (!f) throw std::runtime_error("space to street: no place named \"" + place + "\" in the bundled Natural Earth 1:50m populated places (try its English name, or give lon and lat)");
        const geo::LonLat p = f->labelPoint();
        j.name = f->name();
        j.lon = p.lon; j.lat = p.lat;
    } else {
        j.lon = lon; j.lat = lat;
        char b[64];
        std::snprintf(b, sizeof b, "%.4f, %.4f", lon, lat);
        j.name = b;
    }
    if (!(std::fabs(j.lat) <= 89.9) || !std::isfinite(j.lon)) throw std::runtime_error("space to street: latitude must be within 89.9 degrees");
    j.street = { j.lon, j.lat, o.eye };
    j.heading = o.heading > -360 ? o.heading : 200.0;
    // The bundled sample: Kaerntner Strasse in Vienna, the view the street layer was made to look along.
    if (o.bundled) {
        const std::string archive = media::resolve("data/geo/vienna/vienna.pmtiles"), dem = std::filesystem::path(archive).parent_path().string() + "/dem";
        std::error_code ec;
        if (std::filesystem::is_regular_file(archive, ec) && std::filesystem::is_directory(dem, ec)) {
            const auto a = geo::vt::openArchive(archive);
            const geo::Bounds b = street::dataBounds(*a, a->info().maxZoom);
            if (j.lon > b.west && j.lon < b.east && j.lat > b.south && j.lat < b.north) {
                j.archive = archive; j.dem = dem; j.covered = true;
                if (o.heading <= -360) { j.street = { 16.37130, 48.20600, o.eye }; j.heading = 198; }
            }
        }
    }
    const Geo look = offsetBy(j.street.lon, j.street.lat, j.heading, o.ahead);
    const double endPitch = -std::asin(std::clamp(o.eye / o.ahead, 0.0, 0.9)) * RAD;
    const double startHeading = o.startHeading > -360 ? o.startHeading : 0.0;          // north up through orbit and region: no turn of the picture until the city
    Waypoint orbit{ { j.lon + o.offsetLon, std::clamp(j.lat + o.offsetLat, -85.0, 85.0), 0 }, o.startDistance, startHeading, -90, o.fov };
    Waypoint region{ { j.lon, j.lat, 0 }, o.regionDistance, startHeading, -90, o.fov };
    const double cityHeading = o.cityHeading > -360 ? o.cityHeading : startHeading + 0.55 * (j.heading - 10 - startHeading);   // the turn to the street bearing starts in the city leg: just over half of it here, the rest over block and end
    Waypoint city{ { look.lon, look.lat, 0 }, o.cityDistance, cityHeading, -62, o.fov };
    Waypoint block{ { look.lon, look.lat, 0 }, o.blockDistance, cityHeading + 0.6 * (j.heading - 10 - cityHeading), -17, o.fov };   // the turn is spread over the three last legs
    Waypoint end{ { look.lon, look.lat, 0 }, o.ahead, j.heading, endPitch, o.fov };
    j.keys = { orbit, region, city, block, end };
    return j;
}

// ---------------------------------------------------------------- feel
double cloudDensity(double altitude, double base, double top, double cover) {
    const double edge = std::max(0.15 * (top - base), 50.0);
    return std::clamp(cover, 0.0, 1.0) * smooth01(base - edge, base + edge, altitude) * (1 - smooth01(top - edge, top + edge, altitude));
}

namespace {
uint32_t hash32(uint32_t x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16; return x; }
double noise1(double t, uint32_t seed) {            // smooth value noise in -1..1
    const double f = std::floor(t), x = t - f;
    const uint32_t i = (uint32_t)(int64_t)f;
    auto v = [&](uint32_t k) { return (hash32(seed * 2654435761u + k * 40503u) >> 8) * (1.0 / 8388608.0) - 1.0; };
    const double s = x * x * (3 - 2 * x);
    return lerp(v(i), v(i + 1), s);
}
} // namespace

Camera shake(const Camera& c, double seconds, double amount, unsigned seed) {
    if (amount <= 0) return c;
    auto n = [&](double hz, uint32_t salt) { return 0.6 * noise1(seconds * hz, seed * 7919u + salt) + 0.4 * noise1(seconds * hz * 2.7 + 11.0, seed * 7919u + salt + 101u); };
    const DVec3 right = normalize(cross(c.forward, c.up));
    Camera r = c;
    const double yaw = n(4.1, 1) * 0.30 * amount, pitch = n(5.3, 2) * 0.22 * amount, roll = n(3.3, 3) * 0.35 * amount;
    DVec3 f = rotate(c.forward, c.up, yaw);
    DVec3 u = rotate(c.up, c.up, yaw);
    const DVec3 rt = normalize(cross(f, u));
    f = rotate(f, rt, pitch); u = rotate(u, rt, pitch);
    u = rotate(u, f, roll);
    (void)right;
    r.forward = normalize(f); r.up = normalize(u - r.forward * dot(u, r.forward));
    return r;
}

double windLevel(double air, double speed) { return std::clamp(air, 0.0, 1.0) * std::tanh(std::max(speed, 0.0) / 250.0); }

std::vector<float> windTrack(const Flight& flight, int rate) {
    const double seconds = flight.options().seconds;
    const size_t n = (size_t)(seconds * rate);
    std::vector<float> out(n, 0.f);
    if (n == 0) return out;
    // The level at 50 Hz from the ideal path (no terrain needed: the altitude and the speed of the camera).
    const int steps = std::max(2, (int)(seconds * 50));
    std::vector<double> level((size_t)steps + 1);
    const double dt = 0.04, du = dt / seconds;
    for (int i = 0; i <= steps; i++) {
        const double u = (double)i / steps, uc = std::clamp(u, du, 1 - du);
        const DVec3 a = flight.ideal(uc - du).position, b = flight.ideal(uc + du).position;
        const double speed = length(b - a) / (2 * dt), alt = toGeo(flight.ideal(u).position).alt;
        level[(size_t)i] = windLevel(std::exp(-std::max(alt, 0.0) / air::kRayleighHeight), speed);
    }
    uint32_t rng = 0x9e3779b9u;
    auto white = [&]() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return (double)(int32_t)rng * (1.0 / 2147483648.0); };
    double lp1 = 0, lp2 = 0, rumble = 0;
    for (size_t i = 0; i < n; i++) {
        const double pos = (double)i / (double)n * steps;
        const size_t k = std::min((size_t)pos, (size_t)steps - 1);
        const double lv = lerp(level[k], level[k + 1], pos - k);
        const double gust = 1.0 + 0.22 * noise1((double)i / rate * 0.7, 5) + 0.10 * noise1((double)i / rate * 2.3, 6);
        const double fc = 220 + 3800 * std::pow(lv, 0.8);                 // brighter as it blows harder
        const double a = 1 - std::exp(-TAU * fc / rate);
        const double w = white();
        lp1 += a * (w - lp1); lp2 += a * (lp1 - lp2);                       // two poles: a soft roll-off
        rumble += 0.004 * (w - rumble);                                      // a low rumble under it
        out[i] = (float)(std::pow(lv, 0.75) * gust * (2.6 * lp2 + 5.0 * rumble));
    }
    float peak = 0;
    for (float s : out) peak = std::max(peak, std::fabs(s));
    if (peak > 0) { const float k = 0.8f / std::max(peak, 0.8f); for (float& s : out) s *= k; }      // never louder than 0.8, but not boosted when quiet
    // 80 ms fades so the file starts and ends at silence.
    const size_t fade = std::min<size_t>(n / 2, (size_t)(0.08 * rate));
    for (size_t i = 0; i < fade; i++) { const float g = (float)i / fade; out[i] *= g; out[n - 1 - i] *= g; }
    return out;
}

bool writeWind(const Flight& flight, const std::string& path, int rate) { return writeWavMono(path, rate, windTrack(flight, rate)); }

FlightShot shoot(const Flight& flight, double u, double shakeAmount, double lines) {
    FlightShot s;
    s.state = flight.at(u);
    s.camera = shake(s.state.camera, std::clamp(u, 0.0, 1.0) * flight.options().seconds, shakeAmount * std::min(1.0, 2.0 * s.state.cloud));
    s.wind = windLevel(s.state.air, s.state.speed);
    s.lines = std::clamp(std::pow(s.wind, 1.3) * lines, 0.0, 1.0);
    return s;
}

void drawSpeedLines(const Ctx& c, Rectangle vp, double amount, int frame) {
    if (amount < 0.02 || vp.width < 8 || vp.height < 8) return;
    const double cx = vp.x + vp.width * 0.5, cy = vp.y + vp.height * 0.5, half = 0.5 * std::hypot(vp.width, vp.height), scale = vp.height / 1080.0;
    const uint32_t tick = (uint32_t)(frame / 2);
    rlDrawRenderBatchActive();
    for (int k = 0; k < 90; k++) {
        auto rnd = [&](uint32_t salt) { return (hash32(tick * 7919u + (uint32_t)k * 104729u + salt * 15485863u) >> 8) * (1.0 / 16777216.0); };
        if (rnd(6) > amount * 1.5) continue;
        const double a = rnd(1) * 2 * kPi, r0 = (0.42 + 0.5 * rnd(2)) * half, len = (0.05 + 0.20 * rnd(3)) * half * (0.5 + amount);
        const double w = (1.0 + 2.0 * rnd(4)) * scale, alpha = amount * 0.34 * (0.35 + 0.65 * rnd(5));
        const double ca = std::cos(a), sa = std::sin(a);
        const Vector2 p0 = mapP(c, { (float)(cx + ca * r0), (float)(cy + sa * r0) }), p1 = mapP(c, { (float)(cx + ca * (r0 + len * 0.55)), (float)(cy + sa * (r0 + len * 0.55)) }),
                      p2 = mapP(c, { (float)(cx + ca * (r0 + len)), (float)(cy + sa * (r0 + len)) });
        auto col = [&](double f) { return Color{ 236, 242, 252, (unsigned char)std::clamp((int)std::lround(255 * alpha * f * c.a), 0, 255) }; };
        DrawLineEx(p0, p1, (float)(w * c.s), col(0.55));
        DrawLineEx(p1, p2, (float)(w * 0.7 * c.s), col(1.0));
    }
    rlDrawRenderBatchActive();
}

void addSpeedLines(g3d::Scene& scene, double amount) {
    auto previous = scene.overlay;
    scene.overlay = [previous, amount](int t, g3d::Scene& s, const Ctx& c, Rectangle vp) {
        if (previous) previous(t, s, c, vp);
        drawSpeedLines(c, vp, amount, t);
    };
}

// ---------------------------------------------------------------- a chase camera
namespace {
struct Track {
    std::vector<DVec3> p;
    std::vector<double> cum;
    double length = 0;
    DVec3 at(double s, DVec3* tangent = nullptr) const {
        s = std::clamp(s, 0.0, length);
        size_t i = 0;
        while (i + 2 < cum.size() && s > cum[i + 1]) i++;
        const double seg = cum[i + 1] - cum[i], t = seg > 0 ? (s - cum[i]) / seg : 0.0;
        const size_t n = p.size();
        const DVec3 p0 = p[i > 0 ? i - 1 : 0], p1 = p[i], p2 = p[i + 1], p3 = p[i + 2 < n ? i + 2 : n - 1];
        const double t2 = t * t, t3 = t2 * t;
        auto cr = [&](double a, double b, double c, double d) { return 0.5 * ((2 * b) + (-a + c) * t + (2 * a - 5 * b + 4 * c - d) * t2 + (-a + 3 * b - 3 * c + d) * t3); };
        auto dcr = [&](double a, double b, double c, double d) { return 0.5 * ((-a + c) + 2 * (2 * a - 5 * b + 4 * c - d) * t + 3 * (-a + 3 * b - 3 * c + d) * t2); };
        const DVec3 q{ cr(p0.x, p1.x, p2.x, p3.x), cr(p0.y, p1.y, p2.y, p3.y), cr(p0.z, p1.z, p2.z, p3.z) };
        if (tangent) *tangent = { dcr(p0.x, p1.x, p2.x, p3.x), dcr(p0.y, p1.y, p2.y, p3.y), dcr(p0.z, p1.z, p2.z, p3.z) };
        return normalize(q);
    }
};
Track makeTrack(const std::vector<Geo>& pts) {
    Track t;
    for (const Geo& g : pts) t.p.push_back(unitOf(g.lon, g.lat));
    t.cum.push_back(0);
    for (size_t i = 1; i < t.p.size(); i++) t.cum.push_back(t.cum.back() + std::acos(std::clamp(dot(t.p[i - 1], t.p[i]), -1.0, 1.0)) * radius);
    t.length = t.cum.back();
    return t;
}
// The heading (degrees clockwise from north) of a motion `dir` at the unit vector n.
double headingOf(const DVec3& n, const DVec3& dir) {
    double lon, lat;
    lonLatOf(n, lon, lat);
    const Frame f = enu({ lon, lat, 0 });
    return std::atan2(dot(dir, f.east), dot(dir, f.north)) * RAD;
}
} // namespace

ChaseShot chase(const std::vector<Geo>& track, double u, const std::shared_ptr<const tiles::Terrain>& terrain, const ChaseOptions& o) {
    if (track.size() < 2) throw std::invalid_argument("a chase track needs at least two points");
    const Track T = makeTrack(track);
    FlightOptions fo;
    fo.terrain = terrain;
    // The altitude along the track: the ground over a window from 400 m behind to 1200 m ahead, as a smooth maximum, plus `agl`. It is never
    // below the ground under the aircraft plus `agl`, and it starts to climb before a ridge, not at it.
    const double res = std::clamp(o.agl * 0.02, 2.0, 3000.0);
    auto altitudeAt = [&](double s) {
        double g[17];
        double m = -1e30;
        for (int k = 0; k < 17; k++) {
            double lon, lat;
            lonLatOf(T.at(std::clamp(s + (k - 4) * 100.0, 0.0, T.length)), lon, lat);
            g[k] = groundAt(fo, lon, lat, res);
            m = std::max(m, g[k]);
        }
        const double temperature = 1.0 + 0.04 * o.agl;
        double sum = 0;
        for (int k = 0; k < 17; k++) sum += std::exp((g[k] - m) / temperature);
        return m + temperature * std::log(sum) + o.agl;
    };
    auto at = [&](double s, double& hdg, double& alt, double& lon, double& lat) {
        DVec3 tan;
        const DVec3 n = T.at(s, &tan);
        lonLatOf(n, lon, lat);
        hdg = headingOf(n, tan - n * dot(tan, n));
        alt = altitudeAt(s);
    };
    const double s = std::clamp(u, 0.0, 1.0) * T.length, ds = std::max(150.0, T.length * 0.004);
    double h0, a0, lon, lat;
    at(s, h0, a0, lon, lat);
    double hm, am, lonm, latm, hp, ap, lonp, latp;
    at(std::max(s - ds, 0.0), hm, am, lonm, latm);
    at(std::min(s + ds, T.length), hp, ap, lonp, latp);
    const double span = std::min(s + ds, T.length) - std::max(s - ds, 0.0);
    double dh = hp - hm;
    while (dh > 180) dh -= 360;
    while (dh < -180) dh += 360;
    ChaseShot out;
    const double turnRate = span > 0 ? dh * DEG / (span / std::max(o.speed, 1.0)) : 0.0;           // rad/s, positive: a right turn
    const double roll = std::clamp(std::atan(o.speed * turnRate / kG) * RAD, -o.maxBank, o.maxBank);
    const double pitch = span > 0 ? std::clamp(std::atan2(ap - am, span) * RAD, -30.0, 30.0) : 0.0;
    out.aircraft = { { lon, lat, a0 }, h0, pitch, roll };
    out.ground = a0 - o.agl;
    const Frame f = enu({ lon, lat, a0 });
    const Pose p = pose(f, h0, pitch, roll);
    if (o.cockpit) {
        Camera c;
        c.position = f.origin + f.up * 2.2 + p.forward * 12.0;
        c.forward = p.forward; c.up = p.up; c.fov = o.fov;
        out.camera = c;
        return out;
    }
    const Pose level = pose(f, h0, 0, 0);
    const DVec3 eye = f.origin - level.forward * o.behind + f.up * o.above, look = f.origin + level.forward * o.lookAhead;
    out.camera = Camera::lookAt(eye, look, f.up, o.fov);
    // The camera too must clear the ground it flies over.
    const Geo eg = toGeo(out.camera.position);
    const double ground = envelope(fo, eg.lon, eg.lat, 20.0, 0.5, 20.0), need = ground + std::max(3.0, 0.1 * o.agl);
    if (eg.alt < need) out.camera.position = out.camera.position + enu({ eg.lon, eg.lat, 0 }).up * (need - eg.alt);
    return out;
}

} } // rmtn::planet
