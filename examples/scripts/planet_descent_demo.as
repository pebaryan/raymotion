// Planet descent demo -- The 0.16 release reel: one call flies from orbit to a street in Vienna while a readout and a log-altitude ruler show the scale and the data layer in use.
// Category: 3D

// docs/planet-descent-demo-brief.md. Utility reel for planetSpaceToStreet: no voice, a procedural pad, the flight's own wind.
// Every number on screen is read from the flight at draw time (planetAltitude, planetResolution, planetLayer); none is typed in.
// Run from the repository folder: the DEM and the city are read by path.

int W() { return 1920; }
int H() { return 1080; }
int FLIGHT_FRAMES() { return 840; }           // 28 s: the flight; the street then holds to the end card
double FLIGHT_SECONDS() { return 28.0; }

float smooth(float a, float b, float x) {
    float t = (x - a) / (b - a);
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return t * t * (3.0f - 2.0f * t);
}

// A card: the frame it is on screen from and to (the visual start leads the change it names), and its text.
void card(int i, int &out from, int &out to, string &out title, string &out note, string &out call) {
    if (i == 0) { from = 51; to = 168; title = "Orbit"; note = "from orbit: the whole disc, the terminator, one camera"; call = "planetSpaceToStreet(\"Vienna\", u)"; }
    else if (i == 1) { from = 177; to = 378; title = "Region"; note = "rivers and borders drawn from data; names fade in by scale"; call = "planetLines · planetLabels"; }
    else if (i == 2) { from = 387; to = 588; title = "Ground"; note = "terrain, then OpenStreetMap tiles, take over from the map data with no cut"; call = "planetDem · planetTiles"; }
    else { from = 597; to = 828; title = "City"; note = "buildings extruded from OpenStreetMap, street names follow the road"; call = "planetCity · planetLabels"; }
}

string altitudeText(double m) {
    if (m >= 1000000.0) return formatFloat(m / 1000.0, "", 0, 0) + " km";
    if (m >= 1000.0) return formatFloat(m / 1000.0, "", 0, 1) + " km";
    if (m >= 10.0) return formatFloat(m, "", 0, 0) + " m";
    return formatFloat(m, "", 0, 1) + " m";
}

string resolutionText(double mPerPx) {
    if (mPerPx >= 1000.0) return formatFloat(mPerPx / 1000.0, "", 0, 1) + " km / px";
    if (mPerPx >= 10.0) return formatFloat(mPerPx, "", 0, 0) + " m / px";
    if (mPerPx >= 1.0) return formatFloat(mPerPx, "", 0, 1) + " m / px";
    return formatFloat(mPerPx * 1000.0, "", 0, 0) + " mm / px";
}

string decadeLabel(int d) {
    if (d == 0) return "1 m";
    if (d == 1) return "10 m";
    if (d == 2) return "100 m";
    if (d == 3) return "1 km";
    if (d == 4) return "10 km";
    if (d == 5) return "100 km";
    if (d == 6) return "1 000 km";
    return "10 000 km";
}


void configure(Composition &inout c) {
    c.name = "planet-descent-demo";
    c.w = 1920; c.h = 1080; c.fps = 30; c.duration = 1080;
    c.background = 0x000000;
    scene(0, c.duration, "draw");
    media::audio(0, c.duration, "out/script-assets/planet-descent-demo-wind.wav", 0, 0, 1, false, 0.35f);
    // The pad: one chord per chapter, a step up each time, resolving on the end card (frames / 30 = seconds).
    synth::enable();
    synth::gain(0.8);                      // the score is normalised to -1.4 dBFS; 0.8 puts its peak near -3.4 dBFS (the brief asks for -3 or below)
    // orbit 0-6 s: A minor, open
    synth::note(0.8, 5.6, 110.0, 0.30, false); synth::note(0.8, 5.6, 164.81, 0.20, false); synth::note(0.8, 5.6, 220.0, 0.16, false);
    // region 6-13 s: C major
    synth::note(6.0, 7.0, 130.81, 0.30, false); synth::note(6.0, 7.0, 196.0, 0.20, false); synth::note(6.0, 7.0, 261.63, 0.16, false);
    // cloud 13-20 s: D minor, quieter under the wind
    synth::note(13.0, 7.0, 146.83, 0.22, false); synth::note(13.0, 7.0, 220.0, 0.15, false); synth::note(13.0, 7.0, 293.66, 0.12, false);
    // city 20-28 s: F major, fuller as the wind falls
    synth::note(20.0, 8.2, 174.61, 0.30, false); synth::note(20.0, 8.2, 261.63, 0.22, false); synth::note(20.0, 8.2, 349.23, 0.16, false);
    // the landing: a bell at 28 s, then the resolving chord to the end
    synth::note(28.0, 2.5, 880.0, 0.30, true); synth::note(28.0, 2.5, 1318.5, 0.14, true);
    synth::note(28.2, 7.8, 130.81, 0.30, false); synth::note(28.2, 7.8, 196.0, 0.22, false); synth::note(28.2, 7.8, 261.63, 0.18, false); synth::note(28.2, 7.8, 329.63, 0.12, false);
    // a low swell at the cloud deck
    synth::note(12.6, 1.6, 55.0, 0.30, false);
}

