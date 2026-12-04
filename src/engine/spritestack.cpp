// spritestack.cpp -- g3d::SpriteStack: a solid built from horizontal slices of art.
//
// The slices are baked (on the CPU, at draw time) into a w x h x d volume of texels. The mesh
// then cuts that volume three ways, every cut alpha-tested against the same volume:
//   * the horizontal slices (planes of constant y): roofs, floors, the tops of set-backs;
//   * planes of constant x, one per texel column: the walls seen along x;
//   * planes of constant z, one per texel row: the walls seen along z.
// A ray that enters the solid meets a plane within one texel pitch, and the volume is opaque
// inside, so no view shows a gap, the side-on one included (horizontal slices alone vanish
// edge-on). What a wall shows is the volume's outermost texels, i.e. the rim of each slice.
// Everything goes through the ordinary lit, depth and shadow passes: one mesh, one atlas
// texture, cut-out material.
#include "rmtn/scene3d.hpp"
#include "rmtn/media.hpp"
#include <raymath.h>
#include <rlgl.h>
#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>

namespace rmtn {
namespace g3d {

// ------------------------------------------------------------------ slice art
Color SpriteSlice::get(int x, int z) const {
    if (x < 0 || z < 0 || x >= w || z >= d) return BLANK;
    return px[(size_t)z * w + x];
}
void SpriteSlice::set(int x, int z, Color c) {
    if (x < 0 || z < 0 || x >= w || z >= d) return;
    px[(size_t)z * w + x] = c;
}
void SpriteSlice::fill(Color c) { std::fill(px.begin(), px.end(), c); }
void SpriteSlice::rect(int x0, int z0, int x1, int z1, Color c) {
    for (int z = std::max(z0, 0); z < std::min(z1, d); z++)
        for (int x = std::max(x0, 0); x < std::min(x1, w); x++) px[(size_t)z * w + x] = c;
}
void SpriteSlice::frame(int x0, int z0, int x1, int z1, int thickness, Color c) {
    const int k = std::max(1, thickness);
    rect(x0, z0, x1, z0 + k, c);
    rect(x0, z1 - k, x1, z1, c);
    rect(x0, z0 + k, x0 + k, z1 - k, c);
    rect(x1 - k, z0 + k, x1, z1 - k, c);
}
void SpriteSlice::disc(float cx, float cz, float radius, Color c) {
    for (int z = std::max(0, (int)std::floor(cz - radius)); z <= std::min(d - 1, (int)std::ceil(cz + radius)); z++)
        for (int x = std::max(0, (int)std::floor(cx - radius)); x <= std::min(w - 1, (int)std::ceil(cx + radius)); x++) {
            const float dx = x + 0.5f - cx, dz = z + 0.5f - cz;
            if (dx * dx + dz * dz <= radius * radius) px[(size_t)z * w + x] = c;
        }
}

Color SpriteVolume::at(int x, int y, int z) const {
    if (x < 0 || y < 0 || z < 0 || x >= w || y >= h || z >= d) return BLANK;
    return px[((size_t)y * d + z) * w + x];
}
bool SpriteVolume::solid(int x, int y, int z, float alphaCutoff) const {
    return at(x, y, z).a >= alphaCutoff * 255.f;
}

SliceMotion& SpriteStack::slice(int i) {
    if (i < 0) throw std::out_of_range("SpriteStack::slice: negative index");
    if ((size_t)i >= motion.size()) motion.resize((size_t)i + 1);
    return motion[(size_t)i];
}

SliceMotion sliceMotionAt(const SpriteStack& s, int i, int t) {
    SliceMotion m = (i >= 0 && (size_t)i < s.motion.size()) ? s.motion[(size_t)i] : SliceMotion{};
    if (!s.popIn) return m;
    const float p = (t - s.popStart - i * s.popStagger) / std::max(s.popDur, 1e-3f);
    if (p <= 0) { m.scale = 0; return m; }
    const float u = std::min(p, 1.f);
    const float e = u * u * (3 - 2 * u);
    m.scale *= s.popScale + (1 - s.popScale) * e;
    return m;
}

// ------------------------------------------------------------------ baking
namespace {

int sliceCount(const SpriteStack& s) { return s.files.empty() ? s.slices : (int)s.files.size(); }

// Copy a picture into a slice, resized (nearest) to the slice's texels.
void takePicture(Image img, SpriteSlice& s) {
    if (!img.data || img.width <= 0 || img.height <= 0) throw std::runtime_error("SpriteStack: empty slice picture");
    if (img.width != s.w || img.height != s.d) ImageResizeNN(&img, s.w, s.d);
    Color* c = LoadImageColors(img);
    for (int i = 0; i < s.w * s.d; i++) s.px[(size_t)i] = c[i];
    UnloadImageColors(c);
}

}  // namespace

SpriteVolume bakeSpriteVolume(const SpriteStack& st, int variant) {
    const int n = sliceCount(st);
    SpriteVolume v;
    v.w = st.texW; v.h = n; v.d = st.texD;
    v.px.assign((size_t)v.w * v.h * v.d, BLANK);
    SpriteSlice s;
    s.w = st.texW; s.d = st.texD; s.count = n; s.variant = variant;
    Image sheet{};
    int cellW = 0, cellH = 0;
    if (!st.paint && !st.image && st.files.empty()) {
        if (st.sheet.empty()) throw std::runtime_error("SpriteStack has no art (set paint, image, files or sheet)");
        sheet = media::loadImage(st.sheet);
        const int cols = std::max(1, st.sheetColumns), rows = (n + cols - 1) / cols;
        cellW = sheet.width / cols; cellH = sheet.height / rows;
        if (cellW < 1 || cellH < 1) { UnloadImage(sheet); throw std::runtime_error("SpriteStack sheet is too small for its slices"); }
    }
    for (int i = 0; i < n; i++) {
        s.index = i;
        s.px.assign((size_t)s.w * s.d, BLANK);
        if (st.paint) st.paint(i, n, s);
        else if (st.image) takePicture(st.image(i, n), s);
        else if (!st.files.empty()) takePicture(media::loadImage(st.files[(size_t)i]), s);
        else {
            const int cols = std::max(1, st.sheetColumns);
            takePicture(ImageFromImage(sheet, { (float)(i % cols * cellW), (float)(i / cols * cellH), (float)cellW, (float)cellH }), s);
        }
        std::copy(s.px.begin(), s.px.end(), v.px.begin() + (size_t)i * v.w * v.d);
    }
    if (sheet.data) UnloadImage(sheet);
    return v;
}

// ------------------------------------------------------------------ atlas layout
namespace {

// The atlas holds three grids of cells, one under the other: the slices (texW x texD cells),
// the x planes (texD wide, one row per slice) and the z planes (texW wide).
struct Layout {
    int n = 0, tw = 0, td = 0;
    int yCols = 1, xCols = 1, zCols = 1;
    int xTop = 0, zTop = 0;             // atlas row where the x grid and the z grid start
    int W = 0, H = 0;
    explicit Layout(const SpriteStack& s) {
        n = sliceCount(s); tw = s.texW; td = s.texD;
        auto cols = [](int count) { return std::max(1, (int)std::ceil(std::sqrt((double)count))); };
        auto rowsOf = [](int count, int c) { return (count + c - 1) / c; };
        yCols = cols(n); xCols = cols(tw); zCols = cols(td);
        const int yH = rowsOf(n, yCols) * td;
        const int xH = rowsOf(tw, xCols) * n;
        const int zH = rowsOf(td, zCols) * n;
        xTop = yH; zTop = yH + xH;
        W = std::max({ yCols * tw, xCols * td, zCols * tw });
        H = yH + xH + zH;
    }
    Vector2 cellY(int j) const { return { (float)(j % yCols * tw), (float)(j / yCols * td) }; }
    Vector2 cellX(int i) const { return { (float)(i % xCols * td), (float)(xTop + i / xCols * n) }; }
    Vector2 cellZ(int i) const { return { (float)(i % zCols * tw), (float)(zTop + i / zCols * n) }; }
};

void checkStack(const SpriteStack& s) {
    const int n = sliceCount(s);
    if (n < 1 || n > 1024) throw std::invalid_argument("SpriteStack: slices must be 1..1024");
    if (s.texW < 1 || s.texD < 1 || s.texW > 256 || s.texD > 256) throw std::invalid_argument("SpriteStack: texW and texD must be 1..256");
    if (!(s.size.x > 0 && s.size.y > 0 && s.size.z > 0)) throw std::invalid_argument("SpriteStack: size must be positive");
    const Layout L(s);
    if (L.W > 8192 || L.H > 8192) throw std::invalid_argument("SpriteStack: the atlas would exceed 8192 texels; use fewer slices or texels");
}

// The atlas image for one variant: each plane's texels cut from the volume. Empty texels take
// the average colour of the solid ones, so mip levels do not draw dark fringes round a silhouette.
Image atlasOf(const SpriteStack& st, int variant) {
    const SpriteVolume v = bakeSpriteVolume(st, variant);
    const Layout L(st);
    Image img = GenImageColor(L.W, L.H, BLANK);
    Color* out = (Color*)img.data;
    long sr = 0, sg = 0, sb = 0, count = 0;
    for (const Color& c : v.px) if (c.a >= 128) { sr += c.r; sg += c.g; sb += c.b; count++; }
    const Color body = count ? Color{ (unsigned char)(sr / count), (unsigned char)(sg / count), (unsigned char)(sb / count), 0 } : BLANK;
    auto put = [&](int x, int y, Color c) { out[(size_t)y * L.W + x] = c.a ? c : body; };
    for (int j = 0; j < L.n; j++) {
        const Vector2 o = L.cellY(j);
        for (int z = 0; z < L.td; z++)
            for (int x = 0; x < L.tw; x++) put((int)o.x + x, (int)o.y + z, v.at(x, j, z));
    }
    for (int i = 0; i < L.tw; i++) {
        const Vector2 o = L.cellX(i);
        for (int j = 0; j < L.n; j++)
            for (int z = 0; z < L.td; z++) put((int)o.x + z, (int)o.y + (L.n - 1 - j), v.at(i, j, z));
    }
    for (int i = 0; i < L.td; i++) {
        const Vector2 o = L.cellZ(i);
        for (int j = 0; j < L.n; j++)
            for (int x = 0; x < L.tw; x++) put((int)o.x + x, (int)o.y + (L.n - 1 - j), v.at(x, j, i));
    }
    return img;
}

// Baked art shared by every object that draws it: one atlas texture per variant.
struct Art {
    SpriteStackPtr src;
    std::map<int, DynamicTexturePtr> textures;
    DynamicTexturePtr textureFor(int variant) {
        auto it = textures.find(variant);
        if (it != textures.end()) return it->second;
        auto tex = std::make_shared<DynamicTexture>();
        tex->crisp = true;
        tex->every = 1 << 28;           // baked once, at the first draw
        const SpriteStackPtr stack = src;
        tex->make = [stack, variant](int) { return atlasOf(*stack, variant); };
        textures[variant] = tex;
        return tex;
    }
};

// Scripts rebuild their scene each frame: stacks with an artKey take one Art from here (the
// last few are kept, so their GPU textures stay too).
std::shared_ptr<Art> artFor(const SpriteStackPtr& s) {
    static std::map<std::string, std::shared_ptr<Art>> cache;
    static std::vector<std::string> order;
    std::string key;
    if (!s->artKey.empty())
        key = s->artKey + "|" + std::to_string(sliceCount(*s)) + "x" + std::to_string(s->texW) + "x" + std::to_string(s->texD);
    if (!key.empty()) {
        auto it = cache.find(key);
        if (it != cache.end()) return it->second;
    }
    auto art = std::make_shared<Art>();
    art->src = s;
    if (!key.empty()) {
        cache[key] = art;
        order.push_back(key);
        if (order.size() > 32) { cache.erase(order.front()); order.erase(order.begin()); }
    }
    return art;
}

// ------------------------------------------------------------------ mesh
// Quads are written as two triangles each, positions and uvs from `Quad`.
struct Corner { Vector3 p; Vector2 uv; };
struct QuadOut {
    SpriteMeshData* d;
    void put(const Corner& c, Vector3 n) {
        d->position.insert(d->position.end(), { c.p.x, c.p.y, c.p.z });
        d->normal.insert(d->normal.end(), { n.x, n.y, n.z });
        d->uv.insert(d->uv.end(), { c.uv.x / d->atlasW, c.uv.y / d->atlasH });
    }
    // Whether the quad's corners (top-left, top-right, bottom-right, bottom-left) run
    // clockwise seen from along +n, so its triangles must be reversed to face that way.
    static bool flips(const Corner c[4], Vector3 n) {
        const Vector3 g = Vector3CrossProduct(Vector3Subtract(c[1].p, c[0].p), Vector3Subtract(c[2].p, c[0].p));
        return Vector3DotProduct(g, n) < 0;
    }
    void quad(const Corner c[4], Vector3 n, bool flip) {
        const int a[6] = { 0, 1, 2, 0, 2, 3 }, b[6] = { 0, 2, 1, 0, 3, 2 };
        for (int k = 0; k < 6; k++) put(c[flip ? b[k] : a[k]], n);
    }
};

}  // namespace

SpriteMeshData spriteStackMesh(const SpriteStack& st, const std::vector<SliceMotion>& motion) {
    checkStack(st);
    const Layout L(st);
    SpriteMeshData out;
    out.atlasW = L.W; out.atlasH = L.H;
    QuadOut q{ &out };
    const int n = L.n;
    const float hx = st.size.x * 0.5f, hz = st.size.z * 0.5f, H = st.size.y;
    // Planes that are not a face of the box stop a hair short of the faces, so their edges sit
    // behind the face planes instead of fighting them for the same pixels (ticks along the walls).
    const float eps = 0.15f * std::min({ st.size.x / L.tw, st.size.z / L.td, st.size.y / n });
    auto inset = [&](float half, float scale, bool inner) { return std::max(0.f, half * scale - (inner ? eps : 0.f)); };
    const bool rows = st.animated;
    const int strips = rows ? n : 1;
    auto mo = [&](int j) {
        if (!rows || (size_t)j >= motion.size()) return SliceMotion{};
        SliceMotion m = motion[(size_t)j];
        m.scale = std::max(m.scale, 0.f);
        return m;
    };
    // Plane positions: the first and last sit on the box faces, the rest between them.
    auto at = [](float half, int i, int count) { return count < 2 ? 0.f : -half + 2 * half * i / (count - 1); };

    // The corners of each plane's quad for a slice motion m (top-left, top-right, bottom-right,
    // bottom-left of the picture).
    auto yQuad = [&](int j, const SliceMotion& m, Corner c[4]) {
        // At the top of its strip, so a slice that is scaled down while the one below is not (a stack
        // rising) leaves no open ledge: the plane below covers it.
        const float y = (j + 1) * H / n;
        const bool inner = j != n - 1;
        const float x0 = m.offset.x - inset(hx, m.scale, inner), x1 = m.offset.x + inset(hx, m.scale, inner);
        const float z0 = m.offset.y - inset(hz, m.scale, inner), z1 = m.offset.y + inset(hz, m.scale, inner);
        const Vector2 o = L.cellY(j);
        const Corner k[4] = { { { x0, y, z0 }, { o.x, o.y } }, { { x1, y, z0 }, { o.x + L.tw, o.y } },
                              { { x1, y, z1 }, { o.x + L.tw, o.y + L.td } }, { { x0, y, z1 }, { o.x, o.y + L.td } } };
        std::copy(k, k + 4, c);
    };
    auto xQuad = [&](int i, int j, const SliceMotion& m, const SliceMotion& mb, Corner c[4]) {
        const Vector2 o = L.cellX(i);
        // The strip's top edge follows its own slice, its bottom edge the slice below: a slice that is
        // scaled down while the one under it is not becomes a slope, not a ledge, so a rising stack
        // has neither gaps nor steps.
        const float x = m.offset.x + at(hx, i, L.tw) * m.scale, xb = mb.offset.x + at(hx, i, L.tw) * mb.scale;
        const bool inner = i != 0 && i != L.tw - 1;
        const float z0 = m.offset.y - inset(hz, m.scale, inner), z1 = m.offset.y + inset(hz, m.scale, inner);
        const float z0b = mb.offset.y - inset(hz, mb.scale, inner), z1b = mb.offset.y + inset(hz, mb.scale, inner);
        const float y0 = rows ? j * H / n : 0, y1 = (rows ? (j + 1) * H / n : H) - (inner && (!rows || j == n - 1) ? eps : 0.f);
        const float v0 = rows ? o.y + (n - 1 - j) : o.y, v1 = rows ? v0 + 1 : o.y + n;
        const Corner k[4] = { { { x, y1, z0 }, { o.x, v0 } }, { { x, y1, z1 }, { o.x + L.td, v0 } },
                              { { xb, y0, z1b }, { o.x + L.td, v1 } }, { { xb, y0, z0b }, { o.x, v1 } } };
        std::copy(k, k + 4, c);
    };
    auto zQuad = [&](int i, int j, const SliceMotion& m, const SliceMotion& mb, Corner c[4]) {
        const Vector2 o = L.cellZ(i);
        const float z = m.offset.y + at(hz, i, L.td) * m.scale, zb = mb.offset.y + at(hz, i, L.td) * mb.scale;
        const bool inner = i != 0 && i != L.td - 1;
        const float x0 = m.offset.x - inset(hx, m.scale, inner), x1 = m.offset.x + inset(hx, m.scale, inner);
        const float x0b = mb.offset.x - inset(hx, mb.scale, inner), x1b = mb.offset.x + inset(hx, mb.scale, inner);
        const float y0 = rows ? j * H / n : 0, y1 = (rows ? (j + 1) * H / n : H) - (inner && (!rows || j == n - 1) ? eps : 0.f);
        const float v0 = rows ? o.y + (n - 1 - j) : o.y, v1 = rows ? v0 + 1 : o.y + n;
        const Corner k[4] = { { { x0, y1, z }, { o.x, v0 } }, { { x1, y1, z }, { o.x + L.tw, v0 } },
                              { { x1b, y0, zb }, { o.x + L.tw, v1 } }, { { x0b, y0, zb }, { o.x, v1 } } };
        std::copy(k, k + 4, c);
    };
    // The winding of each family comes from an undisturbed quad, so a slice that is hidden or
    // moving never changes which way its triangles face.
    const Vector3 nx{ 1, 0, 0 }, ny{ 0, 1, 0 }, nz{ 0, 0, 1 };
    Corner c[4];
    yQuad(0, {}, c); const bool fy = QuadOut::flips(c, ny);
    xQuad(0, 0, {}, {}, c); const bool fx = QuadOut::flips(c, nx);
    zQuad(0, 0, {}, {}, c); const bool fz = QuadOut::flips(c, nz);

    // The motion a strip's bottom edge follows: the slice below, unless this one is hidden or is the
    // first (then its own).
    auto below = [&](int j) { const SliceMotion m = mo(j); return (j > 0 && m.scale > 0) ? mo(j - 1) : m; };
    for (int j = 0; j < n; j++) { yQuad(j, mo(j), c); q.quad(c, ny, fy); }
    for (int i = 0; i < L.tw; i++)
        for (int j = 0; j < strips; j++) { xQuad(i, j, mo(j), below(j), c); q.quad(c, nx, fx); }
    for (int i = 0; i < L.td; i++)
        for (int j = 0; j < strips; j++) { zQuad(i, j, mo(j), below(j), c); q.quad(c, nz, fz); }
    return out;
}

// ------------------------------------------------------------------ the object
namespace {

struct Pose { std::vector<SliceMotion> applied; };   // the motion the mesh holds (or is about to)

bool same(const std::vector<SliceMotion>& a, const std::vector<SliceMotion>& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); i++)
        if (a[i].offset.x != b[i].offset.x || a[i].offset.y != b[i].offset.y || a[i].scale != b[i].scale) return false;
    return true;
}

// The positions only: what changes from frame to frame (uv, normals and winding do not, as
// motion never turns a quad over; a hidden slice collapses to a point).
void writePositions(Mesh& m, const SpriteStack& st, const std::vector<SliceMotion>& motion) {
    const SpriteMeshData d = spriteStackMesh(st, motion);
    if ((int)(d.position.size() / 3) != m.vertexCount) return;
    std::copy(d.position.begin(), d.position.end(), m.vertices);
}

}  // namespace

