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

### Paper look

`sheet.paper(front, back = same, edgeShade = 0.9)` sets the whole look in one call: matte
paper materials (roughness 0.92) with a fibre normal map, light through the paper, a cut edge in
the face colour scaled by `edgeShade`, and a soft contact shadow. Each part has its own setting too
(`front`/`back` materials, `edgeColor`, `lightLayers`, `ink`, `curls`, `contactShadow`), and
`paperMaterial(color, thickness, fibre)` gives the material alone. In a script's material JSON,
`"paper": true` (or a thickness in metres) starts from that material.

**Fibre.** The normal map is made in code, once, the first time a paper sheet is drawn: 2800
short soft ridges at 6-24 px in a 512 px tile, lying mostly in one direction, plus a blurred
grain, scaled to a slope of 0.2 per axis and wrapped so it tiles. It repeats every 10 cm, so a
fibre is a fraction of a millimetre. The shader reads it with the screen derivatives of the tiled
coordinates, so it fades with the mip chain: close up it is a tooth, from 1.5 m it is gone, and
there is no shimmer when the camera creeps (tested against a build that forces mip 0, which
shimmers at 16 grey levels RMS).

**Light through the paper.** The material's `translucency` (the sun-through term already in the
engine) is set from the thickness: `0.55 * exp(-T / 0.15 mm)`, so 0.1 mm paper passes about half
what an infinitely thin sheet would and 0.5 mm card passes almost nothing. Where two layers lie
over each other (a fold flat on its neighbour), `lightLayers` darkens that stretch. For each
vertex the mesh counts the other panels that are parallel, within 12 pitches of it and over its
(u, v); the vertex's translucency is multiplied by `transmission^(layers - 1)`. It is stored in
the vertex colour's alpha (`vertexTranslucency` on the material). 0.1 mm paper doubled passes
0.51 of the single-layer light, 0.5 mm paper 0.04.

*Limits.* The darkening is per vertex, so the change from one layer to two is blended across a
triangle; a coarse sheet shows a soft edge to the doubled area (set a smaller
`tessellation`, the cell size in metres). It uses only the paper's own layers, not other objects in front of it.
Only translucency is layered; the surface colour is not.

**Cut edge.** `edgeColor` colours the edge strip. With `paper()` it is the face colour times
`edgeShade` (use a value above 1 for a lighter core, as with card).

**Ink.** `ink.folds`, `ink.edges`, `ink.back` draw lines on the creases and the cut edges, in
`ink.color`, `ink.width` pixels. A valley is dashed, a mountain dash-dot (the usual crease-pattern
convention), a plain outline for edges; `Fold::crease` overrides the style per fold (`Auto`,
`Valley`, `Mountain`, `Solid`, `None`), and `ink.unit` sets the dash length (0 = automatic).
The lines are drawn in the sheet's own group and rebuilt from the angles, so they sit on the
folding hinge and stay attached to the moving panels; they are a function of the angles and `t`
only. On a folded sheet the dash pattern follows the fold's run, not the screen.

**Curl.** `curl(panel)` returns `Curl{ panel, angle, axis }`, set from the frame like a fold angle.
`angle` is the degrees the surface turns from the hinge to the far end (a few degrees up to about
40; positive towards the front). A panel that hangs from a fold curls about an axis parallel to
that fold, from the fold outwards: the surface is an arc with `phi = kappa * s`, `s` the distance
from the hinge line. The hinge line itself never moves, so hinge points coincide at every
angle (tested to 1e-4 m; measured 1e-8 m). The rule: only a leaf panel (nothing hinged to it) can
curl, or a sheet with a single panel, which bends about the line through its centre at `axis`
degrees from the u axis, both halves rising. Curling a panel that has others hinged to it throws
`std::invalid_argument` naming the panel, because the bend would pull their hinges off it.
`Sheet::point` follows the curl. Declare the `curls` entries before `addSheet`, since a curling
sheet is tessellated when it is added.

