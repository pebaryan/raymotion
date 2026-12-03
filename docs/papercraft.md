# Papercraft

Paper that folds: sheets with printed sides that fold along lines, then (in later 0.15 items) pop-up
cards, a paper look and models assembled from a net. This page covers what exists. The plan is
`docs/papercraft-plan.md`.

## Folding sheets

`g3d::Sheet` (`include/rmtn/paper.hpp`) is a flat outline cut by fold lines into rigid panels. The
panels hang off one root panel in a tree of hinges, so the fold angles alone pose the whole sheet:
every panel transform is solved from the hinge lines, nothing is placed by hand. Paper is folded,
not bent.

    auto sheet = std::make_shared<g3d::Sheet>();
    sheet->rect(0, 0, 0.4f, 0.3f);                          // metres: u across, v down the page
    sheet->addFold({ 0.2f, -1 }, { 0.2f, 1 }, 0);           // a fold line across the sheet
    sheet->front.map = "art/front.png";                     // the print (front, back), in sheet coordinates
    sheet->up = [](int t, g3d::Sheet& s) { s.fold(0).angle = 90.0f * smooth(t / 60.0f); };
    g3d::addSheet(*scene, sheet);                           // a group; move and turn it like any object

`examples/scripts/folding_box.as` folds a cross-shaped net into a closed cube and back, from a script.

### Coordinates, front and back

The sheet lies in the object's x-z plane with its FRONT facing +y. Sheet (u, v) is object (x = u,
z = v). Seen from the front with u to the right, v runs towards the viewer, the way the rows of a
picture run (v down). A picture mapped u to x and v to row therefore reads upright and unmirrored.

The back picture is what you see after turning the sheet over like a page of a book, about its
vertical (v) axis: its x runs towards -u, its y down with v. Draw a back picture the right way round
for the person looking at it; it is never mirrored.

The print covers a rectangle, by default the outline's bounding box (`printMin`, `printMax` to
change it). It is mapped in sheet coordinates, so art lines up across folds.

### Outline, holes, cuts, folds

* `outline`: a simple polygon, any winding (`rect()` for a rectangle). Non-convex outlines are fine.
* `holes`: polygons cut out of it.
* `cuts`: straight slits, `cutWidth` wide (0.2 mm), cut through the paper, so the two sides are
  separate. Both ends lie inside the outline; a cut through the edge belongs in the outline as a
  notch.
* `folds`: segments that cross the sheet from edge to edge (the outline, a hole or a cut). The ends
  may overshoot the sheet. A fold splits every panel it crosses.

The sheet is triangulated, the triangles are split along the folds, and triangles that share an edge
join into one panel unless the edge is a fold. These are refused with a message that names the fold
(`std::invalid_argument` from `panelCount()`, `addSheet`, any query): a fold that ends inside a
panel, a fold that crosses nothing, a loop (two folds that join the same panels, as two crossing
creases do), panels cut apart with nothing joining them, a self-crossing outline. P1 hinges must form
a tree.

Topology (panels and hinges) is built on first use and kept; the builders (`rect`, `addFold`,
`addCut`, `addHole`) reset it, and `invalidate()` does after editing a field by hand. Fold angles are
not part of it. Equal definitions share one topology through a cache, because scripts rebuild their
scene every frame.

### Fold angles

Degrees, 0 = flat. POSITIVE is a VALLEY fold: the child (the panel on the far side of the hinge from
the root) swings towards the front, so the two front faces come together. +90 lifts the child up off a
sheet lying front-up; +180 lays it face to face on its parent. NEGATIVE is a MOUNTAIN fold: -90 sends
it down, -180 puts back to back. The angle is measured from the parent's flat state, whichever side
the root is on and whichever way the fold line was drawn. The test suite checks the direction
numerically (valley +90 puts the far edge of a 1 m sheet at y = 0.50, mountain at y = -0.50).

