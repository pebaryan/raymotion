// Paper city -- A town of folded-paper buildings on a board, with paper people walking the pavements.
// Category: 3D

// addPaperCity(width, depth, seed, seconds, people) lays out blocks and streets, folds each building from one sheet
// (cut windows that glow, a gable or flat roof), plants pines in the empty lots and walks cut-out paper dolls up
// and down the streets: their places and strides are pure functions of `seconds`.
// Props: "seed" changes the town.

void configure(Composition &inout c) {
    c.name = "paper-city";
    c.w = 1280; c.h = 720; c.fps = 30; c.duration = 300;
    c.background = 0x8fb8d8;
    scene(0, c.duration, "draw");
}

void draw(int frame) {
    g3d::Scene3D@ world = g3d::scene();
    float f = float(frame);
    float a = -0.5f + 1.0f * f / 300.0f;
    world.camera(sin(a) * 1.9f, 1.05f - 0.2f * f / 300.0f, cos(a) * 1.9f - 0.3f, 0.0f, 0.12f, 0.0f, 0, 1, 0, 40);
    world.addDirectional(1.5f, 4, 2.0f, 0xfff0d8, 0.8f, true);
    world.addDirectional(-3.0f, 2.0f, 2.5f, 0xdfe8ff, 0.5f, false);
    world.lightConfig(0, 0, 1.5f, 4, 2.0f, 0, 0, 0, 0xfff0d8, 0.9f, 0, 0, 0, true, 2.4f, 0.0015f);
    Material3D@ table = g3d::material();
    table.configure("{\"color\":\"#6b5a48\",\"roughness\":0.9}");
    Object3D@ slab = world.add(g3d::box(4.0f, 0.2f, 3.2f), table);
    slab.position(0.0f, -0.1004f - 0.0083f, 0);
    world.addPaperCity(1.6f, 1.2f, int(props::number("seed", 0)), f / 30.0f, 6);
    world.render(frame, 0, 0, 1280, 720);
}
