// Paper world demo -- One material from a tabletop stage to a planet: a pop-up stage, hills of stacked card, a folded-paper town, then a wood and a planet switched to paper.
// Category: 3D

// docs/paper-world-demo-brief.md. Utility reel: no voice, a procedural pad. Every gauge shows the value
// handed to the engine call on that frame. The planet's relief is procedural (illustrative).

int W() { return 1920; }
int H() { return 1080; }

float smooth(float a, float b, float x) {
    float t = (x - a) / (b - a);
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return t * t * (3.0f - 2.0f * t);
}
// Fades in over 0.3 s from `from`, out over 0.3 s to `to` (seconds).
float vis(float s, float from, float to) { return smooth(from, from + 0.3f, s) * (1.0f - smooth(to - 0.3f, to, s)); }

void configure(Composition &inout c) {
    c.name = "paper-world-demo";
    c.w = 1920; c.h = 1080; c.fps = 30; c.duration = 1020;
    c.background = 0x0c1016;
    scene(0, c.duration, "draw");
    synth::enable();
    synth::gain(0.7);
    // one chord per chapter, a step up each time, home on the end card
    synth::note(0.0, 6.0, 110.0, 0.28, false); synth::note(0.0, 6.0, 164.81, 0.19, false); synth::note(0.0, 6.0, 220.0, 0.15, false);
    synth::note(6.0, 6.0, 130.81, 0.28, false); synth::note(6.0, 6.0, 196.0, 0.19, false); synth::note(6.0, 6.0, 261.63, 0.15, false);
    synth::note(12.0, 6.0, 146.83, 0.28, false); synth::note(12.0, 6.0, 220.0, 0.19, false); synth::note(12.0, 6.0, 293.66, 0.15, false);
    synth::note(18.0, 7.0, 174.61, 0.28, false); synth::note(18.0, 7.0, 261.63, 0.19, false); synth::note(18.0, 7.0, 349.23, 0.15, false);
    synth::note(25.0, 5.0, 196.0, 0.28, false); synth::note(25.0, 5.0, 293.66, 0.19, false); synth::note(25.0, 5.0, 392.0, 0.15, false);
    synth::note(30.0, 4.0, 130.81, 0.30, false); synth::note(30.0, 4.0, 196.0, 0.22, false); synth::note(30.0, 4.0, 261.63, 0.18, false); synth::note(30.0, 4.0, 329.63, 0.12, false);
    // bells: the stage is open, the two switches
    synth::note(5.5, 1.5, 880.0, 0.22, true);
    synth::note(21.0, 2.0, 880.0, 0.26, true); synth::note(21.0, 2.0, 1318.5, 0.12, true);
    synth::note(26.5, 2.0, 987.77, 0.26, true); synth::note(26.5, 2.0, 1479.98, 0.12, true);
    // a tick for each new sheet on the hills (frame 219, then every 18)
    for (int i = 0; i < 6; ++i) synth::note(7.3 + 0.6 * i, 0.12, 620.0 + 60.0 * i, 0.16, true);
}

// ---------------------------------------------------------------- chapters (s = seconds on the film's clock)
void stage(int frame, float s) {
    draw::rect(0, 0, 1920, 1080, 0x2a2f3a);
    g3d::Scene3D@ world = g3d::scene();
    float open = 0.12f + 0.88f * smooth(0.0f, 5.5f, s);
    float a = -0.3f + 0.55f * smooth(0.0f, 6.0f, s);
    world.camera(sin(a) * 2.05f, 0.7f, cos(a) * 2.05f, 0.0f, 0.13f, 0.0f, 0, 1, 0, 40);
    world.addDirectional(1.2f, 4, 2.5f, 0xfff0d8, 0.8f, true);
    world.addDirectional(-3.0f, 2.0f, 2.5f, 0xfff2e0, 0.9f, false);
    world.lightConfig(0, 0, 1.2f, 4, 2.5f, 0, 0, 0, 0xfff0d8, 0.9f, 0, 0, 0, true, 2.4f, 0.0015f);
    Material3D@ table = g3d::material();
    table.configure("{\"color\":\"#4a4036\",\"roughness\":0.9}");
    Object3D@ slab = world.add(g3d::box(3.0f, 0.2f, 2.4f), table);
    slab.position(0.0f, -0.1004f, 0);
    world.addPaperDiorama(1.2f, 0.8f, open, 0);
    world.render(frame, 0, 0, W(), H());
    gauge("STAGE OPEN", formatFloat(open * 100.0f, "", 0, 0) + " %", vis(s, 1.4f, 5.7f));
}