void assets() {
    assets::spaceToStreetWind("out/script-assets/planet-descent-demo-wind.wav", "Vienna", FLIGHT_SECONDS());
}

// One card, fading in and out over 0.3 s, bottom-left.
void drawCard(int frame) {
    for (int i = 0; i < 4; ++i) {
        int from, to; string title, note, call;
        card(i, from, to, title, note, call);
        float a = smooth(float(from), float(from + 9), float(frame)) * (1.0f - smooth(float(to - 9), float(to), float(frame)));
        if (a <= 0.0f) continue;
        draw::roundRect(64, 760, 900, 256, 14, 0x0c1016, 0.86f * a);
        draw::text(title, 96, 790, 60, 0xf2f4ff, a, 0, 0, draw::FONT_UI_BOLD);
        draw::text(note, 96, 872, 28, 0xb4bfcc, a);
        draw::text(call, 96, 950, 26, 0xffd27a, a, 0, 0, draw::FONT_MONO);
    }
}

// The readout (top-right) and the log-altitude ruler under it. Every value is read from the flight at draw time.
void drawReadout(g3d::Scene3D@ world, int frame) {
    float a = smooth(24.0f, 33.0f, float(frame));
    if (a <= 0.0f) return;
    double alt = world.planetAltitude();
    double res = world.planetResolution(H());
    string layer = world.planetLayer(H());
    draw::roundRect(1476, 64, 380, 214, 14, 0x0c1016, 0.94f * a);
    draw::text("ALTITUDE", 1504, 86, 22, 0xb4bfcc, a);
    draw::text(altitudeText(alt), 1504, 112, 52, 0x3ad6c5, a, 0, 0, draw::FONT_UI_BOLD);
    draw::text("GROUND", 1504, 176, 22, 0xb4bfcc, a);
    draw::text(resolutionText(res), 1504, 200, 36, 0x3ad6c5, a, 0, 0, draw::FONT_UI_BOLD);
    draw::text(layer, 1504, 246, 22, 0xf2f4ff, a);

    // The ruler: one tick per decade of altitude, the amber marker fixed. The ticks pass at an even rate because the flight's zoom is even on a log scale.
    draw::roundRect(1660, 290, 200, 670, 14, 0x0c1016, 0.72f * a);
    double L = log10(alt < 1.0 ? 1.0 : alt);
    float x = 1790.0f, my = 640.0f, per = 78.0f;
    draw::line(x, 330, x, 950, 2, 0xb4bfcc, 0.5f * a);
    for (int d = 0; d <= 7; ++d) {
        float y = my + float(L - double(d)) * per;
        float e = smooth(330.0f, 400.0f, y) * (1.0f - smooth(880.0f, 950.0f, y));
        if (e <= 0.0f) continue;
        draw::line(x - 14, y, x, y, 3, 0xf2f4ff, a * e);
        draw::text(decadeLabel(d), x - 24, y, 22, 0xb4bfcc, a * e, 1.0f, 0.5f);
    }
    draw::line(x - 34, my, x + 10, my, 4, 0xffd27a, a);
    draw::text("log altitude", x + 30, 300, 20, 0xb4bfcc, a, 1.0f, 0.5f);
}

void drawEndCard(int frame) {
    float s = smooth(945.0f, 957.0f, float(frame));
    if (s <= 0.0f) return;
    draw::rect(0, 0, 1920, 1080, 0x0c1016, 0.86f * s);
    draw::text("ONE CALL. SEVEN ORDERS OF MAGNITUDE.", 960, 380, 64, 0xf2f4ff, s, 0.5f, 0.5f, draw::FONT_UI_BOLD);
    float l = smooth(969.0f, 978.0f, float(frame));
    draw::text("world.planetSpaceToStreet(\"Vienna\", u, 28);", 960, 500, 34, 0xffd27a, l, 0.5f, 0.5f, draw::FONT_MONO);
    float n = smooth(979.0f, 988.0f, float(frame));
    draw::text("buildings: (c) OpenStreetMap contributors; coast, rivers, borders: Natural Earth. The suburb ring and the clouds are procedural.", 960, 580, 22, 0xb4bfcc, n, 0.5f, 0.5f);
    float g = smooth(999.0f, 1008.0f, float(frame));
    icons::logo(960, 700, 96, double(frame - 999), g);
    float r = smooth(1011.0f, 1020.0f, float(frame));
    draw::text("github.com/pebaryan/raymotion", 960, 800, 26, 0xb4bfcc, r, 0.5f, 0.5f);
}

void draw(int frame) {
    g3d::Scene3D@ world = g3d::scene();
    int f = frame < FLIGHT_FRAMES() ? frame : FLIGHT_FRAMES() - 1;
    double u = double(f) / double(FLIGHT_FRAMES() - 1);
    world.planetSpaceToStreet("Vienna", u, FLIGHT_SECONDS(), 0, 0, -1000, 14, 100);
    world.render(frame, 0, 0, W(), H());
    drawReadout(world, frame);
    drawCard(frame);
    drawEndCard(frame);
}
