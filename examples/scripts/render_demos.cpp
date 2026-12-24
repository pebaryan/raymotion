// The 0.18 demo reels for Scene::quality Cinematic, one per headline feature.
//   cinematic-light-demo   what is brighter than white: exposure, bloom, depth of field
//   materials-demo         roughness and metal under image light, occlusion and emissive maps
//   grounding-demo         ambient occlusion, soft shadows, shadow cascades, screen reflections
// Briefs: docs/<name>-brief.md. Run from the repository folder:
//   raymotion render grounding-demo --script examples/scripts/render_demos.cpp
#include "rmtn/raymotion.hpp"
#include "rmtn/synth.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>

using namespace rmtn;

namespace {

const Color INK{ 242, 244, 255, 255 }, AMBER{ 255, 210, 122, 255 }, NIGHT{ 17, 19, 27, 255 };
const char* OUT = "out/render-demos";

// ------------------------------------------------------------------ 2D
void text(const Ctx& c, const std::string& s, float x, float y, float size, Color col, bool bold = false) {
    dr::text(fonts::ui(bold), c, s.c_str(), { x, y }, size, 0, col);
}
float width(const std::string& s, float size, bool bold) { return dr::measure(fonts::ui(bold), s.c_str(), size, 0).x; }

// 0..1 between frames a and b, eased.
float ramp(int t, int a, int b) {
    const float u = std::clamp((t - a) / (float)(b - a), 0.f, 1.f);
    return u * u * (3 - 2 * u);
}
std::string num(const char* format, double v) {
    char b[96];
    std::snprintf(b, sizeof b, format, v);
    return b;
}

// Title and setting of the chapter that began at `from`, over dark bands so they read on any picture.
void caption(const Ctx& c, int t, int from, const std::string& title, const std::string& setting) {
    Ctx a = c; a.a *= ramp(t, from + 6, from + 15);
    dr::rect(a, 40, 36, width(title, 52, true) + 48, 84, { 17, 19, 27, 210 });
    text(a, title, 64, 52, 52, INK, true);
    Ctx b = c; b.a *= ramp(t, from + 24, from + 33);
    dr::rect(b, 40, 128, width(setting, 34, false) + 48, 62, { 17, 19, 27, 210 });
    text(b, setting, 64, 141, 34, AMBER);
}

void endCard(const Ctx& c, int t, const std::string& a, const std::string& b) {
    dr::rect(c, 0, 0, 1920, 1080, { 17, 19, 27, 255 });
    const std::string lines[] = { a, b, "github.com/pebaryan/raymotion" };
    for (int i = 0; i < 3; i++) {
        Ctx x = c; x.a *= ramp(t, 6 + 12 * i, 15 + 12 * i);
        text(x, lines[i], (1920 - width(lines[i], 48, i < 2)) / 2, 420 + i * 100.f, 48, i < 2 ? AMBER : INK, i < 2);
    }
}

// ------------------------------------------------------------------ sound: a pad chord per chapter, a pluck per change
void score(const std::string& path, const std::vector<double>& cuts, double length, const std::vector<double>& plucks) {
    const double chords[][3] = { { 130.81, 196.0, 329.63 }, { 146.83, 220.0, 369.99 }, { 110.0, 164.81, 261.63 },
                                 { 146.83, 220.0, 349.23 }, { 130.81, 261.63, 392.0 } };
    Song song;
    for (size_t i = 0; i < cuts.size(); i++) {
        const double from = cuts[i], to = i + 1 < cuts.size() ? cuts[i + 1] : length;
        const double* k = chords[i + 1 == cuts.size() ? 4 : i % 4];
        const double amp[3] = { 0.24, 0.17, 0.10 };
        for (int n = 0; n < 3; n++) song.push_back({ from, to - from, k[n], amp[n], false });
    }
    for (double p : plucks) song.push_back({ p, 1.2, 587.33, 0.14, true });
    std::filesystem::create_directories(OUT);
    writeWavMono(path, 48000, renderSong(song, length, 48000));
}

// ------------------------------------------------------------------ generated pictures
// An equirectangular sky: a soft gradient, a small very bright sun and, optionally, a softbox.
Image sky(float level, bool softbox) {
    const int w = 1024, h = 512;
    float* p = (float*)MemAlloc(w * h * 4 * sizeof(float));
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            float* c = p + 4 * (y * w + x);
            const float up = std::clamp(1.f - y / (h * 0.5f), 0.f, 1.f), below = std::clamp((y - h * 0.5f) / 12.f, 0.f, 1.f);
            const float base[3] = { 0.55f - 0.35f * up, 0.60f - 0.25f * up, 0.70f + 0.10f * up };
            const float ground[3] = { 0.09f, 0.08f, 0.07f };
            for (int k = 0; k < 3; k++) c[k] = level * (base[k] + (ground[k] - base[k]) * below);
            const float dx = x - 700.f, dy = y - 130.f;
            if (dx * dx + dy * dy < 100) { c[0] = 80 * level; c[1] = 70 * level; c[2] = 55 * level; }
            if (softbox && x > 180 && x < 320 && y > 140 && y < 230) c[0] = c[1] = c[2] = 6 * level;
            c[3] = 1;
        }
    return Image{ p, w, h, 1, PIXELFORMAT_UNCOMPRESSED_R32G32B32A32 };
}

