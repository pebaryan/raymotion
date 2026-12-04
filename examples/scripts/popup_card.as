// Pop-up card -- A greeting card on a desk opens and closes: a fir (v-fold across the spine), a house-box with a pennant, a floating layer and a pull tab that turns a sun; every part's pose is solved from the open angle, so glue lines stay on their pages.
// Category: 3D

// Card space: the spine is the x axis (0..0.32 m), the fixed page lies on the desk in front of it, the turning page is behind it.
// Prints are DRAWN into each sheet (metres: x = u, y = v). On the fixed page v runs from the spine towards you; on the turning
// page v runs from its free edge down to the spine.
// Props: "open" (0..180) pins the open angle; "view" 0 = gentle orbit, 1 = front, 2 = three-quarter, 3 = close on the tree.

float W() { return 0.32f; }
float D() { return 0.14f; }

void printFixed(int frame) {                    // the fixed page: grass, with a path
    vg::fill(vg::rect(0, 0, W(), D()), 0x8fbf6a);
    vg::fill(vg::rect(0, 0, W(), 0.012f), 0x6d9f52);
    vg::fill(vg::rect(0.1f, 0.08f, 0.07f, 0.06f), 0xcfc28a);     // sand under the pull tab
    for (int i = 0; i < 14; i++) vg::fill(vg::circle(0.02f + 0.022f * i, 0.125f - 0.006f * (i % 3), 0.003f), 0xf4e27a);
}

void printSky(int frame) {                      // the turning page: sky, sun, hills (the free edge is v = 0, at the top when standing)
    vg::fill(vg::rect(0, 0, W(), D()), 0x9cd2f0);
    vg::fill(vg::rect(0, 0, W(), 0.04f), 0xb9e1f7);
    vg::fill(vg::circle(0.275f, 0.035f, 0.016f), 0xfff0a8);
    vg::fill(vg::circle(0.07f, 0.13f, 0.06f), 0x7fae78);
    vg::fill(vg::circle(0.19f, 0.15f, 0.08f), 0x6f9f6c);
    vg::fill(vg::circle(0.30f, 0.14f, 0.05f), 0x7fae78);
}

void printBox(int frame) {                      // the box is a house: facade with a door and windows on the wall, red roof tiles on the top (strip coordinates: x across 0..0.07, y along the strip from its glued foot)
    vg::fill(vg::rect(-0.1f, -0.1f, 0.3f, 0.5f), 0xf0dfb8);                                   // plaster everywhere
    vg::fill(vg::rect(-0.1f, 0.097f, 0.3f, 0.2f), 0xb8453a);                                   // the roof: the top panel
    for (int r = 0; r < 5; r++) vg::fill(vg::rect(-0.1f, 0.100f + 0.009f * r, 0.3f, 0.0022f), 0x8f2f27);
    vg::fill(vg::rect(0.027f, 0.012f, 0.017f, 0.030f), 0x7a4a2a);                              // the door
    vg::fill(vg::circle(0.0405f, 0.027f, 0.0013f), 0xf2c94c);
    for (int w = 0; w < 2; w++) for (int h = 0; h < 2; h++) {
        float x = 0.008f + 0.044f * float(w), y = 0.050f + 0.024f * float(h);
        vg::fill(vg::rect(x, y, 0.016f, 0.016f), 0x8fc6e8);
        vg::fill(vg::rect(x + 0.007f, y, 0.002f, 0.016f), 0xf0dfb8);
        vg::fill(vg::rect(x, y + 0.007f, 0.016f, 0.002f), 0xf0dfb8);
    }
}

void printFlag(int frame) {                     // the pennant on the roof: red with a white stripe and a yellow star
    vg::fill(vg::rect(-0.2f, -0.2f, 0.5f, 0.5f), 0xe23b32);
    vg::fill(vg::rect(-0.2f, 0.0f, 0.5f, 0.006f), 0xffffff);
    vg::fill(vg::circle(0.012f, 0.022f, 0.0045f), 0xffd23a);
}

