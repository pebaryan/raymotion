// Papercraft model -- A low-poly fox is printed as a flat net with glue tabs on a desk, folds up into the solid over a few seconds, holds and turns; beside it a house wears the papercraft look (flat facets, inked seams, little inner tabs).
// Category: 3D

// The net is made by unfolding a mesh: g3d::paperModel() holds a preset solid and the options, Scene3D.addPaperNet() unfolds it
// (the result is cached, so rebuilding the scene every frame is cheap) and poses it from `assemble`, 0 = flat net, 1 = the model.
// Every frame is a pure function of the frame number. Props: "model" (fox, house, rocket, cube...), "assemble" pins the fold 0..1,
// "file" uses a model file (glTF/GLB/OBJ) instead of the preset, "fileScale" its scale; g3d::paperModelTriangles(xyz) takes the script's own triangles.
// "turn" pins the turntable angle, "view" 0 = the film's camera, 1 = the net from above, 2 = a seam and its tab close up,
// 3 = the papercraft look close up, 4 = the model assembled, seen from the front.

float ease(float x) { if (x < 0.0f) x = 0.0f; if (x > 1.0f) x = 1.0f; return x * x * (3.0f - 2.0f * x); }

// 0 (frames 0..40: the printed net lies still), folding up over frames 40..190, 1 afterwards.
float assembled(int frame) {
    float pin = float(props::number("assemble", -1));
    if (pin >= 0.0f) return pin;
    return ease((float(frame) - 40.0f) / 150.0f);
}

// The turntable: still while the paper folds, then one slow turn (frames 230..360).
float turned(int frame) {
    float pin = float(props::number("turn", -1));
    if (pin >= 0.0f) return pin;
    return 360.0f * ease((float(frame) - 230.0f) / 130.0f);
}

void configure(Composition &inout c) {
    c.name = "papercraft-model";
    c.w = 1280; c.h = 720; c.fps = 30; c.duration = 360;
    c.background = 0x1c2630;
    scene(0, c.duration, "draw");
}

float lerp(float a, float b, float k) { return a + (b - a) * k; }

// The film's camera: over the whole net while it lies flat, then closing in on the fox as it folds up (frames 30..200) and staying there for the turn.
void filmCamera(g3d::Scene3D@ world, int frame) {
    float k = ease((float(frame) - 30.0f) / 170.0f);
    world.camera(lerp(0.04f, 0.54f, k), lerp(0.80f, 0.23f, k), lerp(0.62f, 0.47f, k),
                 lerp(0.02f, 0.17f, k), lerp(0.0f, 0.085f, k), lerp(0.04f, 0.0f, k), 0, 1, 0, lerp(38.0f, 34.0f, k));
}

void draw(int frame) {
    int view = int(props::number("view", 0));
    float lookX = 0.43f, lookZ = -0.10f;                                     // where the house stands
    g3d::Scene3D@ world = g3d::scene();
    if (view == 1) world.camera(0.0f, 0.95f, 0.001f, 0.0f, 0.0f, 0.0f, 0, 0, -1, 38);
    else if (view == 2) world.camera(-0.07f, 0.075f, 0.16f, -0.07f, 0.0f, 0.03f, 0, 1, 0, 30);
    else if (view == 3) world.camera(lookX + 0.05f, 0.14f, lookZ + 0.22f, lookX, 0.07f, lookZ, 0, 1, 0, 30);
    else if (view == 4) world.camera(0.0f, 0.18f, 0.55f, 0.0f, 0.08f, 0.0f, 0, 1, 0, 36);
    else filmCamera(world, frame);
    world.addDirectional(1.5f, 4, 3, 0xfff0d8, 1.1f, true);
    world.addDirectional(-0.8f, 1.5f, 4, 0xdde8ff, 0.7f, false);        // a soft fill from the front, so the standing parts are not black
    world.lightConfig(0, 0, 1.5f, 4, 3, 0, 0, 0, 0xfff0d8, 1.25f, 0, 0, 0, true, 1.4f, 0.002f);

    Material3D@ desk = g3d::material();
    desk.configure("{\"color\":\"#5a4636\",\"roughness\":0.85}");
    Object3D@ slab = world.add(g3d::box(20.0f, 0.2f, 14.0f), desk);
    slab.position(0.2f, -0.1003f, 0);

    // The model that folds: unfolded with its tabs, deepest folds first (stagger).
    string preset = props::text("model", "fox");
    string file = props::text("file", "");                   // a model file instead of a preset: g3d::paperModelFile("assets/models/lodge.glb", 1.0f)
    g3d::PaperModel@ paper = file != "" ? g3d::paperModelFile(file, float(props::number("fileScale", 1))) : g3d::paperModel(preset, 1.0f);
    paper.setStagger(0.5f);
    paper.setAssemble(assembled(frame));
    Object3D@ net = world.addPaperNet(paper);
    net.rotation(0, turned(frame), 0);

    // The same craft look on another mesh: no unfolding, one mesh with the seams inked and little tabs visible in the gaps.
    g3d::PaperModel@ house = g3d::paperModel("house", 1.0f);
    Object3D@ shown = world.addPapercraftMesh(house, 7, 0.8f, 0.0009f, true);
    shown.position(lookX, 0, lookZ);
    shown.rotation(0, 24.0f + 20.0f * turned(frame) / 360.0f, 0);

    world.render(frame, 0, 0, 1280, 720);
    draw::text("PAPERCRAFT   " + (file != "" ? file : preset) + "  unfolded: " + paper.faceCount() + " faces, " + paper.pieceCount() + " pieces, " + paper.tabCount() + " glue tabs", 38, 676, 18, 0xe8e2d5);
    draw::text("assembled " + int(assembled(frame) * 100.0f) + " %   closing error " + int(paper.closingError() * 10000.0f) / 10.0f + " mm   (the papercraft look on the right)", 38, 698, 14, 0xb9b3a6);
}
