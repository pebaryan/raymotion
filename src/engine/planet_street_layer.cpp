// planet_street_layer.cpp -- planet:: S5 of 0.16: the street, the GPU side. The layer that draws planet_street.cpp's tile models:
// meshes built lazily on the first frame a tile is in range and cached for the process, a facade texture with lit windows,
// instanced trees and lamps, a lawn per tile, water bodies re-placed camera-relative, real lamp lights, the map credit.
// See include/rmtn/planet_street.hpp and docs/planet.md ("S5").
#include "rmtn/planet_street.hpp"
#include "rmtn/flora.hpp"
#include <raymath.h>
#include "rmtn/timeline.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>

extern "C" void (*glfwGetProcAddress(const char*))(void);
namespace rmtn {
namespace planet {
namespace street {

namespace {
constexpr double DEG = kPi / 180;
double smooth01(double a, double b, double x) { const double t = std::clamp((x - a) / (b - a), 0.0, 1.0); return t * t * (3 - 2 * t); }
uint64_t mix64(uint64_t x) { return h64(x); }
double unit(uint64_t h) { return (double)(mix64(h) >> 11) * (1.0 / 9007199254740992.0); }
}

// ---------------------------------------------------------------- the facade picture
Image facadeImage(bool lit) {
    constexpr int N = 512, CELL = 128;
    Image img = GenImageColor(N, N, BLANK);
    ImageFormat(&img, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    Color* px = (Color*)img.data;
    for (int cy = 0; cy < 4; cy++)
        for (int cx = 0; cx < 4; cx++) {
            const uint64_t id = (uint64_t)cy * 4 + cx;
            const double r = unit(id * 7919 + 17);                              // a window is lit when r is under the share
            const double warm = unit(id * 104729 + 3);
            for (int y = 0; y < CELL; y++)
                for (int x = 0; x < CELL; x++) {
                    Color c = lit ? Color{ 0, 0, 0, 0 } : Color{ 246, 243, 236, 255 };
                    const int gx = x, gy = y;
                    const bool glass = gx >= 36 && gx < 92 && gy >= 24 && gy < 96;
                    const bool frame = gx >= 31 && gx < 97 && gy >= 19 && gy < 101 && !glass;
                    const bool sill = gx >= 27 && gx < 101 && gy >= 101 && gy < 108;
                    const bool mullion = glass && ((gx >= 62 && gx < 66) || (gy >= 58 && gy < 61));
                    if (lit) {
                        if (glass && !mullion) {
                            const double k = 0.82 + 0.18 * warm;
                            c = { (unsigned char)(255 * k), (unsigned char)((200 + 40 * warm) * k), (unsigned char)((120 + 70 * warm * warm) * k), (unsigned char)std::lround(255 * (1.0 - r * 0.97)) };
                        }
                    } else {
                        const int n = (int)(unit(((uint64_t)(cy * CELL + y) << 20) ^ (uint64_t)(cx * CELL + x)) * 7) - 3;      // plaster grain
                        c = { (unsigned char)std::clamp(c.r + n, 0, 255), (unsigned char)std::clamp(c.g + n, 0, 255), (unsigned char)std::clamp(c.b + n, 0, 255), 255 };
                        if (frame) c = { 232, 229, 220, 255 };
                        if (sill) c = { 200, 196, 186, 255 };
                        if (glass) c = mullion ? Color{ 214, 211, 203, 255 } : Color{ 54, 66, 82, 255 };
                        if (glass && gy < 32) c = { 38, 48, 62, 255 };                  // the reveal under the lintel
                        if (gy >= 118) c = { 228, 224, 214, 255 };                      // a string course between floors
                    }
                    px[(size_t)(cy * CELL + y) * N + (size_t)(cx * CELL + x)] = c;
                }
        }
    return img;
}

namespace {

// ---------------------------------------------------------------- small meshes for the instanced things
struct Vert { Vector3 p, n; Vector2 uv; Color c; };
struct Soup { std::vector<Vert> v; std::vector<unsigned short> idx; };

g3d::GeometryPtr geometryOf(std::shared_ptr<const Soup> s) {
    return std::make_shared<g3d::Geometry>([s] {
        Mesh m{};
        m.vertexCount = (int)s->v.size();
        m.triangleCount = (int)s->idx.size() / 3;
        m.vertices = (float*)MemAlloc((unsigned)(m.vertexCount * 3 * sizeof(float)));
        m.normals = (float*)MemAlloc((unsigned)(m.vertexCount * 3 * sizeof(float)));
        m.texcoords = (float*)MemAlloc((unsigned)(m.vertexCount * 2 * sizeof(float)));
        m.colors = (unsigned char*)MemAlloc((unsigned)(m.vertexCount * 4));
        m.indices = (unsigned short*)MemAlloc((unsigned)(s->idx.size() * sizeof(unsigned short)));
        for (int k = 0; k < m.vertexCount; k++) {
            const Vert& v = s->v[(size_t)k];
            m.vertices[k * 3] = v.p.x; m.vertices[k * 3 + 1] = v.p.y; m.vertices[k * 3 + 2] = v.p.z;
            m.normals[k * 3] = v.n.x; m.normals[k * 3 + 1] = v.n.y; m.normals[k * 3 + 2] = v.n.z;
            m.texcoords[k * 2] = v.uv.x; m.texcoords[k * 2 + 1] = v.uv.y;
            m.colors[k * 4] = v.c.r; m.colors[k * 4 + 1] = v.c.g; m.colors[k * 4 + 2] = v.c.b; m.colors[k * 4 + 3] = 255;
        }
        std::memcpy(m.indices, s->idx.data(), s->idx.size() * sizeof(unsigned short));
        UploadMesh(&m, false);
        return m;
    });
}
std::shared_ptr<g3d::AnimatedMesh> animatedOf(const Soup& soup) {
    auto am = std::make_shared<g3d::AnimatedMesh>();
    am->frames = 1;
    am->vertices = (int)soup.v.size();
    am->positions.resize(soup.v.size() * 3);
    am->normals.resize(soup.v.size() * 3);
    Vector3 lo{ 1e9f, 1e9f, 1e9f }, hi{ -1e9f, -1e9f, -1e9f };
    for (size_t i = 0; i < soup.v.size(); i++) {
        const Vert& v = soup.v[i];
        am->positions[i * 3] = v.p.x; am->positions[i * 3 + 1] = v.p.y; am->positions[i * 3 + 2] = v.p.z;
        am->normals[i * 3] = v.n.x; am->normals[i * 3 + 1] = v.n.y; am->normals[i * 3 + 2] = v.n.z;
        lo = Vector3Min(lo, v.p); hi = Vector3Max(hi, v.p);
    }
    am->centre = Vector3Scale(Vector3Add(lo, hi), 0.5f);
    am->radius = Vector3Distance(lo, hi) * 0.5f + 0.05f;
    am->rest = geometryOf(std::make_shared<Soup>(soup));
    return am;
}

// An icosphere (subdiv 1: 80 faces, 2: 320) with each vertex pushed by a hash, as a crown.
void crown(Soup& s, Vector3 centre, float radius, int subdiv, float squash, uint64_t seed, Color top, Color bottom) {
    const float t = (1.f + std::sqrt(5.f)) / 2.f;
    std::vector<Vector3> v = { { -1, t, 0 }, { 1, t, 0 }, { -1, -t, 0 }, { 1, -t, 0 }, { 0, -1, t }, { 0, 1, t }, { 0, -1, -t }, { 0, 1, -t }, { t, 0, -1 }, { t, 0, 1 }, { -t, 0, -1 }, { -t, 0, 1 } };
    for (Vector3& p : v) p = Vector3Normalize(p);
    std::vector<std::array<int, 3>> f = { { 0, 11, 5 }, { 0, 5, 1 }, { 0, 1, 7 }, { 0, 7, 10 }, { 0, 10, 11 }, { 1, 5, 9 }, { 5, 11, 4 }, { 11, 10, 2 }, { 10, 7, 6 }, { 7, 1, 8 },
                                          { 3, 9, 4 }, { 3, 4, 2 }, { 3, 2, 6 }, { 3, 6, 8 }, { 3, 8, 9 }, { 4, 9, 5 }, { 2, 4, 11 }, { 6, 2, 10 }, { 8, 6, 7 }, { 9, 8, 1 } };
    for (int s2 = 0; s2 < subdiv; s2++) {
        std::map<std::pair<int, int>, int> mid;
        auto middle = [&](int a, int b) {
            const auto key = std::make_pair(std::min(a, b), std::max(a, b));
            auto it = mid.find(key);
            if (it != mid.end()) return it->second;
            v.push_back(Vector3Normalize(Vector3Scale(Vector3Add(v[(size_t)a], v[(size_t)b]), 0.5f)));
            return mid[key] = (int)v.size() - 1;
        };
        std::vector<std::array<int, 3>> nf;
        for (const auto& tri : f) {
            const int a = middle(tri[0], tri[1]), b = middle(tri[1], tri[2]), c = middle(tri[2], tri[0]);
            nf.push_back({ tri[0], a, c }); nf.push_back({ tri[1], b, a }); nf.push_back({ tri[2], c, b }); nf.push_back({ a, b, c });
        }
        f = nf;
    }
    std::vector<Vector3> pos(v.size());
    for (size_t i = 0; i < v.size(); i++) {
        const float bump = 0.84f + 0.32f * (float)unit(seed * 131 + i * 17);
        pos[i] = { centre.x + v[i].x * radius * bump, centre.y + v[i].y * radius * bump * squash, centre.z + v[i].z * radius * bump };
    }
    const size_t base = s.v.size();
    for (size_t i = 0; i < v.size(); i++) {
        const float k = std::clamp(v[i].y * 0.5f + 0.5f, 0.f, 1.f);
        const float j = 0.88f + 0.24f * (float)unit(seed * 977 + i * 31);
        Vert vx;
        vx.p = pos[i]; vx.n = Vector3Normalize({ v[i].x, v[i].y * 0.8f, v[i].z }); vx.uv = { 0, 0 };
        vx.c = { (unsigned char)std::clamp((bottom.r + (top.r - bottom.r) * k) * j, 0.f, 255.f), (unsigned char)std::clamp((bottom.g + (top.g - bottom.g) * k) * j, 0.f, 255.f),
                 (unsigned char)std::clamp((bottom.b + (top.b - bottom.b) * k) * j, 0.f, 255.f), 255 };
        s.v.push_back(vx);
    }
    for (const auto& tri : f) { s.idx.push_back((unsigned short)(base + (size_t)tri[0])); s.idx.push_back((unsigned short)(base + (size_t)tri[1])); s.idx.push_back((unsigned short)(base + (size_t)tri[2])); }
}
void prism(Soup& s, float r0, float r1, float y0, float y1, int sides, Color c) {
    const size_t base = s.v.size();
    for (int i = 0; i < sides; i++) {
        const float a = 2 * (float)kPi * i / sides, cx = std::cos(a), cz = std::sin(a);
        for (int k = 0; k < 2; k++) {
            Vert v;
            v.p = { cx * (k ? r1 : r0), k ? y1 : y0, cz * (k ? r1 : r0) };
            v.n = { cx, 0, cz }; v.uv = { 0, 0 }; v.c = c;
            s.v.push_back(v);
        }
    }
    for (int i = 0; i < sides; i++) {
        const size_t a = base + (size_t)i * 2, b = base + (size_t)((i + 1) % sides) * 2;
        s.idx.insert(s.idx.end(), { (unsigned short)a, (unsigned short)(b + 1), (unsigned short)(a + 1), (unsigned short)a, (unsigned short)b, (unsigned short)(b + 1) });
    }
}
std::shared_ptr<g3d::AnimatedMesh> blobTree(int subdiv, uint64_t seed, Color top, Color bottom) {
    Soup s;
    prism(s, 0.24f, 0.15f, 0.f, 3.4f, 6, { 88, 70, 56, 255 });
    crown(s, { 0, 6.2f, 0 }, 3.3f, subdiv, 1.05f, seed, top, bottom);
    return animatedOf(s);
}
struct LampMeshes { std::shared_ptr<g3d::AnimatedMesh> pole, head; };
LampMeshes lampMeshes() {
    static const LampMeshes m = [] {
        LampMeshes out;
        Soup pole, head;
        prism(pole, 0.075f, 0.055f, 0.f, 5.1f, 6, { 52, 56, 60, 255 });
        prism(pole, 0.16f, 0.16f, 0.f, 0.35f, 6, { 46, 50, 54, 255 });
        crown(head, { 0, 5.35f, 0 }, 0.3f, 1, 0.9f, 7, { 255, 244, 214, 255 }, { 255, 226, 170, 255 });
        out.pole = animatedOf(pole);
        out.head = animatedOf(head);
        return out;
    }();
    return m;
}

// ---------------------------------------------------------------- the textures
g3d::DynamicTexturePtr facadeTexture(bool lit) {
    static g3d::DynamicTexturePtr day = [] {
        auto t = std::make_shared<g3d::DynamicTexture>();
        t->make = [](int) { return facadeImage(false); };
        t->every = 1 << 30;
        return t;
    }();
    static g3d::DynamicTexturePtr night = [] {
        auto t = std::make_shared<g3d::DynamicTexture>();
        t->make = [](int) { return facadeImage(true); };
        t->every = 1 << 30;
        return t;
    }();
    return lit ? night : day;
}

// ---------------------------------------------------------------- meshes of a tile on the GPU
struct TileGpu {
    std::shared_ptr<const TileModel> model;
    g3d::GeometryPtr walls, roofs, roads, marks, rails, bridges, overlay;
    std::shared_ptr<const std::vector<float>> parkMask;
};

g3d::GeometryPtr geometryOfMesh(std::shared_ptr<const MeshData> m, float lift = 0) {
    if (!m || m->vertices() < 3) return nullptr;
    return std::make_shared<g3d::Geometry>([m, lift] {
        Mesh mesh{};
        const int n = (int)(m->vertices() / 3 * 3);
        mesh.vertexCount = n;
        mesh.triangleCount = n / 3;
        mesh.vertices = (float*)MemAlloc((unsigned)n * 3 * sizeof(float));
        mesh.normals = (float*)MemAlloc((unsigned)n * 3 * sizeof(float));
        mesh.texcoords = (float*)MemAlloc((unsigned)n * 2 * sizeof(float));
        mesh.colors = (unsigned char*)MemAlloc((unsigned)n * 4);
        std::memcpy(mesh.vertices, m->position.data(), (size_t)n * 3 * sizeof(float));
        std::memcpy(mesh.normals, m->normal.data(), (size_t)n * 3 * sizeof(float));
        std::memcpy(mesh.texcoords, m->uv.data(), (size_t)n * 2 * sizeof(float));
        if (lift != 0)                                              // the lit-window twin of the walls stands a little off them
            for (int i = 0; i < n; i++) for (int k = 0; k < 3; k++) mesh.vertices[i * 3 + k] += m->normal[(size_t)i * 3 + k] * lift;
        if (lift != 0) std::memset(mesh.colors, 255, (size_t)n * 4);
        else std::memcpy(mesh.colors, m->colour.data(), (size_t)n * 4);
        UploadMesh(&mesh, false);
        return mesh;
    });
}

struct Registry {
    std::map<std::string, std::shared_ptr<TileGpu>> tiles;
    std::map<std::string, bool> absent;
    double buildSeconds = 0;
};
Registry& registry() { static Registry r; return r; }

std::string cacheKey(const Options& o, int zoom, const std::string& terrainKey) {
    char b[128];
    std::snprintf(b, sizeof b, "|z%d|f%g|e%g|%d%d%d%d%d|r%d|c%d|b%d|l%d|s%d|%g", zoom, o.floorHeight, o.edge, o.buildings, o.roads, o.water, o.trees, o.lamps, o.estimatedRoofs, o.clipTiles, o.baseMode, o.roadLift, o.suburbs, o.suburbReach);
    return o.archive + b + "|" + terrainKey;
}

// Trees: flora's oak and birch up close, a blob of leaves beyond.
struct TreeKit {
    flora::TreePtr oak, birch;
    std::array<std::shared_ptr<g3d::AnimatedMesh>, 4> blobNear, blobFar;
};
const TreeKit& treeKit() {
    static const TreeKit kit = [] {
        TreeKit k;
        flora::TreeBuild b;
        b.views = 1; b.elevations = 1; b.frames = 8;
        flora::TreeSpec oak = flora::oak(); oak.height = 15; oak.crownRadius = 5.2f; oak.seed = 11;
        flora::TreeSpec birch = flora::birch(); birch.height = 13; birch.seed = 12;
        k.oak = flora::makeTree(oak, b);
        k.birch = flora::makeTree(birch, b);
        const Color tops[4] = { { 98, 138, 62, 255 }, { 84, 126, 58, 255 }, { 112, 148, 70, 255 }, { 92, 120, 70, 255 } };
        for (int i = 0; i < 4; i++) {
            k.blobNear[(size_t)i] = blobTree(2, 100 + (uint64_t)i, tops[i], { (unsigned char)(tops[i].r * 0.55), (unsigned char)(tops[i].g * 0.58), (unsigned char)(tops[i].b * 0.5), 255 });
            k.blobFar[(size_t)i] = blobTree(1, 200 + (uint64_t)i, tops[i], { (unsigned char)(tops[i].r * 0.55), (unsigned char)(tops[i].g * 0.58), (unsigned char)(tops[i].b * 0.5), 255 });
        }
        return k;
    }();
    return kit;
}

// ---------------------------------------------------------------- the layer
struct TileRt {                                     // what the tile's per-frame callbacks need, set by the hook
    double ce = 0, cn = 0, cu = 0;                  // the camera in the tile's frame (east, north, up)
    bool near = false;
};
struct Shared {
    Options options;
    double night = 0;
    float windowShare = 0.45f;
};
struct TileObjects {
    std::shared_ptr<TileGpu> gpu;
    g3d::Object3D* group = nullptr;
    g3d::Object3D* overlay = nullptr;
    g3d::Object3D* poleObj = nullptr;
    g3d::Object3D* headObj = nullptr;
    std::shared_ptr<TileRt> rt;
    std::array<g3d::Object3D*, 12> trees{};
};
struct LayerState {
    Options options;
    std::shared_ptr<const geo::vt::Archive> archive;
    int zoom = 15;
    std::string terrainKey;
    std::shared_ptr<const tiles::Terrain> terrain;
    std::shared_ptr<Shared> shared;
    std::map<uint64_t, TileObjects> objects;
    std::vector<std::array<int, 2>> candidates;
    geo::Bounds data;
    int dx0 = 0, dy0 = 0, dx1 = -1, dy1 = -1;                       // the data tiles' range: candidates outside it are suburb tiles
    std::vector<int> lightIndex;
    size_t bodyBase = 0;
    bool lightsMade = false;
    std::shared_ptr<Layer> layer;
    std::weak_ptr<World> world;
};

} // namespace

struct LayerAccess {
    static void set(Layer& l, int drawn, int built, double seconds, bool credit, int lamps, double night, int trees) {
        l.drawn_ = drawn; l.built_ = built; l.buildSeconds_ = seconds; l.credit_ = credit; l.lamps_ = lamps; l.night_ = night; l.trees_ = trees;
    }
};

namespace {

std::shared_ptr<TileGpu> gpuTile(LayerState& st, int x, int y, int& built, double& seconds) {
    Registry& reg = registry();
    const std::string key = cacheKey(st.options, st.zoom, st.terrainKey) + "/" + std::to_string(x) + "/" + std::to_string(y);
    auto it = reg.tiles.find(key);
    if (it != reg.tiles.end()) return it->second;
    if (reg.absent.count(key)) return nullptr;
    const bool inData = x >= st.dx0 && x <= st.dx1 && y >= st.dy0 && y <= st.dy1;
    std::shared_ptr<const TileModel> model = inData ? buildTile(*st.archive, st.zoom, x, y, st.options, st.terrain.get()) : buildSuburbTile(st.data, st.zoom, x, y, st.options, st.terrain.get());
    if (!model) { reg.absent[key] = true; return nullptr; }
    built++;
    seconds += model->buildSeconds;
    auto g = std::make_shared<TileGpu>();
    g->model = model;
    auto share = [](const MeshData& m) { return std::make_shared<const MeshData>(m); };
    g->walls = geometryOfMesh(share(model->walls));
    g->roofs = geometryOfMesh(share(model->roofs));
    g->roads = geometryOfMesh(share(model->roads));
    g->marks = geometryOfMesh(share(model->marks));
    g->rails = geometryOfMesh(share(model->rails));
    g->bridges = geometryOfMesh(share(model->bridges));
    if (st.options.windows) g->overlay = geometryOfMesh(share(model->walls), 0.035f);
    g->parkMask = std::make_shared<const std::vector<float>>(model->parkMask);
    reg.tiles[key] = g;
    return g;
}

g3d::Material standard(float roughness, bool shadow = true) {
    g3d::Material m;
    m.roughness = roughness;
    m.castShadow = shadow;
    return m;
}

// Where a tile sits this frame: its group is at the tile's origin, its axes the local east / up / south.
void placeGroup(g3d::Object3D& o, const View& v, const planet::Frame& f) {
    o.position = v.point(f.origin);
    o.rotation = eulerFor(v.direction(-f.north), v.direction(f.up));
}

// The objects of a tile: made the first frame it is drawn.
void makeObjects(LayerState& st, g3d::Scene& sc, TileObjects& to) {
    const TileModel& model = *to.gpu->model;
    to.rt = std::make_shared<TileRt>();
    to.group = sc.add();
    to.group->name = "street tile";
    g3d::Object3D& g = *to.group;
    const Options& opt = st.options;
    auto add = [&](g3d::GeometryPtr geo, g3d::Material mat) -> g3d::Object3D* { return geo ? g.add(geo, mat) : nullptr; };
    if (opt.buildings) {
        g3d::Material wall = standard(0.9f);
        wall.dynamicMap = facadeTexture(false);
        wall.distFadeStart = (float)(opt.radius * 0.6); wall.distFadeEnd = (float)opt.radius;      // thin out by the buildings' hash over the last 40 % of the reach, not a cut
        add(to.gpu->walls, wall);
        g3d::Material roofMat = standard(0.85f);
        roofMat.distFadeStart = wall.distFadeStart; roofMat.distFadeEnd = wall.distFadeEnd;
        add(to.gpu->roofs, roofMat);
        if (to.gpu->overlay) {
            g3d::Material w;
            w.unlit = true; w.castShadow = false; w.receiveShadow = false; w.weathering = false;
            w.dynamicMap = facadeTexture(true);
            w.alphaCutoff = 0.5f;
            w.distFadeStart = wall.distFadeStart; w.distFadeEnd = wall.distFadeEnd;
            to.overlay = add(to.gpu->overlay, w);
            if (to.overlay) to.overlay->visible = false;
        }
    }
    if (opt.roads) {
        g3d::Material road = standard(0.88f, false);
        add(to.gpu->roads, road);
        g3d::Material mark = standard(0.7f, false);
        add(to.gpu->marks, mark);
        add(to.gpu->rails, standard(0.8f, false));
        add(to.gpu->bridges, standard(0.85f));
    }
    // a lawn over the parks
    if (opt.parks) {
        bool any = false;
        for (float v : model.parkMask) if (v > 0) { any = true; break; }
        if (any) {
            auto field = std::make_shared<g3d::Field>(flora::lawn());
            const float half = (float)(model.size / 2);
            field->min = { -half, -half }; field->max = { half, half };
            field->density = 160; field->seed = 3;
            field->height = 0.11f; field->width = 0.02f;
            field->mapResolution = 512;
            field->fadeStart = 40; field->fadeEnd = 85; field->shadowDistance = 12;
            const std::shared_ptr<const std::vector<float>> mask = to.gpu->parkMask;
            const std::shared_ptr<const TileModel> mdl = to.gpu->model;
            const double hs = model.size / 2, cell = model.size / 256;
            field->mask = [mask, hs, cell](float x, float z) -> float {
                const int i = (int)((x + hs) / cell), j = (int)((z + hs) / cell);          // z = -north, row 0 is north: row = (hs - n) / cell = (hs + z) / cell
                if (i < 0 || j < 0 || i >= 256 || j >= 256) return 0.f;
                return (*mask)[(size_t)j * 256 + (size_t)i];
            };
            field->ground = [mdl](float x, float z) -> float { return (float)frameY(mdl->ground.at(x, -z), x, -z); };
            g3d::Material gm = flora::grassMaterial();
            g3d::Object3D* fo = g.add(field, gm);
            (void)fo;
        }
    }
    // lamps
    if (opt.lamps && !model.lamps.empty()) {
        const LampMeshes lm = lampMeshes();
        auto poles = std::make_shared<g3d::Instances>(); poles->mesh = lm.pole;
        auto heads = std::make_shared<g3d::Instances>(); heads->mesh = lm.head;
        g3d::Material pm = standard(0.6f); pm.metalness = 0.3f;
        g3d::Material hm = standard(0.4f, false);
        to.poleObj = g.add(poles, pm);
        to.headObj = g.add(heads, hm);
        const std::shared_ptr<TileGpu> gpu = to.gpu;
        const std::shared_ptr<TileRt> rt = to.rt;
        const std::shared_ptr<Shared> sh = st.shared;
        auto fill = [gpu, rt](std::shared_ptr<g3d::Instances> in) {
            in->list.clear();
            for (const LampSpot& l : gpu->model->lamps) {
                const double dx = l.x - rt->ce, dz = l.z + rt->cn;
                if (dx * dx + dz * dz > 700.0 * 700.0) continue;
                g3d::Instance i;
                i.position = { l.x, l.y, l.z };
                i.yaw = (float)(l.hash % 360);
                in->list.push_back(i);
            }
        };
        to.poleObj->up = [fill, poles](int, g3d::Object3D&) { fill(poles); };
        to.headObj->up = [fill, heads, sh](int, g3d::Object3D& self) {
            fill(heads);
            const float k = (float)sh->night;
            self.material.emissive = { (unsigned char)(255 * k), (unsigned char)(196 * k), (unsigned char)(112 * k), 255 };
        };
        // Light pools: the paving is the earth's picture and takes no point light, so each lamp's glow on the ground is a draped
        // disc (a fan of rings that fade to nothing at the rim), warm, unlit and blended, as strong as the night.
        {
            auto mesh = std::make_shared<MeshData>();
            const double R = 10.5;
            const int seg = 14;
            const double ringR[4] = { 0.0, 0.3, 0.62, 1.0 }, ringA[4] = { 0.5, 0.3, 0.11, 0.0 };
            for (const LampSpot& l : model.lamps) {
                const double ce = l.x, cn = -l.z;
                auto vert = [&](double e, double n, double a) {
                    mesh->position.push_back((float)e); mesh->position.push_back((float)frameY(model.ground.at(e, n) + 0.24, e, n)); mesh->position.push_back((float)-n);
                    mesh->normal.push_back(0); mesh->normal.push_back(1); mesh->normal.push_back(0);
                    mesh->uv.push_back(0); mesh->uv.push_back(0);
                    mesh->colour.push_back(255); mesh->colour.push_back(205); mesh->colour.push_back(130); mesh->colour.push_back((unsigned char)std::lround(255 * a));
                };
                for (int r = 0; r < 3; r++)
                    for (int s = 0; s < seg; s++) {
                        const double a0 = 2 * kPi * s / seg, a1 = 2 * kPi * (s + 1) / seg;
                        const double r0 = ringR[r] * R, r1 = ringR[r + 1] * R;
                        auto at = [&](double rr, double aa) { return std::pair<double, double>(ce + std::cos(aa) * rr, cn + std::sin(aa) * rr); };
                        const auto p00 = at(r0, a0), p01 = at(r0, a1), p10 = at(r1, a0), p11 = at(r1, a1);
                        if (r == 0) { vert(ce, cn, ringA[0]); vert(p11.first, p11.second, ringA[1]); vert(p10.first, p10.second, ringA[1]); }
                        else {
                            vert(p00.first, p00.second, ringA[r]); vert(p11.first, p11.second, ringA[r + 1]); vert(p10.first, p10.second, ringA[r + 1]);
                            vert(p00.first, p00.second, ringA[r]); vert(p01.first, p01.second, ringA[r]); vert(p11.first, p11.second, ringA[r + 1]);
                        }
                    }
            }
            // triangles above face down when the winding is east, north, so reverse their order within each triangle
            for (size_t i = 0; i + 2 < mesh->vertices(); i += 3) {
                for (int k = 0; k < 3; k++) { std::swap(mesh->position[(i + 1) * 3 + (size_t)k], mesh->position[(i + 2) * 3 + (size_t)k]); }
                for (int k = 0; k < 4; k++) std::swap(mesh->colour[(i + 1) * 4 + (size_t)k], mesh->colour[(i + 2) * 4 + (size_t)k]);
            }
            // a glow round each lamp head: two crossed upright discs (each triangle both ways round: the material is single-sided)
            {
                const int seg = 10;
                const double ringR[4] = { 0.0, 0.3, 0.65, 1.0 }, ringA[4] = { 0.8, 0.42, 0.14, 0.0 };
                const double R = 1.35, top = 5.38;
                for (const LampSpot& l : model.lamps) {
                    for (int plane = 0; plane < 2; plane++) {
                        auto vert = [&](double u, double w, double a) {
                            const double e = l.x + (plane == 0 ? u : 0.0), n = -l.z + (plane == 1 ? u : 0.0);
                            mesh->position.push_back((float)e); mesh->position.push_back((float)(l.y + top + w)); mesh->position.push_back((float)-n);
                            mesh->normal.push_back(0); mesh->normal.push_back(1); mesh->normal.push_back(0);
                            mesh->uv.push_back(0); mesh->uv.push_back(0);
                            mesh->colour.push_back(255); mesh->colour.push_back(214); mesh->colour.push_back(140); mesh->colour.push_back((unsigned char)std::lround(255 * a));
                        };
                        auto tri = [&](double u0, double w0, double a0, double u1, double w1, double a1, double u2, double w2, double a2) {
                            vert(u0, w0, a0); vert(u1, w1, a1); vert(u2, w2, a2);
                            vert(u0, w0, a0); vert(u2, w2, a2); vert(u1, w1, a1);
                        };
                        for (int r = 0; r < 3; r++)
                            for (int s = 0; s < seg; s++) {
                                const double a0 = 2 * kPi * s / seg, a1 = 2 * kPi * (s + 1) / seg;
                                const double r0 = ringR[r] * R, r1 = ringR[r + 1] * R;
                                const double u00 = std::cos(a0) * r0, w00 = std::sin(a0) * r0, u01 = std::cos(a1) * r0, w01 = std::sin(a1) * r0;
                                const double u10 = std::cos(a0) * r1, w10 = std::sin(a0) * r1, u11 = std::cos(a1) * r1, w11 = std::sin(a1) * r1;
                                if (r == 0) tri(0, 0, ringA[0], u11, w11, ringA[1], u10, w10, ringA[1]);
                                else { tri(u00, w00, ringA[r], u11, w11, ringA[r + 1], u10, w10, ringA[r + 1]); tri(u00, w00, ringA[r], u01, w01, ringA[r], u11, w11, ringA[r + 1]); }
                            }
                    }
                }
            }
            if (g3d::GeometryPtr geo = geometryOfMesh(mesh)) {
                g3d::Material pm;
                pm.unlit = true; pm.castShadow = false; pm.receiveShadow = false; pm.weathering = false;
                pm.opacity = 0.9f;
                g3d::Object3D* po = g.add(geo, pm);
                const std::shared_ptr<Shared> sh2 = st.shared;
                po->up = [sh2](int, g3d::Object3D& self) {
                    self.visible = sh2->night > 0.04;
                    self.material.opacity = (float)(0.9 * std::clamp((sh2->night - 0.04) / 0.5, 0.0, 1.0));
                };
            }
        }
    }
    // trees: flora's oak and birch near, a blob beyond; 2 species x (hero, reduced) x (wood, leaves), then 4 blob looks x (near, far)
    if (opt.trees && !model.trees.empty()) {
        const TreeKit& kit = treeKit();
        const flora::TreePtr species[2] = { kit.oak, kit.birch };
        const std::shared_ptr<TileGpu> gpu = to.gpu;
        const std::shared_ptr<TileRt> rt = to.rt;
        std::array<std::shared_ptr<g3d::Instances>, 12> lists;
        size_t k = 0;
        for (int sp = 0; sp < 2; sp++) {
            const flora::Tree& tr = *species[sp];
            for (int level = 0; level < 2; level++) {
                const auto& lv = level == 0 ? tr.hero : tr.reduced;
                for (int part = 0; part < 2; part++, k++) {
                    auto in = std::make_shared<g3d::Instances>();
                    in->mesh = part == 0 ? lv.wood : lv.leaves;
                    lists[k] = in;
                    if (in->mesh && in->mesh->vertices > 0) to.trees[k] = g.add(in, part == 0 ? tr.wood : tr.leaves);
                }
            }
        }
        for (int b = 0; b < 4; b++, k += 1) {
            for (int far = 0; far < 1; far++) {
                if (k >= lists.size()) break;
                auto in = std::make_shared<g3d::Instances>();
                in->mesh = kit.blobNear[(size_t)b];
                lists[k] = in;
                g3d::Material bm = standard(0.9f);
                bm.castShadow = true;
                to.trees[k] = g.add(in, bm);
            }
        }
        const float frames = (float)kit.oak->build.frames;
        auto refill = [gpu, rt, lists, kit, frames](int t) {
            for (const auto& l : lists) if (l) l->list.clear();
            const double fpsRate = 6.0 / 30.0;                                      // 6 baked frames of a 4 s loop a second at 30 fps, eight baked frames here
            for (const TreeSpot& tr : gpu->model->trees) {
                const double dx = tr.x - rt->ce, dz = tr.z + rt->cn, dy = tr.y + 5.0 * tr.scale - rt->cu;
                const double d = std::sqrt(dx * dx + dy * dy + dz * dz);
                const int sp = (int)(tr.hash & 1);
                const double a1 = 1 - smooth01(16, 28, d), a2 = std::max(a1, 1 - smooth01(120, 140, d));    // hero [0, a1), reduced [a1, a2), blob [a2, 1)
                g3d::Instance in;
                in.position = { tr.x, tr.y, tr.z };
                in.yaw = (float)(tr.hash % 360);
                in.scale = tr.scale;
                in.frame = (float)std::fmod(t * fpsRate * 0.3 + (tr.hash % 8), (double)frames);
                in.clipStart = 0; in.clipLength = (int)frames;
                auto put = [&](size_t first, double lo, double hi) {
                    if (hi - lo < 1.0 / 64) return;
                    g3d::Instance i = in;
                    if (lo <= 1e-4) i.fade = (float)hi;
                    else if (hi >= 1 - 1e-4) i.fade = (float)-(1 - lo);
                    else { i.fade = (float)hi; i.fadeFrom = (float)lo; }
                    for (size_t part = 0; part < 2; part++) if (lists[first + part]) lists[first + part]->list.push_back(i);
                };
                if (a1 > 0) put((size_t)sp * 4, 0, a1);
                if (a2 > a1) put((size_t)sp * 4 + 2, a1, a2);
                if (a2 < 1) {
                    g3d::Instance i = in;
                    i.frame = 0; i.clipLength = 1;
                    i.scale = tr.scale * 0.95f;
                    if (a2 > 1e-4) i.fade = (float)-a2;                                       // takes the screen door's other share
                    const size_t slot = 8 + (tr.hash >> 3) % 4;
                    if (lists[slot]) lists[slot]->list.push_back(i);
                }
            }
        };
        // the tile's first tree object runs the refill for all of them (every object's `up` runs once a frame, in order)
        for (size_t i = 0; i < to.trees.size(); i++) {
            if (!to.trees[i]) continue;
            to.trees[i]->up = i == 0 || !to.trees[0] ? std::function<void(int, g3d::Object3D&)>([refill](int t, g3d::Object3D&) { refill(t); }) : nullptr;
        }
        bool first = true;
        for (size_t i = 0; i < to.trees.size(); i++) {
            if (!to.trees[i]) continue;
            if (first) { to.trees[i]->up = [refill](int t, g3d::Object3D&) { refill(t); }; first = false; }
            else to.trees[i]->up = nullptr;
        }
    }
}

double nightOf(const LayerState& st, const View& v, int t) {
    const Options& o = st.options;
    if (o.night >= 0) return std::clamp(o.night, 0.0, 1.0);
    const std::shared_ptr<World> w = st.world.lock();
    if (!w || !w->sun) return 0.0;
    const DVec3 up = normalize(v.camera.position);
    const double elev = std::asin(std::clamp(dot(normalize(w->sun(t)), up), -1.0, 1.0)) / DEG;
    return 1.0 - smooth01(-7.0, 3.0, elev);
}

} // namespace

std::shared_ptr<Layer> addStreet(World& world, g3d::Scene& scene, const Options& options) {
    auto state = std::make_shared<LayerState>();
    state->options = options;
    state->archive = geo::vt::openArchive(options.archive);
    state->zoom = options.zoom > 0 ? std::min(options.zoom, state->archive->info().maxZoom) : state->archive->info().maxZoom;
    state->options.zoom = state->zoom;
    state->terrain = options.terrain ? options.terrain : std::make_shared<tiles::Terrain>();
    state->terrainKey = state->terrain->key();
    state->shared = std::make_shared<Shared>();
    state->shared->options = options;
    state->shared->windowShare = options.litShare;
    state->layer = std::make_shared<Layer>();
    state->world = world.shared_from_this();
    // the data tiles
    const geo::Bounds b = dataBounds(*state->archive, state->zoom);
    int x0, y0, x1, y1;
    double px, py;
    geo::vt::lonLatToTile({ b.west + 1e-9, b.north - 1e-9 }, state->zoom, x0, y0, px, py, 4096);
    geo::vt::lonLatToTile({ b.east - 1e-9, b.south + 1e-9 }, state->zoom, x1, y1, px, py, 4096);
    state->data = b; state->dx0 = x0; state->dy0 = y0; state->dx1 = x1; state->dy1 = y1;
    const int ring = (options.suburbs && options.edge > 0) ? (int)std::ceil(options.suburbReach / 700.0) : 0;           // tiles of suburb round the data
    for (int y = y0 - ring; y <= y1 + ring && state->candidates.size() < 400; y++)
        for (int x = x0 - ring; x <= x1 + ring && state->candidates.size() < 400; x++) {
            const bool inData = x >= x0 && x <= x1 && y >= y0 && y <= y1;
            if (inData || ring > 0) state->candidates.push_back({ x, y });
        }
    scene.logDepth = world.logDepth;

    world.addHook([state](int t, g3d::Scene& sc, const View& v, const Camera& cam) -> double {
        LayerState& st = *state;
        const Options& o = st.options;
        if (!st.lightsMade) {                                      // after the caller's own lights, so their indices hold
            st.lightsMade = true;
            st.bodyBase = sc.waterBodies.size();
            const int room = 8 - (int)sc.lights.size();
            const int count = std::clamp(std::min(o.lampLights, room), 0, 6);
            for (int i = 0; i < count; i++) {
                st.lightIndex.push_back((int)sc.lights.size());
                sc.lights.push_back(g3d::Light::point({ 0, 0, 0 }, { 255, 190, 110, 255 }, 0.f, (float)o.lampRange));
            }
        }
        const double night = nightOf(st, v, t);
        st.shared->night = night;
        int drawn = 0, built = 0, lampsOn = 0, treesDrawn = 0;
        double seconds = 0, reach = 0;
        bool onScreen = false;
        const double halfCone = std::atan(std::tan(cam.fov * 0.5 * DEG) * std::sqrt(1 + 16.0 / 9 * 16.0 / 9 * 0.5 + 0.5)) + 0.12;
        const planet::Frame none{};
        (void)none;
        sc.waterBodies.resize(st.bodyBase);
        struct LampPick { double d2; DVec3 at; };
        std::vector<LampPick> picks;
        std::vector<std::pair<double, g3d::WaterBody>> pending;          // this frame's water pieces, with their squared distance
        for (const auto& c : st.candidates) {
            const geo::LonLat centre = geo::vt::tileToLonLat(st.zoom, c[0], c[1], 2048, 2048, 4096);
            const planet::Frame f = enu({ centre.lon, centre.lat, 0 });
            const double size = 2 * kPi * radius * std::cos(centre.lat * DEG) / std::ldexp(1.0, st.zoom);
            const double rad = size * 0.72;
            const double dist = length(f.origin - cam.position);
            const uint64_t key = ((uint64_t)c[0] << 32) | (uint64_t)c[1];
            auto found = st.objects.find(key);
            bool wanted = dist - rad <= o.radius;
            if (wanted && dist > 400) {                              // out of the view cone and far: not worth building yet
                const DVec3 to = (f.origin - cam.position) * (1.0 / dist);
                const double ang = std::acos(std::clamp(dot(to, cam.forward), -1.0, 1.0)), spread = std::asin(std::min(1.0, rad / dist));
                if (ang - spread > halfCone) wanted = false;
            }
            if (!wanted) {
                if (found != st.objects.end() && found->second.group) found->second.group->visible = false;
                continue;
            }
            if (found == st.objects.end()) {
                TileObjects to;
                to.gpu = gpuTile(st, c[0], c[1], built, seconds);
                found = st.objects.emplace(key, std::move(to)).first;
                if (found->second.gpu) makeObjects(st, sc, found->second);
            }
            TileObjects& to = found->second;
            if (!to.gpu || !to.group) continue;
            const TileModel& model = *to.gpu->model;
            to.group->visible = true;
            placeGroup(*to.group, v, f);
            const DVec3 delta = cam.position - f.origin;
            to.rt->ce = dot(delta, f.east); to.rt->cn = dot(delta, f.north); to.rt->cu = dot(delta, f.up);
            drawn++;
            treesDrawn += (int)model.trees.size();
            if (std::getenv("RM_STREET_LAMPS")) {                               // debug: where this tile's lamps are (to frame a view with lamps in it)
                std::fprintf(stderr, "[street] tile %d/%d: %zu lamps\n", c[0], c[1], model.lamps.size());
                for (size_t li = 0; li < model.lamps.size(); li += 1)
                    std::fprintf(stderr, "[lamp] %.6f %.6f %d\n", centre.lon + model.lamps[li].x / (radius * DEG * std::cos(centre.lat * DEG)), centre.lat + (-model.lamps[li].z) / (radius * DEG), model.lamps[li].osm ? 1 : 0);
            }
            reach = std::max(reach, dist + rad);
            {
                const DVec3 to2 = (f.origin - cam.position) * (1.0 / std::max(dist, 1.0));
                const double ang = std::acos(std::clamp(dot(to2, cam.forward), -1.0, 1.0)), spread = std::asin(std::min(1.0, rad / std::max(dist, rad)));
                if (dist <= rad || ang - spread <= halfCone) onScreen = true;
            }
            // the lit windows: a share of them, from the night
            if (to.overlay) {
                const double share = o.litShare * smooth01(0.06, 0.55, night);
                to.overlay->visible = share > 0.01 && o.windows;
                to.overlay->material.alphaCutoff = (float)std::clamp(1.0 - share, 0.02, 0.99);
                to.overlay->material.color = { 255, 255, 255, 255 };
            }
            // lamp positions for the real lights
            if (!st.lightIndex.empty() && night > 0.05)
                for (const LampSpot& l : model.lamps) {
                    const double dx = l.x - to.rt->ce, dz = l.z + to.rt->cn, dy = l.y + 5.3 - to.rt->cu;
                    const double d2 = dx * dx + dy * dy + dz * dz;
                    if (d2 > 90.0 * 90.0) continue;
                    picks.push_back({ d2, f.origin + f.east * l.x + f.up * (l.y + 5.3) + f.north * (double)(-l.z) });
                }
            // water: a body per piece, camera-relative
            if (o.water)
                for (const WaterPiece& w : model.water) {
                    if (pending.size() >= 24) break;
                    g3d::WaterBody body = g3d::WaterBody::lake({}, 0);
                    body.outline.reserve(w.outline.size() / 2);
                    double cx = 0, cz = 0;
                    for (size_t i = 0; i + 1 < w.outline.size(); i += 2) { body.outline.push_back({ w.outline[i], w.outline[i + 1] }); cx += w.outline[i]; cz += w.outline[i + 1]; }
                    cx /= body.outline.size(); cz /= body.outline.size();
                    // where the piece's centre is in the render frame, to the metre of the earth's curvature and the tile's tilt
                    const double yc = frameY(w.level, cx, -cz);
                    const Vector3 o3 = v.point(f.origin);
                    const Vector3 de = v.direction(f.east), du = v.direction(f.up), dn = v.direction(f.north);
                    const Vector3 at{ (float)(o3.x + de.x * cx + du.x * yc - dn.x * cz * -1.0 * -1.0 * 0), 0, 0 };
                    (void)at;
                    const Vector3 centre{ (float)(o3.x + de.x * cx + du.x * yc + dn.x * (-cz)), (float)(o3.y + de.y * cx + du.y * yc + dn.y * (-cz)), (float)(o3.z + de.z * cx + du.z * yc + dn.z * (-cz)) };
                    body.anchor = { (float)(centre.x - cx), (float)(centre.z - cz) };
                    body.level = centre.y;
                    body.look = w.river ? g3d::Water::choppy() : g3d::Water::calm();
                    body.look.reflections = g3d::Water::Reflections::Half;
                    body.look.refraction = false;                                      // the carved bank seen through wavelets shows as a coloured fringe: use the straight-down bed
                    body.look.deep = { 22, 58, 68, 255 };
                    body.look.openDepth = 0;
                    body.look.waves.clear();
                    body.look.foam = 0;                                          // no whitecaps on a canal: the shore foam is the body's own
                    body.look.waves.push_back({ 20, 12.0f, 0.008f, 1, 0.5f });
                    body.look.waves.push_back({ 70, 4.0f, 0.0025f, 1, 0.6f });
                    body.look.waves.push_back({ 150, 1.5f, 0.001f, 1, 0.7f });
                    body.look.reflectionDistort = 0.4f;
                    body.fetch = w.river ? 600.f : 120.f;
                    body.edgeSoft = 0.0f; body.foamWidth = 0.5f; body.shoreFoam = 0.0f;
                    pending.push_back({ (double)centre.x * centre.x + (double)centre.z * centre.z, std::move(body) });
                }
        }
        // Only one planar reflection is drawn a frame (the first body's level; others within a tolerance share it). So the nearest
        // piece goes first, and pieces whose level is within 0.3 m of it (the same canal in the next tile) take exactly its level.
        std::sort(pending.begin(), pending.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        for (size_t i = 0; i < pending.size(); i++) {
            if (i > 0 && std::fabs(pending[i].second.level - pending[0].second.level) < 0.3f) pending[i].second.level = pending[0].second.level;
            sc.waterBodies.push_back(std::move(pending[i].second));
        }
        // the nearest lamps' lights
        // the lamps that light the picture: the nearest, those ahead of the camera counting double
        for (LampPick& p : picks) {
            const DVec3 d = p.at - cam.position;
            const double len2 = std::max(dot(d, d), 1e-6);
            p.d2 *= dot(d, cam.forward) > 0.25 * std::sqrt(len2) ? 1.0 : 3.0;
        }
        std::sort(picks.begin(), picks.end(), [](const LampPick& a, const LampPick& b) { return a.d2 < b.d2; });
        for (size_t i = 0; i < st.lightIndex.size(); i++) {
            g3d::Light& l = sc.lights[(size_t)st.lightIndex[i]];
            if (i < picks.size()) {
                const Vector3 p = v.point(picks[i].at);
                l.position = p; l.target = p;
                const double fall = 1.0 - smooth01(60, 120, std::sqrt(picks[i].d2));
                l.intensity = (float)(1.7 * smooth01(0.05, 0.6, night) * fall);
                lampsOn++;
            } else l.intensity = 0;
        }
        sc.atmosphere.groundAmbient = 1.f;                                    // the paving takes the hemisphere light too after dark, so it is not black away from the lamps
        // the credit
        if (o.credit && onScreen) {
            sc.credit.shown = true;
            sc.credit.text = "\xC2\xA9 OpenStreetMap contributors";
        }
        static const bool stats = std::getenv("RM_STREET_STATS") != nullptr;             // set it to print each frame's numbers
        if (stats && t == 0) {                                                            // which GL answered: a GPU or Mesa's software renderer
            typedef const unsigned char* (*GetStringFn)(unsigned int);
            const GetStringFn gs = (GetStringFn)glfwGetProcAddress("glGetString");
            const unsigned char* r = gs ? gs(0x1F01) : nullptr;
            std::fprintf(stderr, "[street] GL_RENDERER: %s\n", r ? (const char*)r : "unknown");
        }
        if (stats && (built > 0 || t == 0)) std::fprintf(stderr, "[street] frame %d: %d tiles in range, %d built in %.3f s, %d lamp lights on, night %.2f\n", t, drawn, built, seconds, lampsOn, night);
        LayerAccess::set(*st.layer, drawn, built, seconds, onScreen, lampsOn, night, treesDrawn);
        registry().buildSeconds += seconds;
        return reach;
    });
    return state->layer;
}

} } } // rmtn::planet::street
