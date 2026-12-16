// Talking face demo -- One voice-over on two identical puppets: the mouth spread evenly over the line against the mouth timed to each word, above the word track and the cue strips that drive them.
// Category: Characters

// docs/talking-face-demo-brief.md. Utility reel for rig::visemesWords / the speechWords descriptor.
// Every word and mouth cue on screen is read from assets/vo/parallella/words.snapped.json at draw time; none is typed in.
// Run from the repository folder: the voice-over and the words file are read by path.

int W() { return 1920; }
int H() { return 1080; }
string WORDS() { return "assets/vo/parallella/words.snapped.json"; }
string CLIP1() { return "01-hook.wav"; }
string CLIP2() { return "02-machine.wav"; }
string TEXT1() { return "A ninety-nine dollar board from twenty twelve wrote this."; }
string TEXT2() { return "It's a Parallella. One chip with sixteen cores, each holding thirty-two kilobytes. Half a megabyte in all."; }
double START1() { return 1.0; }               // line 1 starts at frame 30
double START2() { return 160.0 / 30.0; }      // line 2 starts at frame 160

float smooth(float a, float b, float x) {
    float t = (x - a) / (b - a);
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return t * t * (3.0f - 2.0f * t);
}

void configure(Composition &inout c) {
    c.name = "talking-face-demo";
    c.w = 1920; c.h = 1080; c.fps = 30; c.duration = 420;
    c.background = 0x11131b;
    scene(0, c.duration, "draw");
    media::audio(30, 100, "assets/vo/parallella/01-hook.wav", 0, 0, 1, false, 1.0f);
    media::audio(160, 216, "assets/vo/parallella/02-machine.wav", 0, 0, 1, false, 1.0f);
}

// The cue lists: the old way (letters spread over the whole line) and the new one (each word's letters over its own span).
void spreadCues(string clip, string text, double start, array<double> &inout times, array<string> &inout shapes) {
    array<string> w; array<double> s, e;
    rig::words(WORDS(), clip, start, w, s, e);
    array<double> t; array<string> sh;
    rig::visemes(text, s[0], e[e.length() - 1], t, sh);
    for (uint i = 0; i < t.length(); ++i) { times.insertLast(t[i]); shapes.insertLast(sh[i]); }
}
void timedCues(string clip, double start, array<double> &inout times, array<string> &inout shapes) {
    array<double> t; array<string> sh;
    rig::visemesWords(WORDS(), clip, start, t, sh);
    for (uint i = 0; i < t.length(); ++i) { times.insertLast(t[i]); shapes.insertLast(sh[i]); }
}

string characterJson(bool timed) {
    string speech;
    if (timed) {
        speech = "\"speechWords\":[{\"file\":\"" + WORDS() + "\",\"clip\":\"" + CLIP1() + "\",\"offset\":" + formatFloat(START1(), "", 0, 3) + "},"
               + "{\"file\":\"" + WORDS() + "\",\"clip\":\"" + CLIP2() + "\",\"offset\":" + formatFloat(START2(), "", 0, 3) + "}],";
    } else {
        array<string> w; array<double> s, e;
        rig::words(WORDS(), CLIP1(), START1(), w, s, e);
        double f1 = s[0], t1 = e[e.length() - 1];
        rig::words(WORDS(), CLIP2(), START2(), w, s, e);
        double f2 = s[0], t2 = e[e.length() - 1];
        speech = "\"speech\":[{\"from\":" + formatFloat(f1, "", 0, 3) + ",\"to\":" + formatFloat(t1, "", 0, 3) + ",\"text\":\"" + TEXT1() + "\"},"
               + "{\"from\":" + formatFloat(f2, "", 0, 3) + ",\"to\":" + formatFloat(t2, "", 0, 3) + ",\"text\":\"" + TEXT2() + "\"}],";
    }
    return "{\"preset\":\"toon\",\"hair\":\"hair.bun\",\"skin\":\"#e7b08d\",\"hairColor\":\"#282538\",\"top\":\"#8d3458\",\"bottom\":\"#252d50\",\"accent\":\"#f0ad52\",\"finish\":\"toon\",\"softness\":0.65,\"eyeSize\":1.15,\"eyeSpacing\":1.1,"
         + speech + "\"view\":{\"originX\":440,\"originY\":1150,\"scale\":760,\"yaw\":0,\"outline\":2.5}}";
}

uint shapeColor(string s) {
    if (s == "A") return 0x3ad6c5;
    if (s == "B") return 0x6aa8ff;
    if (s == "C") return 0x8fd18f;
    if (s == "D") return 0xffd27a;
    if (s == "E") return 0xf29e6b;
    if (s == "F") return 0xd98fd1;
    if (s == "G") return 0xe0e0a0;
    if (s == "H") return 0xa0b4ff;
    return 0x3a4658;
}

// Seconds on screen: the playhead sits a third of the way across a six second window.
float TRACK_X0() { return 64.0f; }
float TRACK_W() { return 1792.0f; }
float xOf(double t, double now) { return TRACK_X0() + float((t - now + 2.0) / 6.0) * TRACK_W(); }

