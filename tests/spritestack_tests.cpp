// spritestack_tests.cpp -- g3d::SpriteStack, the headless half: the art bakes lazily and in
// order, the slices become a volume, the mesh is a solid with no gap from any view (checked by
// casting rays at it, and shown to fail when only horizontal slices at the old spacing are
// drawn), every plane faces the way its normal says, the pop-in is pure in t, the motion never
// flips a triangle, and the object that add() makes carries the right material. No GL here;
// the render half is raymotion_spritestack_render_tests (label "gl").
#include "rmtn/raymotion.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <raymath.h>

using namespace rmtn;
using namespace rmtn::g3d;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)
static bool near(float a, float b, float tol = 1e-4f) { return std::fabs(a - b) <= tol; }

// A stack that is one solid box of `c`, w x h x d metres, counting its painter calls.
static SpriteStackPtr solidBox(int n, int tw, int td, Vector3 size, Color c, int* calls = nullptr) {
    auto st = std::make_shared<SpriteStack>();
    st->slices = n; st->texW = tw; st->texD = td; st->size = size;
    st->paint = [c, calls](int, int, SpriteSlice& s) { if (calls) ++*calls; s.fill(c); };
    return st;
}

// A ray against the stack's triangles (Moller-Trumbore); the nearest hit's distance or -1.
// `only` keeps the triangles whose normal is that axis (0 x, 1 y, 2 z); -1 keeps all.
static float castRay(const SpriteMeshData& m, Vector3 o, Vector3 d, int only, Vector3* hit) {
    float best = -1;
    const size_t tris = m.position.size() / 9;
    for (size_t t = 0; t < tris; t++) {
        const float* p = &m.position[t * 9];
        if (only >= 0 && std::fabs(m.normal[t * 9 + only]) < 0.5f) continue;
        const Vector3 a{ p[0], p[1], p[2] }, b{ p[3], p[4], p[5] }, c{ p[6], p[7], p[8] };
        const Vector3 e1 = Vector3Subtract(b, a), e2 = Vector3Subtract(c, a);
        const Vector3 pv = Vector3CrossProduct(d, e2);
        const float det = Vector3DotProduct(e1, pv);
        if (std::fabs(det) < 1e-9f) continue;
        const Vector3 tv = Vector3Subtract(o, a);
        const float u = Vector3DotProduct(tv, pv) / det;
        if (u < -1e-5f || u > 1 + 1e-5f) continue;
        const Vector3 qv = Vector3CrossProduct(tv, e1);
        const float v = Vector3DotProduct(d, qv) / det;
        if (v < -1e-5f || u + v > 1 + 1e-5f) continue;
        const float dist = Vector3DotProduct(e2, qv) / det;
        if (dist > 1e-4f && (best < 0 || dist < best)) { best = dist; if (hit) *hit = Vector3Add(o, Vector3Scale(d, dist)); }
    }
    return best;
}

// Does the volume have a solid texel at local point p (metres)?
static bool solidAt(const SpriteVolume& v, const SpriteStack& s, Vector3 p) {
    const int x = (int)std::floor((p.x / s.size.x + 0.5f) * v.w);
    const int y = (int)std::floor(p.y / s.size.y * v.h);
    const int z = (int)std::floor((p.z / s.size.z + 0.5f) * v.d);
    return v.solid(x, y, z);
}

