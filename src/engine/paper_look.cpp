// paper_look.cpp -- the paper material: matte, a fibre normal map made in code, light through thin paper.
#include "rmtn/paper.hpp"
#include <stdexcept>
#include <raylib.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <vector>

namespace rmtn {
namespace g3d {

namespace {

// splitmix64: a deterministic stream, the same on every platform.
struct Rng {
    uint64_t s;
    explicit Rng(uint64_t seed) : s(seed) {}
    uint64_t next() {
        uint64_t z = (s += 0x9e3779b97f4a7c15ULL);
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
        return z ^ (z >> 31);
    }
    double unit() { return (double)(next() >> 11) / 9007199254740992.0; }
};

const int FIBRE_SIZE = 512;
const double FIBRE_TILE = 0.1;                      // metres of paper in one tile

// The fibre normal map: short soft ridges (cellulose fibres, 1 - 5 mm long, a fraction of a millimetre wide, mostly
// lying along the machine direction with a spread), plus a fine grain, all wrapped at the tile's edges so it repeats.
// The slope is scaled to a fixed RMS, so the map's strength is one number whatever the fibre count.
Image makeFibreImage() {
    const int N = FIBRE_SIZE;
    std::vector<float> h((size_t)N * N, 0.f);
    Rng rng(0x70a9e7f1bULL);
    auto at = [&](int x, int y) -> float& { return h[(size_t)(((y % N) + N) % N) * N + (size_t)(((x % N) + N) % N)]; };
    const int fibres = 2800;
    for (int k = 0; k < fibres; k++) {
        const double x0 = rng.unit() * N, y0 = rng.unit() * N;
        const double spread = (rng.unit() + rng.unit() + rng.unit() - 1.5) * 0.9;       // radians about the machine direction
        const double len = 6 + rng.unit() * 18, amp = 0.5 + rng.unit(), sigma = 0.6 + rng.unit() * 0.5;
        const double dx = std::cos(spread), dy = std::sin(spread);
        for (double s = -len / 2; s <= len / 2; s += 0.5) {
            const double taper = std::sin(3.14159265 * (s + len / 2) / len);
            const double cx = x0 + dx * s, cy = y0 + dy * s;
            for (int j = -2; j <= 2; j++)
                for (int i = -2; i <= 2; i++) {
                    const int px = (int)std::floor(cx) + i, py = (int)std::floor(cy) + j;
                    const double ex = px + 0.5 - cx, ey = py + 0.5 - cy;
                    at(px, py) += (float)(amp * taper * 0.35 * std::exp(-(ex * ex + ey * ey) / (2 * sigma * sigma)));
                }
        }
    }
    std::vector<float> grain((size_t)N * N);
    for (float& g : grain) g = (float)(rng.unit() - 0.5);
    for (int y = 0; y < N; y++)                                   // a 3 x 3 blur of the grain, added at a low weight
        for (int x = 0; x < N; x++) {
            float sum = 0;
            for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) sum += grain[(size_t)(((y + j) % N + N) % N) * N + (size_t)(((x + i) % N + N) % N)];
            at(x, y) += sum / 9 * 0.9f;
        }
    std::vector<float> gx((size_t)N * N), gy((size_t)N * N);
    double sq = 0;
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
            const float dx = (at(x + 1, y) - at(x - 1, y)) * 0.5f, dy = (at(x, y + 1) - at(x, y - 1)) * 0.5f;
            gx[(size_t)y * N + (size_t)x] = dx; gy[(size_t)y * N + (size_t)x] = dy;
            sq += (double)dx * dx + (double)dy * dy;
        }
    const double rms = std::sqrt(sq / ((double)N * N * 2));          // per axis
    const double k = rms > 0 ? 0.20 / rms : 0;                       // the slope's RMS per axis: 0.2 (11 degrees)
    Image img{};
    img.data = MemAlloc((unsigned)(N * N * 4));
    img.width = img.height = N;
    img.mipmaps = 1;
    img.format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
    unsigned char* px = (unsigned char*)img.data;
    for (size_t i = 0; i < (size_t)N * N; i++) {
        double nx = -gx[i] * k, ny = -gy[i] * k, nz = 1;
        const double l = std::sqrt(nx * nx + ny * ny + nz * nz);
        nx /= l; ny /= l; nz /= l;
        px[4 * i] = (unsigned char)std::lround((nx * 0.5 + 0.5) * 255);
        px[4 * i + 1] = (unsigned char)std::lround((ny * 0.5 + 0.5) * 255);
        px[4 * i + 2] = (unsigned char)std::lround((nz * 0.5 + 0.5) * 255);
        px[4 * i + 3] = 255;
    }
    return img;
}

}  // namespace