void drawWordTrack(double now, float a) {
    float y = 706.0f;
    draw::roundRect(TRACK_X0(), y, TRACK_W(), 56, 10, 0x202632, a);
    array<string> w; array<double> s, e;
    for (int c = 0; c < 2; ++c) {
        rig::words(WORDS(), c == 0 ? CLIP1() : CLIP2(), c == 0 ? START1() : START2(), w, s, e);
        for (uint i = 0; i < w.length(); ++i) {
            float x0 = xOf(s[i], now), x1 = xOf(e[i], now);
            if (x1 < TRACK_X0() || x0 > TRACK_X0() + TRACK_W()) continue;
            bool whole = x0 >= TRACK_X0() && x1 <= TRACK_X0() + TRACK_W();
            if (x0 < TRACK_X0()) x0 = TRACK_X0();
            if (x1 > TRACK_X0() + TRACK_W()) x1 = TRACK_X0() + TRACK_W();
            bool on = now >= s[i] && now < e[i];
            draw::roundRect(x0 + 1, y + 6, x1 - x0 - 2, 44, 8, on ? 0xffd27a : 0x2c3646, a);
            if (whole && x1 - x0 > 46) draw::text(w[i], (x0 + x1) * 0.5f, y + 28, 24, on ? 0x11131b : 0xd8dee8, a, 0.5f, 0.5f);
        }
    }
}

void drawCueStrip(double now, float y, bool timed, float a) {
    draw::roundRect(TRACK_X0(), y, TRACK_W(), 56, 10, 0x202632, a);
    array<double> t; array<string> sh;
    if (timed) { timedCues(CLIP1(), START1(), t, sh); timedCues(CLIP2(), START2(), t, sh); }
    else { spreadCues(CLIP1(), TEXT1(), START1(), t, sh); spreadCues(CLIP2(), TEXT2(), START2(), t, sh); }
    for (uint i = 0; i < t.length(); ++i) {
        double end = i + 1 < t.length() ? t[i + 1] : t[i] + 0.2;
        float x0 = xOf(t[i], now), x1 = xOf(end, now);
        if (x1 < TRACK_X0() || x0 > TRACK_X0() + TRACK_W()) continue;
        if (x0 < TRACK_X0()) x0 = TRACK_X0();
        if (x1 > TRACK_X0() + TRACK_W()) x1 = TRACK_X0() + TRACK_W();
        if (sh[i] != "X") draw::roundRect(x0, y + 6, x1 - x0, 44, 6, shapeColor(sh[i]), a);
        else draw::roundRect(x0, y + 22, x1 - x0, 12, 6, shapeColor(sh[i]), a);
        if (sh[i] != "X" && x1 - x0 > 18) draw::text(sh[i], (x0 + x1) * 0.5f, y + 28, 22, 0x11131b, a, 0.5f, 0.5f);
    }
}

void drawPanel(bool timed, int frame, double now) {
    float x = timed ? 976.0f : 64.0f;
    draw::roundRect(x, 100, 880, 560, 14, 0x202632, 1.0f);
    rig::draw(characterJson(timed), now, x, 100, 880, 560);
    float la = smooth(120.0f, 129.0f, float(frame));
    if (la > 0.0f) {
        draw::text(timed ? "TIMED TO EACH WORD" : "SPREAD OVER THE LINE", x + 28, 126, 28, timed ? 0xffd27a : 0xb4bfcc, la, 0.0f, 0.5f, draw::FONT_UI_BOLD);
    }
}

void drawEndCard(int frame) {
    float s = smooth(390.0f, 399.0f, float(frame));
    if (s <= 0.0f) return;
    draw::rect(0, 0, 1920, 1080, 0x11131b, 0.9f * s);
    draw::text("GIVE THE FACE THE WORD TIMES", 960, 420, 56, 0xf2f4ff, s, 0.5f, 0.5f, draw::FONT_UI_BOLD);
    draw::text("\"speechWords\": {\"file\": \"words.json\", \"clip\": \"line.wav\", \"offset\": 1.0}", 960, 530, 30, 0xffd27a, s, 0.5f, 0.5f, draw::FONT_MONO);
    draw::text("letters to mouth shapes, spread over each word. an approximation from spelling, not from the audio.", 960, 600, 22, 0xb4bfcc, s, 0.5f, 0.5f);
}

void draw(int frame) {
    double now = double(frame) / 30.0;
    float k = smooth(0.0f, 9.0f, float(frame));
    draw::text("SAME VOICE, TWO FACES", 64, 40, 22, 0xb4bfcc, k);
    float p = smooth(9.0f, 18.0f, float(frame));
    drawPanel(false, frame, now);
    drawPanel(true, frame, now);
    draw::rect(0, 662, 1920, 418, 0x11131b, 1.0f);      // the puppets are drawn full length; only the bust is shown
    float tr = smooth(24.0f, 33.0f, float(frame));
    if (tr > 0.0f) {
        draw::text("WORDS", 64, 684, 18, 0xb4bfcc, tr);
        drawWordTrack(now, tr);
    }
    float st = smooth(33.0f, 42.0f, float(frame));
    if (st > 0.0f) {
        draw::text("MOUTH CUES, SPREAD", 64, 782, 18, 0xb4bfcc, st);
        drawCueStrip(now, 804.0f, false, st);
        draw::text("MOUTH CUES, TIMED", 64, 880, 18, 0xffd27a, st);
        drawCueStrip(now, 902.0f, true, st);
        // the playhead
        float px = xOf(now, now);
        draw::line(px, 688, px, 706, 3, 0xffd27a, st);
        draw::line(px, 762, px, 804, 3, 0xffd27a, st);
        draw::line(px, 860, px, 902, 3, 0xffd27a, st);
        draw::line(px, 958, px, 976, 3, 0xffd27a, st);
    }
    drawEndCard(frame);
}
