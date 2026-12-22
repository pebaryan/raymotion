// Pop-up book -- A three-spread pop-up book opens from closed and turns its leaves one by one: a house with windows, a fir and a floating cloud, a pull tab that turns a sun; every spread is a pop-up card on the same spine, so nothing crosses a leaf.
// Category: 3D

// Book space: the spine is the x axis (0..0.20 m), the right pages lie towards you (+z), the left pages away from you (-z).
// Pages are painted by meaning, in the page frame: x to your right, y down the page, 0.20 x 0.14 m, the TOP of every page the edge
// farthest from you (a right page: at the spine; a left page: at its free edge; the front cover: at the spine).
// Props: "turn" (0..3) pins the turn; "pull" (0..0.038) pins the pull tab; "view" 0 = gentle orbit, 1 = front, 2 = three-quarter, 3 = from above.

float W() { return 0.20f; }
float D() { return 0.14f; }

void printCover(int frame) {                    // the front cover, outside: cloth with a title and a gilt frame
    vg::fill(vg::rect(0, 0, W(), D()), 0x9a3b34);
    vg::fill(vg::rect(0.012f, 0.012f, W() - 0.024f, D() - 0.024f), 0xd8b25a);
    vg::fill(vg::rect(0.015f, 0.015f, W() - 0.030f, D() - 0.030f), 0x9a3b34);
    draw::text("POP-UP", 0.050f, 0.040f, 0.026f, 0xf1d98a);
    draw::text("BOOK", 0.068f, 0.075f, 0.026f, 0xf1d98a);
}

void printBackCover(int frame) {                // the back cover, outside (turn the book over)
    vg::fill(vg::rect(0, 0, W(), D()), 0x9a3b34);
    vg::fill(vg::rect(0.012f, 0.012f, W() - 0.024f, D() - 0.024f), 0xd8b25a);
    vg::fill(vg::rect(0.015f, 0.015f, W() - 0.030f, D() - 0.030f), 0x9a3b34);
    draw::text("THE END", 0.058f, 0.060f, 0.016f, 0xf1d98a);
}

void printSky(int frame) {                      // spread 0, left page: sky and a sun (its top is the free edge, away from you)
    vg::fill(vg::rect(0, 0, W(), D()), 0x9cd2f0);
    vg::fill(vg::rect(0, 0, W(), 0.035f), 0xb9e1f7);
    vg::fill(vg::circle(0.165f, 0.040f, 0.016f), 0xfff0a8);
    vg::fill(vg::circle(0.040f, 0.125f, 0.060f), 0x7fae78);
    vg::fill(vg::circle(0.120f, 0.145f, 0.075f), 0x6f9f6c);
    draw::text("HOME", 0.012f, 0.012f, 0.012f, 0xffffff);
}

void printGrass(int frame) {                    // spread 0, right page: grass with a path (its top is the spine)
    vg::fill(vg::rect(0, 0, W(), D()), 0x8fbf6a);
    vg::fill(vg::rect(0, 0, W(), 0.010f), 0x6d9f52);
    vg::fill(vg::rect(0.05f, 0.045f, 0.10f, 0.095f), 0xcfc28a);
    for (int i = 0; i < 12; i++) vg::fill(vg::circle(0.015f + 0.015f * i, 0.125f - 0.006f * (i % 3), 0.003f), 0xf4e27a);
}

void printHouse(int frame) {                    // the house-box: facade with a door and windows on the wall, tiles on the top (strip coordinates: x across 0..0.10, y along from the glued foot)
    vg::fill(vg::rect(-0.1f, -0.1f, 0.4f, 0.6f), 0xf0dfb8);
    vg::fill(vg::rect(-0.1f, 0.0695f, 0.4f, 0.2f), 0xb8453a);
    for (int r = 0; r < 3; r++) vg::fill(vg::rect(-0.1f, 0.0745f + 0.009f * r, 0.4f, 0.0022f), 0x8f2f27);
    vg::fill(vg::rect(0.043f, 0.008f, 0.014f, 0.026f), 0x7a4a2a);
    for (int w = 0; w < 2; w++) for (int h = 0; h < 2; h++) {
        float x = 0.012f + 0.056f * float(w), y = 0.040f + 0.016f * float(h);
        vg::fill(vg::rect(x, y, 0.020f, 0.012f), 0x8fc6e8);
        vg::fill(vg::rect(x + 0.009f, y, 0.002f, 0.012f), 0xf0dfb8);
    }
}

void printMeadow(int frame) {                   // spread 1, left page: dusk and hills
    vg::fill(vg::rect(0, 0, W(), D()), 0xf2c9a0);
    vg::fill(vg::rect(0, 0, W(), 0.04f), 0xe9a98a);
    vg::fill(vg::circle(0.045f, 0.050f, 0.012f), 0xfff6dd);
    vg::fill(vg::circle(0.150f, 0.150f, 0.080f), 0x7b9a74);
    vg::fill(vg::circle(0.030f, 0.140f, 0.050f), 0x8aa882);
    draw::text("FIR", 0.150f, 0.014f, 0.012f, 0xffffff);
}

