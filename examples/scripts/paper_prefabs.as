// Paper prefabs -- A greeting card with a standing heart, a paper house that folds up from its net, a box whose walls and lid fold closed and an origami crane with flapping wings, all ready-made printed objects on one desk.
// Category: 3D

// Each is one call: addGreetingCard, addPaperHouse, addPaperBox and addOrigamiCrane build the object, pose it from the numbers given and add it.
// The crane is the finished model (it is not folded from a flat square); the others fold from flat. Props: "view" 0 = orbit, 1 = overhead, 2 = low front, 3 = card close-up; "open" pins the card angle.

float ease(float x) { if (x < 0.0f) x = 0.0f; if (x > 1.0f) x = 1.0f; return x * x * (3.0f - 2.0f * x); }

void configure(Composition &inout c) {
    c.name = "paper-prefabs";
    c.w = 1280; c.h = 720; c.fps = 30; c.duration = 420;
    c.background = 0x1c2630;
    scene(0, c.duration, "draw");
}

void draw(int frame) {
    g3d::Scene3D@ world = g3d::scene();
    int view = int(props::number("view", 0));
    float f = float(frame);
    float orbit = (view == 0) ? 0.30f * sin(f / 420.0f * 6.2831853f) : 0.0f;
    if (view == 1) world.camera(0.0f, 1.3f, 0.3f, 0.0f, 0.0f, 0.0f, 0, 1, 0, 34);
    else if (view == 2) world.camera(0.0f, 0.22f, 1.0f, 0.0f, 0.06f, 0.0f, 0, 1, 0, 36);
    else if (view == 3) world.camera(-0.27f, 0.17f, 0.36f, -0.37f, 0.035f, 0.03f, 0, 1, 0, 30);
    else world.camera(sin(orbit) * 1.0f, 0.60f, cos(orbit) * 1.05f, 0.0f, 0.04f, 0.0f, 0, 1, 0, 40);
    world.addDirectional(1.5f, 4, 3, 0xfff0d8, 1.1f, true);
    world.addDirectional(-0.6f, 1.5f, 4, 0xdde8ff, 0.8f, false);
    world.lightConfig(0, 0, 1.5f, 4, 3, 0, 0, 0, 0xfff0d8, 1.25f, 0, 0, 0, true, 1.6f, 0.001f);

    Material3D@ desk = g3d::material();
    desk.configure("{\"color\":\"#5a4636\",\"roughness\":0.85}");
    Object3D@ slab = world.add(g3d::box(2.6f, 0.2f, 2.0f), desk);
    slab.position(0.0f, -0.1003f, 0);

    float open = 105.0f * (ease((f - 15.0f) / 100.0f) - ease((f - 300.0f) / 90.0f));
    if (float(props::number("open", -1)) >= 0.0f) open = float(props::number("open", -1));
    Object3D@ card = world.addGreetingCard(0.18f, 0.12f, "Hello", "Happy birthday", 0, open);
    card.position(-0.46f, 0.0f, 0.04f);

    float assemble = ease((f - 30.0f) / 200.0f) - ease((f - 330.0f) / 80.0f);
    Object3D@ house = world.addPaperHouse(1.0f, assemble);
    house.position(-0.12f, 0.0f, -0.05f);

    float close = ease((f - 60.0f) / 150.0f) - ease((f - 300.0f) / 90.0f);
    Object3D@ box = world.addPaperBox(0.12f, 0.09f, 0.06f, close, 0xe8c478ff);
    box.position(0.16f, 0.0f, 0.10f);

    float flap = 12.0f + 38.0f * (0.5f + 0.5f * sin(f / 420.0f * 6.2831853f * 4.0f));
    Object3D@ crane = world.addOrigamiCrane(0.22f, flap);
    crane.position(0.42f, 0.0f, -0.02f);
    crane.rotation(0.0f, 25.0f, 0.0f);

    world.render(frame, 0, 0, 1280, 720);
    draw::text("PAPER PREFABS   CARD  HOUSE  BOX  CRANE", 38, 676, 18, 0xe8e2d5);
    draw::text("card open " + int(open) + "   house assembled " + int(assemble * 100.0f) + "%   box closed " + int(close * 100.0f) + "%   wings " + int(flap) + " deg", 38, 698, 14, 0xb9c4cf);
}