void printSign(int frame) {                     // the floating layer: a little cloud
    vg::fill(vg::rect(-0.1f, -0.1f, 0.5f, 0.5f), 0xfafcff);
    vg::fill(vg::circle(0.02f, 0.02f, 0.009f), 0xd8e6f4);
    vg::fill(vg::circle(0.036f, 0.016f, 0.012f), 0xd8e6f4);
    vg::fill(vg::circle(0.05f, 0.022f, 0.009f), 0xd8e6f4);
}

void printTree(int frame) {                     // the fir, on both faces of both panels: tiers, and baubles (the centre fold is its trunk line)
    vg::fill(vg::rect(-0.1f, -0.1f, 0.2f, 0.3f), 0x62bd75);
    for (int k = 0; k < 9; k++) vg::fill(vg::rect(-0.1f, 0.006f + 0.011f * k, 0.2f, 0.0045f), 0x3f9a58);
    for (int k = 0; k < 7; k++) vg::fill(vg::circle(((k * 37) % 11 - 5) * 0.004f, 0.012f + 0.0105f * k, 0.0022f), (k % 2 == 0) ? 0xe85a4f : 0xf6d35a);
    vg::fill(vg::circle(0.0f, 0.003f, 0.004f), 0xffe27a);
}

void printSlider(int frame) {                   // the pull tab's slider: a red strip with chevrons and a word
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
    c.name = "popup-card";
    c.w = 1280; c.h = 720; c.fps = 30; c.duration = 360;
    c.background = 0x1c2630;
    scene(0, c.duration, "draw");
}

float ease(float x) { if (x < 0.0f) x = 0.0f; if (x > 1.0f) x = 1.0f; return x * x * (3.0f - 2.0f * x); }

// Closed -> open -> hold -> closed (frames 0..360), with the pull tab worked while the card stands open.
float openAngle(int frame) {
    float pin = float(props::number("open", -1));
    if (pin >= 0.0f) return pin;
    float f = float(frame);
    return 180.0f * (ease((f - 20.0f) / 110.0f) - ease((f - 250.0f) / 90.0f));
}

