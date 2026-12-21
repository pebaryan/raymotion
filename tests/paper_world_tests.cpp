// paper_world_tests.cpp -- g3d::paperLandscape (rmtn/paper_world.hpp), CPU only: the cuts have the right
// area, holes and nesting, each layer sits on the one below it, and every sheet builds.
#include "rmtn/raymotion.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
static const float PI_F = 3.14159265358979f;

using namespace rmtn;
using namespace rmtn::g3d;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

static float area(const std::vector<Vector2>& p) {
    double a = 0;
    for (size_t i = 0; i < p.size(); i++) a += (double)p[i].x * p[(i + 1) % p.size()].y - (double)p[(i + 1) % p.size()].x * p[i].y;
    return (float)std::fabs(a / 2);
}

// A cone of radius 0.5 m: h = 1 at the centre, 0 at r = 0.5.
static float cone(float x, float z) { return std::max(0.f, 1.f - std::hypot(x, z) / 0.5f); }
// A ring: high between r = 0.2 and r = 0.4, low in the middle and outside.
static float ring(float x, float z) { const float r = std::hypot(x, z); return std::max(0.f, 1.f - std::fabs(r - 0.3f) / 0.1f); }

static void contourArea() {
    for (float level : { 0.25f, 0.5f, 0.75f }) {
        auto regions = paperContours(cone, level, 1.4f, 1.4f, 90, 2, 0);
        CHECK(regions.size() == 1);
        if (regions.size() != 1) continue;
        CHECK(regions[0].holes.empty());
        const float r = 0.5f * (1 - level), want = PI_F * r * r;
        CHECK(std::fabs(area(regions[0].outer) - want) < 0.03f * want);      // within 3 % of the true disc
    }
    CHECK(paperContours(cone, 1.5f, 1.4f, 1.4f, 90, 2, 0).empty());          // above the summit: nothing
}

static void ringHasHole() {
    auto regions = paperContours(ring, 0.5f, 1.4f, 1.4f, 120, 2, 0);
    CHECK(regions.size() == 1);
    if (regions.size() != 1) return;
    CHECK(regions[0].holes.size() == 1);
    if (regions[0].holes.size() == 1) {
        // The band is r in [0.25, 0.35]: area pi (0.35^2 - 0.25^2) = 0.1885; the hole is the disc of r = 0.25.
        CHECK(std::fabs(area(regions[0].holes[0]) - PI_F * 0.25f * 0.25f) < 0.05f * 0.196f);
        CHECK(std::fabs(area(regions[0].outer) - PI_F * 0.35f * 0.35f) < 0.05f * 0.385f);
    }
}

static void bordersAreClosed() {
    // High ground at the border: the cut runs along the border and the loop closes there.
    auto high = [](float, float) { return 0.9f; };
    auto regions = paperContours(high, 0.5f, 2.0f, 1.0f, 40, 0, 0);
    CHECK(regions.size() == 1);
    if (regions.size() == 1) {
        CHECK(std::fabs(area(regions[0].outer) - 2.0f) < 0.02f);
        for (Vector2 p : regions[0].outer) CHECK(std::fabs(p.x) <= 1.0001f && std::fabs(p.y) <= 0.5001f);
    }
}