int sheetsAt(int frame) {
    int n = 2 + (frame < 219 ? 0 : (frame - 219) / 18 + 1);
    return n > 8 ? 8 : n;
}

void hills(int frame, float s) {
    draw::rect(0, 0, 1920, 1080, 0xa9cde4);
    g3d::Scene3D@ world = g3d::scene();
    float t = s - 6.0f;
    float a = -0.3f + 0.5f * t / 6.0f;
    world.camera(sin(a) * 2.7f, 1.3f, cos(a) * 2.7f, 0.0f, 0.06f, 0.0f, 0, 1, 0, 40);
    world.addDirectional(1.5f, 4, 2.5f, 0xfff0d8, 0.8f, true);
    world.addDirectional(-0.6f, 1.5f, 4, 0xdde8ff, 0.7f, false);
    world.lightConfig(0, 0, 1.5f, 4, 2.5f, 0, 0, 0, 0xfff0d8, 0.9f, 0, 0, 0, true, 3.2f, 0.0015f);
    int sheets = sheetsAt(frame);
    world.addPaperLandscape(2.0f, 1.4f, sheets, 0, sheets >= 8 ? 22 : 0);
    Object3D@ sun = world.addPaperSun(0.2f, t);
    sun.position(0.45f, 0.78f, -0.95f);
    for (int i = 0; i < 3; ++i) {
        Object3D@ cloud = world.addPaperCloud(0.42f - 0.08f * float(i), i);
        float drift = t * 0.05f + float(i) * 0.33f + 0.1f;
        cloud.position(-1.0f + 2.0f * (drift - floor(drift)), 0.74f + 0.05f * float(i), -0.9f + 0.05f * float(i));
    }
    Object3D@ sea = world.addPaperSea(2.6f, 0.06f, 5, t);
    sea.position(0.0f, 0.0f, 0.8f);
    world.render(frame, 0, 0, W(), H());
    gauge("SHEETS", "" + sheets, vis(s, 6.9f, 11.7f));
}

void town(int frame, float s) {
    draw::rect(0, 0, 1920, 1080, 0x8fb8d8);
    g3d::Scene3D@ world = g3d::scene();
    float t = s - 12.0f;
    float k = t / 6.0f;
    float a = -0.45f + 0.7f * k;
    float r = 2.05f - 0.3f * smooth(0.0f, 1.0f, k);
    world.camera(sin(a) * r, 1.2f - 0.3f * k, cos(a) * r - 0.1f, 0.0f, -0.06f, 0.1f, 0, 1, 0, 40);
    world.addDirectional(1.5f, 4, 2.0f, 0xfff0d8, 0.8f, true);
    world.addDirectional(-3.0f, 2.0f, 2.5f, 0xdfe8ff, 0.5f, false);
    world.lightConfig(0, 0, 1.5f, 4, 2.0f, 0, 0, 0, 0xfff0d8, 0.9f, 0, 0, 0, true, 2.4f, 0.0015f);
    Material3D@ table = g3d::material();
    table.configure("{\"color\":\"#6b5a48\",\"roughness\":0.9}");
    Object3D@ slab = world.add(g3d::box(4.0f, 0.2f, 3.2f), table);
    slab.position(0.0f, -0.1087f, 0);
    world.addPaperCity(1.6f, 1.2f, 0, t, 10);
    world.render(frame, 0, 0, W(), H());
}

string area() {
    return "{\"min\":[-160,-160],\"max\":[160,160],"
           "\"ground\":{\"hills\":{\"height\":10,\"scale\":70,\"seed\":3}},"
           "\"strips\":[{\"points\":[[-160,-40],[-60,-12],[0,-2],[50,14],[160,50]],\"width\":7}],"
           "\"clearings\":[[30,-34,18]],\"edge\":2,\"maxSlope\":32}";
}

