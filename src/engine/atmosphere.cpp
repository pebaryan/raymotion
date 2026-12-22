// atmosphere.cpp -- planet:: S2 of 0.16: the single-scattering air on the CPU (the model the shader integrates),
// and the maps painted at first use: the planet's surface, the night lights and the far cloud cover.
// See include/rmtn/planet.hpp, docs/planet.md and src/engine/atmosphere_glsl.hpp.
#include "rmtn/planet.hpp"
#include "rmtn/geo.hpp"
#include "rmtn/globe.hpp"
#include "rmtn/media.hpp"
#include "rmtn/timeline.hpp"
#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>

namespace rmtn {
namespace planet {
namespace air {

namespace {
constexpr double PI_ = kPi;
double sq(double x) { return x * x; }
double clamp01(double x) { return std::clamp(x, 0.0, 1.0); }
double smooth(double a, double b, double x) { const double t = clamp01((x - a) / (b - a)); return t * t * (3 - 2 * t); }
double mixd(double a, double b, double t) { return a + (b - a) * t; }

double densityR(double h, double scale) { return std::exp(-std::max(h, 0.0) / scale); }
double densityO(double h) { return std::max(0.0, 1.0 - std::fabs(h - 25000.0) / 15000.0); }

// The distance along a ray from radius r at cosine mu to the sphere of radius rt.
double distanceToTop(double r, double mu, double rt) {
    const double disc = r * r * (mu * mu - 1) + rt * rt;
    return -r * mu + std::sqrt(std::max(disc, 0.0));
}
} // namespace

Optics Optics::of(const g3d::Atmosphere& a) {
    Optics o;
    o.rayleigh = Rgb{ 5.802e-6, 13.558e-6, 33.1e-6 } * (double)a.rayleigh;
    o.mieScatter = Rgb{ 3.996e-6, 3.996e-6, 3.996e-6 } * (double)a.mie;
    o.mieExtinction = Rgb{ 4.40e-6, 4.40e-6, 4.40e-6 } * (double)a.mie;
    o.ozone = Rgb{ 0.650e-6, 1.881e-6, 0.085e-6 } * (double)a.ozone;
    o.top = std::max(1000.0, (double)a.height);
    o.mieG = std::clamp((double)a.mieG, 0.0, 0.98);
    return o;
}

namespace {
Rgb extinctionAt(const Optics& o, double h) {
    const double dr = densityR(h, kRayleighHeight), dm = densityR(h, kMieHeight), dz = densityO(h);
    return o.rayleigh * dr + o.mieExtinction * dm + o.ozone * dz;
}
} // namespace

Rgb transmittance(const Optics& o, double altitude, double mu) {
    const double r = radius + std::max(altitude, 0.0), rt = radius + o.top;
    const double len = distanceToTop(r, mu, rt);
    const int n = 48;
    Rgb tau;
    for (int i = 0; i < n; i++) {
        const double x = (i + 0.5) / n * len;
        const double h = std::sqrt(std::max(r * r + 2 * r * mu * x + x * x, 0.0)) - radius;
        tau = tau + extinctionAt(o, h) * (len / n);
    }
    return { std::exp(-tau.r), std::exp(-tau.g), std::exp(-tau.b) };
}

void tableUv(const Optics& o, double r, double mu, double& u, double& v) {
    const double rt = radius + o.top, H = std::sqrt(rt * rt - radius * radius);
    const double rho = std::sqrt(std::max(r * r - radius * radius, 0.0));
    const double d = distanceToTop(r, mu, rt), dmin = rt - r, dmax = rho + H;
    const double xmu = dmax > dmin ? (d - dmin) / (dmax - dmin) : 0, xr = rho / H;
    const Table t;
    u = 0.5 / t.width + clamp01(xmu) * (1 - 1.0 / t.width);
    v = 0.5 / t.height + clamp01(xr) * (1 - 1.0 / t.height);
}

Table transmittanceTable(const Optics& o) {
    Table t;
    t.rgba.assign((size_t)t.width * t.height * 4, 1.f);
    const double rt = radius + o.top, H = std::sqrt(rt * rt - radius * radius);
    for (int j = 0; j < t.height; j++) {
        const double xr = (double)j / (t.height - 1), rho = H * xr, r = std::sqrt(rho * rho + radius * radius);
        for (int i = 0; i < t.width; i++) {
            const double xmu = (double)i / (t.width - 1);
            const double dmin = rt - r, dmax = rho + H, d = dmin + xmu * (dmax - dmin);
            const double mu = d <= 1e-9 ? 1.0 : std::clamp((H * H - rho * rho - d * d) / (2 * r * d), -1.0, 1.0);
            const Rgb tr = transmittance(o, r - radius, mu);
            float* p = &t.rgba[((size_t)j * t.width + i) * 4];
            p[0] = (float)tr.r; p[1] = (float)tr.g; p[2] = (float)tr.b; p[3] = 1.f;
        }
    }
    return t;
}

Rgb scattered(const Optics& o, double altitude, double mu, double sunMu, double cosSun, Rgb* transmit) {
    const double r0 = radius + std::max(altitude, 0.0), rt = radius + o.top;
    mu = std::clamp(mu, -1.0, 1.0);
    double len = distanceToTop(r0, mu, rt);
    const double disc = r0 * r0 * (mu * mu - 1) + radius * radius;           // the ground
    if (mu < 0 && disc > 0) len = std::min(len, -r0 * mu - std::sqrt(disc));
    // The view ray in the plane (x across, y up); the sun's direction from the two angles given.
    const double sinV = std::sqrt(std::max(0.0, 1 - mu * mu));
    const double sx = sinV > 1e-6 ? (cosSun - mu * sunMu) / sinV : 0;
    const double sz = std::sqrt(std::max(0.0, 1 - sunMu * sunMu - sx * sx));
    const double g = o.mieG;
    const double phaseR = 3.0 / (16 * PI_) * (1 + cosSun * cosSun);
    const double phaseM = (1 - g * g) / (4 * PI_ * std::pow(1 + g * g - 2 * g * cosSun, 1.5));
    const int n = 160;
    Rgb tau, sum;
    for (int i = 0; i < n; i++) {
        // Steps shorter near the viewer and the ground, longer far away.
        const double u0 = (double)i / n, u1 = (double)(i + 1) / n;
        const double t0 = len * u0 * u0 * (3 - 2 * u0) * 0.5 + len * u0 * 0.5, t1 = len * u1 * u1 * (3 - 2 * u1) * 0.5 + len * u1 * 0.5;
        const double ds = t1 - t0, x = 0.5 * (t0 + t1);
        const double px = sinV * x, py = r0 + mu * x, r = std::sqrt(px * px + py * py), h = r - radius;
        const Rgb ext = extinctionAt(o, h);
        tau = tau + ext * ds;
        const double sunAtP = (px * sx + py * sunMu) / r;                    // cosine of the sun from this point's vertical
        const double cosHor = -std::sqrt(std::max(0.0, 1 - sq(radius / r)));
        const double vis = smooth(cosHor - 0.005, cosHor + 0.005, sunAtP);
        if (vis <= 0) continue;
        const Rgb ts = transmittance(o, h, sunAtP);
        const double dr = densityR(h, kRayleighHeight), dm = densityR(h, kMieHeight);
        const Rgb scat = o.rayleigh * (dr * phaseR) + o.mieScatter * (dm * phaseM);
        const Rgb tv{ std::exp(-tau.r + 0.5 * ext.r * ds), std::exp(-tau.g + 0.5 * ext.g * ds), std::exp(-tau.b + 0.5 * ext.b * ds) };
        sum = sum + tv * ts * scat * (ds * vis);
        (void)sz;
    }
    if (transmit) *transmit = Rgb{ std::exp(-tau.r), std::exp(-tau.g), std::exp(-tau.b) };
    return sum * PI_;
}

// ---------------------------------------------------------------- noise on the sphere
namespace {
unsigned long long hashCell(int x, int y, int z, unsigned seed) {
    unsigned long long h = (unsigned long long)(unsigned)x * 0x9E3779B97F4A7C15ULL ^ (unsigned long long)(unsigned)y * 0xC2B2AE3D27D4EB4FULL ^
                           (unsigned long long)(unsigned)z * 0x165667B19E3779F9ULL ^ (unsigned long long)seed * 0x27D4EB2F165667C5ULL;
    h ^= h >> 33; h *= 0xFF51AFD7ED558CCDULL; h ^= h >> 33; h *= 0xC4CEB9FE1A85EC53ULL; h ^= h >> 33;
    return h;
}
double lattice(int x, int y, int z, unsigned seed) { return (double)(hashCell(x, y, z, seed) >> 40) / 16777216.0; }
double vnoise(double x, double y, double z, unsigned seed) {
    const double fx = std::floor(x), fy = std::floor(y), fz = std::floor(z);
    const int ix = (int)fx, iy = (int)fy, iz = (int)fz;
    const double tx = x - fx, ty = y - fy, tz = z - fz;
    const double ux = tx * tx * (3 - 2 * tx), uy = ty * ty * (3 - 2 * ty), uz = tz * tz * (3 - 2 * tz);
    double c[2][2][2];
    for (int a = 0; a < 2; a++) for (int b = 0; b < 2; b++) for (int d = 0; d < 2; d++) c[a][b][d] = lattice(ix + a, iy + b, iz + d, seed);
    const double x00 = mixd(c[0][0][0], c[1][0][0], ux), x10 = mixd(c[0][1][0], c[1][1][0], ux);
    const double x01 = mixd(c[0][0][1], c[1][0][1], ux), x11 = mixd(c[0][1][1], c[1][1][1], ux);
    return mixd(mixd(x00, x10, uy), mixd(x01, x11, uy), uz);
}
double fbm(double x, double y, double z, int octaves, unsigned seed) {
    double sum = 0, amp = 0.5, norm = 0;
    for (int i = 0; i < octaves; i++) {
        sum += amp * vnoise(x, y, z, seed + (unsigned)i * 7919u);
        norm += amp;
        amp *= 0.5; x *= 2.03; y *= 2.03; z *= 2.03;
    }
    return sum / norm;
}
struct Dir { double x, y, z; };
// The unit vector at the centre of pixel (px, py) of an equirectangular map `w` wide (row 0 = north).
Dir dirOf(int px, int py, int w, int h, double* lonDeg = nullptr, double* latDeg = nullptr) {
    const double lon = ((px + 0.5) / w * 2 - 1) * PI_, lat = (0.5 - (py + 0.5) / h) * PI_;
    if (lonDeg) *lonDeg = lon * 180 / PI_;
    if (latDeg) *latDeg = lat * 180 / PI_;
    return { std::cos(lat) * std::cos(lon), std::cos(lat) * std::sin(lon), std::sin(lat) };
}

// Natural Earth land as 0..255 coverage, `w` x `w / 2`.
const std::vector<unsigned char>& landMask(int w) {
    static std::map<int, std::vector<unsigned char>> cache;
    auto it = cache.find(w);
    if (it != cache.end()) return it->second;
    const int h = w / 2;
    std::vector<unsigned char> mask((size_t)w * h, 0);
    try {
        globe::Map m(w, Color{ 0, 0, 0, 0 });
        m.fill(geo::land().merged(), Color{ 255, 255, 255, 255 });
        for (int y = 0; y < h && y < m.height(); y++)
            for (int x = 0; x < w; x++) mask[(size_t)y * w + x] = m.pixel(x, y).a;
    } catch (const std::exception&) {}
    return cache.emplace(w, std::move(mask)).first->second;
}

// A box blur of `src` (w x h, longitude wraps, the poles clamp), radius r, twice.
std::vector<float> blurred(const std::vector<unsigned char>& src, int w, int h, int r) {
    std::vector<float> a(src.size()), b(src.size());
    for (size_t i = 0; i < src.size(); i++) a[i] = src[i] / 255.f;
    for (int pass = 0; pass < 2; pass++) {
        for (int y = 0; y < h; y++) {                                  // along x
            double acc = 0;
            for (int k = -r; k <= r; k++) acc += a[(size_t)y * w + ((k % w) + w) % w];
            for (int x = 0; x < w; x++) {
                b[(size_t)y * w + x] = (float)(acc / (2 * r + 1));
                acc += a[(size_t)y * w + (x + r + 1) % w] - a[(size_t)y * w + ((x - r) % w + w) % w];
            }
        }
        for (int x = 0; x < w; x++) {                                  // along y
            double acc = 0;
            for (int k = -r; k <= r; k++) acc += b[(size_t)std::clamp(k, 0, h - 1) * w + x];
            for (int y = 0; y < h; y++) {
                a[(size_t)y * w + x] = (float)(acc / (2 * r + 1));
                acc += b[(size_t)std::clamp(y + r + 1, 0, h - 1) * w + x] - b[(size_t)std::clamp(y - r, 0, h - 1) * w + x];
            }
        }
    }
    return a;
}

struct C3 { double r, g, b; };
C3 mix3(C3 a, C3 b, double t) { return { mixd(a.r, b.r, t), mixd(a.g, b.g, t), mixd(a.b, b.b, t) }; }
} // namespace

const Raster& earthAlbedo(int width) {
    static std::map<int, Raster> cache;
    auto found = cache.find(width);
    if (found != cache.end()) return found->second;
    const int w = std::max(256, width), h = w / 2;
    const std::vector<unsigned char>& mask = landMask(w);
    const std::vector<float> shelf = blurred(mask, w, h, std::max(2, w / 340));
    Raster out;
    out.width = w; out.height = h; out.channels = 4;
    out.px.resize((size_t)w * h * 4);
    // The biome noise varies over hundreds of kilometres: evaluated every 4th pixel each way, then bilinear.
    const int bw = w / 4 + 2, bh = h / 4 + 2;
    std::vector<float> nA((size_t)bw * bh), nB((size_t)bw * bh);
    for (int j = 0; j < bh; j++)
        for (int i = 0; i < bw; i++) {
            const Dir d = dirOf(std::min(i * 4, w - 1), std::min(j * 4, h - 1), w, h);
            nA[(size_t)j * bw + i] = (float)fbm(d.x * 2.6, d.y * 2.6, d.z * 2.6, 4, 11);
            nB[(size_t)j * bw + i] = (float)fbm(d.x * 8.0, d.y * 8.0, d.z * 8.0, 3, 29);
        }
    auto sampleN = [&](const std::vector<float>& n, int x, int y) {
        const double fx = x / 4.0, fy = y / 4.0;
        const int ix = (int)fx, iy = (int)fy;
        const double tx = fx - ix, ty = fy - iy;
        const auto at = [&](int a, int b) { return (double)n[(size_t)std::min(b, bh - 1) * bw + std::min(a, bw - 1)]; };
        return mixd(mixd(at(ix, iy), at(ix + 1, iy), tx), mixd(at(ix, iy + 1), at(ix + 1, iy + 1), tx), ty);
    };
    const C3 tropical{ 34, 66, 36 }, grass{ 92, 112, 58 }, savanna{ 142, 128, 72 }, desert{ 192, 162, 112 }, boreal{ 54, 72, 54 },
             tundra{ 120, 118, 104 }, snow{ 238, 242, 246 }, deep{ 8, 30, 72 }, shallow{ 20, 62, 100 }, seaIce{ 214, 226, 236 };
    for (int y = 0; y < h; y++) {
        const double lat = (0.5 - (y + 0.5) / h) * 180, alat = std::fabs(lat);
        for (int x = 0; x < w; x++) {
            const double lon = ((x + 0.5) / w * 2 - 1) * 180;
            const double na = sampleN(nA, x, y), nb = sampleN(nB, x, y);
            const double land = mask[(size_t)y * w + x] / 255.0;
            // Land: bands of climate by latitude, broken up by noise.
            const double desertBand = std::exp(-sq((alat - 24) / 9)) * smooth(0.38, 0.58, na);
            const double trop = (1 - smooth(8, 20, alat)) * (1 - smooth(0.55, 0.8, na));
            const double sav = std::exp(-sq((alat - 14) / 8)) * smooth(0.3, 0.55, 1 - na);
            const double bor = smooth(46, 56, alat + nb * 8 - 4) * (1 - smooth(62, 70, alat + nb * 6 - 3));
            const double tun = smooth(62, 68, alat + nb * 6 - 3);
            double ice = smooth(68, 74, alat + nb * 6 - 3);
            if (lat < -60) ice = 1;                                          // Antarctica
            if (lat > 59 && lon > -75 && lon < -12) ice = std::max(ice, smooth(0.0, 0.2, 1.0 - std::fabs(nb - 0.5) * 0.5));   // Greenland
            C3 c = grass;
            c = mix3(c, tropical, trop);
            c = mix3(c, savanna, sav * (1 - trop));
            c = mix3(c, desert, desertBand);
            c = mix3(c, boreal, bor);
            c = mix3(c, tundra, tun);
            c = mix3(c, snow, ice);
            c = mix3(c, { c.r * 0.9, c.g * 0.92, c.b * 0.9 }, smooth(0.45, 0.8, nb));    // a little unevenness
            // Sea: deep far out, shallower and greener near the coast; ice at the poles.
            const double near = 0.6 * smooth(0.02, 0.3, shelf[(size_t)y * w + x]) * (0.25 + 1.0 * na);   // a faint, uneven shelf tint
            C3 s = mix3(deep, shallow, near);
            const double iceW = smooth(66, 74, alat + nb * 5 - 2.5) * (1 - near * 0.4);
            s = mix3(s, seaIce, iceW);
            const C3 col = mix3(s, c, land);
            unsigned char* p = &out.px[((size_t)y * w + x) * 4];
            p[0] = (unsigned char)std::clamp(std::lround(col.r), 0L, 255L);
            p[1] = (unsigned char)std::clamp(std::lround(col.g), 0L, 255L);
            p[2] = (unsigned char)std::clamp(std::lround(col.b), 0L, 255L);
            p[3] = (unsigned char)std::lround(255 * (1 - land) * (1 - iceW));   // sea ice is a solid surface: no sun glint, no wave shading
        }
    }
    return cache.emplace(width, std::move(out)).first->second;
}

Raster nightLights(int width, const std::string& image) {
    const int w = std::max(256, width), h = w / 2;
    Raster out;
    out.width = w; out.height = h; out.channels = 1;
    out.px.assign((size_t)w * h, 0);
    if (!image.empty()) {
        Image img = LoadImage(media::resolve(image).c_str());
        if (!img.data) throw std::runtime_error("planet: cannot read the night lights image " + image);
        ImageResize(&img, w, h);
        Color* cols = LoadImageColors(img);
        for (size_t i = 0; i < out.px.size(); i++)
            out.px[i] = (unsigned char)std::lround(0.2126 * cols[i].r + 0.7152 * cols[i].g + 0.0722 * cols[i].b);
        UnloadImageColors(cols);
        UnloadImage(img);
        return out;
    }
    const std::vector<unsigned char>& land = landMask(w);
    std::vector<float> acc((size_t)w * h, 0.f);
    const auto splat = [&](double lon, double lat, double sigmaKm, double amp) {
        const double kmY = 20015.0 / h, kmX = std::max(40075.0 * std::cos(lat * PI_ / 180) / w, kmY * 0.05);
        const double px = (lon + 180) / 360 * w - 0.5, py = (90 - lat) / 180 * h - 0.5;
        const int rx = (int)std::ceil(3 * sigmaKm / kmX), ry = (int)std::ceil(3 * sigmaKm / kmY);
        for (int dy = -ry; dy <= ry; dy++) {
            const int y = (int)std::lround(py) + dy;
            if (y < 0 || y >= h) continue;
            for (int dx = -std::min(rx, w / 2); dx <= std::min(rx, w / 2); dx++) {
                const int xr = (int)std::lround(px) + dx, x = ((xr % w) + w) % w;
                const double ex = (xr - px) * kmX, ey = (y - py) * kmY;
                const double e = (ex * ex + ey * ey) / (2 * sigmaKm * sigmaKm);
                if (e < 4.5 && land[(size_t)y * w + x] > 100) acc[(size_t)y * w + x] += (float)(amp * std::exp(-e));
            }
        }
    };
    const geo::Layer& cities = geo::cities();
    unsigned idx = 0;
    for (const geo::Feature& f : cities.features) {
        if (f.geometry.points.empty()) continue;
        const geo::LonLat c = f.geometry.points[0];
        const double pop = f.properties["pop"].isNumber() ? f.properties["pop"].asNumber() : 500000.0;
        const double pm = std::max(pop, 1e5) / 1e6, root = std::sqrt(pm);
        splat(c.lon, c.lat, 4 + 3 * root, 1.0);                                      // the core
        splat(c.lon, c.lat, 22 + 14 * root, 0.32);                                   // the built-up area round it
        const int towns = (int)std::clamp(40 + 28 * pm, 40.0, 650.0);
        for (int k = 0; k < towns; k++, idx++) {                                     // a scatter of towns, thinner outwards
            const double a = rrange(77, idx * 3 + 0, 0, 2 * PI_), rr = (60 + 340 * std::pow(rnd01(77, idx * 3 + 1), 1.7)) * (0.55 + 0.12 * root);
            const double dLat = rr * std::cos(a) / 111.2, dLon = rr * std::sin(a) / (111.2 * std::max(std::cos(c.lat * PI_ / 180), 0.2));
            const double amp = 0.12 + 0.55 * std::pow(rnd01(77, idx * 3 + 2), 2.0);
            splat(c.lon + dLon, std::clamp(c.lat + dLat, -85.0, 85.0), 2.5 + 3.5 * rnd01(78, idx), amp * std::exp(-rr / 600.0));
        }
    }
    for (size_t i = 0; i < acc.size(); i++) out.px[i] = (unsigned char)std::clamp(std::lround(255.0 * (1 - std::exp(-1.6 * acc[i]))), 0L, 255L);
    return out;
}

Raster cloudCover(int width, unsigned seed) {
    const int w = std::max(64, width), h = w / 2;
    Raster out;
    out.width = w; out.height = h; out.channels = 1;
    std::vector<float> value((size_t)w * h);
    const double s = seed * 13.37;
    float lo = 1e9f, hi = -1e9f;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const Dir d = dirOf(x, y, w, h);
            const double lat = std::asin(d.z) * 180 / PI_, alat = std::fabs(lat);
            const double wx = fbm(d.x * 1.4 + s, d.y * 1.4, d.z * 1.4, 3, 101 + seed) - 0.5;
            const double wy = fbm(d.x * 1.4, d.y * 1.4 + s, d.z * 1.4, 3, 211 + seed) - 0.5;
            const double wz = fbm(d.x * 1.4, d.y * 1.4, d.z * 1.4 + s, 3, 307 + seed) - 0.5;
            // Frontal bands run along the latitude lines: stretch the noise along them.
            const double big = fbm(d.x * 3.0 + wx * 1.6, d.y * 3.0 + wy * 1.6, d.z * 4.5 + wz * 1.6 + s, 5, 401 + seed);
            const double fine = fbm(d.x * 10 + wx * 3, d.y * 10 + wy * 3, d.z * 30 + wz * 3, 5, 503 + seed);
            const double belts = 0.55 * std::exp(-sq(lat / 11)) + 0.45 * std::exp(-sq((alat - 55) / 13)) - 0.3 * std::exp(-sq((alat - 26) / 9));
            const float v = (float)(big * 0.58 + fine * 0.42 + 0.18 * belts);
            value[(size_t)y * w + x] = v;
            lo = std::min(lo, v); hi = std::max(hi, v);
        }
    // Rank-equalise through a histogram: byte b means "b / 255 of the globe lies below".
    const int bins = 2048;
    std::vector<double> hist(bins, 0.0);
    // Weight by the area of a row (cos latitude), so the share is of the globe, not of the map.
    std::vector<double> rowWeight((size_t)h);
    double total = 0;
    for (int y = 0; y < h; y++) { rowWeight[(size_t)y] = std::cos((0.5 - (y + 0.5) / h) * PI_); total += rowWeight[(size_t)y] * w; }
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const int b = std::clamp((int)((value[(size_t)y * w + x] - lo) / std::max(hi - lo, 1e-6f) * (bins - 1)), 0, bins - 1);
            hist[(size_t)b] += rowWeight[(size_t)y];
        }
    std::vector<double> cdf(bins);
    double run = 0;
    for (int b = 0; b < bins; b++) { run += hist[(size_t)b]; cdf[(size_t)b] = run / total; }
    out.px.resize((size_t)w * h);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const int b = std::clamp((int)((value[(size_t)y * w + x] - lo) / std::max(hi - lo, 1e-6f) * (bins - 1)), 0, bins - 1);
            out.px[(size_t)y * w + x] = (unsigned char)std::lround(255.0 * cdf[(size_t)b]);
        }
    return out;
}

} } } // rmtn::planet::air
