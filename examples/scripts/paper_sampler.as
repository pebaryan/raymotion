// Paper sampler -- Seven sheets side by side: a plain flat colour, paper with fibre, card with a visible cut edge, a curled sheet, a back-lit sheet folding flat to show the darker double layer, an inked mountain/valley crease pattern, and a half-folded card with ink and a contact shadow.
// Category: 3D

// Every sheet is a g3d::Sheet. The paper look is: a matte material with a fibre normal map (a subtle tooth up
// close, smooth far away), light through thin paper (more for thinner paper, less where two layers overlap),
// a cut edge in its own colour, ink along folds and edges, a gentle curl, and a soft contact shadow on the table.
// The sun's shadow map is set tight (extent 1.6 m, bias 1 mm): the default 8 m / 2 cm bias is far too coarse for
// paper that is a third of a millimetre thick.

float ease(float x) { if (x < 0.0f) x = 0.0f; if (x > 1.0f) x = 1.0f; return x * x * (3.0f - 2.0f * x); }
float span(int frame, float start, float dur) { return ease((float(frame) - start) / dur); }

void configure(Composition &inout c) {
    c.name = "paper-sampler";
    c.w = 1920; c.h = 1080; c.fps = 30; c.duration = 240;
    c.background = 0x161c1a;
    scene(0, c.duration, "draw");
}

// A W x H lying sheet centred on (x, z) on the table.
Object3D@ lay(g3d::Scene3D@ world, Sheet@ s, float x, float z, float w, float h) {
    Object3D@ o = world.addSheet(s);
    o.position(x - 0.5f * w, 0, z - 0.5f * h);
    return o;
}

void label(string text, float x, float y) {
    draw::text(text, x, y, 21, 0xe8e2d5);
}

void draw(int frame) {
    g3d::Scene3D@ world = g3d::scene();
    world.camera(0.0f, 1.6f, 1.85f, 0.0f, 0.05f, 0.02f, 0, 1, 0, 36);
    world.ambient(0.3f);
    world.addDirectional(-1.5f, 5.0f, 1.8f, 0xfff0dc, 1.0f, true);
    world.lightConfig(0, 0, -1.5f, 5.0f, 1.8f, 0, 0, 0, 0xfff0dc, 1.0f, 0, 0, 0, true, 1.6f, 0.001f);
    world.addPoint(-0.4f, 0.22f, -0.9f, 0xfff4e0, 3.0f, 1.3f);       // the lamp behind the standing sheet

    Material3D@ table = g3d::material();
    table.configure("{\"color\":\"#76847b\",\"roughness\":0.95}");
    world.add(g3d::plane(12, 12), table);

    float W = 0.3f, H = 0.4f;

    // 1. Plain: the P1 look, a flat colour and nothing else.
    {
        Sheet@ s = g3d::sheet();
        s.rect(0, 0, W, H);
        Material3D@ m = g3d::material();
        m.configure("{\"color\":\"#ddd8c9\",\"roughness\":0.85}");
        s.setFront(m); s.setBack(m);
        lay(world, s, -0.66f, 0.30f, W, H);
    }
    // 2. Paper with fibre: matte, a fibre tooth, a contact shadow; nothing else.
    {
        Sheet@ s = g3d::sheet();
        s.rect(0, 0, W, H);
        s.setPaper(0xddd8c9ff, 0, 0.92f);
        lay(world, s, -0.22f, 0.30f, W, H);
    }
    // 3. Card: 4 mm thick, a red face and a cream core that shows along the cut edge.
    {
        Sheet@ s = g3d::sheet();
        s.rect(0, 0, W, H);
        s.setThickness(0.004f);
        s.setPaper(0xb8402fff, 0, 1.0f);
        s.setEdgeColor(0xf0e8d6ff);
        lay(world, s, 0.22f, 0.30f, W, H);
    }
    // 4. Curled: one panel bent about the u axis, from flat to 35 degrees over its half length.
    {
        Sheet@ s = g3d::sheet();
        s.rect(0, 0, W, H);
        s.setPaper(0xcfdcc4ff, 0, 0.92f);
        s.setCurl(0, 35.0f * span(frame, 20, 60), 0);
        lay(world, s, 0.66f, 0.30f, W, H);
    }
    // 5. Back-lit: thin paper standing up in front of the lamp. A third of it folds over onto the rest, so the doubled
    //    stretch lets less light through. (Front faces +z, towards the camera; the page's v runs down.)
    {
        Sheet@ s = g3d::sheet();
        s.rect(0, 0, 0.5f, H);
        int f = s.addFold(0.3f, -1, 0.3f, 2, 0);
        s.setRoot(s.panelAt(0.15f, 0.2f));
        s.setThickness(0.0001f);
        s.setPaper(0xf2ead8ff, 0, 0.92f);
        s.setAngle(f, 180.0f * span(frame, 60, 80));
        Object3D@ o = world.addSheet(s);
        o.rotation(90, 0, 0);
        o.position(-0.5f, H, -0.4f);
    }
    // 6. Ink: a valley (dashed), a mountain (dash-dot) and a corner fold, drawn flat the way a crease pattern is, with the outline inked.
    {
        Sheet@ s = g3d::sheet();
        s.rect(0, 0, W, H);
        int v = s.addFold(0.1f, -1, 0.1f, 2, 0);
        int m = s.addFold(0.2f, -1, 0.2f, 2, 0);
        int d = s.addFold(-0.01f, 0.09f, 0.09f, -0.01f, 0);
        s.setRoot(s.panelAt(0.15f, 0.2f));
        s.setCrease(v, 1); s.setCrease(m, 2); s.setCrease(d, 1);
        s.setPaper(0xd9d3c1ff, 0, 0.92f);
        s.setInk(true, true, false, 0x26242eff, 2.0f);
        s.setInkUnit(0.012f);
        lay(world, s, 0.0f, -0.34f, W, H);
    }
    // 7. A card half folded, with ink on the fold and cut edges and a soft contact shadow on the table.
    {
        Sheet@ s = g3d::sheet();
        s.rect(0, 0, W, H);
        int f = s.addFold(0.15f, -1, 0.15f, 2, 0);
        s.setRoot(s.panelAt(0.07f, 0.2f));
        s.setThickness(0.001f);
        s.setPaper(0x4d78b8ff, 0xe9e4d6ff, 0.9f);
        s.setInk(true, true, false, 0x1c2230ff, 1.8f);
        s.setContactShadow(0.45f, 0.012f);
        s.setAngle(f, 70.0f * span(frame, 20, 60));
        lay(world, s, 0.5f, -0.34f, W, H);
    }

    world.render(frame, 0, 0, 1920, 1080);

    label("PLAIN COLOUR", 330, 860);
    label("PAPER: FIBRE", 670, 860);
    label("CARD: CUT EDGE", 1010, 860);
    label("CURL", 1440, 860);
    label("BACK-LIT, DOUBLED", 560, 150);
    label("INK: VALLEY / MOUNTAIN", 840, 320);
    label("CARD, INK, CONTACT SHADOW", 1100, 250);
}