void forest(int frame, float s) {
    bool paper = s >= 21.0f;
    float u = (s - 15.0f) / 12.0f;
    float ease = u * u * (3 - 2 * u);
    float x = -70 + 60 * ease, z = -16 + 10 * ease, y = 15 + 30 * ease * ease;
    string cam = "{\"position\":[" + x + "," + y + "," + z + "],\"target\":[" + (x + 40) + "," + (2 + 10 * ease) + "," + (z - 6 - 30 * ease) + "],\"fov\":55}";
    string land = area();
    string world = "{" + (paper ? "\"paperLook\":{}," : "") + "\"camera\":" + cam + ",\"ambient\":0.34,\"shadowMapSize\":4096,"
                   "\"sky\":{\"enabled\":true,\"zenith\":\"#4a6aa0\",\"horizon\":\"#e9cfa6\",\"ground\":\"#3a3324\","
                   "\"sunDirection\":[0.45,0.42,-0.78],\"sunColor\":\"#ffe6bc\",\"sunGlow\":0.7,\"show\":true},"
                   "\"fogMode\":\"exponential2\",\"fogDensity\":0.0045,\"fogFromSky\":true,"
                   "\"lights\":[{\"type\":\"directional\",\"position\":[30,28,-52],\"target\":[0,0,0],\"color\":\"#ffe6bc\","
                   "\"intensity\":2.3,\"castShadow\":true,\"shadowExtent\":70}],"
                   "\"objects\":["
                   "{\"geometry\":\"terrain\",\"area\":" + land + ",\"resX\":200,\"resZ\":200,"
                   "\"material\":{\"color\":\"#55602e\",\"roughness\":1}},"
                   "{\"grass\":{\"preset\":\"meadow\",\"area\":" + land + ",\"density\":300,\"seed\":7,\"windDirection\":[1,-0.3],"
                   "\"fadeEnd\":70,\"shadowDistance\":30}},"
                   "{\"forest\":{\"trees\":[\"oak\",\"birch\",{\"preset\":\"spruce\",\"seed\":4},\"pine\"],"
                   "\"scatter\":{\"area\":" + land + ",\"spacing\":9,\"clumping\":0.75,\"clumpScale\":45,"
                   "\"scaleMin\":0.75,\"scaleMax\":1.2,\"seed\":5},"
                   "\"reducedFrom\":35,\"impostorFrom\":90,\"blend\":8,\"windDirection\":[1,-0.3],\"gust\":0.5}}]}";
    g3d::draw(world, frame, 0, 0, W(), H());
    gauge("PAPER LOOK", paper ? "on" : "off", vis(s, 19.3f, 24.7f));
}

string readout(double d) {
    if (d >= 10000.0) return formatFloat(d / 1000.0, "", 0, 0) + " km";
    return formatFloat(d / 1000.0, "", 0, 1) + " km";
}

void planet(int frame, float s) {
    g3d::Scene3D@ world = g3d::scene();
    float u = 0.42f + 0.34f * ((s < 30.0f ? s : 30.0f) - 25.0f) / 5.0f;
    world.planetTerrain(1.0, true, 1);
    world.planetTiles(3.0, 17);
    double endLon = 24.01, endLat = 45.96;
    double valley = world.planetHeight(endLon, endLat);
    double p = smooth(0.0f, 0.78f, u);
    double lon = endLon + 0.6 * (1.0 - p);
    double lat = endLat - 1.1 * (1.0 - p);
    double ground = world.planetHeight(lon, lat);
    double altitude = valley + 2500.0 + 80000.0 * pow(1.0 - p, 2.4);
    if (altitude < ground + 1000.0) altitude = ground + 1000.0;
    double pitch = -30.0 + 28.0 * smooth(0.3f, 0.95f, u);
    world.planetCamera(lon, lat, altitude, 100.0 - 60.0 * (1.0 - p), pitch, 0.0, 55.0f);
    world.planetDepth(true);
    world.planetNearest(1.0);
    world.addDirectional(1, 1, 1, 0xffffff, 1.3f, true);
    world.planetSun(25.0, -13.0, 0);
    world.ambient(0.35f);
    world.planetAtmosphere(true, 1.0, 1.0, 1.0);
    world.planetStars(1.0, 1.0);
    bool paper = s >= 26.5f;
    if (paper) world.paperLook(3, 0.25f, true);
    world.render(frame, 0, 0, W(), H());
    float a = vis(s, 25.7f, 29.7f);
    gauge("PAPER LOOK", paper ? "on" : "off", a);
    if (a > 0.0f) {
        draw::roundRect(1476, 206, 380, 100, 14, 0x0c1016, 0.86f * a);
        draw::text("altitude " + readout(altitude), 1504, 220, 30, 0xf2f4ff, a);
        draw::text("procedural relief (illustrative)", 1504, 266, 22, 0xb4bfcc, a);
    }
}