// The block's two maps: grooves between tiles (occlusion) and a thin ring in each tile (emissive).
void writeMaps() {
    std::filesystem::create_directories(OUT);
    Image ao = GenImageColor(512, 512, WHITE), glow = GenImageColor(512, 512, BLACK);
    for (int y = 0; y < 512; y++)
        for (int x = 0; x < 512; x++) {
            const int gx = x % 128, gy = y % 128;
            const float edge = (float)std::min({ gx, 127 - gx, gy, 127 - gy });
            const unsigned char v = (unsigned char)(40 + 215 * std::clamp(edge / 22.f, 0.f, 1.f));
            ImageDrawPixel(&ao, x, y, { v, v, v, 255 });
            const float r = std::hypot(gx - 63.5f, gy - 63.5f);
            if (r > 26 && r < 34) ImageDrawPixel(&glow, x, y, { 60, 220, 205, 255 });
        }
    ExportImage(ao, (std::string(OUT) + "/block-occlusion.png").c_str());
    ExportImage(glow, (std::string(OUT) + "/block-emissive.png").c_str());
    UnloadImage(ao);
    UnloadImage(glow);
}

// ------------------------------------------------------------------ scenes
using ScenePtr = std::shared_ptr<g3d::Scene>;
const Vector3 ORIGIN{ 0, 0, 0 };

ScenePtr studio(Vector3 from, Vector3 to, float fov, float skyLevel, bool softbox) {
    auto s = std::make_shared<g3d::Scene>();
    s->camera.position = from;
    s->camera.target = to;
    s->camera.fov = fov;
    s->environmentGenerator = [skyLevel, softbox] { return sky(skyLevel, softbox); };
    s->background = NIGHT;
    return s;
}
g3d::Material paint(Color c, float roughness, float metalness = 0) {
    g3d::Material m;
    m.color = c;
    m.roughness = roughness;
    m.metalness = metalness;
    return m;
}
g3d::Object3D* put(const ScenePtr& s, g3d::GeometryPtr g, g3d::Material m, Vector3 at) {
    g3d::Object3D* o = s->add(std::move(g), std::move(m));
    o->position = at;
    return o;
}

// ------------------------------------------------------------------ 1: light
ScenePtr lightScene() {
    auto s = studio({ 0, 2.0f, 7.5f }, { 0, 1.25f, 0 }, 34, 0.12f, true);
    put(s, g3d::Geometry::plane(60, 60), paint({ 46, 48, 58, 255 }, 0.45f), ORIGIN);
    put(s, g3d::Geometry::sphere(0.95f), paint({ 205, 45, 45, 255 }, 0.22f), { -0.7f, 0.95f, 0 });
    put(s, g3d::Geometry::sphere(0.6f), paint({ 225, 228, 235, 255 }, 0.08f, 1), { 1.35f, 0.6f, 0.7f });
    const Color lamps[] = { { 255, 214, 150, 255 }, { 150, 205, 255, 255 }, { 255, 150, 170, 255 } };
    for (int i = 0; i < 30; i++) {
        g3d::Material m;
        m.color = BLACK;
        m.emissive = lamps[i % 3];
        m.emissiveStrength = 6;
        const float x = (float)rrange(11, i, -9, 9), y = (float)rrange(12, i, 0.4, 5.5), z = (float)rrange(13, i, -22, -12);
        Vector2 seen;                                       // none behind the caption
        if (g3d::project(s->camera, { x, y, z }, { 0, 0, 1920, 1080 }, seen) && seen.x < 860 && seen.y < 260) continue;
        put(s, g3d::Geometry::sphere(0.11f), m, { x, y, z });
    }
    s->lights.push_back(g3d::Light::directional({ 4, 6, 5 }, { 255, 238, 214, 255 }, 5.0f, true));
    s->up = [](int t, g3d::Scene& self) {
        self.quality = t < 150 ? g3d::Scene::Quality::Classic : g3d::Scene::Quality::Cinematic;
        self.exposure = -2 * (ramp(t, 195, 240) - ramp(t, 250, 285)) * (t < 300 ? 1.f : 0.f);
        self.bloom = 0.35f * ramp(t, 345, 405);
    };
    s->camera.dof.focusDistance = 7.6f;
    s->camera.dof.maxBlur = 30;
    s->camera.up = [](int t, g3d::Camera& self) { self.dof.aperture = 1.2f * ramp(t, 495, 555); };
    return s;
}

