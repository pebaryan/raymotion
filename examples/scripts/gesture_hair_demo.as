// Gesture and hair demo -- A puppet gestures along with a voice-over beside the track that drives it, then eight hair styles trail their heads in 2D and four in 3D.
// Category: Characters

// docs/gesture-hair-demo-brief.md. Utility reel for rig talking gestures and swept-volume hair.
// The gesture names and times on screen are read from rig::gestures with the same words and seed as the clip.
// Run from the repository folder: the voice-over and the words file are read by path.

string WORDS() { return "assets/vo/parallella/words.snapped.json"; }
string CLIP1() { return "01-hook.wav"; }
string CLIP2() { return "02-machine.wav"; }
uint SEED() { return 4; }

float smooth(float a, float b, float x) {
    float t = (x - a) / (b - a);
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return t * t * (3.0f - 2.0f * t);
}
string num(double v) { return formatFloat(v, "", 0, 3); }

void configure(Composition &inout c) {
    c.name = "gesture-hair-demo";
    c.w = 1920; c.h = 1080; c.fps = 30; c.duration = 870;
    c.background = 0x11131b;
    scene(0, c.duration, "draw");
    media::audio(30, 100, "assets/vo/parallella/01-hook.wav", 0, 0, 1, false, 1.0f);
    media::audio(150, 220, "assets/vo/parallella/02-machine.wav", 0, 0, 1, false, 1.0f);
    synth::enable();
    synth::gain(0.6);
    synth::note(13.0, 8.0, 130.81, 0.24, false); synth::note(13.0, 8.0, 196.0, 0.17, false); synth::note(13.0, 8.0, 329.63, 0.10, false);
    synth::note(21.0, 5.0, 146.83, 0.24, false); synth::note(21.0, 5.0, 220.0, 0.17, false); synth::note(21.0, 5.0, 369.99, 0.10, false);
    synth::note(26.0, 3.0, 130.81, 0.28, false); synth::note(26.0, 3.0, 261.63, 0.18, false); synth::note(26.0, 3.0, 392.0, 0.12, false);
}

string wordsRef(string clip, double offset) {
    return "{\"file\":\"" + WORDS() + "\",\"clip\":\"" + clip + "\",\"offset\":" + num(offset) + "}";
}
string look(string hair, string colour) {
    return "\"preset\":\"toon\",\"finish\":\"toon\",\"hair\":\"" + hair + "\",\"skin\":\"#e7b08d\",\"hairColor\":\"" + colour
         + "\",\"top\":\"#8d3458\",\"bottom\":\"#252d50\",\"accent\":\"#f0ad52\",\"softness\":0.65,\"eyeSize\":1.15,\"eyeSpacing\":1.1";
}
string speaker() {
    string words = "[" + wordsRef(CLIP1(), 1.0) + "," + wordsRef(CLIP2(), 5.0) + "]";
    return "{" + look("hair.curtain", "#7a4630") + ",\"speechWords\":" + words
         + ",\"clips\":[{\"name\":\"talk\",\"from\":0,\"seed\":" + SEED() + ",\"words\":" + words + "}]"
         + ",\"view\":{\"originX\":470,\"originY\":1400,\"scale\":730,\"yaw\":0,\"outline\":3}}";
}
string hold(float x, float y, double from) {
    return ",{\"name\":\"hold\",\"joints\":{\"head\":[" + num(x) + "," + num(y) + ",0]},\"from\":" + num(from) + ",\"fade\":0.22}";
}
// a head that idles, whips one way, the other, nods, and settles
string shaker(double start) {
    return "\"clips\":[{\"name\":\"idle\",\"from\":0}" + hold(0, 52, start) + hold(0, -52, start + 0.7) + hold(0, 0, start + 1.4)
         + hold(24, 0, start + 2.1) + hold(-12, 0, start + 2.6) + hold(0, 0, start + 3.1) + "]";
}