// ---------------------------------------------------------------- the text layer
void gauge(const string &in label, const string &in value, float a) {
    if (a <= 0.0f) return;
    draw::roundRect(1476, 64, 380, 130, 14, 0x0c1016, 0.9f * a);
    draw::text(label, 1504, 86, 22, 0xb4bfcc, a);
    draw::text(value, 1504, 114, 52, 0x3ad6c5, a, 0, 0, draw::FONT_UI_BOLD);
}

void card(float a, const string &in title, const string &in note, const string &in call) {
    if (a <= 0.0f) return;
    draw::roundRect(64, 810, 900, 206, 14, 0x0c1016, 0.86f * a);
    draw::text(title, 96, 830, 60, 0xf2f4ff, a, 0, 0, draw::FONT_UI_BOLD);
    draw::text(note, 96, 910, 28, 0xb4bfcc, a);
    draw::text(call, 96, 962, 26, 0xffd27a, a, 0, 0, draw::FONT_MONO);
}

void endCard(float s) {
    float k = smooth(30.2f, 30.5f, s);
    if (k <= 0.0f) return;
    draw::rect(0, 0, 1920, 1080, 0x0c1016, 0.86f * k);
    draw::text("ONE MATERIAL. TABLE TO PLANET.", 960, 300, 72, 0xf2f4ff, k, 0.5f, 0.5f, draw::FONT_UI_BOLD);
    draw::text("addPaperDiorama · addPaperLandscape", 960, 440, 34, 0xffd27a, smooth(31.0f, 31.3f, s), 0.5f, 0.5f, draw::FONT_MONO);
    draw::text("addPaperCity", 960, 500, 34, 0xffd27a, smooth(31.4f, 31.7f, s), 0.5f, 0.5f, draw::FONT_MONO);
    draw::text("world.paperLook()", 960, 560, 34, 0xffd27a, smooth(31.8f, 32.1f, s), 0.5f, 0.5f, draw::FONT_MONO);
    float g = smooth(32.3f, 32.6f, s);
    icons::logo(960, 720, 96, double(s - 32.3f) * 30.0, g);
    draw::text("github.com/pebaryan/raymotion", 960, 830, 26, 0xb4bfcc, smooth(32.7f, 33.0f, s), 0.5f, 0.5f);
}

void draw(int frame) {
    float s = float(frame) / 30.0f;
    if (frame < 180) {
        stage(frame, s);
        card(vis(s, 0.4f, 5.7f), "A stage that opens", "walls and flats hinge up; every pose is solved from one value", "addPaperDiorama(width, depth, open)");
    } else if (frame < 360) {
        hills(frame, s);
        card(vis(s, 6.3f, 11.7f), "Hills cut from card", "one sheet for each height step, with a paper sun and sea", "addPaperLandscape(width, depth, sheets)");
    } else if (frame < 540) {
        town(frame, s);
        card(vis(s, 12.3f, 17.7f), "A town of folded paper", "each building is folded from one sheet; the dolls walk", "addPaperCity(width, depth, seed, seconds, people)");
    } else if (frame < 750) {
        forest(frame, s);
        card(vis(s, 18.3f, 24.7f), "Not paper? Make it paper", "grass, trees and sky are re-cut into flat layered shapes", "\"paperLook\": {}");
    } else {
        planet(frame, s);
        card(vis(s, 25.2f, 29.7f), "Up to a planet", "the ground is cut into contour sheets", "world.paperLook()");
        endCard(s);
    }
}