// ------------------------------------------------------------------ 2: materials
ScenePtr rampScene() {
    auto s = studio({ 0, 6.6f, 10.0f }, { 0, 0.4f, -0.7f }, 34, 1.0f, true);
    s->showEnvironment = true;
    put(s, g3d::Geometry::plane(40, 40), paint({ 70, 72, 80, 255 }, 0.8f), ORIGIN);
    for (int row = 0; row < 2; row++)
        for (int i = 0; i < 5; i++)
            put(s, g3d::Geometry::sphere(0.72f, 48, 64),
                paint(row ? Color{ 235, 200, 120, 255 } : Color{ 190, 40, 40, 255 }, 0.05f + 0.23f * i, row ? 1.f : 0.f),
                { (i - 2) * 1.75f, 0.72f, row ? -2.4f : 0.7f });
    s->lights.push_back(g3d::Light::directional({ 5, 6, 3 }, WHITE, 1.2f, true));
    s->up = [](int t, g3d::Scene& self) {
        self.quality = t < 150 ? g3d::Scene::Quality::Classic : g3d::Scene::Quality::Cinematic;
        self.exposure = -0.5f;
        self.environmentRotation = 120 * ramp(t, 345, 435);
    };
    return s;
}

ScenePtr mapScene(bool maps) {
    auto s = studio({ 3.6f, 3.0f, 5.2f }, { 0, 1.0f, 0 }, 34, 0.55f, true);
    put(s, g3d::Geometry::plane(30, 30), paint({ 60, 62, 70, 255 }, 0.7f), ORIGIN);
    g3d::Material m = paint({ 196, 198, 205, 255 }, 0.55f);
    if (maps) {
        m.occlusionMap = std::string(OUT) + "/block-occlusion.png";
        m.emissiveMap = std::string(OUT) + "/block-emissive.png";
        m.emissive = WHITE;
        m.emissiveStrength = 4;
    }
    put(s, g3d::Geometry::box(2.2f, 2.2f, 2.2f), m, { 0, 1.1f, 0 });
    s->lights.push_back(g3d::Light::directional({ 2, 6, 4 }, WHITE, 0.5f, true));
    s->quality = g3d::Scene::Quality::Cinematic;
    s->bloom = 0.25f;
    return s;
}

// ------------------------------------------------------------------ 3: grounding
ScenePtr contactScene() {
    auto s = studio({ 0, 3.6f, 7.0f }, { 0, 0.7f, 0 }, 34, 1.0f, false);
    s->quality = g3d::Scene::Quality::Cinematic;
    s->exposure = -0.3f;
    s->occlusionRadius = 0.7f;
    put(s, g3d::Geometry::plane(200, 200), paint({ 190, 188, 184, 255 }, 0.9f), ORIGIN);
    const g3d::Material white = paint({ 215, 212, 205, 255 }, 0.85f);
    for (int i = 0; i < 3; i++) put(s, g3d::Geometry::box(1, 1, 1), white, { -2.6f + i * 1.04f, 0.5f, -0.4f });
    for (int i = 0; i < 2; i++) put(s, g3d::Geometry::box(1, 1, 1), white, { -2.08f + i * 1.04f, 1.5f, -0.4f });
    for (int i = 0; i < 3; i++) put(s, g3d::Geometry::sphere(0.55f), white, { 1.0f + i * 0.95f, 0.55f, 0.5f - (i % 2) * 0.9f });
    s->lights.push_back(g3d::Light::directional({ 1, 8, 2 }, WHITE, 0.35f, false));
    s->up = [](int t, g3d::Scene& self) { self.ambientOcclusion = ramp(t, 45, 105); };
    return s;
}

// The height of the bar's underside: up and down once for the hard shadow, once for the soft one.
float barLift(int t) {
    if (t < 240) return 0.15f + 2.6f * (ramp(t, 180, 210) - ramp(t, 222, 240));
    return 0.15f + 2.6f * ramp(t, 252, 285);
}