static void landscapeStacks() {
    PaperLandscapeOptions o;
    o.height = cone;
    o.width = o.depth = 1.4f;
    o.layers = 6;
    auto land = paperLandscape(o);
    CHECK(land->pieces.size() >= 6);
    int last = -1;
    float prevArea = 1e9f;
    for (const auto& p : land->pieces) {
        CHECK(p.layer >= last);
        last = p.layer;
        try { CHECK(p.sheet->panelCount() >= 1); } catch (const std::exception& e) { std::fprintf(stderr, "layer %d pts %zu holes %zu: %s\n", p.layer, p.sheet->outline.size(), p.sheet->holes.size(), e.what()); failures++; }
    }
    for (int layer = 0; layer < o.layers; layer++) {        // one cone: one piece a layer, each smaller than the last
        float total = 0;
        int count = 0;
        for (const auto& p : land->pieces)
            if (p.layer == layer) { total += area(p.sheet->outline); count++; }
        CHECK(count == 1);
        CHECK(total < prevArea);
        prevArea = total;
    }
    // Each layer's outline lies on the layer below.
    for (const auto& up : land->pieces) {
        if (up.layer == 0) continue;
        int covered = 0, total = 0;
        for (Vector2 q : up.sheet->outline) {
            total++;
            for (const auto& lo : land->pieces)
                if (lo.layer == up.layer - 1 && lo.sheet->panelAt({ q.x, q.y }) >= 0) { covered++; break; }
        }
        CHECK(covered == total);
    }
    // A prop's height follows the ground.
    CHECK(land->topAt(0, 0) > land->topAt(0.3f, 0));
    CHECK(land->topAt(0.3f, 0) > land->topAt(0.69f, 0.69f));
    CHECK(std::fabs(land->topAt(0.69f, 0.69f) - land->layerTop(0)) < 1e-6f);
    CHECK(land->layersAt(0, 0) == 6);
}

static void meshSize() {
    PaperLandscapeOptions o;
    o.trees = 0;
    auto land = paperLandscape(o);
    size_t verts = 0;
    for (const auto& p : land->pieces) {
        auto m = sheetMesh(*p.sheet);
        std::printf("  layer %d: front %zu back %zu edge %zu contact %zu\n", p.layer, m.front.position.size() / 3, m.back.position.size() / 3, m.edge.position.size() / 3, m.contact.position.size() / 3);
        verts += m.front.position.size() / 3 + m.back.position.size() / 3 + m.edge.position.size() / 3 + m.contact.position.size() / 3;
    }
    std::printf("landscape: %zu pieces, %zu mesh vertices\n", land->pieces.size(), verts);
    CHECK(verts < 100000);       // thick board is not tessellated for light-through-layers
}

static void dioramaBuilds() {
    // Every seed and every stage of opening builds (the cut-outs triangulate: pines never touch each other or the ends).
    int built = 0;
    for (int seed = 0; seed < 12; seed++)
        for (float open : { 0.f, 0.15f, 0.4f, 0.6f, 0.85f, 1.f }) {
            Scene scene;
            PaperDioramaOptions o;
            o.seed = seed;
            o.open = open;
            try {
                Object3D* g = addPaperDiorama(scene, o);
                CHECK(g != nullptr);
                built++;
            } catch (const std::exception& e) {
                std::fprintf(stderr, "diorama seed %d open %.2f: %s\n", seed, open, e.what());
                failures++;
            }
        }
    CHECK(built == 72);
    bool threw = false;
    try { Scene scene; PaperDioramaOptions o; o.width = 0; addPaperDiorama(scene, o); } catch (const std::invalid_argument&) { threw = true; }
    CHECK(threw);
}