**Contact shadow.** The engine's shadow map cannot show a 0.3 mm gap: its bias is millimetres
and its texel is centimetres at the default 8 m extent. With `contactShadow = strength` a skirt
is drawn on the ground round each panel's footprint, `contactWidth` wide (default 6 mm), black,
fading out with distance from the edge and with the height of the paper above the ground
(`1 / (1 + (h / 12 mm)^2)`). *Limits.* It only works for sheets lying or folded on a horizontal
surface; it is not drawn between paper layers or under a vertical panel.

**Shadow map setup.** The sun's default shadow extent (8 m, bias 0.02) is far too coarse for
paper. It also puts a faint dark patch inside a box's interior (P1 defect b), the shadow map's
own acne on the inside walls, not the ground or the lift. Use a tight setup:
`lightConfig(..., extent 1.2 - 1.6, bias 0.001)`. `folding_box.as` and `paper_sampler.as` do.

**Fold line (P1 defect a).** The light dotted line at a fold was the edge strips of the two panels
showing through the hinge gap. Folds are now closed with a bridge strip from one panel's face edge
to the other's (`closeFolds`, default true; set it false to get the P1 mesh back). The seam
between two walls that are not hinged to each other is two free edges and stays visible; an edge
colour close to the print border hides it.

### Scripts

`g3d::sheet()` makes a `Sheet` handle and `Scene3D.addSheet(sheet)` adds it, returning the group
`Object3D`. See `docs/scripting.md` for the keys. Scripts rebuild their scene every frame, so set the
fold angles straight from the frame in `draw`.

## Pop-up cards

`g3d::PopupCard` (`include/rmtn/popup.hpp`, `src/engine/popup.cpp`) is a card of two pages on a spine with parts glued to
it. Every page and every piece is a `g3d::Sheet`, so each has a print, the paper look, an ink and a cut edge. The pose of
every part is **solved** from the open angle by closed-form geometry; nothing is placed by hand, so glue lines cannot drift.

**Card space** (metres, degrees). The spine is the x axis, 0 to `width`. The *fixed* page lies on the desk on y = 0 and runs
towards the viewer (+z), its inside face up. The *turning* page is behind it: with open angle `a` it lies in the plane through
the spine with direction (0, sin a, cos a): 0 is closed flat on top of the fixed page, 90 stands, 180 is flat open on the
desk towards -z. It rises off the desk and closes on top of the fixed page, never through it. The card never quite closes
(`closedAngle`, default 2 degrees), so the layers of a closed card have room; angles below it behave as it.
The fixed page's sheet coordinates are (u along the spine, v from the spine towards the viewer); the turning page's v runs from
its free edge to the spine.

**Mechanisms** (each `addX` solves its geometry at once and throws `std::invalid_argument` with the reason when impossible:
a piece too small to reach, a profile outside its wedge, a step that cannot reach its second glue line at any open angle in
a 2.5 degree sweep, a pull tab whose link cannot reach):

* **V-fold** (`addVFold`, `VFold`): a piece glued across the spine at two angles; it stands as the card opens and lies flat
  when closed. Flat layout: from the apex S on the spine at `x`, the centre fold (length `foldLength`), and two glue lines
  (`glueLength`) at the paper angles `phiA` / `phiB` from it. On the card, line A lies on the fixed page at `alphaA` from the
  spine, line B on the turning page at `alphaB`. The centre fold is the intersection of two cones (closed form). Needs
  |phiA - phiB| <= |alphaA - alphaB| and phiA + phiB >= alphaA + alphaB; it lies flat when closed only if
  alphaA = alphaB (otherwise it is a tent that sticks out of a closed card), and opens flat at 180 only if the angle sums are
  equal. Each glue line has a tab (`tabWidth`, starting `tabStart` from the spine, where the pages meet). `profile` is the free
  edge of each panel as (s, w) points (s along the centre fold, w across it, inside the wedge); empty = a triangle.