void printSnow(int frame) {                     // spread 1, right page: snow
    vg::fill(vg::rect(0, 0, W(), D()), 0xeef3f8);
    vg::fill(vg::rect(0, 0, W(), 0.010f), 0xd5e1ec);
    for (int i = 0; i < 9; i++) vg::fill(vg::circle(0.020f + 0.021f * i, 0.110f + 0.012f * float(i % 2), 0.0035f), 0xc7d8e6);
}

void printTree(int frame) {                     // the fir (both faces of both panels): tiers and baubles
    vg::fill(vg::rect(-0.1f, -0.1f, 0.2f, 0.3f), 0x62bd75);
    for (int k = 0; k < 9; k++) vg::fill(vg::rect(-0.1f, 0.006f + 0.011f * k, 0.2f, 0.0045f), 0x3f9a58);
    for (int k = 0; k < 7; k++) vg::fill(vg::circle(((k * 37) % 11 - 5) * 0.004f, 0.012f + 0.0105f * k, 0.0022f), (k % 2 == 0) ? 0xe85a4f : 0xf6d35a);
}

void printCloud(int frame) {                    // the floating layer
    vg::fill(vg::rect(-0.1f, -0.1f, 0.5f, 0.5f), 0xfafcff);      // strip coordinates: the top panel is y 0.092..0.132, x across 0..0.06
    vg::fill(vg::circle(0.016f, 0.114f, 0.008f), 0xaec6de);
    vg::fill(vg::circle(0.030f, 0.110f, 0.011f), 0xaec6de);
    vg::fill(vg::circle(0.044f, 0.114f, 0.008f), 0xaec6de);
}

void printNight(int frame) {                    // spread 2, left page: night
    vg::fill(vg::rect(0, 0, W(), D()), 0x1f2a4d);
    for (int i = 0; i < 18; i++) vg::fill(vg::circle(0.012f + 0.0105f * float((i * 7) % 18), 0.010f + 0.0066f * float(i), 0.0018f), 0xfff3b0);
    vg::fill(vg::circle(0.150f, 0.120f, 0.060f), 0x2f3b66);
    draw::text("PULL", 0.012f, 0.012f, 0.012f, 0xdfe6ff);
}

void printSand(int frame) {                     // spread 2, right page: sand under the pull tab
    vg::fill(vg::rect(0, 0, W(), D()), 0xe3d3a5);
    vg::fill(vg::rect(0, 0, W(), 0.010f), 0xc9b784);
    vg::fill(vg::rect(0.125f, 0.060f, 0.030f, 0.080f), 0xcfc28a);
}

void printSlider(int frame) {
    vg::fill(vg::rect(-0.1f, -0.1f, 0.3f, 0.3f), 0xd9483b);
    for (int k = 0; k < 6; k++) vg::fill(vg::rect(-0.1f, 0.003f + 0.012f * k, 0.3f, 0.0035f), 0xf4c2b8);
    draw::text("PULL", 0.001f, 0.004f, 0.0085f, 0xffffff);
}

void printSun(int frame) {                      // the flap: a sun with a face (flap coordinates, the pivot at the origin)
    vg::fill(vg::rect(-0.05f, -0.05f, 0.1f, 0.1f), 0xf6c23a);
    vg::fill(vg::circle(0.0f, 0.0f, 0.021f), 0xffd23a);
    vg::fill(vg::circle(-0.0075f, -0.004f, 0.0024f), 0x7a4a14);
    vg::fill(vg::circle(0.0075f, -0.004f, 0.0024f), 0x7a4a14);
    vg::fill(vg::rect(-0.008f, 0.006f, 0.016f, 0.0025f), 0x7a4a14);
}

void configure(Composition &inout c) {
    c.name = "popup-book";
    c.w = 1280; c.h = 720; c.fps = 30; c.duration = 560;
    c.background = 0x1c2630;
    scene(0, c.duration, "draw");
}

float ease(float x) { if (x < 0.0f) x = 0.0f; if (x > 1.0f) x = 1.0f; return x * x * (3.0f - 2.0f * x); }

// Closed -> the cover opens (spread 0) -> a leaf turns (spread 1) -> a leaf turns (spread 2): three leaves over the duration.
float turnAt(int frame) {
    float pin = float(props::number("turn", -1));
    if (pin >= 0.0f) return pin;
    float f = float(frame);
    return ease((f - 30.0f) / 90.0f) + ease((f - 170.0f) / 70.0f) + ease((f - 300.0f) / 70.0f);
}

float pullAt(int frame) {
    float pin = float(props::number("pull", -1));
    if (pin >= 0.0f) return pin;
    return 0.038f * ease((float(frame) - 410.0f) / 40.0f);
}