static void cityBuilds() {
    int built = 0;
    for (int seed = 0; seed < 16; seed++)
        for (int roof = 0; roof < 2; roof++) {
            Scene scene;
            PaperBuildingOptions o;
            o.seed = seed;
            o.roof = roof;
            o.width = 0.08f + 0.01f * (seed % 7);
            o.depth = 0.07f + 0.01f * (seed % 5);
            o.height = 0.12f + 0.03f * (seed % 9);
            try {
                Object3D* g = addPaperBuilding(*scene.add(), o);
                CHECK(g != nullptr);
                built++;
            } catch (const std::exception& e) {
                std::fprintf(stderr, "building seed %d roof %d: %s\n", seed, roof, e.what());
                failures++;
            }
        }
    CHECK(built == 32);
    for (int seed = 0; seed < 6; seed++)
        for (float t : { 0.f, 1.3f, 9.f }) {
            Scene scene;
            PaperPersonOptions o;
            o.seed = seed;
            o.seconds = t;
            o.wave = seed % 2;
            try { addPaperPerson(*scene.add(), o); }
            catch (const std::exception& e) { std::fprintf(stderr, "person seed %d: %s\n", seed, e.what()); failures++; }
        }
    for (int seed = 0; seed < 4; seed++) {
        Scene scene;
        PaperCityOptions o;
        o.seed = seed;
        o.seconds = 3.f * seed;
        try { CHECK(addPaperCity(scene, o) != nullptr); }
        catch (const std::exception& e) { std::fprintf(stderr, "city seed %d: %s\n", seed, e.what()); failures++; }
    }
    bool threw = false;
    try { Scene scene; PaperBuildingOptions b; b.width = 0; addPaperBuilding(*scene.add(), b); } catch (const std::invalid_argument&) { threw = true; }
    CHECK(threw);
    threw = false;
    try { Scene scene; PaperCityOptions c; c.street = 0.6f; addPaperCity(scene, c); } catch (const std::invalid_argument&) { threw = true; }
    CHECK(threw);
}

static void paperLookWholeScene() {
    Scene scene;
    g3d::Material shiny;
    shiny.roughness = 0.1f;
    shiny.metalness = 1.f;
    Object3D* a = scene.add(Geometry::box(1, 1, 1), shiny);
    Object3D* group = scene.add();
    Object3D* b = group->add(Geometry::box(1, 1, 1), shiny);
    g3d::Material lamp = shiny;
    lamp.unlit = true;
    Object3D* c = scene.add(Geometry::box(1, 1, 1), lamp);
    g3d::Material glass = shiny;
    glass.opacity = 0.5f;
    Object3D* d = scene.add(Geometry::box(1, 1, 1), glass);
    g3d::Material toon = shiny;
    toon.shading = Shading::Toon;
    toon.toon.bands = 5;
    Object3D* e = scene.add(Geometry::box(1, 1, 1), toon);
    ScenePaperLook look;
    look.bands = 3;
    CHECK(applyScenePaperLook(scene, look) == 2);                 // the plain mesh and the one in the group
    CHECK(a->material.shading == Shading::Toon && a->material.toon.bands == 3);
    CHECK(b->material.shading == Shading::Toon);              // children are reached
    CHECK(a->material.roughness >= 0.9f && a->material.metalness < 0.2f);
    CHECK(a->material.dynamicNormalMap != nullptr);
    CHECK(scene.lines.enabled);
    CHECK(scene.cutPaper.enabled);                             // the picture filter, for what materials cannot reach
    { Scene plain; ScenePaperLook off; off.cut = false; applyScenePaperLook(plain, off); CHECK(!plain.cutPaper.enabled); }
    CHECK(c->material.shading == Shading::Standard && c->material.roughness < 0.2f);   // unlit left alone
    CHECK(d->material.shading == Shading::Standard);                                   // see-through left alone
    CHECK(e->material.toon.bands == 5);                                                // its own shading kept
    CHECK(applyScenePaperLook(scene, look) == 0);                 // idempotent: nothing left to change
    bool threw = false;
    try { ScenePaperLook bad; bad.matte = 2; applyScenePaperLook(scene, bad); } catch (const std::invalid_argument&) { threw = true; }
    CHECK(threw);
}

static void refusals() {
    bool threw = false;
    PaperLandscapeOptions o;
    o.layers = 1;
    try { paperLandscape(o); } catch (const std::invalid_argument&) { threw = true; }
    CHECK(threw);
}

int main() try {
    contourArea();
    ringHasHole();
    bordersAreClosed();
    landscapeStacks();
    meshSize();
    dioramaBuilds();
    cityBuilds();
    paperLookWholeScene();
    refusals();
    if (failures) { std::fprintf(stderr, "%d failures\n", failures); return 1; }
    std::puts("paper world tests passed");
    return 0;
} catch (const std::exception& e) {
    std::fprintf(stderr, "exception: %s\n", e.what());
    return 1;
}
