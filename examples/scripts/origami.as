// Origami -- A Miura-ori patch folds from flat to nearly flat-folded and a waterbomb base closes, both as rigid origami with every interior vertex solved so its creases close; beside them a paper crane flaps its wings (the finished model, not folded from a square).
// Category: 3D

// Rigid origami with loops: the crease pattern has interior vertices where four or more creases meet, so the creases round
// a vertex cannot be set one by one. The script names the DRIVING folds (addDrive) and sets their angle; the engine solves the
// rest so that every vertex closes (docs/papercraft.md, "Loops"). Each crease needs a mountain/valley assignment (setCrease 1 valley, 2 mountain).
// Props: "fold" (0..1) pins the folding amount, "view" 0 = orbit, 1 = overhead, 2 = low three-quarter, 3 = crane close, 4 = Miura close.

float ease(float x) { if (x < 0.0f) x = 0.0f; if (x > 1.0f) x = 1.0f; return x * x * (3.0f - 2.0f * x); }

void configure(Composition &inout c) {
    c.name = "origami";
    c.w = 1280; c.h = 720; c.fps = 30; c.duration = 360;
    c.background = 0x1c2630;
    scene(0, c.duration, "draw");
}

float foldAmount(int frame) {
    float pin = float(props::number("fold", -1));
    if (pin >= 0.0f) return pin;
    float f = float(frame);
    return ease((f - 20.0f) / 150.0f) - ease((f - 220.0f) / 110.0f);
}

// A Miura-ori patch of 3 x 3 parallelogram cells (0.06 x 0.05 m, skewed 0.018 m): 16 vertices, 4 of them interior, 12 creases. The zigzag
// columns are one kind each and alternate; the straight rows alternate along the row and from row to row. The first zigzag crease drives; its angle is set from `amount`.
Sheet@ miura(float amount) {
    Sheet@ s = g3d::sheet();
    float a = 0.06f, b = 0.05f, shift = 0.018f;
    int nx = 3, ny = 3;
    for (int i = 0; i <= nx; i++) s.addPoint(float(i) * a, 0.0f);
    for (int j = 1; j <= ny; j++) s.addPoint(float(nx) * a + ((j % 2 == 1) ? shift : 0.0f), float(j) * b);
    for (int i = nx - 1; i >= 0; i--) s.addPoint(float(i) * a + ((ny % 2 == 1) ? shift : 0.0f), float(ny) * b);
    for (int j = ny - 1; j >= 1; j--) s.addPoint(((j % 2 == 1) ? shift : 0.0f), float(j) * b);
    int zig = -1;
    for (int i = 1; i < nx; i++)
        for (int j = 0; j < ny; j++) {
            float x0 = float(i) * a + ((j % 2 == 1) ? shift : 0.0f), x1 = float(i) * a + (((j + 1) % 2 == 1) ? shift : 0.0f);
            int f = s.addFold(x0, float(j) * b, x1, float(j + 1) * b, 0.0f);
            s.setCrease(f, (i % 2 == 1) ? 1 : 2);
            if (zig < 0) zig = f;
        }
    for (int j = 1; j < ny; j++)
        for (int i = 0; i < nx; i++) {
            float off = (j % 2 == 1) ? shift : 0.0f;
            int f = s.addFold(float(i) * a + off, float(j) * b, float(i + 1) * a + off, float(j) * b, 0.0f);
            s.setCrease(f, ((i + j) % 2 == 0) ? 1 : 2);
        }
    s.addDrive(zig, 0);
    s.setAngle(zig, 172.0f * amount);
    s.setPaper(0xf4ead8ff, 0xe8833aff, 0.9f);
    s.setInk(true, true, false, 0x303040ff, 1.3f);
    return s;
}