Set the angles absolutely each frame (`Sheet::up`, or in a script's `draw`); the mesh is derived from
the angles alone, so a frame is a pure function of `t`.

The root is `Sheet::root`, a panel index; by default the panel under the sheet's centre.

### Drawn prints

A print can be drawn instead of loaded: `sheet->drawFront` and `sheet->drawBack` are callbacks
`(const Ctx& c, int t)` that paint with the 2D drawing (`dr::`, `vg::`, text, images). The `Ctx` maps
metres to texture pixels, so you draw in sheet metres. The picture is rendered once, lazily at draw
time, into a texture with a mip chain and 16x anisotropic filtering (`DynamicTexture::mipmaps`), so it
stays crisp up close, at a slant and far away, and does not shimmer. Resolution is
`printPixelsPerMetre`, or by default 2048 px along the longer side of the print rectangle (capped at
4096). `drawFront` works in (u, v). `drawBack` works in the back picture's own frame, x = `backX(u)`
(metres from the print rectangle's right edge, running left) and y = v: the sheet as seen from the
back. A drawn print wins over `front.map`/`back.map`. A close-up disc edge is 4 mid-tone pixels wide
drawn, against 7 and blocky from a 40 px picture (`drawnEdgeIsCrisp` in the tests).

Scripts rebuild their scene every frame, so give a drawn print a key (`setPrintKey`): sheets with the
same key and size share one texture. `Sheet.drawFront("fn")` / `drawBack("fn")` name a
`void fn(int frame)` that draws with `draw::` and `vg::` in those metre coordinates;
`folding_box.as` draws its die pips as circles this way.

### Thickness, gap and lying on a surface

Each panel is a slab `thickness` thick (default 0.3 mm: paper, for a scene in metres) with a front
face, a back face and a thin edge strip (`edgeColor`) all round. A fold hinges about a line offset
(thickness + gap) / 2 towards the side it folds to (above for a valley, below for a mountain), so a
panel folded 180 degrees rests `gap` away from its parent and layers stack (thickness + gap) apart,
never touching faces and never z-fighting. `gap` defaults to the thickness. A flat sheet is exactly
flat.

Because of that offset, the mid-plane points of two panels either side of a fold differ by up to
(thickness + gap) at the fold. The points ON the hinge axis agree exactly (`foldPoint`), and a cube
net folded to 90 degrees closes to the paper's own thickness (0.4 mm at 0.3 mm paper; 1e-8 m with
`thickness = 0`).

`lift` (default 0.4 mm) is how far the root's back face floats above the object's y = 0 plane, so a
sheet lying on the ground or a desk never z-fights with it. Without it the front face sits in the
surface's plane and half the sheet vanishes. The depth buffer's resolution gets coarser with
distance: for cameras more than about 15 m away raise `lift`, or raise the camera's `nearPlane`.

### Queries (CPU, at the current angles)

* `panelCount()`, `panelAt(uv)`, `panelArea(i)`, `panelTriangles(i)`, `panelParent(i)`, `panelFold(i)`.
* `panelMatrix(i)` / `panelMatrices()`: the transform from a flat panel point (u, h, v) = (x, y, z) to
  the sheet's object space; h is the height above the panel's mid-plane along its front.
* `point(panel, uv, h = 0)` and `point(uv, h)`: where a sheet point is. `normal(panel)`.
* `foldPoint(fold, s, fromChild)`: the point at fraction s along a fold line on its hinge axis, reached
  from the parent or from the child; both give the same point at every angle.

These are exact (closed-form matrices) and cheap (a walk up the hinge tree).

### Scripts

`g3d::sheet()` makes a `Sheet` handle and `Scene3D.addSheet(sheet)` adds it, returning the group
`Object3D`. See `docs/scripting.md` for the keys. Scripts rebuild their scene every frame, so set the
fold angles straight from the frame in `draw`.

### What is not here yet

Curl, fibre, translucency and the paper material (P2), pop-up mechanisms built on these queries (P3),
unfolding a mesh into a net (P4). **P1 limit:** the creases must form a tree, so a crease pattern with a cycle is refused (fold in half, then in
half again; origami vertices). Consistent cycles are planned (the origami crane prefab in P5 needs them). An accordion of parallel folds gives
the same quarter-size stack.