// Rays from far away in direction `dir` over a grid of start points covering the stack: those
// that pass through a solid texel (found by marching the volume) must hit a triangle at a point
// that is itself solid. Returns {rays through solid, of those how many were missed}.
static std::pair<int, int> coverage(const SpriteStack& s, const SpriteVolume& v, const SpriteMeshData& m, Vector3 dir, int only) {
    dir = Vector3Normalize(dir);
    const Vector3 centre{ 0, s.size.y * 0.5f, 0 };
    const float L = Vector3Length(s.size), R = 2 * L;
    const Vector3 ref = std::fabs(dir.y) > 0.99f ? Vector3{ 0, 0, 1 } : Vector3{ 0, 1, 0 };
    const Vector3 side = Vector3Normalize(Vector3CrossProduct(dir, ref));
    const Vector3 upv = Vector3Normalize(Vector3CrossProduct(side, dir));
    int through = 0, missed = 0;
    const int G = 61;
    for (int a = 0; a < G; a++)
        for (int b = 0; b < G; b++) {
            const float ua = (a / (float)(G - 1) - 0.5f) * 1.2f * L;
            const float ub = (b / (float)(G - 1) - 0.5f) * 1.2f * L;
            const Vector3 o = Vector3Add(Vector3Subtract(centre, Vector3Scale(dir, R)), Vector3Add(Vector3Scale(side, ua), Vector3Scale(upv, ub)));
            bool passes = false;                                  // march the ray through the volume
            for (float t = R - L; t < R + L && !passes; t += 0.02f) {
                const Vector3 p = Vector3Add(o, Vector3Scale(dir, t));
                if (std::fabs(p.x) < s.size.x * 0.5f && p.y > 0 && p.y < s.size.y && std::fabs(p.z) < s.size.z * 0.5f && solidAt(v, s, p)) passes = true;
            }
            if (!passes) continue;
            through++;
            Vector3 hit{};
            const float d = castRay(m, o, dir, only, &hit);
            // A face of the box sits on the boundary: look a hair inside it.
            if (d < 0 || !solidAt(v, s, Vector3Add(hit, Vector3Scale(dir, 1e-3f)))) missed++;
        }
    return { through, missed };
}

static void bakeIsLazyAndOrdered() {
    int calls = 0;
    auto st = solidBox(8, 4, 4, { 2, 2, 2 }, mkColor(0xcc2222), &calls);
    std::vector<int> seen;
    st->paint = [&](int i, int n, SpriteSlice& s) {
        seen.push_back(i);
        CHECK(n == 8 && s.index == i && s.count == 8 && s.w == 4 && s.d == 4);
        s.fill(i == 3 ? mkColor(0x00ff00) : mkColor(0xff0000));
        s.set(1, 2, mkColor(0x0000ff));
    };
    Scene scene;
    scene.add(st);                                   // building the scene and its mesh bakes nothing
    const SpriteMeshData m = spriteStackMesh(*st, {});
    CHECK(seen.empty());
    const SpriteVolume v = bakeSpriteVolume(*st);
    CHECK(seen.size() == 8);
    for (int i = 0; i < 8; i++) CHECK(seen[(size_t)i] == i);
    CHECK(v.w == 4 && v.h == 8 && v.d == 4);
    CHECK(v.at(0, 3, 0).g == 255 && v.at(0, 2, 0).r == 255 && v.at(0, 2, 0).g == 0);
    CHECK(v.at(1, 5, 2).b == 255 && v.at(2, 5, 2).b == 0);          // set(x=1, z=2) is texel x 1, depth 2
    CHECK(v.at(9, 0, 0).a == 0 && v.at(0, -1, 0).a == 0);          // outside is empty
    CHECK(!m.position.empty());
    (void)calls;
}

static void sliceHelpers() {
    SpriteSlice s; s.w = 8; s.d = 6; s.px.assign(48, BLANK);
    s.rect(2, 1, 5, 3, WHITE);
    int white = 0; for (const Color& c : s.px) white += c.a == 255;
    CHECK(white == 6);
    s.fill(BLANK); s.frame(0, 0, 8, 6, 1, WHITE);
    white = 0; for (const Color& c : s.px) white += c.a == 255;
    CHECK(white == 8 * 6 - 6 * 4);                                  // the rim of an 8x6 rectangle
    CHECK(s.get(0, 0).a == 255 && s.get(3, 3).a == 0 && s.get(-1, 0).a == 0 && s.get(8, 0).a == 0);
    s.fill(BLANK); s.disc(4, 3, 2, WHITE);
    CHECK(s.get(4, 3).a == 255 && s.get(0, 0).a == 0);
    s.rect(-5, -5, 100, 100, WHITE);                                  // clipped, no overrun
    CHECK(s.get(7, 5).a == 255);
}