void title(string head, string key, float a) {
    if (a <= 0.0f) return;
    draw::text(head, 64, 66, 52, 0xf2f4ff, a, 0.0f, 0.5f, draw::FONT_UI_BOLD);
    draw::text(key, 64, 126, 30, 0xffd27a, a, 0.0f, 0.5f, draw::FONT_MONO);
}

void talk(float s) {
    rig::draw(speaker(), s, 0, 0, 940, 1080);
    title("Hands follow the words", "{\"name\": \"talk\", \"words\": ...}", smooth(0.2f, 0.5f, s));
    // the spoken line, the word being said lit
    array<string> w; array<double> from, to;
    rig::words(WORDS(), s < 4.6f ? CLIP1() : CLIP2(), s < 4.6f ? 1.0 : 5.0, w, from, to);
    float x = 990, y = 250;
    for (uint i = 0; i < w.length(); ++i) {
        float wide = float(w[i].length()) * 19.0f + 18.0f;
        if (x + wide > 1860) { x = 990; y += 58; }
        bool on = double(s) >= from[i] && double(s) < to[i];
        draw::text(w[i], x, y, 34, on ? 0xffd27a : 0x8e98ab, 1.0f, 0.0f, 0.5f, draw::FONT_MONO);
        x += wide;
    }
    // the gestures chosen for both lines, each appearing as it starts
    array<double> at; array<string> names;
    int row = 0;
    for (int c = 0; c < 2; ++c) {
        rig::gestures(WORDS(), c == 0 ? CLIP1() : CLIP2(), c == 0 ? 1.0 : 5.0, SEED(), at, names);
        for (uint i = 0; i < at.length(); ++i, ++row) {
            float t0 = float(at[i]);
            float a = smooth(t0, t0 + 0.25f, s);
            if (a <= 0.0f) continue;
            float next = i + 1 < at.length() ? float(at[i + 1]) : (c == 0 ? 4.6f : 12.6f);
            bool on = s >= t0 && s < next;
            float ry = 480.0f + float(row) * 72.0f;
            draw::roundRect(990, ry, 870, 60, 12, on ? 0x1f4b4b : 0x202632, a);
            draw::text(formatFloat(t0 < 0.0f ? 0.0f : t0, "", 0, 1) + " s", 1020, ry + 30, 26, 0x8e98ab, a, 0.0f, 0.5f, draw::FONT_MONO);
            draw::text(names[i], 1180, ry + 30, 32, on ? 0x3ad6c5 : 0xf2f4ff, a, 0.0f, 0.5f, draw::FONT_UI_BOLD);
        }
    }
}

array<string> STYLES() { return {"hair.curtain", "hair.chunk", "hair.swoosh", "hair.crown", "hair.mane", "hair.braid", "hair.ringlets", "hair.loops"}; }
array<string> TINTS() { return {"#7a4630", "#b2562d", "#d9ab5c", "#2a8c92", "#8a3f66", "#4a6fb0", "#b9bec8", "#5b3f8c"}; }

void hair(float s) {
    array<string> st = STYLES(); array<string> tint = TINTS();
    float yaw = 40.0f * sin(3.14159f * smooth(17.6f, 20.6f, s)) + 180.0f * (smooth(19.0f, 19.7f, s) - smooth(20.2f, 20.9f, s));
    for (int row = 0; row < 2; ++row) {
        float top = row == 0 ? 170.0f : 600.0f;
        for (int i = row * 4; i < row * 4 + 4; ++i) {
            float appear = smooth(13.0f + 0.1f * float(i), 13.3f + 0.1f * float(i), s);
            if (appear <= 0.0f) continue;
            float x = 40.0f + float(i % 4) * 470.0f;
            string json = "{" + look(st[i], tint[i]) + "," + shaker(14.6) + ",\"view\":{\"originX\":215,\"originY\":700,\"scale\":440,\"yaw\":"
                        + num(yaw) + ",\"outline\":2.5,\"shadow\":\"#00000000\"}}";
            rig::draw(json, s, x, top, 430, 420);
        }
        float cut = row == 0 ? 560.0f : 990.0f;
        draw::rect(0, cut, 1920, 1080.0f - cut, 0x11131b);      // only the busts show
        for (int i = row * 4; i < row * 4 + 4; ++i)
            draw::text("\"" + st[i] + "\"", 40.0f + float(i % 4) * 470.0f + 215.0f, cut + 22.0f, 24, 0xffd27a,
                       smooth(13.3f + 0.1f * float(i), 13.6f + 0.1f * float(i), s), 0.5f, 0.5f, draw::FONT_MONO);
    }
    title("Hair with volume, trailing the head", "one key per style", 1.0f);
}

