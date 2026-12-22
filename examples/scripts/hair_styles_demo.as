// Hair styles demo -- Six identical puppets that differ only in their hair part, turning, then recoloured, to show the polished rig hair.
// Category: Characters

// docs/hair-styles-demo-brief.md. Utility reel for the rig hair parts; silent.

float smooth(float a, float b, float x) {
    float t = (x - a) / (b - a);
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return t * t * (3.0f - 2.0f * t);
}

void configure(Composition &inout c) {
    c.name = "hair-styles-demo";
    c.w = 1920; c.h = 1080; c.fps = 30; c.duration = 360;
    c.background = 0x20242c;
    scene(0, c.duration, "draw");
}

array<string> STYLES() { return {"hair.short", "hair.bun", "hair.ponytail", "hair.bob", "hair.long", "hair.spiky"}; }
array<string> COLOUR_NAMES() { return {"chestnut", "ink black", "copper", "honey blond", "silver", "teal"}; }
array<int> BASE() { return {0x4a3226, 0x1c1a24, 0xb2562d, 0xd9ab5c, 0xb9bec8, 0x2a8c92}; }

string hexc(int r, int g, int b) {
    string d = "0123456789abcdef";
    string s = "#";
    s += d.substr(r >> 4, 1); s += d.substr(r & 15, 1);
    s += d.substr(g >> 4, 1); s += d.substr(g & 15, 1);
    s += d.substr(b >> 4, 1); s += d.substr(b & 15, 1);
    return s;
}
string mixHex(int from, int to, float k) {
    int r = int(float((from >> 16) & 255) + float(((to >> 16) & 255) - ((from >> 16) & 255)) * k);
    int g = int(float((from >> 8) & 255) + float(((to >> 8) & 255) - ((from >> 8) & 255)) * k);
    int b = int(float(from & 255) + float((to & 255) - (from & 255)) * k);
    return hexc(r, g, b);
}

string puppet(string hair, string colour, float yaw) {
    return "{\"preset\":\"toon\",\"hair\":\"" + hair + "\",\"skin\":\"#e7b08d\",\"hairColor\":\"" + colour
         + "\",\"top\":\"#8d3458\",\"bottom\":\"#252d50\",\"accent\":\"#f0ad52\",\"finish\":\"toon\",\"softness\":0.65,\"eyeSize\":1.15,\"eyeSpacing\":1.1,"
         + "\"view\":{\"originX\":150,\"originY\":1160,\"scale\":760,\"yaw\":" + formatFloat(yaw, "", 0, 1) + ",\"outline\":2.5}}";
}

void draw(int frame) {
    float f = float(frame);
    array<string> st = STYLES(); array<string> cn = COLOUR_NAMES(); array<int> base = BASE();
    float k = smooth(0.0f, 9.0f, f);
    float recolour = smooth(160.0f, 200.0f, f);
    // a slow turn: front, 3/4, front; the second half turns the other way, a little
    float yaw = 0.0f;
    if (f < 150.0f) yaw = 58.0f * sin(3.14159f * smooth(10.0f, 140.0f, f));
    else yaw = -26.0f * sin(3.14159f * smooth(215.0f, 290.0f, f));
    float tA = smooth(0.0f, 9.0f, f) * (1.0f - recolour);
    float tB = recolour * (1.0f - smooth(300.0f, 309.0f, f));
    draw::text("SIX HAIR PARTS, ONE DESCRIPTOR KEY", 64, 56, 28, 0xf2f4ff, k, 0.0f, 0.5f, draw::FONT_UI_BOLD);
    for (uint i = 0; i < 6; ++i) {
        float x = 20.0f + float(i) * 315.0f;
        draw::roundRect(x, 230, 300, 640, 14, 0x2a303c, k);
        string colour = mixHex(base[0], base[i], recolour);
        rig::draw(puppet(st[i], colour, yaw), 0.0, x, 230, 300, 640);
    }
    draw::rect(0, 870, 1920, 210, 0x20242c, 1.0f);   // only the bust is shown
    for (uint i = 0; i < 6; ++i) {
        float cx = 20.0f + float(i) * 315.0f + 150.0f;
        if (tA > 0.0f) draw::text("\"" + st[i] + "\"", cx, 912, 24, 0xffd27a, tA, 0.5f, 0.5f, draw::FONT_MONO);
        if (tB > 0.0f) draw::text(cn[i], cx, 912, 28, 0xf2f4ff, tB, 0.5f, 0.5f, draw::FONT_UI_BOLD);
    }
    float e = smooth(310.0f, 319.0f, f);
    if (e > 0.0f) {
        draw::rect(0, 0, 1920, 1080, 0x20242c, 0.92f * e);
        draw::text("CHANGE ONE KEY", 960, 440, 56, 0xf2f4ff, e, 0.5f, 0.5f, draw::FONT_UI_BOLD);
        draw::text("\"hair\": \"hair.bun\", \"hairColor\": \"#b2562d\"", 960, 540, 32, 0xffd27a, e, 0.5f, 0.5f, draw::FONT_MONO);
    }
}