void draw(int frame) {
    g3d::Scene3D@ world = g3d::scene();
    int view = int(props::number("view", 0));
    float f = float(frame);
    float sway = float(props::number("sway", 1)) * 6.0f * sin(f / 360.0f * 6.2831853f);
    if (view == 1) world.camera(0.16f, 0.13f, 0.52f, 0.16f, 0.06f, 0.0f, 0, 1, 0, 38);
    else if (view == 2) world.camera(0.50f, 0.22f, 0.44f, 0.16f, 0.05f, 0.03f, 0, 1, 0, 38);
    else if (view == 5) world.camera(0.135f, 0.30f, 0.115f, 0.135f, 0.0f, 0.095f, 0, 1, 0, 30);
    else if (view == 4) world.camera(0.03f, 0.05f, 0.16f, 0.075f, 0.025f, 0.0f, 0, 1, 0, 30);
    else if (view == 3) world.camera(0.12f, 0.12f, 0.30f, 0.09f, 0.035f, 0.03f, 0, 1, 0, 34);
    else world.camera(0.16f + sway * 0.012f, 0.24f, 0.46f, 0.16f, 0.04f, 0.02f, 0, 1, 0, 38);
    world.addDirectional(1.5f, 4, 3, 0xfff0d8, 1.1f, true);
    world.addDirectional(-0.6f, 1.5f, 4, 0xdde8ff, 0.7f, false);        // a soft fill from the front, so the standing parts are not black
    world.lightConfig(0, 0, 1.5f, 4, 3, 0, 0, 0, 0xfff0d8, 1.25f, 0, 0, 0, true, 1.0f, 0.003f);

    Material3D@ desk = g3d::material();
    desk.configure("{\"color\":\"#5a4636\",\"roughness\":0.85}");
    Object3D@ slab = world.add(g3d::box(2.0f, 0.2f, 2.0f), desk);
    slab.position(0.16f, -0.1003f, 0);

    PopupCard@ card = g3d::popupCard();
    card.setSize(W(), D());
    card.setPageColors(0xefe6d2ff, 0xe6dcc6ff);
    card.setOpen(openAngle(frame));

    // The parts. Each call solves its geometry now and refuses an impossible piece with a clear error.
    array<float> fir = { 0.040f, 0.034f, 0.046f, 0.022f, 0.052f, 0.030f, 0.058f, 0.018f, 0.064f, 0.024f, 0.070f, 0.012f, 0.078f, 0.014f };   // the free edge: tiers of a fir (s along the centre fold, w across it)
    int tree = card.addVFoldShaped(0.075f, 35, 35, 45, 45, 0.090f, 0.040f, 0.010f, fir);   // a classic v-fold across the spine: one tab on each page
    int box = card.addStep(0.165f, 0.235f, 0.045f, 0.085f);                            // a parallel fold: a 4.5 cm deep, 8.5 cm tall box, printed as a house
    int roof = card.addVFoldOn(box, 0.20f, 40, 40, 50, 50, 0.030f, 0.025f, 0.006f);  // a small v-fold on the roof corner: a pennant
    int sign = card.addLayer(0.255f, 0.315f, 0.04f, 0.08f);                            // a floating layer on two side supports
    array<float> flap;                                                                   // the flap: a twelve-ray sun around its pivot
    for (int k = 0; k < 24; k++) { float r = (k % 2 == 0) ? 0.034f : 0.024f; float t = 6.2831853f * float(k) / 24.0f; flap.insertLast(r * cos(t)); flap.insertLast(r * sin(t)); }
    int pull = card.addPull(0.135f, 0.135f, 0.065f, 0.025f, 0.045f, 0.04f, flap);

    // Paper colours and prints.
    card.paper(-2, 0, 0xefe6d2ff, 0xe6dcc6ff);
    card.paper(-1, 0, 0xefe6d2ff, 0xe6dcc6ff);
    card.drawFront(-2, 0, "printFixed");
    card.drawFront(-1, 0, "printSky");
    card.paper(tree, 0, 0x62bd75ff, 0x55a868ff);
    card.paper(box, 0, 0xf0dfb8ff, 0xd9c9a0ff);
    card.drawFront(box, 0, "printBox");
    card.paper(roof, 0, 0xe23b32ff, 0xc02f27ff);
    card.drawFront(roof, 0, "printFlag");
    card.drawBack(roof, 0, "printFlag");
    card.paper(sign, 0, 0xfafcffff, 0xdfe8f2ff);
    card.drawFront(sign, 0, "printSign");
    card.paper(pull, 0, 0xe8c25aff, 0xd2ac47ff);
    card.paper(pull, 1, 0xe8c25aff, 0xd2ac47ff);
    card.paper(pull, 2, 0xf6c23aff, 0xe0ab2aff);
    card.drawFront(pull, 0, "printSlider");
    card.drawFront(pull, 2, "printSun");
    card.drawFront(tree, 0, "printTree");
    card.drawBack(tree, 0, "printTree");

    // The pull tab is worked while the card stands open (frames 150..250); recompute the card, then place it.
    float stroke = 0.038f * (ease((f - 150.0f) / 25.0f) - ease((f - 215.0f) / 25.0f));
    card.setPull(0, float(props::number("pull", -1)) >= 0 ? float(props::number("pull", -1)) : stroke);

    Object3D@ g = world.addPopupCard(card);
    g.position(0, 0, 0);

    world.render(frame, 0, 0, 1280, 720);
    draw::text("POP-UP CARD   V-FOLD  BOX  LAYER  PULL TAB", 38, 676, 18, 0xe8e2d5);
    float shown = float(props::number("pull", -1)) >= 0 ? float(props::number("pull", -1)) : stroke;
    draw::text("open " + int(openAngle(frame)) + "   pull " + int(shown * 1000.0f) + " mm   sun turned " + int(card.flapAngle(pull, shown)) + " deg", 38, 698, 14, 0xb9c4cf);
}