ScenePtr softScene() {
    auto s = studio({ 0, 5.2f, 7.6f }, { -0.3f, 1.55f, -0.3f }, 36, 0.55f, false);
    s->quality = g3d::Scene::Quality::Cinematic;
    put(s, g3d::Geometry::plane(200, 200), paint({ 196, 192, 184, 255 }, 0.9f), ORIGIN);
    // a post stands behind, and an arm from it carries the bar, so the bar is held, not floating
    put(s, g3d::Geometry::cylinder(0.09f, 3.6f), paint({ 70, 72, 84, 255 }, 0.5f), { -2.4f, 1.8f, -1.0f });
    g3d::Object3D* arm = put(s, g3d::Geometry::box(1.3f, 0.1f, 0.1f), paint({ 70, 72, 84, 255 }, 0.5f), ORIGIN);
    arm->up = [](int t, g3d::Object3D& o) { o.position = { -1.75f, barLift(t) + 0.15f, -1.0f }; };
    g3d::Object3D* bar = put(s, g3d::Geometry::box(2.4f, 0.3f, 1.0f), paint({ 214, 86, 60, 255 }, 0.6f), ORIGIN);
    bar->up = [](int t, g3d::Object3D& o) { o.position = { 0, barLift(t) + 0.15f, -0.7f }; };
    s->lights.push_back(g3d::Light::directional({ -1.5f, 6, 3.5f }, { 255, 240, 218, 255 }, 1.8f, true));
    s->lights[0].shadowExtent = 6;
    s->up = [](int t, g3d::Scene& self) { self.shadowSoftness = t < 240 ? 0.f : 4.f; };
    return s;
}

ScenePtr rowScene() {
    auto s = studio({ 7.5f, 4.5f, 9.0f }, { -1.0f, 0.6f, -12 }, 40, 0.6f, false);
    s->quality = g3d::Scene::Quality::Cinematic;
    s->camera.farPlane = 200;
    put(s, g3d::Geometry::plane(200, 200), paint({ 192, 186, 172, 255 }, 0.95f), ORIGIN);
    for (int i = 0; i < 18; i++)
        put(s, g3d::Geometry::cylinder(0.45f, 3.2f), paint({ 206, 200, 188, 255 }, 0.8f), { 0, 1.6f, 2 - i * 3.0f });
    s->lights.push_back(g3d::Light::directional({ -5, 5, 2 }, { 255, 236, 205, 255 }, 2.0f, true));
    s->lights[0].shadowExtent = 7;
    s->lights[0].cascadeDistance = 70;
    s->lights[0].up = [](int t, g3d::Light& l) { l.cascades = t < 405 ? 0 : 4; };
    return s;
}

ScenePtr mirrorScene() {
    auto s = studio({ 0, 2.6f, 8.0f }, { 0, 0.8f, 0 }, 34, 0.45f, false);
    s->quality = g3d::Scene::Quality::Cinematic;
    s->showEnvironment = true;
    put(s, g3d::Geometry::plane(40, 40), paint({ 52, 56, 66, 255 }, 0.06f), ORIGIN);
    const Color colours[] = { { 210, 60, 52, 255 }, { 232, 182, 70, 255 }, { 60, 170, 160, 255 }, { 90, 100, 200, 255 } };
    for (int i = 0; i < 4; i++)
        put(s, g3d::Geometry::sphere(0.68f, 48, 64), paint(colours[i], 0.3f), { -2.55f + i * 1.7f, 0.68f, (i % 2) * -0.9f });
    put(s, g3d::Geometry::box(0.7f, 2.2f, 0.7f), paint({ 215, 212, 205, 255 }, 0.7f), { 0, 1.1f, -2.6f });
    s->lights.push_back(g3d::Light::directional({ 3, 6, 4 }, WHITE, 1.3f, true));
    s->up = [](int t, g3d::Scene& self) { self.screenReflections = ramp(t, 525, 585); };
    return s;
}

// ------------------------------------------------------------------ the reels
using Draw = std::function<void(const Ctx&, int)>;