* **Parallel fold, box or step** (`addStep`, `Step`): a strip glued on the fixed page at distance `dA` from the spine, rising
  by a wall to a top glued on the turning page at `dB`; every fold parallel to the spine. The default wall = dB, top = dA is a
  parallelogram (the four-bar linkage of pages, wall and top): a box standing rectangular at 90, flat at 0 and 180. Other
  lengths solve the four-bar by circle-circle intersection. `windows` cut holes in the top.
* **Floating layer** (`addLayer`): a step whose wall and tabs are two narrow supports (`supportWidth`, default 12 mm) at the
  ends, so the top floats parallel to the base as a flat piece, a sign or a cloud.
* **Pull tab** (`addPull`, `Pull`): a slider slides out of the fixed page's front edge; a link joins its pin to a crank pin
  on a flap that turns about a pivot on the page. Slider-crank in closed form: the flap angle is atan2(dy, dx) + acos(K / R)
  (R the pin-to-pivot distance, K from the crank and link lengths); `flapAngle(part, stroke)` returns it. `pulls[i]` is the
  stroke of pull `i` at this frame.
* **Nesting**: a v-fold can be glued on a step (`VFold::onPart`), across its top and its first wall, one level; a deeper
  nest, or a piece on anything but a step, is refused.
**Paper thickness: folds give a little, like real card.** The sheets are solved as planes meeting at hinge lines, then posed by fold angles. Rigid thick panels cannot close both glue lines of a v-fold (about 16 equations against 9 unknowns), so a glued tab is fixed to its page exactly: its vertices sit on the page surface, offset by the page's and the tab's half thicknesses, and the glue error is 0 (below 1e-5 mm in the tests). The residual is taken up by the tab-to-piece fold, as in real card: `Sheet::Fold::give` (a shift and a turn of the child, default zero) lets the fold's bridge strip stretch and twist. The three fold angles and the gives are fitted together (Gauss-Newton) so the gives are as small as possible; at 0.25 mm the two ends of a tab's fold line stay within 1.7 thicknesses of each other at 0, 30, 60, 90, 120, 150 and 180 degrees (the test limit is 2.5). Steps and layers close exactly with no give. Pieces are 0.25 mm card stock (`partThickness`), the pages 0.6 mm; a tab's back face rests on the page face, so tabs never z-fight with pages, nested pieces glue on their parent's outer faces (half its thickness out), and the layers of a closed card stack in glue order.
so tabs never z-fight with pages, and the layers of a closed card stack in glue order.

**Queries** (card space, current angles): `point(part, k, panel, uv, h)`, `glueEdges(part)` (the ends of each glue line as
built and as wanted, with the surface), `pageFrame(which)`, `surfacesOf(part)`, `partCount()`, `kind(part)`, `flapAngle`.

**Scene and scripts.** `g3d::addPopupCard(scene, card)` adds a group with one object per sheet; set `card->open` (and
`pulls`) in `card->up` or before adding. In a script: `g3d::popupCard()`, `setSize`, `setOpen`, `addVFold` / `addVFoldShaped` /
`addVFoldOn`, `addStep` / `addStepWindowed`, `addLayer` / `addLayerWindowed`, `addPull`, `setPull`, then `paper` and
`drawFront` / `drawBack` per sheet (part -2 is the fixed page, -1 the turning page), and `Scene3D.addPopupCard`; see
`docs/scripting.md`. `examples/scripts/popup_card.as` opens a card with a box, a v-fold on it, a tree, a floating layer and a
pull tab. Tests: `tests/paper_tests.cpp` (glue edges within 0.1 mm over 1596 samples at 0..180; panels rigid to 1e-5 m;
nothing through pages; pull tab against the closed form; refusals; a render at 90 and tab speckle).

### What is not here yet

Unfolding a mesh into a net (P4). **P1 limit:** the creases must form a tree, so a crease pattern with a cycle is refused (fold in half, then in
half again; origami vertices). Consistent cycles are planned (the origami crane prefab in P5 needs them). An accordion of parallel folds gives
the same quarter-size stack.
