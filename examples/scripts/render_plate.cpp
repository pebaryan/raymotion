// render-plate -- the test plate of docs/render-quality-plan.md: roughness ramps (a dielectric and a metal)
// and two boxes under a generated HDR sky with a small, very bright sun.
//   render-plate      a strong sun and a softbox: highlights far above white
//   render-plate-dim  nothing near white: contact shadows and reflections can be judged
//   render-plate-cinematic  render-plate with Scene::quality Cinematic, one stop down
//   raymotion still render-plate --script examples/scripts/render_plate.cpp --png plate.png
#include "rmtn/raymotion.hpp"

using namespace rmtn;

namespace {

Image hdrSky(bool softbox) {
    const int w = 1024, h = 512;
    float* p = (float*)MemAlloc(w * h * 4 * sizeof(float));
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const bool above = y < h / 2;
            float* c = p + 4 * (y * w + x);
            c[0] = above ? 0.25f : 0.08f;
            c[1] = above ? 0.40f : 0.07f;
            c[2] = above ? 0.75f : 0.06f;
            const float dx = x - 700.f, dy = y - 130.f;
            if (dx * dx + dy * dy < 100) { c[0] = 80; c[1] = 70; c[2] = 55; }
            if (softbox && x > 180 && x < 300 && y > 150 && y < 230) c[0] = c[1] = c[2] = 6;
            c[3] = 1;
        }
    return Image{ p, w, h, 1, PIXELFORMAT_UNCOMPRESSED_R32G32B32A32 };
}

void plate(Registry& comps, const char* name, bool dim, bool cinematic = false) {
    Comp c;
    c.name = name;
    c.duration = 1;
    c.background = BLACK;
    c.build = [dim, cinematic](Comp& comp, const Json&) {
        comp.roots.clear();
        auto s = std::make_shared<g3d::Scene>();
        s->camera.position = { 0, 4.2f, 11 };
        s->camera.target = { 0, 0.8f, 0 };
        s->camera.fov = 32;
        s->environmentGenerator = [dim] { return hdrSky(!dim); };
        s->showEnvironment = true;
        if (cinematic) { s->quality = g3d::Scene::Quality::Cinematic; s->exposure = -1; }

        g3d::Material ground;
        ground.color = dim ? Color{ 80, 80, 80, 255 } : Color{ 150, 150, 150, 255 };
        ground.roughness = 0.35f;
        s->add(g3d::Geometry::plane(30, 30), ground);

        for (int row = 0; row < 2; row++)
            for (int i = 0; i < 5; i++) {
                g3d::Material m;
                m.color = row ? Color{ 235, 200, 120, 255 } : Color{ 190, 40, 40, 255 };
                m.metalness = row ? 1.f : 0.f;
                m.roughness = 0.05f + 0.23f * i;
                s->add(g3d::Geometry::sphere(0.65f), m)->position = { (i - 2) * 1.6f, 0.65f, row ? -1.9f : 0.3f };
            }

        g3d::Material box;
        box.color = dim ? Color{ 170, 170, 170, 255 } : WHITE;
        box.roughness = 0.8f;
        s->add(g3d::Geometry::box(1.2f, 1.2f, 1.2f), box)->position = { -2.2f, 0.6f, 2.3f };
        s->add(g3d::Geometry::box(1.2f, 1.2f, 1.2f), box)->position = { -0.9f, 0.6f, 2.3f };

        s->lights.push_back(g3d::Light::directional({ 5, 6, 3 }, WHITE, dim ? 0.8f : 2.5f, true));
        addRoot(comp.roots, 0, 1)->fn = g3d::draw(s);
    };
    comps.push_back(std::move(c));
}

}

void registerComps(Registry& comps) {
    plate(comps, "render-plate", false);
    plate(comps, "render-plate-dim", true);
    plate(comps, "render-plate-cinematic", false, true);
}
