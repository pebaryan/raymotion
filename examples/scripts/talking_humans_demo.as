// Talking humans demo -- Four city-scale roles say one voice-over, then the camera pushes into one face and pulls back to street scale.
// Category: Characters

// docs/talking-humans-demo-brief.md. Utility reel for the speechWords key on a human prefab.
// Run from the repository folder: the voice-over and the words file are read by path.

string WORDS() { return "assets/vo/parallella/words.snapped.json"; }

float smooth(float a, float b, float x) {
    float t = (x - a) / (b - a);
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return t * t * (3.0f - 2.0f * t);
}
float mix(float a, float b, float t) { return a + (b - a) * t; }

void configure(Composition &inout c) {
    c.name = "talking-humans-demo";
    c.w = 1920; c.h = 1080; c.fps = 30; c.duration = 390;
    c.background = 0x20242c;
    scene(0, c.duration, "draw");
    media::audio(30, 100, "assets/vo/parallella/01-hook.wav", 0, 0, 1, false, 1.0f);
    media::audio(160, 216, "assets/vo/parallella/02-machine.wav", 0, 0, 1, false, 1.0f);
}

string speech(int seed) {
    return "\"speechWords\":[{\"file\":\"" + WORDS() + "\",\"clip\":\"01-hook.wav\",\"offset\":1.0},"
         + "{\"file\":\"" + WORDS() + "\",\"clip\":\"02-machine.wav\",\"offset\":5.333}],\"faceSeed\":" + formatInt(seed) + ",";
}

string person(string kind, float x, int seed) {
    return "{\"prefab\":{\"type\":\"human\",\"kind\":\"" + kind + "\"," + speech(seed) + "\"face\":true},\"position\":[" + formatFloat(x, "", 0, 3) + ",0,0],\"rotation\":[0,0,0]}";
}

string names(int i) {
    if (i == 0) return "TEACHER";
    if (i == 1) return "STUDENT";
    if (i == 2) return "CONSTRUCTION WORKER";
    return "HEALTHCARE WORKER";
}

void draw(int frame) {
    float f = float(frame);
    float push = smooth(150.0f, 175.0f, f) - smooth(295.0f, 330.0f, f);   // 0 line-up, 1 close-up
    float far = smooth(300.0f, 340.0f, f);
    // line-up framing, close-up on the student at x=-0.325, street scale
    float cx = mix(0.0f, -0.325f, push);
    float cy = mix(1.5f, 1.68f, push);
    float cz = mix(3.4f, 0.75f, push);
    float ty = mix(1.45f, 1.64f, push);
    cz = mix(cz, 14.0f, far);
    cy = mix(cy, 1.7f, far);
    cx = mix(cx, 0.0f, far);
    ty = mix(ty, 1.5f, far);
    string cam = "{\"position\":[" + formatFloat(cx, "", 0, 3) + "," + formatFloat(cy, "", 0, 3) + "," + formatFloat(cz, "", 0, 3)
               + "],\"target\":[" + formatFloat(cx, "", 0, 3) + "," + formatFloat(ty, "", 0, 3) + ",0],\"fov\":30}";
    string objs = person("human-teacher", -0.975f, 3) + "," + person("human-student", -0.325f, 7) + ","
                + person("human-construction-worker", 0.325f, 11) + "," + person("human-healthcare-worker", 0.975f, 19);
    string sc = "{\"fps\":30,\"camera\":" + cam + ",\"ambient\":0.8,\"lights\":[{\"type\":\"directional\",\"position\":[-2,4,3],\"intensity\":1.6}],\"objects\":[" + objs + "]}";
    g3d::draw(sc, frame, 0, 0, 1920, 1080);

    float k = smooth(0.0f, 9.0f, f) * (1.0f - smooth(140.0f, 150.0f, f));
    if (k > 0.0f) draw::text("FOUR ROLES, ONE VOICE", 64, 56, 28, 0xf2f4ff, k, 0.0f, 0.5f, draw::FONT_UI_BOLD);
    float lab = smooth(24.0f, 33.0f, f) * (1.0f - smooth(140.0f, 150.0f, f));
    if (lab > 0.0f) {
        // x positions from the projection: the line-up spans the frame evenly
        for (int i = 0; i < 4; ++i) draw::text(names(i), 960.0f + (float(i) - 1.5f) * 0.65f / 2.86f * 1920.0f, 1000, 20, 0xb4bfcc, lab, 0.5f, 0.5f);
    }
    float e = smooth(325.0f, 334.0f, f);
    if (e > 0.0f) {
        draw::text("THE SAME KEY ON ANY HUMAN PREFAB: \"speechWords\"", 960, 960, 30, 0xffd27a, e, 0.5f, 0.5f, draw::FONT_MONO);
        draw::text("shapes come from spelling, not from the audio", 960, 1010, 22, 0xb4bfcc, e, 0.5f, 0.5f);
    }
}