void solid(int frame, float s) {
    g3d::Scene3D@ world = g3d::scene();
    float a = -0.5f + 3.6f * smooth(21.0f, 26.0f, s);
    world.camera(sin(a) * 4.6f, 1.55f, cos(a) * 4.6f, 0.0f, 0.98f, 0.0f, 0, 1, 0, 34);
    world.addDirectional(2.0f, 4, 3.0f, 0xfff0d8, 1.5f, true);
    world.addDirectional(-3.0f, 2.0f, -2.0f, 0xdfe8ff, 1.0f, false);
    world.addDirectional(0.0f, 2.0f, 4.0f, 0xffffff, 0.8f, false);
    world.lightShadow(0, 2.6f, 0.0025f);
    world.ambient(0.55f);
    Material3D@ floor = g3d::material();
    floor.configure("{\"color\":\"#2c3242\",\"roughness\":0.95}");
    Object3D@ slab = world.add(g3d::box(5.0f, 0.1f, 5.0f), floor);
    slab.position(0.0f, -0.052f, 0);
    array<string> st = {"hair.chunk", "hair.mane", "hair.ringlets", "hair.loops"};
    array<string> tint = {"#d98b45", "#a94a7a", "#c9a15c", "#4a86c8"};
    for (uint i = 0; i < st.length(); ++i) {
        float turn = 1.5708f * float(i) + 0.7854f;
        Object3D@ o = world.addCharacter("{" + look(st[i], tint[i]) + "," + shaker(22.0 + 0.12 * double(i)) + "}", 30);
        o.position(sin(turn) * 0.85f, 0.0f, cos(turn) * 0.85f);
        o.rotation(0, turn * 57.2958f, 0);
    }
    world.render(frame, 0, 0, 1920, 1080);
    title("The same parts in 3D", "world.addCharacter(...)", smooth(21.2f, 21.5f, s));
}

void draw(int frame) {
    float s = float(frame) / 30.0f;
    if (s < 13.0f) talk(s);
    else if (s < 21.0f) hair(s);
    else {
        solid(frame, s);
        float e = smooth(26.0f, 26.3f, s);
        if (e > 0.0f) {
            draw::rect(0, 0, 1920, 1080, 0x0c1016, 0.9f * e);
            draw::text("GESTURES FROM WORDS. HAIR WITH VOLUME.", 960, 360, 56, 0xf2f4ff, e, 0.5f, 0.5f, draw::FONT_UI_BOLD);
            draw::text("\"clips\": [{\"name\": \"talk\", \"words\": ...}]", 960, 500, 34, 0xffd27a, smooth(26.2f, 26.5f, s), 0.5f, 0.5f, draw::FONT_MONO);
            draw::text("\"hair\": \"hair.mane\"", 960, 570, 34, 0xffd27a, smooth(26.8f, 27.1f, s), 0.5f, 0.5f, draw::FONT_MONO);
            draw::text("raymotion", 960, 720, 40, 0x3ad6c5, smooth(27.4f, 27.7f, s), 0.5f, 0.5f, draw::FONT_UI_BOLD);
        }
    }
}
