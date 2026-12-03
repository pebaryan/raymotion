# Sprite stacks

A sprite stack is a solid built from horizontal slices of art, like a stack of pancakes. You paint
slice 0 (the bottom) to slice n-1 (the top) as top-down pictures; the engine draws the whole as one
solid that stands on the ground, lit, shadowed and rotated like any other object. Nothing is
tipped: the slices lie in the stack's local xz plane and stack up local y.

    auto st = std::make_shared<g3d::SpriteStack>();
    st->size = { 3, 9, 3 };              // metres: x width, y height, z depth
    st->slices = 72; st->texW = st->texD = 24;
    st->paint = [](int i, int n, g3d::SpriteSlice& s) {
        s.fill(mkColor(0x6f675e));                      // the floor (never seen from outside)
        s.frame(0, 0, s.w, s.d, 1, mkColor(0x9a9184));  // the wall: the outermost texels
        if (i % 12 >= 3 && i % 12 < 9)                  // windows are texels on the rim
            for (int x = 2; x < s.w - 2; x++) if (x % 5 < 3) s.set(x, s.d - 1, mkColor(0x6f98b4));
        if (i == n - 1) s.fill(mkColor(0x5b4f45));      // the roof
    };
    g3d::Object3D* tower = scene->add(st);   // a group at the origin: move it, turn it (rotation.y)

`examples/scripts/sprite_stack.as` is the same thing from a script, and
`examples/showcase/spritestack_demo.cpp` builds a whole city from stacks.

## What the picture is

Slice i is the volume cut at height band i and seen from above: texel x runs along +x, texel z along
+z (the back edge of the picture is -z). Local space has the base centre at the origin, so `size.y`
is the height of the top slice's roof and the stack stands on the object's position.

What you see from the side is the outermost texels of each slice. A facade is therefore painted on
the rim of the slices (the first and last texel column and row), one slice per band of height. A
window is a rim texel in glass colour on the slices that are the window's height. The inside of a
slice only shows on the top slice of a part (a roof, or the deck of a set-back), so a stepped tower
is slices whose footprint shrinks, and its top slice at each step is the roof of that step.

Pick the pitch so a texel is about as tall as it is wide: 3 m by 3 m by 9 m with 24 x 24 texels and
72 slices is 0.125 m a texel and 0.125 m a slice. Small voxels give a smooth solid; large ones give
the blocky pixel-art look.

## How it is drawn, and why

Flat slices vanish edge-on and, spaced a metre apart, show gaps from any angle that is not almost
top-down. So the stack is cut three ways, and every cut is a cut-out plane (alpha-tested, depth
writing, shadow casting) in one mesh with one atlas texture:

* the horizontal slices themselves (planes of constant y): roofs, floors, the tops of set-backs;
* planes of constant x, one per texel column, each taking its picture from the same volume;
* planes of constant z, one per texel row.

The outermost x and z planes lie on the box faces, so they show the volume's outermost texels: the
walls. A ray that enters the solid meets one of the planes within one texel pitch, and inside the
solid every texel is opaque, so no view shows a gap, side-on and grazing views included. The
alternative, marching a box through the slices in a fragment shader, would need the same change in
the lit, depth, shadow and g-buffer programs, and would drop the ink lines, instancing and
reflection passes that take ordinary meshes for free; three cuts of one mesh keep all of them.

Planes that are not box faces stop 0.15 of a texel short of the faces so their edges do not fight
the face planes for pixels.

The slice art is baked on the CPU into a texel volume the first time a frame draws the stack (never
when the scene is built), then packed into one atlas (the slices, the x planes and the z planes) and
uploaded once per variant. The atlas draws hard texels up close and mipmaps far away.

## Art sources

One of these, checked in this order:

* `paint(i, n, slice)`: slice art by code (`SpriteSlice::fill`, `rect`, `frame`, `disc`, `set`);
* `image(i, n)`: a raylib `Image` per slice, made by code or loaded; it is resized to the texels;
* `files`: one picture file per slice, bottom first; `slices` becomes the number of files;
* `sheet` and `sheetColumns`: one picture holding the slices in a grid, left to right, top to bottom.

`variant` picks which art shows. The painter sees `slice.variant`, so one stack can be day (0) and
night (1) with lit windows; set it from `up`, a pure function of t. Each variant is baked and uploaded
the first time it is shown, and costs another atlas.

`artKey`: stacks with the same non-empty key, slice count and texel sizes share one baked art.
Scripts rebuild the scene every frame and need it; C++ can simply share one `SpriteStack` pointer's art
by giving the same key.

## Motion

Per-slice motion is absolute from t, like every `up`:

* `motion[i].offset` and `motion[i].scale` (`SpriteStack::slice(i)` grows the vector) shift a slice
  in its plane, in metres, and scale it about its centre; scale 0 hides it. Walls follow, because
  each wall plane is made of one strip per slice.
* `popIn`, `popStart`, `popStagger`, `popDur`, `popScale`: slice i is absent until
  `popStart + i * popStagger`, then grows from `popScale` to 1 over `popDur` frames. With a stagger
  of 100 / n frames the stack rises floor by floor in about 100 frames. A wall strip's top edge
  follows its own slice and its bottom edge the slice below, and each horizontal plane sits at the
  top of its strip, so a slice that is scaled down becomes a slope rather than a ledge: a rising
  stack has no slits at any frame (`spritestack_render` counts them).
* `up(t, stack)` runs once a frame before the pose, to set motion or the variant.

Motion needs a strip per slice in the walls, so it costs more triangles and a vertex update when the
pose changes. It is on when `popIn` or `up` is set, or `animated` is true; a stack without motion is
`slices + texW + texD` quads.

Cost: a stack is `slices + texW + texD` quads (about 150 to 300), or `slices + (texW + texD) * slices`
with motion (about 20 000 to 80 000 for a tall tower). The atlas is RGBA with mips: a
72-slice 24 x 24 stack is about 1 MB, a 208-slice 34 x 34 tower about 8 MB, per variant. The atlas
may not pass
8192 texels either way (`std::invalid_argument` otherwise); texW and texD are at most 256, slices at
most 1024.

## Materials, shadows and ink

`SpriteStack::material` is the look (tint, roughness, metalness, toon shading, `castShadow`,
`receiveShadow`); its map is ignored and it is always double sided and alpha-cut at
`alphaCutoff` (0.5). A stack casts and receives shadows like a solid. A stepped texel surface can
draw many ink lines if `Scene::lines` is on; set `material.lineWidth = 0` on stacks to leave them out.

## Limits

* The art is static per variant (no per-frame painter); animate with variants and slice motion.
* No per-texel glow: lit windows are bright texels under the scene's lighting, so a night scene
  keeps some ambient light.
* A stack is a box of texels. A sphere or a tree canopy is a stack of discs, with the voxel look.
* A moved or scaled slice reveals the planes behind it in places (a deliberate shear or tilt of a
  tower is fine; a slice pushed more than a few texels from the others shows its edge).

Tests: `tests/spritestack_tests.cpp` (the volume, the mesh, rays cast at it, the pop-in) and
`tests/spritestack_render_tests.cpp` (side-on solidity, the stepped silhouette, the wall art, the
shadow, purity of the pop-in in t).
