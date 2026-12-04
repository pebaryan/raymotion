// Sprite stack -- A tower painted slice by slice: the rim of each slice is the wall, so its windows show from every side, and it rises floor by floor, turns and casts a shadow like a solid.
// Category: 3D

// A stack is N slices of art, each a picture of the volume seen from above (texel x across, z
// down the picture). paint() runs once per slice, lazily, and the baked art is shared between
// frames through the art key. The outermost texels of a slice become the wall, so the windows
// are painted on the rim.
void paintTower(int i) {
    SpriteSlice@ s = g3d::paintSlice();
    int n = s.count(), w = s.width(), d = s.depth();
    if (i == n - 1) {                       // the roof
        s.fill(0x5b4f45ff);
        s.rect(5, 5, 9, 9, 0x3a332cff);
        s.rect(15, 12, 19, 18, 0x3a332cff);
        return;
    }
    s.fill(0x6f675eff);                     // the floor inside, never seen from outside
    s.frame(0, 0, w, d, 1, 0x9a9184ff);     // the wall: one texel thick
    int storey = i % 12;                    // 12 slices per storey; windows in the middle 6
    if (storey >= 3 && storey < 9) {
        for (int k = 2; k < w - 2; k++) {
            if (k % 5 < 3) {
                s.setTexel(k, 0, 0x6f98b4ff);       // back and front faces
                s.setTexel(k, d - 1, 0x6f98b4ff);
            }
        }
        for (int k = 2; k < d - 2; k++) {
            if (k % 5 < 3) {
                s.setTexel(0, k, 0x6f98b4ff);       // left and right faces
                s.setTexel(w - 1, k, 0x6f98b4ff);
            }
        }
    }
}

void configure(Composition &inout c) {
    c.name = "sprite-stack";
    c.w = 1280; c.h = 720; c.fps = 30; c.duration = 150;
    c.background = 0x101820;
    scene(0, c.duration, "draw");
}

void draw(int frame) {
    g3d::Scene3D@ world = g3d::scene();
    world.camera(14, 9, 17, 0, 4.2f, 0, 0, 1, 0, 40);
    world.addDirectional(5, 4, 3, 0xfff0d8, 2.0f, true);

    Material3D@ ground = g3d::material();
    ground.configure("{\"color\":\"#3b4a44\",\"roughness\":0.95,\"castShadow\":false}");
    world.add(g3d::plane(30, 30), ground);

    SpriteStack@ stack = g3d::spriteStack();
    stack.setSize(3, 9, 3);                 // metres: x, height, z
    stack.setSlices(72);                    // 0.125 m a slice
    stack.setTexels(24, 24);                // 0.125 m a texel
    stack.setArtKey("sprite-stack-example");// the scene is rebuilt every frame: bake the art once
    stack.paint("paintTower");
    stack.setPopIn(4, 1.0f, 12, 0.85f);     // slice i grows in at frame 4 + i
    Object3D@ tower = world.addSpriteStack(stack);
    tower.rotation(0, 20 + frame * 0.6f, 0);

    world.render(frame, 0, 0, 1280, 720);
    draw::text("SPRITE STACK  72 SLICES, ONE SOLID", 38, 676, 18, 0xe8e2d5);
}