DynamicTexturePtr paperFibreMap() {
    static std::mutex lock;
    static DynamicTexturePtr map;
    std::lock_guard<std::mutex> g(lock);
    if (!map) {
        map = std::make_shared<DynamicTexture>();
        map->make = [](int) { return makeFibreImage(); };    // run at draw time, once
        map->every = 1 << 30;
    }
    return map;
}

float paperTransmission(float thickness) {
    return std::exp(-std::max(thickness, 0.f) / 0.00015f);
}

Material paperMaterial(Color color, float thickness, bool fibre) {
    Material m;
    m.color = color;
    m.roughness = 0.92f;
    m.metalness = 0;
    m.reflection = 0.5f;
    m.translucency = 0.55f * paperTransmission(thickness);
    m.translucencyColor = { 255, 238, 210, 255 };
    m.vertexTranslucency = true;
    if (fibre) {
        m.dynamicNormalMap = paperFibreMap();
        m.normalScale = 0.3f;                      // a faint tooth at card-viewing distance (1 read as stucco on a 0.3 m card)
        m.normalTile = { 1, 1 };                      // a Sheet sets the repeat from its size; a mesh sets its own
    }
    return m;
}

void Sheet::paper(Color frontColor, Color backColor, float edgeShade) {
    if (backColor.a == 0) backColor = frontColor;
    front = paperMaterial(frontColor, thickness);
    back = paperMaterial(backColor, thickness);
    auto shade = [&](unsigned char c) { return (unsigned char)std::clamp((int)std::lround(c * edgeShade), 0, 255); };
    edgeColor = { shade(frontColor.r), shade(frontColor.g), shade(frontColor.b), 255 };
    lightLayers = true;
    contactShadow = 0.4f;
}

// ---------------------------------------------------------------- the paper look for a whole scene
namespace {
bool isPaperSheet(const Material& m) { return m.vertexTranslucency && m.translucency > 0; }   // a Sheet already has its own paper look

bool hasFoliage(const Object3D& o) {
    if (o.field || o.instances) return true;
    for (const auto& c : o.children) if (hasFoliage(*c)) return true;
    return false;
}
void paperify(Object3D& o, const ScenePaperLook& look, int& count) {
    if (look.lines && (o.field || o.instances || o.model || o.splats || o.surface || o.emitter)) o.material.lineWidth = 0;   // grass, trees, models: an outline round every blade is ink soup
    if (o.geometry && !o.model) {
        Material& m = o.material;
        const bool skip = m.unlit || m.opacity < 1.f || m.earth || m.shadowOnly || isPaperSheet(m) || m.shading != Shading::Standard;
        if ((m.unlit || m.opacity < 1.f || m.earth || m.shadowOnly) && look.lines) m.lineWidth = 0;   // sea, glass, the planet surface: no outline
        if (!skip) {
            m.roughness = std::max(m.roughness, look.matte);
            m.metalness *= 1.f - look.matte * 0.9f;
            m.reflection = std::min(m.reflection, 0.35f);
            if (look.bands > 0) {
                m.shading = Shading::Toon;
                m.toon.bands = look.bands;
                m.toon.softness = look.softness;
                m.toon.highlight = 0;
                m.toon.rim = BLANK;
            }
            if (look.fibre > 0 && m.normalMap.empty() && !m.dynamicNormalMap) {
                m.dynamicNormalMap = paperFibreMap();
                m.normalScale = look.fibre;
                m.normalTile = { look.tile, look.tile };
            }
            if (look.lines) { m.lineColor = BLANK; m.lineWidth = 1; }
            count++;
        }
    }
    for (auto& c : o.children) paperify(*c, look, count);
}
}  // namespace

int applyScenePaperLook(Scene& scene, const ScenePaperLook& look) {
    if (look.bands < 0 || look.softness < 0 || look.fibre < 0 || look.matte < 0 || look.matte > 1)
        throw std::invalid_argument("applyScenePaperLook: bands, softness and fibre must not be negative and matte is 0..1");
    int count = 0;
    bool foliage = false;                       // an outline round every blade of grass and leaf is ink soup: no lines in such a scene
    for (auto& o : scene.objects) foliage = foliage || hasFoliage(*o);
    ScenePaperLook eff = look;
    if (foliage) eff.lines = false;
    for (auto& o : scene.objects) paperify(*o, eff, count);
    if (look.cut) scene.cutPaper.enabled = true;
    if (eff.lines) {
        scene.lines.enabled = true;
        scene.lines.color = look.lineColor;
        scene.lines.width = look.lineWidth;
        scene.lines.wobble = look.wobble;
    }
    return count;
}

}  // namespace g3d
}  // namespace rmtn
