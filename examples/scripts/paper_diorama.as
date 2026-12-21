// Paper diorama -- A paper stage that opens like a pop-up: walls fold up, then flats of sky, mountains, hills with pines, a sun and clouds stand one after another.
// Category: 3D

// addPaperDiorama(width, depth, open, seed) builds the stage from hinged sheets; `open` runs 0 (closed, every flat lying folded
// back on the floor) to 1 (open). Each pose is solved from the fold angles, so the paper stays attached at every frame.
// Props: "seed" changes the hills and where the pines stand.

float ease(float x) { if (x < 0.0f) x = 0.0f; if (x > 1.0f) x = 1.0f; return x * x * (3.0f - 2.0f * x); }

void configure(Composition &inout c) {
    c.name = "paper-diorama";
    c.w = 1280; c.h = 720; c.fps = 30; c.duration = 300;
    c.background = 0x2a2f3a;
    scene(0, c.duration, "draw");
}

void draw(int frame) {
    g3d::Scene3D@ world = g3d::scene();
    float f = float(frame);
    float open = ease((f - 20.0f) / 190.0f);
    float a = 0.35f * sin(f / 300.0f * 6.2831853f) ;
    world.camera(sin(a) * 1.9f, 0.62f, cos(a) * 1.9f, 0.0f, 0.26f, 0.0f, 0, 1, 0, 40);
    world.addDirectional(1.2f, 4, 2.5f, 0xfff0d8, 0.8f, true);
    world.addDirectional(-3.0f, 2.0f, 2.5f, 0xfff2e0, 0.9f, false);
    world.lightConfig(0, 0, 1.2f, 4, 2.5f, 0, 0, 0, 0xfff0d8, 0.9f, 0, 0, 0, true, 2.4f, 0.0015f);
    Material3D@ table = g3d::material();
    table.configure("{\"color\":\"#4a4036\",\"roughness\":0.9}");
    Object3D@ slab = world.add(g3d::box(3.0f, 0.2f, 2.4f), table);
    slab.position(0.0f, -0.1004f, 0);
    world.addPaperDiorama(1.2f, 0.8f, open, int(props::number("seed", 0)));
    world.render(frame, 0, 0, 1280, 720);
}
