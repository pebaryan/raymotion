// render-plate -- the test plate of docs/render-quality-plan.md: roughness ramps (a dielectric and a metal)
// and two boxes under a generated HDR sky with a small, very bright sun.
//   render-plate      a strong sun and a softbox: highlights far above white
//   render-plate-dim  nothing near white: contact shadows and reflections can be judged
//   render-plate-cinematic  render-plate with Scene::quality Cinematic, one stop down
//   render-plate-bloom      the same with Scene::bloom
//   render-bokeh            small bright balls behind the point in focus (Cinematic, bloom and depth of field)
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

void plate(Registry& comps, const char* name, bool dim, bool cinematic = false, float bloom = 0) {
    Comp c;
    c.name = name;
    c.duration = 1;
    c.background = BLACK;
    c.build = [dim, cinematic, bloom](Comp& comp, const Json&) {
        comp.roots.clear();
        auto s = std::make_shared<g3d::Scene>();
        s->camera.position = { 0, 4.2f, 11 };
        s->camera.target = { 0, 0.8f, 0 };
        s->camera.fov = 32;
        s->environmentGenerator = [dim] { return hdrSky(!dim); };
        s->showEnvironment = true;
        if (cinematic) { s->quality = g3d::Scene::Quality::Cinematic; s->exposure = -1; }
        s->bloom = bloom;
        if (cinematic) { s->ambientOcclusion = 1; s->shadowSoftness = 4; s->screenReflections = 1; }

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


void bokeh(Registry& comps) {
    Comp c;
    c.name = "render-bokeh";
    c.duration = 1;
    c.background = BLACK;
    c.build = [](Comp& comp, const Json&) {
        comp.roots.clear();
        auto s = std::make_shared<g3d::Scene>();
        s->camera.position = { 0, 1.6f, 6 };
        s->camera.target = { 0, 1.2f, 0 };
        s->camera.fov = 34;
        s->camera.dof.focusDistance = 6;
        s->camera.dof.aperture = 1.2f;
        s->camera.dof.maxBlur = 34;
        s->background = { 8, 10, 20, 255 };
        s->quality = g3d::Scene::Quality::Cinematic;
        s->bloom = 0.25f;
        g3d::Material ball;
        ball.color = { 190, 40, 40, 255 };
        ball.roughness = 0.3f;
        s->add(g3d::Geometry::sphere(0.7f), ball)->position = { 0, 1.2f, 0 };
        g3d::Material lamp;                         // no light reaches these: emissive alone, above white
        lamp.color = WHITE;
        lamp.roughness = 0.25f;
        lamp.emissive = WHITE;
        lamp.emissiveStrength = 5;
        for (int i = 0; i < 24; i++) {
            const float x = (float)rrange(1, i, -8, 8), y = (float)rrange(2, i, 0.2, 5), z = (float)rrange(3, i, -22, -12);
            s->add(g3d::Geometry::sphere(0.09f), lamp)->position = { x, y, z };
        }
        s->lights.push_back(g3d::Light::directional({ 2, 3, 6 }, { 255, 236, 200, 255 }, 9, false));
        addRoot(comp.roots, 0, 1)->fn = g3d::draw(s);
    };
    comps.push_back(std::move(c));
}

}

void registerComps(Registry& comps) {
    plate(comps, "render-plate", false);
    plate(comps, "render-plate-dim", true);
    plate(comps, "render-plate-cinematic", false, true);
    plate(comps, "render-plate-bloom", false, true, 0.3f);
    bokeh(comps);
}