static void meshFacesAndBounds() {
    for (bool animated : { false, true }) {
        auto st = solidBox(10, 6, 4, { 3, 5, 2 }, WHITE);
        st->animated = animated;
        const SpriteMeshData m = spriteStackMesh(*st, std::vector<SliceMotion>(10));
        const size_t verts = m.position.size() / 3;
        const size_t quads = animated ? 10 + 6 * 10 + 4 * 10 : 10 + 6 + 4;
        CHECK(verts == quads * 6);
        int wrong = 0;
        for (size_t t = 0; t < verts / 3; t++) {                    // each triangle faces its declared normal
            const float* p = &m.position[t * 9];
            const Vector3 g = Vector3CrossProduct(Vector3Subtract({ p[3], p[4], p[5] }, { p[0], p[1], p[2] }),
                                                  Vector3Subtract({ p[6], p[7], p[8] }, { p[0], p[1], p[2] }));
            const Vector3 n{ m.normal[t * 9], m.normal[t * 9 + 1], m.normal[t * 9 + 2] };
            if (Vector3DotProduct(g, n) <= 0) wrong++;
        }
        CHECK(wrong == 0);
        float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f, z0 = 1e9f, z1 = -1e9f;
        for (size_t i = 0; i < verts; i++) {
            x0 = std::min(x0, m.position[i * 3]); x1 = std::max(x1, m.position[i * 3]);
            y0 = std::min(y0, m.position[i * 3 + 1]); y1 = std::max(y1, m.position[i * 3 + 1]);
            z0 = std::min(z0, m.position[i * 3 + 2]); z1 = std::max(z1, m.position[i * 3 + 2]);
        }
        std::printf("[spritestack] mesh animated=%d: %zu triangles, box x %.2f..%.2f y %.2f..%.2f z %.2f..%.2f\n",
                    animated, verts / 3, x0, x1, y0, y1, z0, z1);
        CHECK(near(x0, -1.5f) && near(x1, 1.5f) && near(y0, 0) && near(y1, 5) && near(z0, -1) && near(z1, 1));   // the faces sit on the box
        float uMax = 0, vMax = 0;
        for (size_t i = 0; i < verts; i++) { uMax = std::max(uMax, m.uv[i * 2]); vMax = std::max(vMax, m.uv[i * 2 + 1]); }
        CHECK(uMax <= 1.0001f && vMax <= 1.0001f && uMax > 0.5f && vMax > 0.9f);                       // the uvs fill the atlas
    }
}

// The solid has no gaps from any view; horizontal slices alone (the old arrangement, at the
// old spacing) do.
static void noGaps() {
    auto st = solidBox(96, 16, 16, { 4, 26, 4 }, WHITE);
    const SpriteVolume v = bakeSpriteVolume(*st);
    const SpriteMeshData m = spriteStackMesh(*st, {});
    const struct { const char* name; Vector3 dir; } views[] = {
        { "side-on x", { -1, 0, 0 } }, { "side-on z", { 0, 0, -1 } }, { "diagonal level", { -1, 0, -1 } },
        { "grazing 5 deg", { -1, -0.0875f, -0.3f } }, { "iso", { -1, -1, -1 } }, { "top", { 0, -1, 0.001f } },
    };
    int totalMissed = 0;
    for (const auto& vw : views) {
        const auto [through, missed] = coverage(*st, v, m, vw.dir, -1);
        std::printf("[spritestack] solid, %-14s: %d rays through the stack, %d missed\n", vw.name, through, missed);
        CHECK(through > 40);
        totalMissed += missed;
    }
    CHECK(totalMissed == 0);

    // The old arrangement: 12 horizontal slices over 26 m. Seen side-on nothing is drawn.
    auto old = solidBox(12, 16, 16, { 4, 26, 4 }, WHITE);
    const SpriteVolume ov = bakeSpriteVolume(*old);
    const SpriteMeshData om = spriteStackMesh(*old, {});
    const auto [throughSide, missedSide] = coverage(*old, ov, om, { -1, 0, 0 }, 1);
    const auto [throughGraze, missedGraze] = coverage(*old, ov, om, { -1, -0.0875f, -0.3f }, 1);
    std::printf("[spritestack] old spacing (12 horizontal slices, 26 m): side-on %d of %d rays missed, grazing %d of %d\n",
                missedSide, throughSide, missedGraze, throughGraze);
    CHECK(missedSide == throughSide);                               // every side-on ray goes between the slices
    CHECK(missedGraze > throughGraze / 2);                          // and a grazing one mostly does
}

