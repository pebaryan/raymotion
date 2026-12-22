// planet_tiles.cpp -- planet:: S3 of 0.16: the surface as a cube-sphere quadtree of tiles, terrain heights from DEM
// tiles or a procedural relief, imagery. See include/rmtn/planet_tiles.hpp and docs/planet.md ("S3").
#include "rmtn/planet_tiles.hpp"
#include "rmtn/media.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <list>
#include <map>
#include <sstream>
#include <unordered_map>

namespace rmtn {
namespace planet {
namespace tiles {

namespace fs = std::filesystem;

namespace {
constexpr double DEG = kPi / 180, RAD = 180 / kPi;
double sq(double x) { return x * x; }
double smooth(double a, double b, double x) { const double t = std::clamp((x - a) / (b - a), 0.0, 1.0); return t * t * (3 - 2 * t); }
double mixd(double a, double b, double t) { return a + (b - a) * t; }

// ---- the Web Mercator tile scheme
constexpr double kMercatorLat = 85.0511287798;
double mercX(double lon) { return (lon + 180.0) / 360.0; }
double mercY(double lat) {
    lat = std::clamp(lat, -kMercatorLat, kMercatorLat) * DEG;
    return (1.0 - std::asinh(std::tan(lat)) / kPi) / 2.0;
}
double mercLon(double x) { return x * 360.0 - 180.0; }
double mercLat(double y) { return std::atan(std::sinh(kPi * (1.0 - 2.0 * y))) * RAD; }
uint64_t tileKey(int z, long long x, long long y) { return ((uint64_t)z << 56) | ((uint64_t)x << 28) | (uint64_t)y; }

std::string directory(const std::string& folder) {
    std::error_code ec;
    if (fs::is_directory(fs::u8path(folder), ec)) return folder;
    const std::string alt = "assets/" + folder;
    if (fs::is_directory(fs::u8path(alt), ec)) return alt;
    return folder;
}

// An image from a file, as straight RGBA8 (empty: no such file or not a picture).
struct Rgba { int w = 0, h = 0; std::vector<unsigned char> px; };
std::shared_ptr<Rgba> readPicture(const std::string& path) {
    std::error_code ec;
    if (!fs::is_regular_file(fs::u8path(path), ec)) return nullptr;
    Image img = LoadImage(path.c_str());
    if (!img.data) return nullptr;
    ImageFormat(&img, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    auto out = std::make_shared<Rgba>();
    out->w = img.width; out->h = img.height;
    out->px.assign((unsigned char*)img.data, (unsigned char*)img.data + (size_t)img.width * img.height * 4);
    UnloadImage(img);
    return out;
}

// The zoom folders of a tile pyramid and the size of its tiles.
struct Pyramid {
    int zmin = 99, zmax = -1, size = 256;
    void scan(const std::string& folder) {
        std::error_code ec;
        for (const auto& e : fs::directory_iterator(fs::u8path(folder), ec)) {
            if (!e.is_directory()) continue;
            const std::string name = e.path().filename().string();
            if (name.empty() || !std::all_of(name.begin(), name.end(), [](char c) { return c >= '0' && c <= '9'; })) continue;
            const int z = std::atoi(name.c_str());
            if (z < 0 || z > 24) continue;
            zmin = std::min(zmin, z);
            if (z > zmax) {                                   // the size of this zoom's first picture
                for (const auto& xs : fs::directory_iterator(e.path(), ec)) {
                    if (!xs.is_directory()) continue;
                    for (const auto& ys : fs::directory_iterator(xs.path(), ec)) {
                        if (!ys.is_regular_file()) continue;
                        Image info = LoadImage(ys.path().string().c_str());
                        if (info.data) { size = info.width; UnloadImage(info); zmax = z; }
                        break;
                    }
                    if (zmax == z) break;
                }
                if (zmax < z) zmax = std::max(zmax, z);
            }
        }
    }
    // The zoom whose pixel is not coarser than `resolution` metres at latitude `lat` (clamped to what exists).
    int zoomFor(double lat, double resolution) const {
        const double circumference = 40075016.686 * std::cos(std::clamp(lat, -kMercatorLat, kMercatorLat) * DEG);
        const double z = std::ceil(std::log2(std::max(circumference, 1.0) / (size * std::max(resolution, 1e-3))));
        return std::clamp((int)z, zmin, zmax);
    }
};

// A cache of decoded tiles, least recently used out first.
template <class T>
struct TileCache {
    std::unordered_map<uint64_t, std::pair<std::shared_ptr<const T>, unsigned long long>> map;
    unsigned long long clock = 0;
    size_t capacity = 192;
    bool find(uint64_t key, std::shared_ptr<const T>& out) {
        auto it = map.find(key);
        if (it == map.end()) return false;
        it->second.second = ++clock;
        out = it->second.first;
        return true;
    }
    void put(uint64_t key, std::shared_ptr<const T> v) {
        if (map.size() >= capacity) {
            std::vector<std::pair<unsigned long long, uint64_t>> age;
            for (const auto& [k, e] : map) age.push_back({ e.second, k });
            std::sort(age.begin(), age.end());
            for (size_t i = 0; i < age.size() / 2; i++) map.erase(age[i].second);
        }
        map[key] = { std::move(v), ++clock };
    }
};

// ---------------------------------------------------------------- DEM: XYZ folder
struct DemTile { int size = 0; std::vector<float> h; };    // NaN: no data

class DemXyz : public DemSource {
public:
    DemXyz(const std::string& folder, DemEncoding enc, int dbg) : folder_(directory(folder)), enc_(enc), dbg_(dbg) { pyr_.scan(folder_); }
    bool sample(double lon, double lat, double resolution, double& metres) const override {
        if (pyr_.zmax < 0) return false;
        for (int z = pyr_.zoomFor(lat, resolution); z >= pyr_.zmin; z--)
            if (bilinear(z, lon, lat, metres)) return true;
        return false;
    }
    std::string key() const override { return "dem:" + folder_ + (enc_ == DemEncoding::Terrarium ? ":terrarium" : ":mapbox") + (dbg_ ? ":dbg" + std::to_string(dbg_) : ""); }
private:
    std::shared_ptr<const DemTile> tile(int z, long long x, long long y) const {
        const uint64_t key = tileKey(z, x, y);
        std::shared_ptr<const DemTile> t;
        if (cache_.find(key, t)) return t;
        auto pic = readPicture(folder_ + "/" + std::to_string(z) + "/" + std::to_string(x) + "/" + std::to_string(y) + ".png");
        if (pic && pic->w == pic->h) {
            auto d = std::make_shared<DemTile>();
            d->size = pic->w;
            d->h.resize((size_t)pic->w * pic->h);
            const DemEncoding enc = dbg_ == 2 ? (enc_ == DemEncoding::Terrarium ? DemEncoding::MapboxRgb : DemEncoding::Terrarium) : enc_;
            for (size_t i = 0; i < d->h.size(); i++) {
                const unsigned char* p = &pic->px[i * 4];
                if (p[3] == 0) { d->h[i] = std::nanf(""); continue; }
                d->h[i] = enc == DemEncoding::Terrarium ? (float)(p[0] * 256.0 + p[1] + p[2] / 256.0 - 32768.0)
                                                        : (float)(-10000.0 + (p[0] * 65536.0 + p[1] * 256.0 + p[2]) * 0.1);
            }
            t = d;
        }
        cache_.put(key, t);
        return t;
    }
    bool pixel(int z, long long gx, long long gy, double& v) const {
        const long long n = 1LL << z, span = n * pyr_.size;
        gx = ((gx % span) + span) % span;
        gy = std::clamp(gy, 0LL, span - 1);
        auto t = tile(z, gx / pyr_.size, gy / pyr_.size);
        if (!t) return false;
        const float h = t->h[(size_t)(gy % pyr_.size) * t->size + (size_t)(gx % pyr_.size)];
        if (std::isnan(h)) return false;
        v = h;
        return true;
    }
    bool bilinear(int z, double lon, double lat, double& metres) const {
        const double span = (double)(1LL << z) * pyr_.size;
        double gx = mercX(lon) * span - 0.5, gy = mercY(lat) * span - 0.5;
        if (dbg_ == 1) gx += 1.0;                               // the defect the tests look for: one pixel to the side
        const double fx = std::floor(gx), fy = std::floor(gy), tx = gx - fx, ty = gy - fy;
        double v[2][2];
        for (int j = 0; j < 2; j++)
            for (int i = 0; i < 2; i++)
                if (!pixel(z, (long long)fx + i, (long long)fy + j, v[j][i])) return false;
        metres = mixd(mixd(v[0][0], v[0][1], tx), mixd(v[1][0], v[1][1], tx), ty);
        return true;
    }
    std::string folder_;
    DemEncoding enc_;
    int dbg_;
    Pyramid pyr_;
    mutable TileCache<DemTile> cache_;
};

// ---------------------------------------------------------------- DEM: ESRI ASCII grid
class DemAscii : public DemSource {
public:
    DemAscii(const std::string& path, int dbg) : path_(path), dbg_(dbg) {
        std::string file = path;
        std::error_code ec;
        if (!fs::is_regular_file(fs::u8path(file), ec)) file = media::resolve(path);
        std::ifstream in(file, std::ios::binary);
        if (!in) throw std::runtime_error("planet: cannot read the ASCII grid " + path);
        std::stringstream ss;
        ss << in.rdbuf();
        const std::string text = ss.str();
        size_t pos = 0;
        auto word = [&](std::string& w) {
            while (pos < text.size() && std::isspace((unsigned char)text[pos])) pos++;
            const size_t b = pos;
            while (pos < text.size() && !std::isspace((unsigned char)text[pos])) pos++;
            w = text.substr(b, pos - b);
            return !w.empty();
        };
        double xll = 0, yll = 0, cell = 0, dx = 0, dy = 0;
        bool xCentre = false, yCentre = false;
        std::string key, value;
        for (;;) {                                               // the header: name value pairs, until a number alone
            const size_t save = pos;
            if (!word(key)) break;
            std::string lower = key;
            std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return (char)std::tolower(c); });
            const bool isKey = std::isalpha((unsigned char)lower[0]);
            if (!isKey) { pos = save; break; }
            word(value);
            const double v = std::atof(value.c_str());
            if (lower == "ncols") cols_ = (int)v;
            else if (lower == "nrows") rows_ = (int)v;
            else if (lower == "xllcorner") xll = v;
            else if (lower == "xllcenter") { xll = v; xCentre = true; }
            else if (lower == "yllcorner") yll = v;
            else if (lower == "yllcenter") { yll = v; yCentre = true; }
            else if (lower == "cellsize") cell = v;
            else if (lower == "dx") dx = v;
            else if (lower == "dy") dy = v;
            else if (lower == "nodata_value") nodata_ = v;
        }
        if (cols_ < 2 || rows_ < 2) throw std::runtime_error("planet: the ASCII grid " + path + " needs ncols and nrows of at least 2");
        dx_ = dx > 0 ? dx : cell;
        dy_ = dy > 0 ? dy : cell;
        if (dx_ <= 0 || dy_ <= 0) throw std::runtime_error("planet: the ASCII grid " + path + " needs a cellsize");
        west_ = xCentre ? xll - dx_ / 2 : xll;
        south_ = yCentre ? yll - dy_ / 2 : yll;
        h_.resize((size_t)cols_ * rows_);
        const char* p = text.c_str() + pos;
        for (size_t i = 0; i < h_.size(); i++) {
            char* end = nullptr;
            const double v = std::strtod(p, &end);
            if (end == p) throw std::runtime_error("planet: the ASCII grid " + path + " has fewer values than ncols x nrows");
            h_[i] = v == nodata_ ? std::nanf("") : (float)v;
            p = end;
        }
    }
    bool sample(double lon, double lat, double, double& metres) const override {
        const double east = west_ + cols_ * dx_, north = south_ + rows_ * dy_;
        for (double shift : { 0.0, 360.0, -360.0 }) {
            const double L = lon + shift;
            if (L < west_ || L > east || lat < south_ || lat > north) continue;
            double gx = (L - west_) / dx_ - 0.5, gy = (north - lat) / dy_ - 0.5;
            if (dbg_ == 1) gx += 1.0;
            const double fx = std::floor(gx), fy = std::floor(gy), tx = gx - fx, ty = gy - fy;
            double v[2][2];
            for (int j = 0; j < 2; j++)
                for (int i = 0; i < 2; i++) {
                    const int c = std::clamp((int)fx + i, 0, cols_ - 1), r = std::clamp((int)fy + j, 0, rows_ - 1);
                    const float h = h_[(size_t)r * cols_ + c];
                    if (std::isnan(h)) return false;
                    v[j][i] = h;
                }
            metres = mixd(mixd(v[0][0], v[0][1], tx), mixd(v[1][0], v[1][1], tx), ty);
            return true;
        }
        return false;
    }
    std::string key() const override { return "asc:" + path_ + (dbg_ ? ":dbg" + std::to_string(dbg_) : ""); }
private:
    std::string path_;
    int dbg_, cols_ = 0, rows_ = 0;
    double west_ = 0, south_ = 0, dx_ = 0, dy_ = 0, nodata_ = -9999;
    std::vector<float> h_;
};

// ---------------------------------------------------------------- imagery: tiles from a folder, an archive or vector data
// A pyramid of Web Mercator pictures, read through `Loader` (a folder of files, a PMTiles or MBTiles raster, or vector
// tiles drawn flat). A missing tile falls back to a coarser zoom; where picture alpha varies, the mix between pixels
// is weighted by it, so a transparent pixel adds no colour of its own.
class RasterXyz : public RasterSource {
public:
    using Loader = std::function<std::shared_ptr<Rgba>(int z, long long x, long long y)>;
    RasterXyz(Pyramid pyr, std::string key, Loader load, std::string credit = {}) : pyr_(pyr), key_(std::move(key)), load_(std::move(load)), credit_(std::move(credit)) {}
    std::string credit() const override { return credit_; }
    bool sample(double lon, double lat, double resolution, Color& c) const override {
        if (pyr_.zmax < 0) return false;
        for (int z = pyr_.zoomFor(lat, resolution); z >= pyr_.zmin; z--)
            if (bilinear(z, lon, lat, c)) return true;
        return false;
    }
    std::string key() const override { return key_; }
private:
    std::shared_ptr<const Rgba> tile(int z, long long x, long long y) const {
        const uint64_t key = tileKey(z, x, y);
        std::shared_ptr<const Rgba> t;
        if (cache_.find(key, t)) return t;
        t = load_(z, x, y);
        cache_.put(key, t);
        return t;
    }
    bool pixel(int z, long long gx, long long gy, unsigned char* rgba) const {
        const long long span = (1LL << z) * pyr_.size;
        gx = ((gx % span) + span) % span;
        gy = std::clamp(gy, 0LL, span - 1);
        auto t = tile(z, gx / pyr_.size, gy / pyr_.size);
        if (!t || t->w != pyr_.size) return false;
        std::memcpy(rgba, &t->px[((size_t)(gy % pyr_.size) * t->w + (size_t)(gx % pyr_.size)) * 4], 4);
        return true;
    }
    bool bilinear(int z, double lon, double lat, Color& out) const {
        const double span = (double)(1LL << z) * pyr_.size;
        const double gx = mercX(lon) * span - 0.5, gy = mercY(lat) * span - 0.5;
        const double fx = std::floor(gx), fy = std::floor(gy), tx = gx - fx, ty = gy - fy;
        unsigned char px[2][2][4];
        bool have[2][2], any = false;
        for (int j = 0; j < 2; j++)
            for (int i = 0; i < 2; i++) { have[j][i] = pixel(z, (long long)fx + i, (long long)fy + j, px[j][i]); any |= have[j][i]; }
        if (!any) return false;
        for (int j = 0; j < 2; j++)                              // a corner in a missing tile takes the value of the nearest corner that exists (never of another missing one: that is uninitialised memory)
            for (int i = 0; i < 2; i++)
                if (!have[j][i]) {
                    int bj = -1, bi = -1, best = 99;
                    for (int jj = 0; jj < 2; jj++)
                        for (int ii = 0; ii < 2; ii++)
                            if (have[jj][ii]) {
                                const int d = std::abs(jj - j) * 2 + std::abs(ii - i) * 2 + ((jj == (ty < 0.5 ? 0 : 1)) ? 0 : 1) + ((ii == (tx < 0.5 ? 0 : 1)) ? 0 : 1);
                                if (d < best) { best = d; bj = jj; bi = ii; }
                            }
                    std::memcpy(px[j][i], px[bj][bi], 4);
                }
        double sum[3] = { 0, 0, 0 }, alpha = 0, weight = 0;
        for (int j = 0; j < 2; j++)
            for (int i = 0; i < 2; i++) {
                const double w = (i ? tx : 1 - tx) * (j ? ty : 1 - ty), a = px[j][i][3];
                alpha += w * a;
                weight += w * a;
                for (int k = 0; k < 3; k++) sum[k] += w * a * px[j][i][k];
            }
        if (weight <= 0) return false;
        out = { (unsigned char)std::lround(sum[0] / weight), (unsigned char)std::lround(sum[1] / weight), (unsigned char)std::lround(sum[2] / weight), (unsigned char)std::lround(alpha) };
        return out.a > 0;
    }
    Pyramid pyr_;
    std::string key_;
    Loader load_;
    std::string credit_;
    mutable TileCache<Rgba> cache_;
};

// A picture from the bytes of a PNG or JPEG tile (empty: not a picture this build can read).
std::shared_ptr<Rgba> pictureFromMemory(const std::vector<unsigned char>& bytes) {
    const char* kind = nullptr;
    if (bytes.size() > 8 && bytes[0] == 0x89 && bytes[1] == 'P' && bytes[2] == 'N' && bytes[3] == 'G') kind = ".png";
    else if (bytes.size() > 3 && bytes[0] == 0xff && bytes[1] == 0xd8) kind = ".jpg";
    if (!kind) return nullptr;
    Image img = LoadImageFromMemory(kind, bytes.data(), (int)bytes.size());
    if (!img.data) return nullptr;
    ImageFormat(&img, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    auto out = std::make_shared<Rgba>();
    out->w = img.width; out->h = img.height;
    out->px.assign((unsigned char*)img.data, (unsigned char*)img.data + (size_t)img.width * img.height * 4);
    UnloadImage(img);
    return out;
}

Pyramid pyramidOf(const geo::vt::Archive& a) {
    Pyramid p;
    p.zmin = a.info().minZoom;
    p.zmax = a.info().maxZoom;
    p.size = a.info().tileSize;
    if (p.size <= 0) {                                           // the size of the first picture at the finest zoom
        p.size = 256;
        int x, y;
        std::vector<unsigned char> bytes;
        for (int z = p.zmax; z >= p.zmin; z--)
            if (a.anyTile(z, x, y) && a.tile(z, x, y, bytes)) {
                if (auto pic = pictureFromMemory(bytes)) p.size = pic->w;
                break;
            }
    }
    return p;
}

// Sources are shared by what they were told, so a script that asks for the same folder every frame reads it once.
template <class P, class F>
P sharedSource(const std::string& key, F make) {
    static std::map<std::string, P> all;
    auto it = all.find(key);
    if (it != all.end()) return it->second;
    return all[key] = make();
}
} // namespace

DemPtr demXyz(const std::string& folder, DemEncoding encoding, int debugBreak) {
    return sharedSource<DemPtr>("xyz|" + folder + "|" + std::to_string((int)encoding) + "|" + std::to_string(debugBreak),
                                [&] { return DemPtr(std::make_shared<DemXyz>(folder, encoding, debugBreak)); });
}
DemPtr demAscii(const std::string& path, int debugBreak) {
    return sharedSource<DemPtr>("asc|" + path + "|" + std::to_string(debugBreak), [&] { return DemPtr(std::make_shared<DemAscii>(path, debugBreak)); });
}
RasterPtr rasterXyz(const std::string& folder) {
    return sharedSource<RasterPtr>("raster|" + folder, [&] {
        const std::string dir = directory(folder);
        Pyramid pyr;
        pyr.scan(dir);
        return RasterPtr(std::make_shared<RasterXyz>(pyr, "raster:" + dir, [dir](int z, long long x, long long y) -> std::shared_ptr<Rgba> {
            for (const char* ext : { ".png", ".jpg", ".jpeg" })
                if (auto t = readPicture(dir + "/" + std::to_string(z) + "/" + std::to_string(x) + "/" + std::to_string(y) + ext)) return t;
            return nullptr;
        }));
    });
}

RasterPtr rasterArchive(const std::string& path) {
    return sharedSource<RasterPtr>("archive|" + path, [&] {
        const std::shared_ptr<const geo::vt::Archive> a = geo::vt::openArchive(path);
        const auto type = a->info().type;
        if (type == geo::vt::ArchiveInfo::TileType::Mvt)
            throw std::runtime_error("planet: " + path + " holds vector tiles; use rasterVector for those, rasterArchive is for PNG and JPEG pictures");
        if (type == geo::vt::ArchiveInfo::TileType::Webp || type == geo::vt::ArchiveInfo::TileType::Avif)
            throw std::runtime_error("planet: " + path + " holds WebP or AVIF tiles, which this build does not decode (PNG and JPEG are read)");
        return RasterPtr(std::make_shared<RasterXyz>(pyramidOf(*a), "archive:" + path, [a](int z, long long x, long long y) -> std::shared_ptr<Rgba> {
            std::vector<unsigned char> bytes;
            if (x < 0 || y < 0 || !a->tile(z, (int)x, (int)y, bytes)) return nullptr;
            return pictureFromMemory(bytes);
        }));
    });
}

RasterPtr rasterVector(const std::string& path, const geo::vt::Style& style) {
    char tag[160];
    std::snprintf(tag, sizeof tag, "%08x%08x%08x%08x%08x%08x%08x%08x%08x%d%d%d%g%d", style.earth, style.water, style.park, style.landuse, style.natural, style.building,
                  style.road, style.minorRoad, style.rail, style.roads, style.buildings, style.outlines, style.roadScale, style.minZoom);
    return sharedSource<RasterPtr>("vector|" + path + "|" + tag, [&] {
        const std::shared_ptr<const geo::vt::Archive> a = geo::vt::openArchive(path);
        if (a->info().type != geo::vt::ArchiveInfo::TileType::Mvt && a->info().type != geo::vt::ArchiveInfo::TileType::Unknown)
            throw std::runtime_error("planet: " + path + " holds picture tiles; use rasterArchive for those");
        Pyramid pyr;
        pyr.zmin = a->info().minZoom;
        pyr.zmax = 22;
        pyr.size = 256;
        const int dataMax = a->info().maxZoom;
        return RasterPtr(std::make_shared<RasterXyz>(pyr, "vector:" + path + ":" + tag, [a, style, dataMax](int z, long long x, long long y) -> std::shared_ptr<Rgba> {
            if (z < style.minZoom) return nullptr;
            const int dz = std::min(z, dataMax), k = std::min(z - dz, 10);
            if (z - dz > 10 || x < 0 || y < 0) return nullptr;
            const long long r = 1LL << k;
            geo::vt::Tile data;
            if (!a->vector(dz, (int)(x >> k), (int)(y >> k), data)) return nullptr;
            const int extent = data.layers.empty() ? 4096 : data.layers[0].extent;
            const geo::LonLat centre = geo::vt::tileToLonLat(dz, (int)(x >> k), (int)(y >> k), extent / 2.0, extent / 2.0, extent);
            const double metresPerUnit = 40075016.686 * std::cos(centre.lat * DEG) / (double)(1LL << dz) / extent;
            auto out = std::make_shared<Rgba>();
            out->w = out->h = 256;
            geo::vt::render(data, style, 256, (double)(x & (r - 1)) * extent / (double)r, (double)(y & (r - 1)) * extent / (double)r, (double)extent / (double)(r * 256), metresPerUnit, out->px);
            return out;
        }, "\xC2\xA9 OpenStreetMap contributors"));
    });
}

void mercatorTile(double lon, double lat, int zoom, int tileSize, int& x, int& y, double& px, double& py) {
    const double span = (double)(1LL << zoom) * tileSize, gx = mercX(lon) * span, gy = mercY(lat) * span;
    x = (int)std::floor(gx / tileSize);
    y = (int)std::floor(gy / tileSize);
    px = gx - (double)x * tileSize;
    py = gy - (double)y * tileSize;
}

void writeDemXyz(const std::string& folder, double west, double south, double east, double north, int zoom, DemEncoding encoding,
                 const std::function<double(double, double)>& f, int tileSize) {
    int x0, y0, x1, y1;
    double px, py;
    mercatorTile(west, north, zoom, tileSize, x0, y0, px, py);
    mercatorTile(east, south, zoom, tileSize, x1, y1, px, py);
    const double span = (double)(1LL << zoom) * tileSize;
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            std::vector<unsigned char> rgba((size_t)tileSize * tileSize * 4);
            for (int j = 0; j < tileSize; j++)
                for (int i = 0; i < tileSize; i++) {
                    const double lon = mercLon(((double)x * tileSize + i + 0.5) / span), lat = mercLat(((double)y * tileSize + j + 0.5) / span);
                    const double h = f(lon, lat);
                    unsigned char* p = &rgba[((size_t)j * tileSize + i) * 4];
                    if (encoding == DemEncoding::Terrarium) {
                        const double v = std::clamp(h + 32768.0, 0.0, 65535.99);
                        const double whole = std::floor(v);
                        p[0] = (unsigned char)(whole / 256.0);
                        p[1] = (unsigned char)std::fmod(whole, 256.0);
                        p[2] = (unsigned char)std::clamp(std::floor((v - whole) * 256.0), 0.0, 255.0);
                    } else {
                        const long v = std::clamp(std::lround((h + 10000.0) * 10.0), 0L, 16777215L);
                        p[0] = (unsigned char)(v >> 16); p[1] = (unsigned char)((v >> 8) & 255); p[2] = (unsigned char)(v & 255);
                    }
                    p[3] = 255;
                }
            const std::string dir = folder + "/" + std::to_string(zoom) + "/" + std::to_string(x);
            std::error_code ec;
            fs::create_directories(fs::u8path(dir), ec);
            Image img{ rgba.data(), tileSize, tileSize, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
            ExportImage(img, (dir + "/" + std::to_string(y) + ".png").c_str());
        }
}

// ---------------------------------------------------------------- terrain
namespace {
uint64_t hash3(int x, int y, int z, unsigned seed) {
    uint64_t h = (uint64_t)(unsigned)x * 0x9E3779B97F4A7C15ULL ^ (uint64_t)(unsigned)y * 0xC2B2AE3D27D4EB4FULL ^
                 (uint64_t)(unsigned)z * 0x165667B19E3779F9ULL ^ (uint64_t)seed * 0x27D4EB2F165667C5ULL;
    h ^= h >> 33; h *= 0xFF51AFD7ED558CCDULL; h ^= h >> 33; h *= 0xC4CEB9FE1A85EC53ULL; h ^= h >> 33;
    return h;
}
double lattice(int x, int y, int z, unsigned seed) { return (double)(hash3(x, y, z, seed) >> 40) / 16777216.0; }
double vnoise(double x, double y, double z, unsigned seed) {
    const double fx = std::floor(x), fy = std::floor(y), fz = std::floor(z);
    const int ix = (int)fx, iy = (int)fy, iz = (int)fz;
    const double tx = x - fx, ty = y - fy, tz = z - fz;
    const double ux = tx * tx * (3 - 2 * tx), uy = ty * ty * (3 - 2 * ty), uz = tz * tz * (3 - 2 * tz);
    double c[2][2][2];
    for (int a = 0; a < 2; a++) for (int b = 0; b < 2; b++) for (int d = 0; d < 2; d++) c[a][b][d] = lattice(ix + a, iy + b, iz + d, seed);
    return mixd(mixd(mixd(c[0][0][0], c[1][0][0], ux), mixd(c[0][1][0], c[1][1][0], ux), uy),
                mixd(mixd(c[0][0][1], c[1][0][1], ux), mixd(c[0][1][1], c[1][1][1], ux), uy), uz);
}

// The land share (1 land, 0 sea) of the 4096 x 2048 earth map at a place, bilinear.
double landShare(double lon, double lat) {
    const air::Raster& map = air::earthAlbedo(4096);
    const double fx = (lon + 180.0) / 360.0 * map.width - 0.5, fy = (90.0 - lat) / 180.0 * map.height - 0.5;
    const int x0 = (int)std::floor(fx), y0 = (int)std::floor(fy);
    const double tx = fx - x0, ty = fy - y0;
    auto at = [&](int x, int y) {
        x = ((x % map.width) + map.width) % map.width;
        y = std::clamp(y, 0, map.height - 1);
        return 1.0 - map.px[((size_t)y * map.width + x) * 4 + 3] / 255.0;
    };
    return mixd(mixd(at(x0, y0), at(x0 + 1, y0), tx), mixd(at(x0, y0 + 1), at(x0 + 1, y0 + 1), tx), ty);
}
} // namespace

double Terrain::procedural(double lon, double lat, double resolution, unsigned seed, bool cutByResolution) {
    const double land = landShare(lon, lat);
    const double ramp = smooth(0.5, 0.68, land);                  // the coast is the half level of the (blurred) land map
    if (ramp <= 0) return 0;
    const double cl = std::cos(lat * DEG), x = cl * std::cos(lon * DEG), y = cl * std::sin(lon * DEG), z = std::sin(lat * DEG);
    // Where the mountains are: a low-frequency mask, so plains stay plains and ranges are some hundreds of km long.
    const double m = 0.55 * vnoise(x * 3.0, y * 3.0, z * 3.0, seed + 3) + 0.30 * vnoise(x * 7.0, y * 7.0, z * 7.0, seed + 4) + 0.15 * vnoise(x * 17.0, y * 17.0, z * 17.0, seed + 5);
    const double mask = smooth(0.50, 0.66, m);
    // The height is the same at every resolution: tiles of different levels must agree where they meet.
    // Only the planetary-scale tiles (grid spacing over 60 km, seen from orbit) are band-limited: sampled pointwise they would
    // show single-vertex spikes of a few km; at that scale a level change is below a pixel.
    const double shortest = (cutByResolution || resolution > 60000.0) ? std::max(2.5 * resolution, 10.0) : 10.0;
    // Ridged multifractal: each octave is a sharp crease pattern, weighted by the one before, so the high ground carries
    // the fine detail and the valley floors stay smooth (the erosion look).
    double range = 0, weight = 1, amp = 1, hills = 0;
    int k = 0;
    for (double lambda = 40e3; lambda >= shortest && k < 22; lambda *= 0.5, k++) {
        const double s = radius / lambda, n = vnoise(x * s, y * s, z * s, seed + 31u * (unsigned)k);
        double r = 1.0 - std::fabs(2.0 * n - 1.0);
        r = 0.8 * r + 0.2 * r * r;                       // sharp crests
        r *= weight;
        weight = std::clamp(r * 2.2, 0.0, 1.0);
        range += r * amp;
        hills += (n - 0.5) * amp;
        amp *= 0.66;
    }
    const double tt = std::max(range - 1.50, 0.0);                                                  // a soft foot: the range rises from the plain over tens of km, not a step
    const double raw = 5200.0 * tt * tt / (tt + 0.25);                                              // peaks of 2 to 4.5 km in the ranges, compressed softly above 3.4 km
    const double relief = raw < 3400.0 ? raw : 3400.0 + 1100.0 * std::tanh((raw - 3400.0) / 1100.0);
    const double foothills = 150.0 * hills * (0.4 + 0.6 * (1.0 - mask));      // plains roll a little
    return ramp * (200.0 + foothills + mask * (relief + 100.0 * mask));
}

namespace {
// The global grid is a smooth 4.6 km surface. Where it says the ground is rough (the most it climbs or falls within a cell of
// where it is), the same ridged octaves as the procedural relief add the detail below 6 km; on plains they add almost nothing.
// Zero-mean, so the grid's own heights stay the mean heights.
double fineRelief(double lon, double lat, double resolution, unsigned seed, double relief, bool cutByResolution) {
    const double cl = std::cos(lat * DEG), x = cl * std::cos(lon * DEG), y = cl * std::sin(lon * DEG), z = std::sin(lat * DEG);
    const double shortest = (cutByResolution || resolution > 60000.0) ? std::max(2.5 * resolution, 10.0) : 10.0;
    double range = 0, weight = 1, amp = 1, hills = 0;
    int k = 0;
    for (double lambda = 6e3; lambda >= shortest && k < 20; lambda *= 0.5, k++) {
        const double s = radius / lambda, n = vnoise(x * s, y * s, z * s, seed + 977u + 31u * (unsigned)k);
        double r = 1.0 - std::fabs(2.0 * n - 1.0);
        r = 0.8 * r + 0.2 * r * r;
        r *= weight;
        weight = std::clamp(r * 2.2, 0.0, 1.0);
        range += r * amp;
        hills += (n - 0.5) * amp;
        amp *= 0.66;
    }
    return std::clamp(0.35 * relief, 0.0, 500.0) * (0.6 * (range - 0.55) + 1.0 * hills);
}

// How far inside the data of `d` the place is, 0 at its edge to 1 `reach` metres in: the nearest edge is found along eight rays
// (the first uncovered step, then bisection), so the weight is continuous and does not step as a probe crosses the edge.
double interior(const DemSource& d, double lon, double lat, double resolution, double reach) {
    if (reach <= 0) return 1;
    const double my = radius * DEG, mx = my * std::max(std::cos(lat * DEG), 1e-3);
    double scratch = 0, nearest = reach;
    bool all = true;
    for (int k = 0; k < 8; k++) {
        const double ca = std::cos(k * kPi / 4), sa = std::sin(k * kPi / 4);
        auto covered = [&](double m) { return d.sample(lon + m * ca / mx, lat + m * sa / my, resolution, scratch); };
        if (covered(reach)) continue;
        all = false;
        double lo = 0, hi = reach;
        for (int i = 0; i < 12; i++) { const double m = 0.5 * (lo + hi); if (covered(m)) lo = m; else hi = m; }
        nearest = std::min(nearest, hi);
    }
    return all ? 1.0 : smooth(0, reach, nearest);
}
} // namespace

Terrain::Terrain(TerrainOptions options) : options_(std::move(options)) {
    if (options_.procedural) global_ = options_.global ? options_.global : (options_.globalHeights && earthdata::haveHeights() ? globalHeights() : nullptr);
    std::ostringstream k;
    k << "terrain/3/" << options_.seed << "/" << options_.heightScale << "/" << options_.procedural << "/" << options_.clampSea << "/" << options_.cutByResolution
      << "/g" << (global_ ? global_->key() : "0") << "/s" << options_.seamReach;
    for (const DemPtr& d : options_.dem) k << "/" << d->key();
    key_ = k.str();
}

double Terrain::background(double lon, double lat, double resolution) const {
    if (!options_.procedural) return 0.0;
    double g = 0;
    if (!global_ || !global_->sample(lon, lat, resolution, g)) return procedural(lon, lat, resolution, options_.seed, options_.cutByResolution);
    if (g <= 1.0) return g;
    // The relief of the grid round here: the largest difference among the cell and its eight neighbours.
    const double step = 360.0 / 8640.0, cl = std::max(std::cos(lat * DEG), 1e-3);
    double lo = g, hi = g, v = 0;
    for (int j = -1; j <= 1; j++)
        for (int i = -1; i <= 1; i++) {
            if ((i || j) && global_->sample(lon + i * step / cl, std::clamp(lat + j * step, -89.9, 89.9), resolution, v)) { lo = std::min(lo, v); hi = std::max(hi, v); }
        }
    const double rough = smooth(0, 60, g);
    return g + rough * fineRelief(lon, lat, resolution, options_.seed, hi - lo, options_.cutByResolution);
}

double Terrain::height(double lon, double lat, double resolution) const {
    double h = 0;
    const DemSource* used = nullptr;
    for (const DemPtr& d : options_.dem)
        if (d->sample(lon, lat, resolution, h)) { used = d.get(); break; }
    if (!used) h = background(lon, lat, resolution);
    else if (global_ && options_.seamReach > 0) {                // a local DEM's edge blends into the global ground; with only the procedural relief behind it the edge stays a step (S3)
        const double w = interior(*used, lon, lat, resolution, options_.seamReach);
        if (w < 1) { const double b = background(lon, lat, resolution); h = b + w * (h - b); }
    }
    h *= options_.heightScale;
    return options_.clampSea ? std::max(h, 0.0) : h;
}

// ---------------------------------------------------------------- the cube sphere
namespace {
struct FaceAxes { DVec3 n, u, v; };
const FaceAxes kFaces[6] = {
    { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } },   { { -1, 0, 0 }, { 0, 0, 1 }, { 0, 1, 0 } },
    { { 0, 1, 0 }, { 0, 0, 1 }, { 1, 0, 0 } },   { { 0, -1, 0 }, { 1, 0, 0 }, { 0, 0, 1 } },
    { { 0, 0, 1 }, { 1, 0, 0 }, { 0, 1, 0 } },   { { 0, 0, -1 }, { 0, 1, 0 }, { 1, 0, 0 } } };
double tileSizeMetres(int level) { return kPi / 2 * radius / (double)(1LL << level); }
uint64_t idKey(const TileId& id) { return ((uint64_t)id.face << 60) | ((uint64_t)id.level << 52) | ((uint64_t)id.x << 26) | (uint64_t)id.y; }
void lonLat(const DVec3& d, double& lon, double& lat) { lon = std::atan2(d.y, d.x) * RAD; lat = std::atan2(d.z, std::hypot(d.x, d.y)) * RAD; }
} // namespace

DVec3 faceDirection(int face, double a, double b) {
    const FaceAxes& f = kFaces[std::clamp(face, 0, 5)];
    return normalize(f.n + f.u * std::tan(a * kPi / 4) + f.v * std::tan(b * kPi / 4));
}
DVec3 tileDirection(const TileId& id, double fx, double fy) {
    const double n = (double)(1LL << id.level);
    return faceDirection(id.face, -1 + 2 * (id.x + fx) / n, -1 + 2 * (id.y + fy) / n);
}

TileOptions::TileOptions() { material.roughness = 0.95f; }

// ---------------------------------------------------------------- tile data
namespace {
constexpr int N = kGrid;
constexpr int GRID = (N + 1) * (N + 1), VERTS = GRID + 4 * (N + 1), TRIS = N * N * 2 + 4 * N * 2;
constexpr int RASTER = 256;                              // texels of a tile's picture
constexpr double NOISE_PERIOD = 65536.0;

// The grid vertex of the k-th vertex round the tile (counter-clockwise seen from outside, starting at the corner (0, 0)).
int edgeVertex(int edge, int k) {
    switch (edge) {
        case 0: return 0 * (N + 1) + k;                  // bottom: j = 0, i = k
        case 1: return k * (N + 1) + N;                  // right: i = N, j = k
        case 2: return N * (N + 1) + (N - k);            // top: j = N, i = N - k
        default: return (N - k) * (N + 1);               // left: i = 0, j = N - k
    }
}

struct TileData : TileMesh {
    std::vector<unsigned char> grid;                     // the vertex colours that carry (i, j): 4 per vertex
    std::vector<unsigned char> plain;                    // flat colours for a scene without the earth material (made on first need)
    std::vector<unsigned char> picture;                  // RASTER x RASTER RGBA, when the user's imagery covers the tile
    bool hasPicture = false;
    int pictureMode = 0;                                 // 2: the user's colours, 3: land share in alpha (the coast from Natural Earth)
    std::vector<double> lon, lat;                        // per vertex
};

struct Node {
    DVec3 centre;
    double radius = 0, hmin = 0, hmax = 0, err = 0;
};

struct Config {
    int index = 0;
    std::shared_ptr<const Terrain> terrain;
    RasterPtr raster;
    CoastScale coast = CoastScale::Auto;
    std::string key;
    std::unordered_map<uint64_t, Node> nodes;
    struct Entry { std::shared_ptr<TileData> data; unsigned long long used = 0; };
    std::unordered_map<uint64_t, Entry> built;
};

std::shared_ptr<const Terrain> defaultTerrain() {
    static const std::shared_ptr<const Terrain> t = std::make_shared<Terrain>();
    return t;
}

std::shared_ptr<Config> configFor(const TileOptions& o) {
    static std::map<std::string, std::shared_ptr<Config>> all;
    const std::shared_ptr<const Terrain> terrain = o.terrain ? o.terrain : defaultTerrain();
    const std::string key = terrain->key() + "|" + (o.raster ? o.raster->key() : "") + "|g" + std::to_string(N) + "|c" + std::to_string((int)o.coast) + (geo::available(geo::Detail::M10) ? "t" : "");
    auto it = all.find(key);
    if (it != all.end()) return it->second;
    auto c = std::make_shared<Config>();
    c->index = (int)all.size();
    c->terrain = terrain;
    c->raster = o.raster;
    c->coast = o.coast;
    c->key = key;
    return all[key] = c;
}

double heightOf(const Config& c, const DVec3& dir, double resolution) {
    double lon, lat;
    lonLat(dir, lon, lat);
    return c.terrain->height(lon, lat, resolution);
}

// The bounding sphere of a tile from a 9 x 9 sample of its surface, and its error (before the parent's cap).
const Node& nodeOf(Config& c, const TileId& id) {
    const uint64_t key = idKey(id);
    auto it = c.nodes.find(key);
    if (it != c.nodes.end()) return it->second;
    const double size = tileSizeMetres(id.level), seg = size / N;
    DVec3 pts[81], sum;
    double hmin = 1e30, hmax = -1e30;
    for (int j = 0; j < 9; j++)
        for (int i = 0; i < 9; i++) {
            const DVec3 d = tileDirection(id, i / 8.0, j / 8.0);
            const double h = heightOf(c, d, size / 8);
            hmin = std::min(hmin, h); hmax = std::max(hmax, h);
            pts[j * 9 + i] = d * (radius + h);
            sum = sum + d;
        }
    Node n;
    n.centre = normalize(sum) * (radius + 0.5 * (hmin + hmax));
    for (const DVec3& p : pts) n.radius = std::max(n.radius, length(p - n.centre));
    n.radius += 0.15 * (hmax - hmin) + 0.02 * size;
    n.hmin = hmin; n.hmax = hmax;
    n.err = seg * seg / (8 * radius) + std::min(0.25 * seg, 0.5 * (hmax - hmin));
    return c.nodes.emplace(key, n).first->second;
}

// ---- selection
struct Ctx {
    Config& cfg;
    const TileOptions& o;
    const Camera& cam;
    double K, tau, halfCone, camR, horizonAngle;
    DVec3 camDir;
    std::vector<Selected>* out;
};

bool visible(const Ctx& x, const Node& n, double dist) {
    if (dist <= n.radius) return true;
    const DVec3 to = (n.centre - x.cam.position) * (1.0 / dist);
    const double ang = std::acos(std::clamp(dot(to, x.cam.forward), -1.0, 1.0)), spread = std::asin(std::min(1.0, n.radius / dist));
    if (ang - spread > x.halfCone) return false;
    if (x.camR > radius * 1.0000001) {                          // below the horizon: the camera's angle to the tile against the horizon cone, with the tile's own height
        const double centreR = length(n.centre);
        const double tileAngle = std::acos(std::clamp(dot(x.camDir, n.centre * (1.0 / centreR)), -1.0, 1.0));
        const double top = std::max(n.hmax, 0.0), tileSpread = std::asin(std::min(1.0, n.radius / centreR));
        if (tileAngle - tileSpread > x.horizonAngle + std::acos(radius / (radius + top))) return false;
    }
    return true;
}

void visit(Ctx& x, const TileId& id, double parentDistance, double parentErr, double parentSplit) {
    const Node& n = nodeOf(x.cfg, id);
    const double dist = length(n.centre - x.cam.position);
    if (!visible(x, n, dist)) return;
    double err = id.level == 0 ? n.err : std::min(n.err, 0.95 * parentErr);
    if (x.o.raster) err = std::max(err, tileSizeMetres(id.level) / 256.0);       // imagery: a tile's 256 texels set the sharpest the picture can be, so split until a texel is about a pixel
    const double d = std::max({ dist - n.radius, parentDistance, 1e-3 });
    // The colours (rock, snow, forest) are cut by contours of the height across a tile's triangles, so a range seen from far has the
    // coarse grid for an outline; the shading error is a few times the geometric one, hence the factor (S7: 4 = 0.75 px for the default 3).
    // Only from above 25 to 160 km (a ramp in the logarithm of the height, so a descent changes it a little each frame): lower down the tiles are many and near, and the cost of the finer split is large.
    const double hAlt = std::clamp((std::log(std::max(x.camR - radius, 1.0)) - std::log(25000.0)) / std::log(160000.0 / 25000.0), 0.0, 1.0), kShadeFinesse = 1.0 + 3.0 * hAlt * hAlt * (3 - 2 * hAlt);
    const double split = err * x.K * kShadeFinesse / x.tau;      // the distance inside which the tile is replaced by its children
    if (id.level < x.o.maxLevel && split > d && x.out->size() < 6000) {
        for (int c = 0; c < 4; c++) visit(x, { id.face, id.level + 1, id.x * 2 + (c & 1), id.y * 2 + (c >> 1) }, d, err, split);
        return;
    }
    Selected s;
    s.id = id;
    s.distance = d;
    s.morph = (id.level == 0 || !x.o.geomorph) ? 0.0 : smooth(split, parentSplit, d);
    s.centre = n.centre;
    s.radius = n.radius;
    x.out->push_back(s);
}

// ---- building a tile
// The heights, positions and normals of a (n + 3)^2 grid with one ring beyond the tile, `step` grid cells between samples.
struct Grid {
    int n;                                                       // samples along a side, ring included
    std::vector<DVec3> p;
    std::vector<double> h;
    const DVec3& at(int i, int j) const { return p[(size_t)(j + 1) * n + (size_t)(i + 1)]; }   // i, j from -1
};

Grid sampleGrid(Config& c, const TileId& id, int cells, double resolution) {
    Grid g;
    g.n = cells + 3;
    g.p.resize((size_t)g.n * g.n);
    g.h.resize((size_t)g.n * g.n);
    for (int j = -1; j <= cells + 1; j++)
        for (int i = -1; i <= cells + 1; i++) {
            const DVec3 d = tileDirection(id, (double)i / cells, (double)j / cells);
            const double h = heightOf(c, d, resolution);
            g.h[(size_t)(j + 1) * g.n + (size_t)(i + 1)] = h;
            g.p[(size_t)(j + 1) * g.n + (size_t)(i + 1)] = d * (radius + h);
        }
    return g;
}
DVec3 gridNormal(const Grid& g, int i, int j) {
    const DVec3 n = cross(g.at(i + 1, j) - g.at(i - 1, j), g.at(i, j + 1) - g.at(i, j - 1));
    return normalize(n);
}
void put3(std::vector<float>& v, int i, const DVec3& p) { v[3 * (size_t)i] = (float)p.x; v[3 * (size_t)i + 1] = (float)p.y; v[3 * (size_t)i + 2] = (float)p.z; }

// ---------------------------------------------------------------- the coast from Natural Earth
// A picture with transparent texels takes the colour of its covered neighbours there (two rings), so that the GPU's
// bilinear filter does not darken the edge of the covered part.
void bleedColour(std::vector<unsigned char>& rgba) {
    std::vector<char> has((size_t)RASTER * RASTER);
    for (size_t i = 0; i < has.size(); i++) has[i] = rgba[i * 4 + 3] != 0;
    for (int pass = 0; pass < 2; pass++) {
        const std::vector<unsigned char> src = rgba;
        const std::vector<char> was = has;
        for (int j = 0; j < RASTER; j++)
            for (int i = 0; i < RASTER; i++) {
                if (was[(size_t)j * RASTER + i]) continue;
                int sum[3] = { 0, 0, 0 }, n = 0;
                for (int dj = -1; dj <= 1; dj++)
                    for (int di = -1; di <= 1; di++) {
                        const int x = i + di, y = j + dj;
                        if (x < 0 || y < 0 || x >= RASTER || y >= RASTER || !was[(size_t)y * RASTER + x]) continue;
                        for (int k = 0; k < 3; k++) sum[k] += src[((size_t)y * RASTER + x) * 4 + k];
                        n++;
                    }
                if (!n) continue;
                for (int k = 0; k < 3; k++) rgba[((size_t)j * RASTER + i) * 4 + k] = (unsigned char)(sum[k] / n);
                has[(size_t)j * RASTER + i] = 1;
            }
    }
}

const geo::Geometry& landOf(geo::Detail s) { static std::map<int, geo::Geometry> all; auto it = all.find((int)s); return it != all.end() ? it->second : all.emplace((int)s, geo::land(s).merged()).first->second; }
const geo::Geometry& lakesOf(geo::Detail s) { static std::map<int, geo::Geometry> all; auto it = all.find((int)s); return it != all.end() ? it->second : all.emplace((int)s, geo::lakes(s).merged()).first->second; }

// The share of each cell of `box` that is land at one scale (lakes taken out).
geo::Coverage landCoverage(geo::Detail s, const geo::Bounds& box, int w, int h) {
    geo::Coverage land = geo::coverage(landOf(s), box, w, h);
    const geo::Coverage lakes = geo::coverage(lakesOf(s), box, w, h);
    for (size_t i = 0; i < land.v.size(); i++) land.v[i] = std::max(0.f, land.v[i] - lakes.v[i]);
    return land;
}

// The land share of tile `id`'s texels as alpha (RGB zero), or empty when the tile keeps the global map: too coarse (9 km a
// pixel or more), too near a pole, or too wide for a lon/lat window.
std::vector<unsigned char> coastTexels(const TileId& id, double size, CoastScale mode) {
    const double mpp = size / RASTER;
    if (mpp >= 9000.0) return {};
    geo::DetailMix mix;
    if (mode == CoastScale::Auto) mix = geo::detailFor(mpp, true);
    else {
        const geo::Detail s = mode == CoastScale::M110 ? geo::Detail::M110 : (mode == CoastScale::M10 && geo::available(geo::Detail::M10)) ? geo::Detail::M10 : geo::Detail::M50;
        mix.coarse = mix.fine = s;
    }
    double lonC, latC;
    lonLat(tileDirection(id, 0.5, 0.5), lonC, latC);
    double dlMin = 1e9, dlMax = -1e9, latMin = 1e9, latMax = -1e9;
    for (int j = 0; j <= 8; j++)
        for (int i = 0; i <= 8; i++) {
            double lon, lat;
            lonLat(tileDirection(id, i / 8.0, j / 8.0), lon, lat);
            double dl = lon - lonC;
            while (dl > 180) dl -= 360;
            while (dl < -180) dl += 360;
            dlMin = std::min(dlMin, dl); dlMax = std::max(dlMax, dl);
            latMin = std::min(latMin, lat); latMax = std::max(latMax, lat);
        }
    if (latMax > 86 || latMin < -86 || dlMax - dlMin > 80) return {};
    const double mLon = 0.08 * (dlMax - dlMin) + 1e-6, mLat = 0.08 * (latMax - latMin) + 1e-6;
    geo::Bounds box;
    box.west = lonC + dlMin - mLon; box.east = lonC + dlMax + mLon;
    box.south = latMin - mLat; box.north = latMax + mLat;
    while (box.west < -180) { box.west += 360; box.east += 360; }
    if (box.east > 180) box.east -= 360;                       // west > east: the window wraps the antimeridian
    const int cells = 384;
    geo::Coverage cov = landCoverage(mix.coarse, box, cells, cells);
    if (mix.fineWeight > 0 && mix.fine != mix.coarse) {
        const geo::Coverage fine = landCoverage(mix.fine, box, cells, cells);
        const float w = (float)mix.fineWeight;
        for (size_t i = 0; i < cov.v.size(); i++) cov.v[i] = (1 - w) * cov.v[i] + w * fine.v[i];
    }
    std::vector<unsigned char> out((size_t)RASTER * RASTER * 4, 0);
    for (int j = 0; j < RASTER; j++)
        for (int i = 0; i < RASTER; i++) {
            double lon, lat;
            lonLat(tileDirection(id, (double)i / (RASTER - 1), (double)j / (RASTER - 1)), lon, lat);
            out[((size_t)j * RASTER + i) * 4 + 3] = (unsigned char)std::lround(255.0 * std::clamp((double)cov.sample({ lon, lat }), 0.0, 1.0));
        }
    return out;
}

std::shared_ptr<TileData> makeTile(Config& c, const TileId& id) {
    auto t = std::make_shared<TileData>();
    const Node& node = nodeOf(c, id);
    const double size = tileSizeMetres(id.level), seg = size / N;
    t->origin = node.centre;
    t->vertices = VERTS;
    const Grid fine = sampleGrid(c, id, N, seg);
    const bool root = id.level == 0;
    const Grid coarse = root ? Grid{} : sampleGrid(c, id, N / 2, 2 * seg);
    for (std::vector<float>* v : { &t->position, &t->parentPosition, &t->normal, &t->parentNormal }) v->assign((size_t)VERTS * 3, 0.f);
    t->texcoord.assign((size_t)VERTS * 2, 0.f);
    t->height.resize((size_t)GRID);
    t->grid.assign((size_t)VERTS * 4, 255);
    t->lon.resize((size_t)VERTS); t->lat.resize((size_t)VERTS);

    // The parent's grid in the child's indices: even vertices are the parent's own, odd ones the average of their neighbours
    // along the parent's cell edges and diagonal (the triangles run (i, j) to (i + 1, j + 1)).
    auto coarseAt = [&](int i, int j) -> DVec3 {                   // i, j in -2 .. N + 2, even
        return coarse.at(i / 2, j / 2);
    };
    auto coarsePos = [&](int i, int j) -> DVec3 {
        if (root) return fine.at(i, j);
        const bool oi = i & 1, oj = j & 1;
        if (!oi && !oj) return coarseAt(i, j);
        if (oi && !oj) return (coarseAt(i - 1, j) + coarseAt(i + 1, j)) * 0.5;
        if (!oi && oj) return (coarseAt(i, j - 1) + coarseAt(i, j + 1)) * 0.5;
        return (coarseAt(i - 1, j - 1) + coarseAt(i + 1, j + 1)) * 0.5;
    };
    auto coarseNormalAt = [&](int i, int j) { return gridNormal(coarse, i / 2, j / 2); };
    auto coarseNormal = [&](int i, int j) -> DVec3 {
        if (root) return gridNormal(fine, i, j);
        const bool oi = i & 1, oj = j & 1;
        if (!oi && !oj) return coarseNormalAt(i, j);
        if (oi && !oj) return normalize(coarseNormalAt(i - 1, j) + coarseNormalAt(i + 1, j));
        if (!oi && oj) return normalize(coarseNormalAt(i, j - 1) + coarseNormalAt(i, j + 1));
        return normalize(coarseNormalAt(i - 1, j - 1) + coarseNormalAt(i + 1, j + 1));
    };

    const double n = (double)(1LL << id.level);
    const double a0 = -1 + 2.0 * id.x / n, a1 = -1 + 2.0 * (id.x + 1) / n, b0 = -1 + 2.0 * id.y / n, b1 = -1 + 2.0 * (id.y + 1) / n;
    const double ua = 0.5 * (a0 + a1) * kPi / 4 * radius, ub = 0.5 * (b0 + b1) * kPi / 4 * radius;     // metres on the face, the noise coordinates' origin
    const double ua0 = std::fmod(std::fmod(ua, NOISE_PERIOD) + NOISE_PERIOD, NOISE_PERIOD), ub0 = std::fmod(std::fmod(ub, NOISE_PERIOD) + NOISE_PERIOD, NOISE_PERIOD);
    for (int j = 0; j <= N; j++)
        for (int i = 0; i <= N; i++) {
            const int v = j * (N + 1) + i;
            put3(t->position, v, fine.at(i, j) - t->origin);
            put3(t->parentPosition, v, coarsePos(i, j) - t->origin);
            put3(t->normal, v, gridNormal(fine, i, j));
            put3(t->parentNormal, v, coarseNormal(i, j));
            t->height[(size_t)v] = fine.h[(size_t)(j + 1) * fine.n + (size_t)(i + 1)];
            const double a = mixd(a0, a1, (double)i / N), b = mixd(b0, b1, (double)j / N);
            t->texcoord[2 * (size_t)v] = (float)(ua0 + (a * kPi / 4 * radius - ua));
            t->texcoord[2 * (size_t)v + 1] = (float)(ub0 + (b * kPi / 4 * radius - ub));
            t->grid[4 * (size_t)v] = (unsigned char)(i * 7); t->grid[4 * (size_t)v + 1] = (unsigned char)(j * 7); t->grid[4 * (size_t)v + 2] = 255;
            lonLat(normalize(fine.at(i, j)), t->lon[(size_t)v], t->lat[(size_t)v]);
        }
    // Skirts: as deep as the largest mismatch with a coarser neighbour along the edge.
    double mismatch = 0;
    for (int edge = 0; edge < 4; edge++) {
        for (int k = 0; k <= N; k++) {
            const int v = edgeVertex(edge, k);
            auto pos = [&](int vv) { return DVec3{ t->position[3 * (size_t)vv], t->position[3 * (size_t)vv + 1], t->position[3 * (size_t)vv + 2] }; };
            mismatch = std::max(mismatch, length(pos(v) - DVec3{ t->parentPosition[3 * (size_t)v], t->parentPosition[3 * (size_t)v + 1], t->parentPosition[3 * (size_t)v + 2] }));
            for (int stride : { 4, 8 }) {
                const int k0 = k - k % stride, k1 = std::min(k0 + stride, N);
                if (k == k0 || k1 == k0) continue;
                const double f = (double)(k - k0) / (k1 - k0);
                mismatch = std::max(mismatch, length(pos(v) - (pos(edgeVertex(edge, k0)) * (1 - f) + pos(edgeVertex(edge, k1)) * f)));
            }
        }
    }
    t->skirtDepth = 2.0 * mismatch + 0.002 * size;
    for (int edge = 0; edge < 4; edge++)
        for (int k = 0; k <= N; k++) {
            const int e = edgeVertex(edge, k), s = GRID + edge * (N + 1) + k;
            for (int copy = 0; copy < 2; copy++) {                 // fine, then the parent's grid
                const std::vector<float>& src = copy ? t->parentPosition : t->position;
                std::vector<float>& dst = copy ? t->parentPosition : t->position;
                const DVec3 p{ src[3 * (size_t)e], src[3 * (size_t)e + 1], src[3 * (size_t)e + 2] };
                const DVec3 up = normalize(p + t->origin);
                put3(dst, s, p - up * t->skirtDepth);
            }
            for (int k3 = 0; k3 < 3; k3++) {
                t->normal[3 * (size_t)s + k3] = t->normal[3 * (size_t)e + k3];
                t->parentNormal[3 * (size_t)s + k3] = t->parentNormal[3 * (size_t)e + k3];
            }
            t->texcoord[2 * (size_t)s] = t->texcoord[2 * (size_t)e]; t->texcoord[2 * (size_t)s + 1] = t->texcoord[2 * (size_t)e + 1];
            for (int k4 = 0; k4 < 4; k4++) t->grid[4 * (size_t)s + k4] = t->grid[4 * (size_t)e + k4];
            t->lon[(size_t)s] = t->lon[(size_t)e]; t->lat[(size_t)s] = t->lat[(size_t)e];
        }
    // The user's picture, when it covers the tile: the texel k is the colour at k / (RASTER - 1) of the tile's width.
    if (c.raster) {
        Color probe;
        int covered = 0;
        for (int j = 0; j <= 4; j++)
            for (int i = 0; i <= 4; i++) {
                double lon, lat;
                lonLat(tileDirection(id, i / 4.0, j / 4.0), lon, lat);
                covered += c.raster->sample(lon, lat, size / RASTER, probe);
            }
        if (covered > 0) {
            t->hasPicture = true;
            t->pictureMode = 2;
            t->picture.assign((size_t)RASTER * RASTER * 4, 0);
            bool partial = false;
            for (int j = 0; j < RASTER; j++)
                for (int i = 0; i < RASTER; i++) {
                    double lon, lat;
                    lonLat(tileDirection(id, (double)i / (RASTER - 1), (double)j / (RASTER - 1)), lon, lat);
                    Color col{ 0, 0, 0, 0 };
                    if (!c.raster->sample(lon, lat, size / RASTER, col)) col = { 0, 0, 0, 0 };
                    partial |= col.a < 255;
                    std::memcpy(&t->picture[((size_t)j * RASTER + i) * 4], &col, 4);
                }
            if (partial) bleedColour(t->picture);
        }
    } else if (c.coast != CoastScale::Global) {
        t->picture = coastTexels(id, size, c.coast);
        if (!t->picture.empty()) { t->hasPicture = true; t->pictureMode = 3; }
    }
    return t;
}

const std::vector<unsigned char>& plainColours(TileData& t) {
    if (t.plain.empty()) {
        const air::Raster& map = air::earthAlbedo(4096);
        t.plain.resize((size_t)VERTS * 4);
        for (int v = 0; v < VERTS; v++) {
            const int x = std::clamp((int)((t.lon[(size_t)v] + 180) / 360 * map.width), 0, map.width - 1), y = std::clamp((int)((90 - t.lat[(size_t)v]) / 180 * map.height), 0, map.height - 1);
            std::memcpy(&t.plain[4 * (size_t)v], &map.px[((size_t)y * map.width + x) * 4], 3);
            t.plain[4 * (size_t)v + 3] = 255;
        }
    }
    return t.plain;
}

std::shared_ptr<TileData> tileData(Config& c, const TileId& id, unsigned long long stamp, int& built) {
    const uint64_t key = idKey(id);
    auto it = c.built.find(key);
    if (it != c.built.end()) { it->second.used = stamp; return it->second.data; }
    if (c.built.size() > 1800) {                                // forget the tiles not drawn lately (the slots keep the ones on show)
        for (auto e = c.built.begin(); e != c.built.end();) {
            if (e->second.used + 30 < stamp) e = c.built.erase(e); else ++e;
        }
    }
    built++;
    auto data = makeTile(c, id);
    c.built[key] = { data, stamp };
    return data;
}

// ---------------------------------------------------------------- the GPU side: slots
// A slot is a Geometry of the fixed topology (the grid, then the skirts) that can hold any tile. They live for the
// process: a Geometry's GPU mesh is freed only at shutdown, so a tile that leaves the screen hands its slot on.
struct Slot {
    g3d::GeometryPtr geometry;
    g3d::DynamicTexturePtr picture;
    std::shared_ptr<TileData> data;
    int config = -1;
    uint64_t id = 0;
    int morph = -1;                                              // quantised to 1 / 255
    bool skirts = true, plain = false, valid = false;
    unsigned long long used = 0;
    bool pictureDirty = false;
};

struct Store {
    std::vector<std::unique_ptr<Slot>> slots;
    std::map<std::pair<int, uint64_t>, size_t> assigned;
    unsigned long long clock = 0;
};
Store& store() { static Store s; return s; }

Mesh makeMesh() {
    Mesh m{};
    m.vertexCount = VERTS;
    m.triangleCount = TRIS;
    m.vertices = (float*)MemAlloc((unsigned)(VERTS * 3 * sizeof(float)));
    m.normals = (float*)MemAlloc((unsigned)(VERTS * 3 * sizeof(float)));
    m.texcoords = (float*)MemAlloc((unsigned)(VERTS * 2 * sizeof(float)));
    m.colors = (unsigned char*)MemAlloc((unsigned)(VERTS * 4));
    m.indices = (unsigned short*)MemAlloc((unsigned)(TRIS * 3 * sizeof(unsigned short)));
    std::memset(m.vertices, 0, (size_t)VERTS * 3 * sizeof(float));
    std::memset(m.normals, 0, (size_t)VERTS * 3 * sizeof(float));
    std::memset(m.texcoords, 0, (size_t)VERTS * 2 * sizeof(float));
    std::memset(m.colors, 255, (size_t)VERTS * 4);
    int t = 0;
    auto tri = [&](int a, int b, int c) { m.indices[t++] = (unsigned short)a; m.indices[t++] = (unsigned short)b; m.indices[t++] = (unsigned short)c; };
    for (int j = 0; j < N; j++)
        for (int i = 0; i < N; i++) {
            const int a = j * (N + 1) + i, b = a + 1, c = a + (N + 1), d = c + 1;
            tri(a, b, d); tri(a, d, c);                           // the diagonal runs (i, j) to (i + 1, j + 1)
        }
    for (int edge = 0; edge < 4; edge++)
        for (int k = 0; k < N; k++) {
            const int e0 = edgeVertex(edge, k), e1 = edgeVertex(edge, k + 1), s0 = GRID + edge * (N + 1) + k, s1 = s0 + 1;
            tri(e0, s0, e1); tri(e1, s0, s1);                     // facing out of the tile
        }
    UploadMesh(&m, true);
    return m;
}

Slot& newSlot() {
    Store& s = store();
    s.slots.push_back(std::make_unique<Slot>());
    Slot& slot = *s.slots.back();
    slot.geometry = std::make_shared<g3d::Geometry>([] { return makeMesh(); });
    slot.picture = std::make_shared<g3d::DynamicTexture>();
    slot.picture->every = 1;
    Slot* raw = &slot;
    slot.picture->make = [raw](int) -> Image {                    // the slot's own picture, uploaded once per tile it takes
        if (!raw->pictureDirty || !raw->data || !raw->data->hasPicture) return Image{};
        raw->pictureDirty = false;
        Image img{};
        const size_t bytes = (size_t)RASTER * RASTER * 4;
        img.data = MemAlloc((unsigned)bytes);
        std::memcpy(img.data, raw->data->picture.data(), bytes);
        img.width = img.height = RASTER;
        img.mipmaps = 1;
        img.format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
        return img;
    };
    return slot;
}

Slot& slotFor(int config, uint64_t id, unsigned long long stamp) {
    Store& s = store();
    auto it = s.assigned.find({ config, id });
    if (it != s.assigned.end() && s.slots[it->second]->used != stamp) {
        Slot& slot = *s.slots[it->second];
        slot.used = stamp;
        return slot;
    }
    for (size_t i = 0; i < s.slots.size(); i++) {
        Slot& slot = *s.slots[i];
        if (slot.used == stamp) continue;                          // taken by this frame's selection
        if (slot.valid) s.assigned.erase({ slot.config, slot.id });
        slot.config = config; slot.id = id; slot.valid = false; slot.morph = -1; slot.data = nullptr;
        slot.used = stamp;
        s.assigned[{ config, id }] = i;
        return slot;
    }
    Slot& slot = newSlot();
    slot.config = config; slot.id = id; slot.used = stamp;
    s.assigned[{ config, id }] = s.slots.size() - 1;
    return slot;
}

// Writes the tile into the mesh at morph m (0 own grid .. 1 the parent's).
void writeTile(Mesh& mesh, const TileData& t, float m, bool skirts, bool plainColour, const std::vector<unsigned char>* plain) {
    for (int v = 0; v < VERTS; v++) {
        const bool skirt = v >= GRID;
        const bool flat = !skirts && skirt;                        // skirts off: the wall collapses onto the edge
        const int src = flat ? edgeVertex((v - GRID) / (N + 1), (v - GRID) % (N + 1)) : v;
        for (int k = 0; k < 3; k++) {
            const size_t a = 3 * (size_t)src + k;
            mesh.vertices[3 * (size_t)v + k] = t.position[a] + (t.parentPosition[a] - t.position[a]) * m;
        }
        float nx = t.normal[3 * (size_t)v], ny = t.normal[3 * (size_t)v + 1], nz = t.normal[3 * (size_t)v + 2];
        nx += (t.parentNormal[3 * (size_t)v] - nx) * m; ny += (t.parentNormal[3 * (size_t)v + 1] - ny) * m; nz += (t.parentNormal[3 * (size_t)v + 2] - nz) * m;
        const float inv = 1.f / std::max(1e-6f, std::sqrt(nx * nx + ny * ny + nz * nz));
        mesh.normals[3 * (size_t)v] = nx * inv; mesh.normals[3 * (size_t)v + 1] = ny * inv; mesh.normals[3 * (size_t)v + 2] = nz * inv;
        mesh.texcoords[2 * (size_t)v] = t.texcoord[2 * (size_t)v]; mesh.texcoords[2 * (size_t)v + 1] = t.texcoord[2 * (size_t)v + 1];
    }
    std::memcpy(mesh.colors, plainColour && plain ? plain->data() : t.grid.data(), (size_t)VERTS * 4);
}

struct LayerState {
    TileOptions options;
    std::shared_ptr<Config> config;
    std::vector<g3d::Object3D*> objects;
    std::shared_ptr<Layer> layer;
};
} // namespace

struct LayerAccess {
    static void set(Layer& l, int selected, int built, std::vector<Selected> tiles) { l.selected_ = selected; l.built_ = built; l.tiles_ = std::move(tiles); }
};

// ---------------------------------------------------------------- public: selection and building
std::vector<Selected> select(const Camera& camera, const TileOptions& options) {
    const std::shared_ptr<Config> cfg = configFor(options);
    std::vector<Selected> out;
    const double tanHalf = std::tan(camera.fov * 0.5 * DEG);
    Ctx x{ *cfg, options, camera, options.viewportHeight / (2 * tanHalf), std::max(options.pixelError, 0.05), 0, length(camera.position), 0, normalize(camera.position), &out };
    x.halfCone = std::atan(tanHalf * std::sqrt(1 + sq(options.aspect))) + 0.06;
    x.horizonAngle = x.camR > radius ? std::acos(radius / x.camR) : 0;
    for (int face = 0; face < 6; face++) visit(x, { face, 0, 0, 0 }, 0, 0, 0);
    return out;
}

TileMesh buildTile(const TileId& id, const TileOptions& options) {
    const std::shared_ptr<Config> cfg = configFor(options);
    return *makeTile(*cfg, id);
}

std::vector<unsigned char> coastPicture(const TileId& id, const TileOptions& options) {
    if (options.coast == CoastScale::Global) return {};
    std::vector<unsigned char> rgba = coastTexels(id, tileSizeMetres(id.level), options.coast);
    std::vector<unsigned char> out;
    out.reserve(rgba.size() / 4);
    for (size_t i = 3; i < rgba.size(); i += 4) out.push_back(rgba[i]);
    return out;
}

std::shared_ptr<Layer> addTiles(World& world, g3d::Scene& scene, const TileOptions& options) {
    auto state = std::make_shared<LayerState>();
    state->options = options;
    state->config = configFor(options);
    state->layer = std::make_shared<Layer>();
    scene.logDepth = world.logDepth;
    world.addHook([state](int, g3d::Scene& sc, const View& v, const Camera& cam) -> double {
        const TileOptions& o = state->options;
        Config& cfg = *state->config;
        Store& st = store();
        const unsigned long long stamp = ++st.clock;
        std::vector<Selected> sel = select(cam, o);
        const bool plain = !sc.atmosphere.enabled || !o.earth;
        int built = 0;
        double hmax = 0;
        const Vector3 turn = planet::eulerFor(v.direction({ 0, 0, 1 }), v.direction({ 0, 1, 0 }));
        for (size_t i = 0; i < sel.size(); i++) {
            const Selected& s = sel[i];
            std::shared_ptr<TileData> data = tileData(cfg, s.id, stamp, built);
            Slot& slot = slotFor(cfg.index, idKey(s.id), stamp);
            const int mq = (int)std::lround(std::clamp(s.morph, 0.0, 1.0) * 255.0);
            if (!slot.valid || slot.data != data || slot.morph != mq || slot.skirts != o.skirts || slot.plain != plain) {
                const bool newTile = !slot.valid || slot.data != data;
                slot.data = data; slot.morph = mq; slot.skirts = o.skirts; slot.plain = plain; slot.valid = true;
                if (newTile && data->hasPicture) { slot.pictureDirty = true; slot.picture->version++; }
                const std::vector<unsigned char>* flat = plain ? &plainColours(*data) : nullptr;
                const bool skirts = o.skirts;
                slot.geometry->update([data, mq, skirts, plain, flat](Mesh& mesh) { writeTile(mesh, *data, mq / 255.f, skirts, plain, flat); },
                                      g3d::Geometry::PositionBuffer | g3d::Geometry::NormalBuffer | g3d::Geometry::TexcoordBuffer | g3d::Geometry::ColorBuffer);
            }
            while (state->objects.size() <= i) state->objects.push_back(sc.add(slot.geometry, g3d::Material{}));
            g3d::Object3D* ob = state->objects[i];
            ob->geometry = slot.geometry;
            ob->material = o.material;
            ob->material.castShadow = false;
            ob->material.earth = o.earth;
            ob->material.earthTile = data->hasPicture ? data->pictureMode : 1;
            ob->material.dynamicMap = data->hasPicture ? slot.picture : nullptr;
            ob->visible = true;
            ob->position = v.point(data->origin);
            ob->rotation = turn;
            ob->name = "planet tile";
            hmax = std::max(hmax, cfg.nodes[idKey(s.id)].hmax);
        }
        for (size_t i = sel.size(); i < state->objects.size(); i++) state->objects[i]->visible = false;
        const int drawn = (int)sel.size();
        if (o.raster && sc.credit.enabled) {                 // vector data from OpenStreetMap on screen: its credit
            const std::string credit = o.raster->credit();
            bool pictured = false;
            for (size_t i = 0; i < sel.size() && !pictured; i++) pictured = tileData(cfg, sel[i].id, stamp, built)->hasPicture;
            if (!credit.empty() && pictured) { sc.credit.shown = true; sc.credit.text = credit; }
        }
        LayerAccess::set(*state->layer, drawn, built, std::move(sel));
        // The far plane: the horizon of the camera and of the highest ground in view.
        return cam.horizon() + std::sqrt(2 * radius * std::max(hmax, 0.0)) + 100.0;
    });
    return state->layer;
}

} } } // rmtn::planet::tiles