// A scene and its caption as one node. `from` is the chapter's first frame; both see composition frames.
void chapter(Comp& comp, int from, int to, const ScenePtr& scene, const std::string& title,
             std::function<std::string(int)> setting) {
    const Draw draw = g3d::draw(scene);
    addRoot(comp.roots, from, to - from)->fn = [draw, from, title, setting](const Ctx& c, int t) {
        draw(c, from + t);
        caption(c, from + t, from, title, setting(from + t));
    };
}
void closing(Comp& comp, int from, const std::string& a, const std::string& b) {
    addRoot(comp.roots, from, comp.duration - from)->fn = [a, b](const Ctx& c, int t) { endCard(c, t, a, b); };
}
void sound(Comp& comp, const std::string& file) {
    media::AudioOptions music;
    music.volume = 0.5f;
    media::audio(addRoot(comp.roots, 0, comp.duration), file, music);
}

Comp reel(const char* name, int duration, std::vector<double> cuts, std::vector<double> plucks, std::function<void(Comp&)> build) {
    Comp c;
    c.name = name;
    c.duration = duration;
    c.background = NIGHT;
    const std::string wav = std::string(OUT) + "/" + name + ".wav";
    c.assets = [wav, cuts, plucks, duration](const Comp&, const Json&) {
        score(wav, cuts, duration / 30.0, plucks);
        writeMaps();
    };
    c.build = [build, wav](Comp& comp, const Json&) {
        comp.roots.clear();
        build(comp);
        if (std::filesystem::exists(wav)) sound(comp, wav);
    };
    return c;
}

} // namespace

void registerComps(Registry& comps) {
    comps.push_back(reel("cinematic-light-demo", 690, { 0, 5, 10, 15, 20 }, { 5, 10, 15 }, [](Comp& comp) {
        const ScenePtr s = lightScene();
        chapter(comp, 0, 150, s, "Classic clips at white", [](int) { return std::string("quality = Classic"); });
        chapter(comp, 150, 300, s, "Cinematic keeps what is above white", [s](int) {
            // Rounded first, so a value just under zero does not print as -0.0.
            return num("quality = Cinematic   exposure = %+.1f", std::round(s->exposure * 10) / 10.0 + 0.0);
        });
        chapter(comp, 300, 450, s, "Bloom comes from that excess", [s](int) { return num("bloom = %.2f", s->bloom); });
        chapter(comp, 450, 600, s, "Out of focus, it stays bright", [](int t) {
            return num("camera.dof.aperture = %.2f", 1.2 * ramp(t, 495, 555));
        });
        closing(comp, 600, "scene->quality = Quality::Cinematic", "exposure   bloom   camera.dof");
    }));

    comps.push_back(reel("materials-demo", 690, { 0, 5, 10, 15, 20 }, { 5, 17.5 }, [](Comp& comp) {
        const ScenePtr s = rampScene();
        chapter(comp, 0, 150, s, "Ten spheres, rougher to the right", [](int) { return std::string("quality = Classic"); });
        chapter(comp, 150, 300, s, "The sky, at every roughness", [](int) { return std::string("quality = Cinematic"); });
        chapter(comp, 300, 450, s, "Turn the sky", [s](int) { return num("environmentRotation = %.0f", s->environmentRotation); });
        const Draw off = g3d::draw(mapScene(false)), on = g3d::draw(mapScene(true));
        addRoot(comp.roots, 450, 150)->fn = [off, on](const Ctx& c, int t) {
            (t < 75 ? off : on)(c, t);
            caption(c, 450 + t, 450, "Maps add shade and glow",
                    t < 75 ? "occlusionMap, emissiveMap: none" : "occlusionMap, emissiveMap: set");
        };
        closing(comp, 600, "Material: roughness, metalness", "occlusionMap   emissiveMap   emissiveStrength");
    }));

    comps.push_back(reel("grounding-demo", 720, { 0, 5, 11, 16, 21 }, { 8, 13.5 }, [](Comp& comp) {
        const ScenePtr contact = contactScene(), soft = softScene(), row = rowScene(), mirror = mirrorScene();
        chapter(comp, 0, 150, contact, "Shade where things meet", [contact](int) {
            return num("ambientOcclusion = %.2f", contact->ambientOcclusion);
        });
        chapter(comp, 150, 330, soft, "Shadows soften with height", [soft](int) {
            return num("shadowSoftness = %.0f degrees", soft->shadowSoftness);
        });
        chapter(comp, 330, 480, row, "Shadows far from the camera", [](int t) {
            return std::string(t < 405 ? "cascades = 0 (one map, 7 units)" : "cascades = 4 (out to 70 units)");
        });
        chapter(comp, 480, 630, mirror, "The floor mirrors what stands on it", [mirror](int) {
            return num("screenReflections = %.2f", mirror->screenReflections);
        });
        closing(comp, 630, "ambientOcclusion   shadowSoftness", "shadowCascades   screenReflections");
    }));
}