void expandSpriteStack(Object3D& o, SpriteStackPtr s) {
    if (!s) throw std::invalid_argument("g3d: add(SpriteStack) needs a stack");
    if (!s->files.empty()) s->slices = (int)s->files.size();
    checkStack(*s);
    if (s->popIn || s->up) s->animated = true;
    o.spriteStack = s;
    const std::shared_ptr<Art> art = artFor(s);
    auto pose = std::make_shared<Pose>();
    if (s->animated) {
        pose->applied.resize((size_t)s->slices);
        for (int i = 0; i < s->slices; i++) pose->applied[(size_t)i] = sliceMotionAt(*s, i, 0);
    }

    Object3D* c = o.add();
    c->name = "sprite-stack";
    c->geometry = std::make_shared<Geometry>([s, pose] {
        const SpriteMeshData d = spriteStackMesh(*s, pose->applied);
        Mesh m{};
        m.vertexCount = (int)(d.position.size() / 3);
        m.triangleCount = m.vertexCount / 3;
        m.vertices = (float*)MemAlloc((unsigned)(d.position.size() * sizeof(float)));
        m.normals = (float*)MemAlloc((unsigned)(d.normal.size() * sizeof(float)));
        m.texcoords = (float*)MemAlloc((unsigned)(d.uv.size() * sizeof(float)));
        std::copy(d.position.begin(), d.position.end(), m.vertices);
        std::copy(d.normal.begin(), d.normal.end(), m.normals);
        std::copy(d.uv.begin(), d.uv.end(), m.texcoords);
        UploadMesh(&m, true);
        return m;
    });
    Material mat = s->material;
    mat.map.clear();
    mat.alphaCutoff = s->alphaCutoff;
    mat.doubleSided = true;
    mat.dynamicMap = art->textureFor(s->variant);
    c->material = std::move(mat);
    GeometryPtr geometry = c->geometry;
    c->up = [s, art, pose, geometry](int t, Object3D& self) {
        if (s->up) s->up(t, *s);
        self.material.dynamicMap = art->textureFor(s->variant);
        if (!s->animated) return;
        std::vector<SliceMotion> now((size_t)s->slices);
        for (int i = 0; i < s->slices; i++) now[(size_t)i] = sliceMotionAt(*s, i, t);
        if (same(now, pose->applied)) return;
        pose->applied = now;
        geometry->update([s, now](Mesh& m) { writePositions(m, *s, now); }, Geometry::PositionBuffer);
    };
}

Object3D* Scene::add(SpriteStackPtr s) {
    Object3D* o = add();
    expandSpriteStack(*o, std::move(s));
    return o;
}

}  // namespace g3d
}  // namespace rmtn
