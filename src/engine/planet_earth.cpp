// planet_earth.cpp -- the whole Earth from files (0.16 S7b): a global height grid and a global colour picture, both fetched by
// tools/fetch_geo.py earth into assets/data/geo/earth/ and used when present. See include/rmtn/planet.hpp ("earthdata")
// and docs/planet.md ("S7b").
#include "rmtn/planet.hpp"
#include "rmtn/planet_tiles.hpp"
#include "rmtn/media.hpp"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <stdexcept>

namespace rmtn {
namespace planet {
namespace earthdata {

namespace {
bool defaultOn() { const char* e = std::getenv("RM_NO_EARTH_DATA"); return !(e && *e && *e != '0'); }   // RM_NO_EARTH_DATA=1: ignore the files (the clean-checkout look)
std::atomic<bool> gOn{ defaultOn() };
std::atomic<int> gBreak{ 0 };

constexpr const char* kHeights = "data/geo/earth/elevation-8640x4320.png";
constexpr const char* kColour = "data/geo/earth/colour-8192x4096.jpg";

// The grid in half metres (int16: -16 km .. 16 km at 0.5 m), row 0 at the north.
struct Heights {
    int w = 0, h = 0;
    std::vector<int16_t> v;
};

std::string where(const char* file) {
    try { return media::resolve(file); } catch (const std::runtime_error&) { return {}; }
}

Heights loadHeights() {
    Heights out;
    const std::string path = where(kHeights);
    if (path.empty()) return out;
    Image img = LoadImage(path.c_str());
    if (!img.data) return out;
    ImageFormat(&img, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    if (img.width < 16 || img.height < 8) { UnloadImage(img); return out; }
    out.w = img.width; out.h = img.height;
    out.v.resize((size_t)out.w * out.h);
    const unsigned char* p = (const unsigned char*)img.data;
    for (size_t i = 0; i < out.v.size(); i++) {
        const double m = p[i * 4] * 256.0 + p[i * 4 + 1] + p[i * 4 + 2] / 256.0 - 32768.0;
        out.v[i] = (int16_t)std::lround(std::clamp(m, -16000.0, 16000.0) * 2.0);
    }
    UnloadImage(img);
    return out;
}

const Heights& heights() {
    static const Heights h = loadHeights();                        // thread-safe, once
    return h;
}

double cell(const Heights& H, long x, long y) {
    x = ((x % H.w) + H.w) % H.w;
    y = std::clamp(y, 0L, (long)H.h - 1);
    return H.v[(size_t)y * H.w + (size_t)x] * 0.5;
}

class Grid : public tiles::DemSource {
public:
    bool sample(double lon, double lat, double, double& metres) const override {
        const double m = height(lon, lat);
        if (std::isnan(m)) return false;
        metres = m;
        return true;
    }
    std::string key() const override { return "global-heights"; }
};
} // namespace

bool enabled() { return gOn.load(); }
void enable(bool on) { gOn.store(on); }
bool haveHeights() { return enabled() && heights().w > 0; }
bool haveColour() { return enabled() && !where(kColour).empty(); }
void testBreak(int what) { gBreak.store(what); }
int heightWidth() { return heights().w; }
int heightHeight() { return heights().h; }
double heightCell(int x, int y) { const Heights& H = heights(); return H.w > 0 ? cell(H, x, y) : std::numeric_limits<double>::quiet_NaN(); }

double height(double lon, double lat) {
    if (!enabled()) return std::numeric_limits<double>::quiet_NaN();
    const Heights& H = heights();
    if (H.w <= 0) return std::numeric_limits<double>::quiet_NaN();
    const double fx = (lon + 180.0) / 360.0 * H.w - 0.5 + (gBreak.load() == 1 ? 1.0 : 0.0), fy = (90.0 - lat) / 180.0 * H.h - 0.5;
    const long x0 = (long)std::floor(fx), y0 = (long)std::floor(fy);
    const double tx = fx - (double)x0, ty = fy - (double)y0;
    const double a = cell(H, x0, y0) * (1 - tx) + cell(H, x0 + 1, y0) * tx, b = cell(H, x0, y0 + 1) * (1 - tx) + cell(H, x0 + 1, y0 + 1) * tx;
    return a * (1 - ty) + b * ty;
}

air::Raster colourPicture() {
    air::Raster r;
    if (!enabled()) return r;
    const std::string path = where(kColour);
    if (path.empty()) return r;
    Image img = LoadImage(path.c_str());
    if (!img.data) return r;
    ImageFormat(&img, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    r.width = img.width; r.height = img.height; r.channels = 4;
    r.px.assign((unsigned char*)img.data, (unsigned char*)img.data + (size_t)img.width * img.height * 4);
    UnloadImage(img);
    return r;
}

} // namespace earthdata

namespace tiles {
DemPtr globalHeights() {
    static const DemPtr g = std::make_shared<earthdata::Grid>();
    return g;
}
} // namespace tiles

} } // rmtn::planet
