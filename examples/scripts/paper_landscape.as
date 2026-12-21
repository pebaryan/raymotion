// Paper landscape -- Hills of stacked cut card with paper pines, a turning paper sun, drifting clouds and a sea of sliding paper waves.
// Category: 3D

// addPaperLandscape(width, depth, layers, seed, trees) cuts the ground into contour layers, one paper sheet each, and
// stands paper pines on the mid layers; addPaperSun, addPaperCloud and addPaperSea stand cut-outs up on edge. Every
// shape is a pure function of its numbers, so the sun turns and the waves slide from the frame's time alone.
// Props: "seed" picks another set of hills, "layers" the number of cards, "trees" how many pines.

void configure(Composition &inout c) {
    c.name = "paper-landscape";
    c.w = 1280; c.h = 720; c.fps = 30; c.duration = 240;
    c.background = 0xa9cde4;
    scene(0, c.duration, "draw");
}

void draw(int frame) {
    g3d::Scene3D@ world = g3d::scene();
    float t = float(frame) / 30.0f;
    float a = float(frame) / 240.0f * 6.2831853f * 0.12f - 0.15f;
    world.camera(sin(a) * 2.5f, 1.05f, cos(a) * 2.5f, 0.0f, 0.22f, 0.0f, 0, 1, 0, 40);
    world.addDirectional(1.5f, 4, 2.5f, 0xfff0d8, 0.8f, true);
    world.addDirectional(-0.6f, 1.5f, 4, 0xdde8ff, 0.7f, false);
    world.lightConfig(0, 0, 1.5f, 4, 2.5f, 0, 0, 0, 0xfff0d8, 0.9f, 0, 0, 0, true, 3.2f, 0.0015f);
    world.addPaperLandscape(2.0f, 1.4f, int(props::number("layers", 8)), int(props::number("seed", 0)), int(props::number("trees", 22)));

    Object3D@ sun = world.addPaperSun(0.2f, t);
    sun.position(0.45f, 0.78f, -0.95f);
    for (int i = 0; i < 3; ++i) {
        Object3D@ cloud = world.addPaperCloud(0.42f - 0.08f * float(i), i);
        float drift = t * 0.05f + float(i) * 0.7f;
        cloud.position(-1.0f + 2.0f * (drift - floor(drift)) , 0.82f + 0.06f * float(i), -0.9f + 0.05f * float(i));
    }
    Object3D@ sea = world.addPaperSea(2.6f, 0.06f, 5, t);
    sea.position(0.0f, 0.0f, 0.8f);
    world.render(frame, 0, 0, 1280, 720);
}