static void holesStayHoles() {
    // A hollow box (rim only, open top and bottom floor aside): a ray through the middle of a
    // slice's inside meets the far wall and nothing before it.
    auto st = std::make_shared<SpriteStack>();
    st->slices = 8; st->texW = 8; st->texD = 8; st->size = { 2, 2, 2 };
    st->paint = [](int, int, SpriteSlice& s) { s.frame(0, 0, 8, 8, 1, WHITE); };
    const SpriteMeshData m = spriteStackMesh(*st, {});
    Vector3 hit{};
    const float d = castRay(m, { -5, 1.0f, 0.01f }, { 1, 0, 0 }, 0, &hit);
    CHECK(d > 0 && near(hit.x, -1.0f, 1e-3f));                      // the nearest x plane is the outer one
    // The painted texels themselves: only the rim is solid in the baked volume.
    const SpriteVolume v = bakeSpriteVolume(*st);
    CHECK(v.solid(0, 3, 4) && !v.solid(3, 3, 4) && v.solid(7, 3, 4) && !v.solid(3, 3, 3));
}

static void popInIsPure() {
    SpriteStack s;
    s.slices = 6; s.popIn = true; s.popStart = 10; s.popStagger = 4; s.popDur = 8; s.popScale = 0.5f;
    s.slice(2).offset = { 0.25f, -0.5f };
    CHECK(sliceMotionAt(s, 0, 9).scale == 0 && sliceMotionAt(s, 0, 10).scale == 0);     // absent before its start
    CHECK(near(sliceMotionAt(s, 0, 14).scale, 0.5f + 0.5f * 0.5f));                     // halfway: smoothstep(0.5) = 0.5
    CHECK(near(sliceMotionAt(s, 0, 18).scale, 1) && near(sliceMotionAt(s, 0, 500).scale, 1));
    CHECK(sliceMotionAt(s, 5, 29).scale == 0 && sliceMotionAt(s, 5, 31).scale > 0.5f);  // slice 5 starts at 10 + 5 * 4
    const SliceMotion m = sliceMotionAt(s, 2, 400);
    CHECK(near(m.offset.x, 0.25f) && near(m.offset.y, -0.5f) && near(m.scale, 1));
    // The same frame in any order of asking gives the same answer.
    const float a = sliceMotionAt(s, 3, 22).scale;
    sliceMotionAt(s, 3, 5); sliceMotionAt(s, 3, 900);
    CHECK(sliceMotionAt(s, 3, 22).scale == a);
    // Without popIn only the slice's own motion applies.
    SpriteStack plain; plain.slice(1).scale = 0.7f;
    CHECK(near(sliceMotionAt(plain, 1, 3).scale, 0.7f) && near(sliceMotionAt(plain, 0, 3).scale, 1));
}

static void motionKeepsWinding() {
    auto st = solidBox(5, 4, 4, { 2, 2, 2 }, WHITE);
    st->animated = true;
    std::vector<SliceMotion> rest(5), moved(5);
    moved[1].scale = 0; moved[2].offset = { 0.4f, -0.3f }; moved[3].scale = 0.6f; moved[4].scale = 1.4f;
    const SpriteMeshData a = spriteStackMesh(*st, rest), b = spriteStackMesh(*st, moved);
    CHECK(a.position.size() == b.position.size());
    CHECK(a.uv == b.uv && a.normal == b.normal);                    // only positions change from frame to frame
    int flipped = 0;
    for (size_t t = 0; t < b.position.size() / 9; t++) {            // moved quads that still have area face the same way
        const float* p = &b.position[t * 9];
        const Vector3 g = Vector3CrossProduct(Vector3Subtract({ p[3], p[4], p[5] }, { p[0], p[1], p[2] }),
                                              Vector3Subtract({ p[6], p[7], p[8] }, { p[0], p[1], p[2] }));
        const Vector3 n{ b.normal[t * 9], b.normal[t * 9 + 1], b.normal[t * 9 + 2] };
        if (Vector3Length(g) > 1e-6f && Vector3DotProduct(g, n) < 0) flipped++;
    }
    CHECK(flipped == 0);
    // A hidden slice collapses to nothing: its y plane has zero area.
    bool collapsed = true;
    const size_t yQuad1 = 1 * 6;                                    // the second slice's quad (y planes come first)
    for (size_t k = 1; k < 6; k++)
        for (int c = 0; c < 3; c++) if (!near(b.position[(yQuad1 + k) * 3 + c], b.position[yQuad1 * 3 + c])) collapsed = false;
    CHECK(collapsed);
}

