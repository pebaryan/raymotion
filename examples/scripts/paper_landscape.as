// Paper landscape -- Hills built of stacked cut card, coloured by height, orbited by the camera.
// Category: 3D

// addPaperLandscape(width, depth, layers, seed) cuts the ground into contour layers, one paper sheet each.
// Props: "seed" picks another set of hills, "layers" the number of cards.

void configure(Composition &inout c) {
    c.name = "paper-landscape";
    c.w = 1280; c.h = 720; c.fps = 30; c.duration = 240;
    c.background = 0xcfe3ee;
    scene(0, c.duration, "draw");
}

void draw(int frame) {
    g3d::Scene3D@ world = g3d::scene();
    float a = float(frame) / 240.0f * 6.2831853f * 0.35f - 0.5f;
    world.camera(sin(a) * 2.1f, 1.25f, cos(a) * 2.1f, 0.0f, 0.1f, 0.0f, 0, 1, 0, 38);
    world.addDirectional(1.5f, 4, 2.5f, 0xfff0d8, 0.8f, true);
    world.addDirectional(-0.6f, 1.5f, 4, 0xdde8ff, 0.7f, false);
    world.lightConfig(0, 0, 1.5f, 4, 2.5f, 0, 0, 0, 0xfff0d8, 0.9f, 0, 0, 0, true, 2.6f, 0.0015f);
    world.addPaperLandscape(2.0f, 1.4f, int(props::number("layers", 8)), int(props::number("seed", 0)));
    world.render(frame, 0, 0, 1280, 720);
}