// A waterbomb base: both midlines valley, both diagonals mountain, a degree-8 vertex in the middle. The four midline halves drive together.
Sheet@ waterbomb(float amount) {
    Sheet@ s = g3d::sheet();
    float h = 0.09f;
    s.rect(0, 0, 2.0f * h, 2.0f * h);
    array<float> cx = { 0, 2.0f * h, 2.0f * h, 0 }, cy = { 0, 0, 2.0f * h, 2.0f * h };
    array<float> mx = { h, 2.0f * h, h, 0 }, my = { 0, h, 2.0f * h, h };
    array<int> mids;
    for (int k = 0; k < 4; k++) {
        int d = s.addFold(h, h, cx[k], cy[k], 0.0f);
        int m = s.addFold(h, h, mx[k], my[k], 0.0f);
        s.setCrease(d, 2);
        s.setCrease(m, 1);
        mids.insertLast(m);
    }
    for (uint k = 0; k < mids.length(); k++) { s.addDrive(mids[k], 0); s.setAngle(mids[k], 168.0f * amount); }
    s.setPaper(0xeaf2f8ff, 0x3f8fc4ff, 0.9f);
    s.setInk(true, true, false, 0x203040ff, 1.3f);
    return s;
}

void draw(int frame) {
    g3d::Scene3D@ world = g3d::scene();
    int view = int(props::number("view", 0));
    float f = float(frame);
    float amount = foldAmount(frame);
    float orbit = (view == 0) ? 0.35f * sin(f / 360.0f * 6.2831853f) : 0.0f;
    if (view == 1) world.camera(-0.1f, 1.0f, 0.2f, -0.1f, 0.0f, 0.0f, 0, 1, 0, 34);
    else if (view == 2) world.camera(-0.15f, 0.30f, 0.62f, -0.15f, 0.02f, 0.0f, 0, 1, 0, 38);
    else if (view == 3) world.camera(0.52f, 0.20f, 0.50f, 0.30f, 0.10f, 0.0f, 0, 1, 0, 30);
    else if (view == 6) world.camera(0.30f, 0.12f, 0.80f, 0.30f, 0.11f, 0.0f, 0, 1, 0, 30);
    else if (view == 5) world.camera(-0.05f, 0.50f, 0.78f, -0.02f, 0.0f, -0.04f, 0, 1, 0, 42);
    else if (view == 4) world.camera(-0.48f, 0.16f, 0.34f, -0.41f, 0.02f, -0.04f, 0, 1, 0, 30);
    else world.camera(sin(orbit) * 0.7f, 0.42f, cos(orbit) * 0.75f, -0.05f, 0.03f, -0.03f, 0, 1, 0, 38);
    world.addDirectional(1.5f, 4, 3, 0xfff0d8, 1.1f, true);
    world.addDirectional(-0.6f, 1.5f, 4, 0xdde8ff, 0.8f, false);
    world.lightConfig(0, 0, 1.5f, 4, 3, 0, 0, 0, 0xfff0d8, 1.25f, 0, 0, 0, true, 1.4f, 0.001f);

    Material3D@ desk = g3d::material();
    desk.configure("{\"color\":\"#5a4636\",\"roughness\":0.85}");
    Object3D@ slab = world.add(g3d::box(2.4f, 0.2f, 2.0f), desk);
    slab.position(0.0f, -0.1003f, 0);

    Sheet@ m = miura(amount);
    Object3D@ mo = world.addSheet(m);
    mo.position(-0.50f, 0.0f, -0.05f);
    Sheet@ w = waterbomb(amount);
    Object3D@ wo = world.addSheet(w);
    float closeErr = m.closureError();
    if (w.closureError() > closeErr) closeErr = w.closureError();
    wo.position(-0.18f, 0.0f, -0.09f);
    float flap = 12.0f + 38.0f * (0.5f + 0.5f * sin(f / 360.0f * 6.2831853f * 3.0f));
    Object3D@ crane = world.addOrigamiCrane(0.22f, flap);
    crane.position(0.30f, 0.0f, 0.0f);
    crane.rotation(0.0f, 20.0f, 0.0f);
    world.render(frame, 0, 0, 1280, 720);
    draw::text("ORIGAMI   MIURA-ORI  WATERBOMB BASE  CRANE", 38, 676, 18, 0xe8e2d5);
    draw::text("fold " + int(amount * 100.0f) + "%   closure error " + (closeErr * 1000.0f) + " mm", 38, 698, 14, 0xb9c4cf);
}