void draw(int frame) {
    g3d::Scene3D@ world = g3d::scene();
    int view = int(props::number("view", 0));
    float f = float(frame);
    float sway = float(props::number("sway", 1)) * 6.0f * sin(f / 560.0f * 6.2831853f);
    if (view == 1) world.camera(0.10f, 0.17f, 0.50f, 0.10f, 0.02f, 0.0f, 0, 1, 0, 38);
    else if (view == 2) world.camera(0.42f, 0.24f, 0.40f, 0.10f, 0.03f, 0.0f, 0, 1, 0, 38);
    else if (view == 3) world.camera(0.10f, 0.52f, 0.12f, 0.10f, 0.0f, 0.0f, 0, 1, 0, 38);
    else world.camera(0.10f + sway * 0.012f, 0.27f, 0.46f, 0.10f, 0.02f, 0.0f, 0, 1, 0, 38);
    world.addDirectional(1.5f, 4, 3, 0xfff0d8, 1.1f, true);
    world.addDirectional(-0.6f, 1.5f, 4, 0xdde8ff, 0.7f, false);
    world.lightConfig(0, 0, 1.5f, 4, 3, 0, 0, 0, 0xfff0d8, 1.25f, 0, 0, 0, true, 0.45f, 0.0015f);   // a tight shadow map: the leaves of a pile are millimetres apart

    Material3D@ desk = g3d::material();
    desk.configure("{\"color\":\"#5a4636\",\"roughness\":0.85}");
    Object3D@ slab = world.add(g3d::box(2.0f, 0.2f, 2.0f), desk);
    slab.position(0.10f, -0.1016f, 0);

    PopupBook@ book = g3d::popupBook();
    book.setSize(W(), D());
    book.setFan(4);                             // degrees between neighbouring leaves of a pile: room for the flattened pull tab
    book.setTurn(turnAt(frame));

    // Spread 0: a box printed as a house, with windows.
    PopupCard@ s0 = book.addSpread();
    int house = s0.addStep(0.05f, 0.15f, 0.03f, 0.07f);
    s0.paper(house, 0, 0xf0dfb8ff, 0xd9c9a0ff);
    s0.drawFront(house, 0, "printHouse");

    // Spread 1: a fir (a v-fold across the spine) and a floating cloud layer.
    PopupCard@ s1 = book.addSpread();
    array<float> fir = { 0.040f, 0.034f, 0.046f, 0.022f, 0.052f, 0.030f, 0.058f, 0.018f, 0.064f, 0.024f, 0.070f, 0.012f, 0.078f, 0.014f };
    int tree = s1.addVFoldShaped(0.060f, 35, 35, 45, 45, 0.090f, 0.040f, 0.010f, fir);
    int cloud = s1.addLayer(0.120f, 0.180f, 0.04f, 0.08f);
    s1.paper(tree, 0, 0x62bd75ff, 0x55a868ff);
    s1.drawFront(tree, 0, "printTree");
    s1.drawBack(tree, 0, "printTree");
    s1.paper(cloud, 0, 0xfafcffff, 0xdfe8f2ff);
    s1.drawFront(cloud, 0, "printCloud");

    // Spread 2: a pull tab that turns a sun (the flap and link stack 7.75 piece thicknesses high, so the fan below leaves room for them over the spine side of the flap).
    PopupCard@ s2 = book.addSpread();
    array<float> flap;
    for (int k = 0; k < 24; k++) { float r = (k % 2 == 0) ? 0.030f : 0.021f; float t = 6.2831853f * float(k) / 24.0f; flap.insertLast(r * cos(t)); flap.insertLast(r * sin(t)); }
    int pull = s2.addPull(0.140f, 0.140f, 0.065f, 0.025f, 0.045f, 0.04f, flap);
    s2.paper(pull, 0, 0xe8c25aff, 0xd2ac47ff);
    s2.paper(pull, 1, 0xe8c25aff, 0xd2ac47ff);
    s2.paper(pull, 2, 0xf6c23aff, 0xe0ab2aff);
    s2.drawFront(pull, 0, "printSlider");
    s2.drawFront(pull, 2, "printSun");
    float stroke = pullAt(frame);
    s2.setPull(0, stroke);

    // Pages and covers, painted by meaning (not by sheet side).
    book.drawFrontCover("printCover");
    book.drawBackCover("printBackCover");
    book.drawLeftPage(0, "printSky");   book.drawRightPage(0, "printGrass");
    book.drawLeftPage(1, "printMeadow"); book.drawRightPage(1, "printSnow");
    book.drawLeftPage(2, "printNight"); book.drawRightPage(2, "printSand");

    Object3D@ g = world.addPopupBook(book);
    g.position(0, 0, 0);

    world.render(frame, 0, 0, 1280, 720);
    draw::text("POP-UP BOOK   HOUSE  FIR  CLOUD  PULL TAB", 38, 676, 18, 0xe8e2d5);
    draw::text("turn " + int(turnAt(frame) * 100.0f) / 100.0f + "   spread open " + int(book.spreadOpen(0)) + " / " + int(book.spreadOpen(1)) + " / " + int(book.spreadOpen(2)) + " deg   pull " + int(stroke * 1000.0f) + " mm   sun turned " + int(s2.flapAngle(pull, stroke)) + " deg", 38, 698, 14, 0xb9c4cf);
}
