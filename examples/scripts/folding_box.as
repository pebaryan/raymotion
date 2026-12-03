// Folding box -- A flat cross-shaped net of paper folds up into a closed cube and back: five fold lines, six panels hinged in a tree, the printed outside (a die) on the back of the sheet.
// Category: 3D

// Sheet coordinates are metres: u runs across the sheet, v down it (the way a picture's pixels run).
// The net is a cross of six squares of side S (0.4 m). Positive fold angles are valley folds: the front
// of the paper is the inside of the box, so the print for the outside goes on the back.

// The outside is DRAWN, not painted per pixel: printBack() runs once, lazily, into a mip-mapped
// texture (2048 px across the net), so the pips stay crisp up close. Its coordinates are the back
// picture's: x runs from the right edge of the net towards -u (the sheet seen from the back), y = v.
float side() { return 0.4f; }               // side of one square of the net, metres

// Pip positions of a die face, in square coordinates 0..1.
void pips(int n, array<float> &out x, array<float> &out y) {
    x.resize(0); y.resize(0);
    if (n == 1 || n == 3 || n == 5) { x.insertLast(0.5f); y.insertLast(0.5f); }
    if (n >= 2) { x.insertLast(0.27f); y.insertLast(0.27f); x.insertLast(0.73f); y.insertLast(0.73f); }
    if (n >= 4) { x.insertLast(0.27f); y.insertLast(0.73f); x.insertLast(0.73f); y.insertLast(0.27f); }
    if (n == 6) { x.insertLast(0.27f); y.insertLast(0.5f); x.insertLast(0.73f); y.insertLast(0.5f); }
}

// Which die face a net cell shows: column, row -> pips (opposite faces add up to 7), 0 = no paper.
int faceAt(int cx, int cy) {
    if (cx == 1 && cy == 1) return 1;       // the floor
    if (cx == 1 && cy == 3) return 6;       // the lid
    if (cx == 1 && cy == 0) return 2;       // north wall
    if (cx == 1 && cy == 2) return 5;       // south wall
    if (cx == 0 && cy == 1) return 3;       // west wall
    if (cx == 2 && cy == 1) return 4;       // east wall
    return 0;
}

void printBack(int frame) {
    float S = side();
    array<float> xs, ys;
    for (int cy = 0; cy < 4; cy++) {
        for (int cx = 0; cx < 3; cx++) {
            int face = faceAt(cx, cy);
            if (face == 0) continue;
            float x0 = 3.0f * S - (cx + 1) * S;     // the cell's left edge in the back picture
            float y0 = cy * S;
            vg::fill(vg::rect(x0, y0, S, S), 0xc9b88f);                         // paper edge colour as a border
            vg::fill(vg::rect(x0 + 0.012f, y0 + 0.012f, S - 0.024f, S - 0.024f), 0xf3ead2);
            pips(face, xs, ys);
            for (uint k = 0; k < xs.length(); k++)
                vg::fill(vg::circle(x0 + xs[k] * S, y0 + ys[k] * S, 0.036f), face == 1 ? 0xb8281c : 0x2a2622);
        }
    }
}

void configure(Composition &inout c) {
    c.name = "folding-box";
    c.w = 1280; c.h = 720; c.fps = 30; c.duration = 300;
    c.background = 0x101820;
    scene(0, c.duration, "draw");
}

float ease(float x) { if (x < 0.0f) x = 0.0f; if (x > 1.0f) x = 1.0f; return x * x * (3.0f - 2.0f * x); }

// 0 = flat, 1 = closed. The walls fold one after another, then the lid; the cube opens again after a hold.
float closing(int frame, float start, float dur) {
    float f = float(frame);
    float down = ease((f - start) / dur);
    float up = ease((f - (start + 150.0f)) / dur);
    return down - up;
}

void draw(int frame) {
    float S = side();
    g3d::Scene3D@ world = g3d::scene();
    world.camera(0.0f, 1.85f, 2.0f, 0, 0.15f, 0.2f, 0, 1, 0, 40);
    world.addDirectional(2.5f, 5, 3, 0xfff0d8, 1.2f, true);
    // Paper is a third of a millimetre thick: a tight shadow map (1.2 m, 1 mm bias). The default (8 m, 2 cm) smears a faint false patch on the floor.
    world.lightConfig(0, 0, 2.5f, 5, 3, 0, 0, 0, 0xfff0d8, 1.2f, 0, 0, 0, true, 1.2f, 0.001f);

    Material3D@ ground = g3d::material();
    ground.configure("{\"color\":\"#3b4a44\",\"roughness\":0.95}");
    world.add(g3d::plane(12, 12), ground);

    Sheet@ sheet = g3d::sheet();
    // The cross: a column of four squares with one square on each side of the second.
    sheet.addPoint(S, 0);       sheet.addPoint(2 * S, 0);
    sheet.addPoint(2 * S, S);   sheet.addPoint(3 * S, S);
    sheet.addPoint(3 * S, 2 * S); sheet.addPoint(2 * S, 2 * S);
    sheet.addPoint(2 * S, 4 * S); sheet.addPoint(S, 4 * S);
    sheet.addPoint(S, 2 * S);   sheet.addPoint(0, 2 * S);
    sheet.addPoint(0, S);       sheet.addPoint(S, S);
    // Five hinges between the squares; each runs from outline to outline.
    int north = sheet.addFold(S, S, 2 * S, S, 0);               // floor | north wall
    int south = sheet.addFold(S, 2 * S, 2 * S, 2 * S, 0);       // floor | south wall
    int lid   = sheet.addFold(S, 3 * S, 2 * S, 3 * S, 0);       // south wall | lid
    int west  = sheet.addFold(S, S, S, 2 * S, 0);               // floor | west wall
    int east  = sheet.addFold(2 * S, S, 2 * S, 2 * S, 0);       // floor | east wall
    sheet.setRoot(sheet.panelAt(1.5f * S, 1.5f * S));           // the floor stays put

    // Angles are absolute values from the frame (nothing accumulates): walls 30..., lid 110...
    sheet.setAngle(north, 90.0f * closing(frame, 30, 50));
    sheet.setAngle(west,  90.0f * closing(frame, 40, 50));
    sheet.setAngle(east,  90.0f * closing(frame, 50, 50));
    sheet.setAngle(south, 90.0f * closing(frame, 60, 50));
    sheet.setAngle(lid,   90.0f * closing(frame, 105, 40));

    // The inside (front) is plain; the outside (back) carries the die.
    Material3D@ inside = g3d::material();
    inside.configure("{\"paper\":true,\"color\":\"#e6a45c\"}");              // the paper material: matte, fibre, light through it
    Material3D@ outside = g3d::material();
    outside.configure("{\"paper\":true}");
    sheet.setFront(inside);
    sheet.setBack(outside);
    sheet.drawBack("printBack");                                 // the die, drawn once into a mip-mapped texture
    sheet.setPrintKey("folding-box-back");                       // the scene is rebuilt every frame: share the texture
    sheet.setEdgeColor(0xb5a581ff);                               // the cut edge takes the print's tan border, so the seams between walls read as a fine line, not a light dotted one
    sheet.setLightLayers(true);
    sheet.setContactShadow(0.4f, 0.006f);

    Object3D@ box = world.addSheet(sheet);
    box.position(-1.5f * S, 0, -1.5f * S);                       // the floor square's centre at the origin

    world.render(frame, 0, 0, 1280, 720);
    draw::text("FOLDING SHEET  5 HINGES, 6 PANELS", 38, 676, 18, 0xe8e2d5);
}
