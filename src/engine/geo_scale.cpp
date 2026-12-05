// geo_scale.cpp -- geo:: at three scales (Natural Earth 110m, 50m, 10m), the choice between them by ground resolution,
// and the coverage raster of polygons that the cross-fade and the planet's coasts use (docs/planet.md, "S4").
#include "rmtn/geo.hpp"
#include "rmtn/media.hpp"
#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <stdexcept>

namespace rmtn {
namespace geo {

const char* name(Detail s) { return s == Detail::M110 ? "110m" : s == Detail::M50 ? "50m" : "10m"; }

bool available(Detail s) {
    if (s != Detail::M10) return true;
    static std::mutex m;
    static int known = -1;
    std::lock_guard<std::mutex> lock(m);
    if (known < 0) {
        try { media::resolve("data/geo/countries-10m.geojson"); known = 1; } catch (const std::runtime_error&) { known = 0; }
    }
    return known == 1;
}

namespace {
const Layer& at(const char* what, Detail s) {
    static std::mutex m;
    static std::map<std::string, std::unique_ptr<Layer>> cache;
    const std::string file = std::string("data/geo/") + what + "-" + name(s) + ".geojson";
    std::lock_guard<std::mutex> lock(m);
    auto it = cache.find(file);
    if (it != cache.end()) return *it->second;
    if (s == Detail::M10 && !available(s))
        throw std::runtime_error("geo: the 1:10m data is not here; run tools/fetch_geo.py ne10 (" + file + ")");
    return *(cache[file] = std::make_unique<Layer>(load(file)));
}
} // namespace

const Layer& countries(Detail s) { return at("countries", s); }
const Layer& land(Detail s) { return at("land", s); }
const Layer& lakes(Detail s) { return at("lakes", s); }
const Layer& rivers(Detail s) { return at("rivers", s); }
const Layer& cities(Detail s) { return at("cities", s); }

DetailMix detailFor(double mpp, bool allow10) {
    const double c1 = 6000.0, c2 = 1500.0;                 // metres per pixel at which the data changes scale
    auto smooth01 = [](double x) { x = std::clamp(x, 0.0, 1.0); return x * x * (3 - 2 * x); };
    auto towardsFine = [&](double centre) { return 1.0 - smooth01(std::log2(std::max(mpp, 1e-6) / centre) + 0.5); };   // 1 below the band, 0 above it
    DetailMix m;
    const double w1 = towardsFine(c1);
    if (w1 < 1.0) {                                         // 110m is showing, wholly or partly
        m.coarse = Detail::M110;
        m.fine = w1 > 0 ? Detail::M50 : Detail::M110;
        m.fineWeight = w1;
        return m;
    }
    const bool ten = allow10 && available(Detail::M10);
    const double w2 = ten ? towardsFine(c2) : 0.0;
    if (w2 <= 0.0) { m.coarse = m.fine = Detail::M50; return m; }
    m.coarse = Detail::M50;
    m.fine = Detail::M10;
    m.fineWeight = w2;
    if (w2 >= 1.0) m.coarse = Detail::M10, m.fineWeight = 0;
    return m;
}

// ---------------------------------------------------------------- coverage
float Coverage::sample(LonLat p) const {
    if (width <= 0 || height <= 0) return 0;
    double west = box.west, east = box.east;
    if (east < west) east += 360.0;
    double lon = p.lon;
    while (lon < west) lon += 360.0;
    while (lon > west + 360.0) lon -= 360.0;
    const double fx = (lon - west) / (east - west) * width - 0.5, fy = (box.north - p.lat) / (box.north - box.south) * height - 0.5;
    const int x0 = (int)std::floor(fx), y0 = (int)std::floor(fy);
    const double tx = fx - x0, ty = fy - y0;
    auto cell = [&](int x, int y) { return (double)v[(size_t)std::clamp(y, 0, height - 1) * width + (size_t)std::clamp(x, 0, width - 1)]; };
    const double a = cell(x0, y0) * (1 - tx) + cell(x0 + 1, y0) * tx, b = cell(x0, y0 + 1) * (1 - tx) + cell(x0 + 1, y0 + 1) * tx;
    return (float)(a * (1 - ty) + b * ty);
}

Coverage coverage(const Geometry& g, const Bounds& box, int width, int height) {
    Coverage out;
    out.width = width; out.height = height; out.box = box;
    out.v.assign((size_t)std::max(width, 0) * std::max(height, 0), 0.f);
    if (width <= 0 || height <= 0 || box.north <= box.south) return out;
    double west = box.west, east = box.east;
    if (east < west) east += 360.0;
    const double dx = (east - west) / width, dy = (box.north - box.south) / height;
    const int rows = height * 4;
    std::vector<std::vector<float>> crossings((size_t)rows);               // x of every edge crossing, per sub-row, in cell units
    for (const auto& polygon : g.polygons)
        for (const Ring& ring : polygon) {
            const size_t n = ring.size();
            if (n < 3) continue;
            for (double shift : { -360.0, 0.0, 360.0 }) {
                for (size_t i = 0; i < n; i++) {
                    const LonLat& a = ring[i];
                    const LonLat& b = ring[(i + 1) % n];
                    if (a.lat == b.lat) continue;
                    const double lo = std::min(a.lat, b.lat), hi = std::max(a.lat, b.lat);
                    if (hi < box.south || lo > box.north) continue;
                    // The sub-rows whose centre is crossed: y = (north - lat) / dy * 4 - 0.5 is the row index of a latitude.
                    const double ya = (box.north - a.lat) / dy * 4.0, yb = (box.north - b.lat) / dy * 4.0;
                    const double ymin = std::min(ya, yb), ymax = std::max(ya, yb);
                    const int r0 = std::max(0, (int)std::ceil(ymin - 0.5)), r1 = std::min(rows - 1, (int)std::ceil(ymax - 0.5) - 1);
                    if (r1 < r0) continue;
                    const double xa = (a.lon + shift - west) / dx, xb = (b.lon + shift - west) / dx;
                    // Edges wholly right of the window still count for parity; the clamp below puts them at its right edge.
                    for (int r = r0; r <= r1; r++) {
                        const double y = r + 0.5;
                        const double t = (y - ya) / (yb - ya);
                        crossings[(size_t)r].push_back((float)(xa + t * (xb - xa)));
                    }
                }
            }
        }
    std::vector<float>& cov = out.v;
    for (int r = 0; r < rows; r++) {
        std::vector<float>& xs = crossings[(size_t)r];
        if (xs.size() < 2) continue;
        std::sort(xs.begin(), xs.end());
        float* row = &cov[(size_t)(r / 4) * width];
        for (size_t i = 0; i + 1 < xs.size(); i += 2) {
            const double x0 = std::clamp((double)xs[i], 0.0, (double)width), x1 = std::clamp((double)xs[i + 1], 0.0, (double)width);
            if (x1 <= x0) continue;
            const int c0 = (int)std::floor(x0), c1 = std::min(width - 1, (int)std::floor(x1));
            for (int c = c0; c <= c1; c++) row[c] += (float)((std::min(x1, (double)c + 1) - std::max(x0, (double)c)) * 0.25);
        }
    }
    for (float& f : cov) f = std::min(f, 1.f);
    return out;
}

} } // rmtn::geo