static void objectAndMaterial() {
    int calls = 0;
    auto st = solidBox(16, 8, 8, { 2, 3, 2 }, mkColor(0x886644), &calls);
    st->material.roughness = 0.9f;
    st->material.castShadow = false;
    st->alphaCutoff = 0.4f;
    Scene scene;
    Object3D* o = scene.add(st);
    CHECK(o->spriteStack == st && o->children.size() == 1);
    Object3D& c = *o->children[0];
    CHECK(c.geometry != nullptr && c.material.dynamicMap != nullptr && c.material.dynamicMap->make != nullptr);
    CHECK(c.material.doubleSided && near(c.material.alphaCutoff, 0.4f) && near(c.material.roughness, 0.9f) && !c.material.castShadow);
    CHECK(c.material.dynamicMap->crisp);
    CHECK(calls == 0);                                              // nothing painted until a frame draws it
    // Bad stacks are refused when added, with a message.
    auto bad = solidBox(0, 8, 8, { 1, 1, 1 }, WHITE);
    bool threw = false;
    try { scene.add(bad); } catch (const std::invalid_argument&) { threw = true; }
    CHECK(threw);
    auto huge = solidBox(1000, 256, 256, { 1, 1, 1 }, WHITE);
    threw = false;
    try { scene.add(huge); } catch (const std::invalid_argument&) { threw = true; }
    CHECK(threw);                                                   // the atlas would pass 8192 texels
    auto flat = solidBox(8, 8, 8, { 1, 0, 1 }, WHITE);
    threw = false;
    try { scene.add(flat); } catch (const std::invalid_argument&) { threw = true; }
    CHECK(threw);
}

static void artKeySharesTheBake() {
    auto a = solidBox(8, 8, 8, { 1, 1, 1 }, WHITE), b = solidBox(8, 8, 8, { 2, 2, 2 }, WHITE), other = solidBox(8, 8, 8, { 1, 1, 1 }, WHITE);
    a->artKey = b->artKey = "shared-test-key";
    Scene scene;
    Object3D* oa = scene.add(a);
    Object3D* ob = scene.add(b);
    Object3D* oc = scene.add(other);
    CHECK(oa->children[0]->material.dynamicMap == ob->children[0]->material.dynamicMap);     // one atlas for both
    CHECK(oa->children[0]->material.dynamicMap != oc->children[0]->material.dynamicMap);     // no key, no sharing
    b->variant = 1;
    CHECK(scene.add(b)->children[0]->material.dynamicMap != oa->children[0]->material.dynamicMap);   // a variant is its own atlas
}

static void filesSetTheCount() {
    auto st = std::make_shared<SpriteStack>();
    st->slices = 3;
    st->files = { "a.png", "b.png", "c.png", "d.png" };
    st->texW = st->texD = 4;
    Scene scene;
    scene.add(st);
    CHECK(st->slices == 4);                                         // the files decide the slice count
}

int main() try {
    bakeIsLazyAndOrdered();
    sliceHelpers();
    meshFacesAndBounds();
    noGaps();
    holesStayHoles();
    popInIsPure();
    motionKeepsWinding();
    objectAndMaterial();
    artKeySharesTheBake();
    filesSetTheCount();
    if (failures) { std::fprintf(stderr, "[spritestack] %d failures\n", failures); return 1; }
    std::printf("[spritestack] all passed\n");
    return 0;
} catch (const std::exception& e) {
    std::fprintf(stderr, "uncaught: %s\n", e.what());
    return 2;
}
