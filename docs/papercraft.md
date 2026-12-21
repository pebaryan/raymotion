# Papercraft

Paper that folds: sheets with printed sides that fold along lines, a paper look, pop-up cards, models
that unfold to a net and fold back up, rigid origami with loops, and four ready-made prefabs. This is
the whole page; the design notes are `docs/papercraft-plan.md`.

**Contents.** [Which one do I use](#which-one-do-i-use) | [Concepts](#concepts) |
[Folding sheets](#folding-sheets) | [Paper look](#paper-look) | [Pop-up cards](#pop-up-cards) | [Pop-up books](#pop-up-books) |
[Papercraft models](#papercraft-models) | [Loops: rigid origami](#loops-rigid-origami) |
[Prefabs](#prefabs) | [Limits](#limits-in-one-place) | [Tests](#tests-and-examples)

## Which one do I use

| You want | Use | Header | Example |
|---|---|---|---|
| a flat printed sheet that folds along lines (a cube net, a die, a letter) | `g3d::Sheet` | `paper.hpp` | `folding_box.as`, `paper_sampler.as` |
| a card that opens and things stand up | `g3d::PopupCard` | `popup.hpp` | `popup_card.as` |
| a low-poly model that unfolds into a net and folds up | `g3d::unfold`, `PaperNet` | `papercraft.hpp` | `papercraft_model.as` |
| the paper look on any mesh, no folding | `g3d::addPapercraftMesh` | `papercraft.hpp` | `papercraft_model.as` |
| a pattern with vertices where 4+ creases meet (Miura, waterbomb, quarters) | `Sheet` with `drive` | `paper.hpp` | `origami.as` |
| a card, house, box or crane without building it | `g3d::prefab::*` | `paper_prefabs.hpp` | `paper_prefabs.as` |

## Concepts

* **Everything is a pure function of its numbers.** A fold angle, `open`, `assemble`, `close` or `flap`
  goes in; the mesh comes out. Nothing carries over from the last frame, so a frame renders the same
  alone or in a sequence.
* **Rigid panels, hinge maths.** Paper is folded, not bent: panels stay flat and exact, and each pose is
  solved from the hinge lines. (`curl` is the one exception, and only on a leaf panel.)
* **Positive angle = valley.** 0 is flat, +90 lifts the far side up, -90 sends it down.
* **Front and back.** The front faces +y; sheet (u, v) is object (x, z); the back is seen by turning the
  sheet like a page.
* **Paper has thickness**, so a folded or glued thing closes to about one thickness, not to zero; the
  limits are stated per feature below.
* **Scripts rebuild the scene each frame**, so every feature caches its topology and prints by key.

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
(`std::invalid_argument` from `panelCount()`, `addSheet`, any query): a fold that crosses nothing, panels
cut apart with nothing joining them, a self-crossing outline, and a fold that ends inside a panel
at a spot that is not a vertex. A fold may end strictly inside the sheet where it meets another
fold: that point becomes a vertex (see "Loops: rigid origami"). Where the creases form a tree the
fold angles alone pose the sheet; where they form loops you name the driving folds.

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

## Pop-up books

`g3d::PopupBook` (`include/rmtn/popup_book.hpp`, `src/engine/popup_book.cpp`) is several spreads on one spine. It is built **on top of
`PopupCard`**: one card per spread, the solver untouched. N spreads are N + 1 leaves: leaf 0 is the front cover, leaf N the back cover,
and spread i lies between leaf i (its left page when open) and leaf i + 1 (its right page). Card i's fixed page is leaf i + 1 and its
turning page is leaf i, so a leaf is the turning page of one card and the fixed page of the next.

```cpp
auto book = std::make_shared<g3d::PopupBook>();
auto s0 = book->addSpread();                  // a PopupCard sized to the book: addVFold / addStep / addLayer / addPull as usual
book->addSpread();
book->frontCover = [](const Ctx& c, int) { /* dr:: drawing in the page frame */ };
book->up = [](int t, g3d::PopupBook& b) { b.turn = 2.0f * smooth(t / 240.0f); };
g3d::addPopupBook(*scene, book);
```

**The model.** Book space is the card space: the spine is the x axis (0..`width`), the right side is +z (towards the reader), the left side
is -z, up is +y. A leaf's angle theta turns about the spine: 0 lies towards +z (on the right), 180 towards -z (on the left). The whole
book is one number, `turn` (0..N): 0 is a closed book, cover up, every leaf on the right; turn = k has k leaves on the left and spread
k - 1 open; a fractional value turns leaf floor(turn). For leaf j, s = clamp(turn - j, 0, 1), rightRest = (N - j) * fan,
leftRest = 180 - j * fan, and theta_j = rightRest + s * (leftRest - rightRest): linear in s (easing is yours: set `turn` from `t`).
Leaf N never turns; the back cover lies on the desk. `fan` (degrees, default 2, at most 10) is the small angle between neighbouring
leaves of a pile; it makes room for the flattened pop-ups, as a real book is thicker at its free edge. Spread i is card i posed with
`open = theta_i - theta_(i+1)` in a frame rotated about the spine by theta_(i+1), so its fixed page IS leaf i + 1 and its turning
page IS leaf i. Everything turns about the one spine line and nothing is placed by hand. `closedAngle` of every card is set to `fan`
(so a closed spread flattens within the gap between its leaves). `leafAngle(j)`, `spreadOpen(i)`, `spreadFrame(i)` and `pose()` are
pure in `turn`.

**Each leaf is drawn once.** Two cards share a leaf, and the two pages coincide in the plane through the spine. Card j - 1's fixed
page is drawn for leaf j (j = 1..N) and card 0's turning page for leaf 0; the other card's turning page is hidden (`visible = false`).
The two card pages have their bodies on opposite sides of that plane (each page's thickness is behind its own inside face), so a
middle leaf is drawn with its **mid-plane through the spine** (shifted half a page thickness); the glued tabs of both spreads then sit
half a page thickness inside the leaf, hidden by it, which is also what a thick page does to a glued tab. The covers keep their inside
face on that plane and grow outwards (`coverThickness`, default 1.5 mm; `coverColor` on the outside). Tests prove that the hidden
page lies in the drawn leaf's plane (to 1e-5 mm) and offset by exactly half a page thickness.

**Which way pages read.** The reader sits on the +z side and looks down at the book. A page is painted in its **page frame**: x to the
reader's right, y down the page as the reader sees it, in metres (0..`width` by 0..`depth`), and the page's **top is the edge farthest
from the reader** (-z). So a right page has its top at the spine, a left page has its top at its free edge (the pages of a notepad
bound at the top; a spread reads like an open laptop); the front cover is read from above with the spine at its top; the back cover is
read by turning the book over about its vertical axis (spine still at the top, x mirrored). The hooks, drawn lazily into each leaf's
texture and set before `addPopupBook`: `frontCover`, `backCover`, `leftPage[i]`, `rightPage[i]`, each `void(const Ctx&, int t)`
(use `dr::`, or the script's `drawFront...`). The book maps them to the right face and turns the ones on a sheet's back through half a
circle. `tests/paper_tests.cpp` paints an F on all eight faces and reads each from above (the back cover from below): all upright.

**Limits.** A leaf is a slab, so within about `pageThickness / sin(fan)` of the spine (17 mm at the defaults) neighbouring leaves
overlap, as the leaves of a real book meet at its spine. The open angle of a spread is at most 180 - (N - 1) * fan. Every spread must
be a card that lies flat at `fan` degrees (the existing rule: a v-fold with `alphaA != alphaB` sticks out of a closed card and so out
of a closed book). Two card limits matter more in a book, because a closed spread sits under another leaf. A **v-fold glued on a
step** (`onPart`) lies flat when closed but reaches past the pages' free edge (the test measures 157.7 mm from the spine on 140 mm
pages), so leave it out of books. A **pull tab's flap and link** stack 7.75 piece thicknesses high (1.9 mm at 0.25 mm); a leaf
`fan` degrees above them leaves r * tan(fan) of room at r from the spine, so the flap's nearest point to the spine, plus half a page
thickness, must stay under that (a flap reaching 45 mm from the spine needs about 3 degrees; at the default 2 its tips show through
the covering leaf; the example uses 4). Spreads are added before
`addPopupBook`; setters on the book come before the first `addSpread`. `examples/scripts/popup_book.as` opens a 3-spread book
and turns both leaves. Tests (`tests/paper_tests.cpp`, `[book]` lines): leaf angles at half-turns against the formulas; glue edges
within 0.1 mm of wanted over turn 0..N in 0.05 steps; every piece point of spread i between leaf i + 1 and leaf i, within half a page
thickness of the planes (and the same check failing when a card is posed about the wrong leaf), and none past the free edge;
duplicate leaves; a render at turn 1.5 and 2 (smooth page regions) and the
eight-face reading test.


## Papercraft models

`unfold(mesh, options)` turns a closed (or open) low-poly mesh into a printed paper **net**, and the net folds back up into the
solid from one number, `net->assemble` (0 = pieces lying flat on the desk, 1 = the model). Header `rmtn/papercraft.hpp`, source
`src/engine/papercraft.cpp`. The unfolding is a plain CPU job (no GL); the pieces are P1 `Sheet`s, so everything in "Folding sheets"
(thickness, hinges, print, paper look) applies to them.

```cpp
auto mesh = g3d::PaperMesh::fox();                          // or fromMesh(raylibMesh), box, prism, icosphere, lExtrusion, house, rocket
g3d::UnfoldOptions o; o.stagger = 0.5f;                     // deepest folds first
auto net = g3d::unfold(mesh, o);                            // cached: the same mesh and options give a copy of the same net
net->up = [](int t, g3d::PaperNet& n) { n.assemble = smooth(t / 180.0f); };
g3d::addPaperNet(*scene, net);                              // a group: one Sheet object per piece, posed every frame
g3d::addPapercraftMesh(*scene, mesh, look);                 // the paper look on a mesh, no unfolding (below)
```

### What unfolding does

1. **Weld** vertices by position, drop degenerate triangles, make the windings consistent (outward is counter-clockwise, decided by
   the signed volume). A non-manifold edge (three or more triangles) is refused; an open mesh is accepted and its free edges stay
   edges (no seam, no tab).
2. **Merge planar faces.** Neighbouring triangles whose planes differ by less than `coplanarDegrees` (default 1) become one polygon
   face, so a cube has 6 panels, not 12, and the non-convex L cap is one face of four triangles. A group whose outline is not one
   simple loop falls back to single triangles.
3. **Seams.** Faces meet along seams (a maximal straight run of mesh edges between the same two faces) with a fold angle = 180 -
   dihedral, **mountain (negative) where the model is convex** seen from outside (so the print is the model's outside), valley where it
   is concave.
4. **Spanning tree.** A Kruskal tree keeps seams that are flat and short (weight 0.7 x flatness + 0.3 x shortness) and cuts sharp
   or long ones, so a flat region stays in one piece. It is deterministic (ties break by index). The kept seams are the folds.
5. **Lay flat.** The tree is laid across its seams, starting at the face whose normal is nearest `rootUp`. A face is tested against the
   faces already laid in its piece (shrunk triangle-against-triangle overlap, plus a corner touching a corner or an edge, so an outline
   can never pinch); if it clashes it **starts a new piece** and its seam becomes a cut. This catches overlaps robustly down to touching.
6. **Tabs.** Every cut seam gets exactly one trapezoid glue tab (`tabWidth`, default 12 mm deep) on one of its two faces. The
   placer tries widths from 100 % down to 10 % and slants from shallow to steep, on either side, and keeps the first that stays clear
   of every face and earlier tab of its piece (0.1 mm or a twentieth of its depth). If nothing fits it uses the smallest. The tab folds
   to lie on the **inside** of the neighbouring face, pushed a paper thickness behind it.
7. **Pieces and packing.** Each piece's outline is chained from the faces' and tabs' boundary edges into one simple loop (an
   outline that touches itself is refused, and cannot happen since the overlap test cuts those apart); folds are the tree seams and the
   tab folds. Pieces are packed on shelves in rows no wider than `deskWidth` (0 = about square), `pieceGap` apart, centred on the origin.

The fox is 57 faces from 102 triangles in 10 pieces with 61 tabs; the house is 13 faces in 2 pieces; the cube is one cross-and-flaps
piece with 7 tabs.

### Folding up

Each fold's angle is `full angle x p`, with `p = assemble` for every fold, or, when `stagger` is above 0 (up to 0.9), a smoothed
window per fold so the deepest folds close first and their parents after. A piece is carried from the desk to its place on the model by
a rotation about its own origin that is also a function of `assemble` (an axis-angle scaled by the same number), so the root face of
every piece sits **exactly at its model pose when assemble is 1**. With `floorAtZero` (default) each piece is lifted just enough that
no panel's mid-plane goes below y = 0 on the way, so pieces do not sink into the desk. Everything is a pure function of `assemble`;
nothing accumulates between frames.

### Print

The net is printed from the mesh: a **texture and UVs**, **vertex colours**, **flat per-triangle colours** (`triColor`), a **shader**
`Color(p, n)` by position and outward normal (the house's windows, the rocket's stripes), or `baseColor`. The print is rasterised on the
CPU into one image per piece and sits on the sheet's back, so the outside of the model is the printed side. Tabs are `tabColor`, the
inside is `backColor`, the cut edge is `edgeColor`. The fold lines are drawn as dashed ink (`ink`) and fade out as the net folds up.

### Queries

`faces`, `seams`, `pieces`, `cutCount()`, `tabCount()`; `corner(face, k)` is where a face's corner is at the last `pose()`;
`closingError()` is the largest disagreement between the places of one vertex over every face that shares it; `faceNormal(face)` is the
outward normal at the last pose; `flatTriangles(face)` and `flatTab(seam)` are desk coordinates for overlap tests; `tabClosure(seam)`
is how far apart a tab's seam ends are from the face glued to.

### Thick paper

With thickness 0 every assembled vertex lands within 0.1 mm of the mesh (the tests measure 0.0001 mm). Paper has thickness, so a net does not
close exactly: each hinge sits (thickness + gap) / 2 off the mid-plane, and the panels either side of a **glued** seam are different
chains of hinges. A net's sheets therefore use a **gap of 0.02 x thickness** (not the sheet default, one thickness), so a hinge is 0.51 t off
the mid-plane instead of t; layers folded flat then rest 0.02 t apart, which does not z-fight because they are separate surfaces facing each
other. At the sheet default the rocket's tab ends were 3.6 thicknesses off (1.08 mm at 0.3 mm paper): the tabs on its steep cone seams are
glued to faces four hinges deep, and every hinge adds its offset. With the smaller gap, at 0.3 mm paper (0.5 mm paper gives the same
thicknesses) over the cube, icosphere, hexprism, L, house, rocket and fox, the glued vertices meet within **0.59 to 1.24 paper
thicknesses** (0.18 to 0.37 mm), not growing with the number of hinges on the path (the deepest chain is 8), and the tab ends are 0.03 to
1.8 thicknesses from the face they glue to (0.55 mm at most, on the rocket; every other mesh is within 0.22 mm). The release limit is
**2 thicknesses** for both.

### Closed solids: the contact skirt and layer light are off

A Sheet lying on the ground gets a **contact skirt** (`contactShadow`, a soft dark halo under it) and **`lightLayers`** (light passing
through stacked sheets). On a closed model both would be wrong: the skirt belongs to the sheet's own y = 0 plane, and a solid would show
it as a halo around itself where it stands; light through layers would brighten walls that are really opaque stacks. `addPaperNet`
therefore sets `contactShadow = 0` and `lightLayers = false` on every piece's sheet. (Set them on `net->pieces[i].sheet` after
`addPaperNet` if you want them on a flat net.)

### The papercraft look

`papercraftLook(mesh, look)` / `addPapercraftMesh(parent, mesh, look)` give any mesh the paper-model look without unfolding: **flat
facets** (one flat normal per merged face), **visible seams** (ink ribbons along every face edge, `seamWidth` 1.2 mm varying +-35 %,
`seamStrength`), optional **inner tabs** (`tabs`, small tabs lying just inside the surface; they show in the `gap`), and
**deterministic imperfection** per `seed`: each face is offset along its normal (`jitter`), tilted (`tilt`, degrees) and bent along a
diagonal (`bend`), all from a hash of (seed, face), never `rand()`. A `gap` pulls every face in towards its centre so the seams show
the inside. The printed detail (a shader, texture or vertex colours) is sampled on sub-triangles of about 1.5 mm, so a door or window
edge is crisp up close. The material is P2 paper (matte, fibre, light through it; `papercraftMaterial()`). The geometry is cached, so a
script that rebuilds its scene each frame builds and uploads it once.

### Limits and refusals

`maxTriangles` (default 4000) is a hard limit: a larger mesh throws `std::invalid_argument` ("the limit is ..."), because the engine has
no mesh simplifier, so reduce the mesh first. An empty mesh, a non-manifold edge and an outline that cannot be chained are refused with
a message naming the cause. Unfolding a few thousand triangles takes well under a second and is cached (12 nets).

### Script

`g3d::paperModel(preset, scale)` makes a `PaperModel` handle (presets cube, box, prism, cylinder, icosphere, lshape, house, rocket,
fox). Arbitrary meshes: `g3d::paperModelFile(file, scale)` loads any model file the scene can load (glTF/GLB, OBJ, ...), merges its meshes
and takes each triangle's colour from its material's diffuse colour (draw callbacks only; the model must be low-poly, at most
`maxTriangles`); `g3d::paperModelTriangles(xyz, scale)` takes the script's own triangles, nine numbers each, counter-clockwise seen from
outside (the scripted geometry handles `g3d::box()` and friends keep their vertices on the GPU, so they cannot be unfolded: build the
triangles in the script). `examples/scripts/papercraft_model.as` takes `{"file": "path/to/low-poly.obj"}` to unfold a file instead of the
fox; the repository ships no low-poly model file, so the example has been tried on a 14-triangle OBJ hut (9 faces, 1 piece, 8 tabs).
`Scene3D.addPaperNet(model)` adds the net posed from `model.setAssemble(x)`, `Scene3D.addPapercraftMesh(model, seed, seamStrength, gap,
tabs)` adds the look. The example lays the fox out as a printed net on a desk, folds it up while the camera closes in, holds and turns it,
with the papercraft house beside it. The keys are in `docs/scripting.md`.

### Tests

`tests/paper_tests.cpp` (`raymotion_paper_tests`): the assembled corners against the mesh at thickness 0 (cube, icosphere, hexprism,
non-convex L, house, rocket, fox); no overlapping faces or tabs in the flat net, by every triangle pair; exactly one tab per cut seam with
its base on the seam and no tab on a fold; 6 panels for a cube; byte-equal layout from two unfoldings; every face's outward normal agrees
with the mesh at assemble 1 (dot > 0.99); purity in `assemble`; the thick-paper closing numbers above; refusals; and, with a GL window, the
assembled cube from three views with no background pixel inside its silhouette, and the look's seams (ink 0 against 0.8).
The clash detector is tested directly on flat triangles (overlap, one shared corner, a corner on an edge, a shared edge, apart), and the layout stage is run with `splitOverlaps = false` to count overlapping face pairs: 0 with the split on for every mesh, 12 on the rocket and 1 on the L when it is off.

## Loops: rigid origami

Where creases meet at an interior vertex (four or more, as in a Miura-ori, a waterbomb base or a sheet
folded in quarters) the hinges form loops: the panels round the vertex must close up, so the fold angles
cannot be set one by one. `Sheet` solves them. You name the **driving folds** and set their angles; the
engine solves the other angles on every loop so that every vertex closes.

    auto s = std::make_shared<g3d::Sheet>();
    s->rect(0, 0, 0.2f, 0.2f);
    // ... addFold for each crease; give every crease a Fold::crease of Valley or Mountain ...
    s->drive = { zigzagFold };                    // the folds you set; one per degree of freedom
    s->up = [=](int t, g3d::Sheet& s) { s.fold(zigzagFold).angle = 170.0f * smooth(t / 90.0f); };
    // s->closureError() is the worst loop gap in metres; s->hasLoops(), s->hingeCount(), s->hingeOnLoop(h)

* **Drivers.** `Sheet::drive` lists the driving folds. A pattern with a single degree of freedom per vertex
  (a Miura patch) needs one driver; the waterbomb base needs its four midlines (equal angles, in one stage).
  `Sheet::driveStage` (parallel to `drive`; default all 0) orders them: drivers of one stage move together
  from flat, then the next stage runs. The 4 x 90 degree vertex (a sheet folded in quarters) has two
  independent families, so it is driven in two stages (line 1 to 180, then line 2).
* **Assignment.** Every crease on a loop that is not driven needs `Fold::crease = Valley` or `Mountain`; it picks the
  branch the solve starts on (a flat vertex has two folded branches).
* **Assignment picks the branch, and is checked.** Flat is a bifurcation point: several motions leave it. The first step
  of each stage starts every crease at rest on its assigned sign (valley +, mountain -), trying a fixed set of deterministic
  seeds, and takes the first motion in which every such crease moves on its sign. If the pattern closes only with a crease
  turning the other way, the solve is refused ("the mountain/valley assignment does not match any way this pattern folds
  from flat: fold N would have to turn the other way") instead of folding on a wrong branch. A Miura-ori needs its rows
  assigned from vertex to vertex (valley where i + j is even in `origami.as`; zigzag columns alternate valley and mountain);
  a mirrored assignment is the other chirality and is refused for this cell.
* **Pure in t.** Every solve starts from the flat sheet and walks to the driver angles in steps of about 3
  degrees, from a fixed seed; nothing is kept from the previous frame except a cache keyed by the driver angles
  alone. A frame rendered alone equals the same frame in a sequence (the purity test: 0 degrees, 0 matrix
  difference).
* **Closure.** `closureError()` reports the largest gap of a loop's closing hinge, in metres. Loops are
  closed with thin hinges (no thickness offset) so they close exactly; keep the drivers below about 170 degrees,
  because layers coincide near a flat-folded state.
* **Vertices.** A fold may end strictly inside the sheet where it meets other folds; that point becomes a
  vertex. A single fold that crosses others, or that ends at a T, must run between vertices: `splitAtVertices()`
  cuts such folds into pieces (it returns how many it cut; call it before the first query).
* **Refusals** name the cause: no `drive` on a pattern with loops; a loop fold with no assignment; a pattern
  that does not close at the driver angles (the message gives the loop and its gap, and what to check); a fold with
  several hinges that lies on a loop and was not split.

Measured (`raymotion_paper_tests`): a degree-4 vertex with sectors 70, 110, 110, 70 closes to 9e-15 m over a
sweep of the up crease from 5 to 170 degrees and matches the spherical closed form to 2e-5 degrees; a 3 x 3 Miura-ori
swept to 175 degrees closes to 8e-16 m, with no panel stretched by more than 1.9e-8 m, and folds to 38 percent of the flat
footprint; at 40, 90 and 140 degrees every one of its 12 creases is on its assigned sign and none is flat (the smallest is 14.6 degrees), the zigzag columns have equal angles to 1.5e-5 degrees and the straight creases match the spherical closed form to 2.3e-5 degrees; a sheet folded in quarters covers exactly a quarter of its area; the waterbomb base closes to 7e-15 m with
its diagonals reaching 95 degrees.

Script: `Sheet.addDrive(fold, stage = 0)`, `clearDrive()`, `splitAtVertices()`, `closureError()`, `hasLoops()`, with
`setCrease(fold, 1 valley | 2 mountain)`; `examples/scripts/origami.as` folds a Miura patch and a waterbomb base.

## Prefabs

`include/rmtn/paper_prefabs.hpp`: four plain factories in `g3d::prefab`. Each builds the object, prints it and returns it;
you pose it from its numbers each frame, as with the underlying type.

| Prefab | C++ | Script | Posed by |
|---|---|---|---|
| greeting card | `prefab::greetingCard(GreetingCardOptions)` returns a `PopupCard`; `g3d::addPopupCard` | `Scene3D.addGreetingCard(width, depth, title, message, popup, open)` | `open` 0..180 |
| paper house | `prefab::paperHouse(PaperHouseOptions)` returns a `PaperNet`; `g3d::addPaperNet` | `Scene3D.addPaperHouse(scale, assemble)` | `assemble` 0..1 |
| paper box | `prefab::paperBox(PaperBoxOptions)`, `prefab::addPaperBox` | `Scene3D.addPaperBox(width, depth, height, close, rgba)` | `close` 0..1 |
| origami crane | `prefab::origamiCrane(OrigamiCraneOptions)`, `prefab::addOrigamiCrane` | `Scene3D.addOrigamiCrane(size, flap)` | `flap` degrees |

    auto card  = g3d::prefab::greetingCard({});                 // a heart that stands up as the card opens
    card->open = 100;  g3d::addPopupCard(*scene, card);
    auto crane = g3d::prefab::origamiCrane({});  crane->flap = 30;
    g3d::prefab::addOrigamiCrane(*scene, crane);

    Object3D@ crane = world.addOrigamiCrane(0.22f, 30.0f);      // script
    crane.position(0.4f, 0.0f, 0.0f);

* **Greeting card**: a printed cover on the turning page's back, the message inside, and one pop-up glued across the
  spine: a parallel-fold step whose wall is cut to a heart (`GreetingCardOptions::Popup::Heart`), a step printed HELLO (`Hello`) or
  none. The wall stays parallel to the spine, so the heart faces straight out of the card at every open angle and reads from
  the front; it is about 40% of the page height, bright red with a lighter highlight on each lobe. It is built with
  `Step::outline`, the strip's whole outline instead of a rectangle (with `tabAU` and `tabBU` saying where tab A and tab B are
  found): the lobe tops are the two hinges to the narrow top, so two small stubs show above the lobes. Glue lines meet to
  1e-8 m over 0..180 degrees in the tests.
* **Paper house**: the papercraft house mesh (`PaperMesh::house()`) unfolded to a net with glue tabs: 13 faces, 2 pieces, 16
  tabs; the corners meet within 0.72 thicknesses at `assemble` 1.
* **Paper box**: a cross-shaped net (bottom, four walls, lid). `close` turns the walls first and then the lid; at 1 the lid
  meets the front wall's top edge to 0.6 mm and the walls are vertical. Pure in `close`.
* **Origami crane**: honest scope. It is **not folded from a square**: a real crane needs petal and reverse folds with
  layers, which rigid hinges cannot do. The prefab is the finished model, posed from hinges: one sheet of ten rigid panels.
  The body is two kites meeting at a keel (narrow at the bottom, widest at the neck and tail roots); the neck and the tail
  are long thin triangles (two layers each, folded up together at about 60 degrees from the roots and splaying outward);
  the head is a small triangle turned down by a slanted crease at the neck's tip (a flat fold within the neck's plane, so
  `OrigamiCraneOptions::headSkew` slants that crease); the wings are two large triangles hinged on the body's top edges,
  and `flap` is their fold angle (0 = continuing the body planes, 50 = well spread). One colour outside (the sheet's back),
  a slightly lighter colour inside the wings. Every panel is rigid (stretch 3e-8 m) and it has no loops. The side-view test
  checks orientation: neck and tail tips outward of the body on opposite sides and standing clear of it, the head lower
  than the neck's tip, the wings above the body's ridge, no hole in the body. The loop solver is shown by the Miura and
  waterbomb examples, not used here.

## Paper world

`include/rmtn/paper_world.hpp`. Scenery built of paper, for dioramas: a landscape of stacked cut card and stand-up cut-outs.

    auto land = g3d::paperLandscape({});                        // C++
    g3d::addPaperLandscape(*scene, land);                       // trees too, if options.trees > 0
    float y = land->topAt(0.3f, -0.2f);                         // where a prop stands

    world.addPaperLandscape(2.0f, 1.4f, 8, 0, 22);              // script: width, depth, layers, seed, trees
    world.addPaperSun(0.2f, seconds);  world.addPaperCloud(0.4f, seed);  world.addPaperSea(2.6f, 0.06f, 5, seconds);

* **Landscape.** The height function (0..1; default: soft hills placed from `seed`) is sliced at `layers` levels. Each slice is the
  ground at least that high, cut as marching-squares contours, smoothed (Chaikin rounds) and simplified, with lakes as holes and
  separate hills as separate sheets. Layer 0 is the whole rectangle. Each card is `thickness` thick (default 18 mm board; thin paper
  shows no steps at this scale) with `gap` between, coloured along `palette` by height, with a darker cut edge. Cards are not
  tessellated for light-through-layers (a scene of 11 cards would be two million vertices).
* **Pines.** `trees` paper pines are scattered on the mid layers (not the base card or the bare summits), each two zig-zag cut-outs
  crossed at right angles, so no side is edge-on.
* **Sun, clouds, sea.** Cut-outs stood on edge. The sun's rays turn, the clouds are flat underneath, and the sea is `rows` wavy strips,
  each nearer and lower than the last, sliding and bobbing with `seconds`. All are pure in their numbers.
* **Diorama.** `addPaperDiorama(scene, options)` (script: `world.addPaperDiorama(width, depth, open, seed)`) is a paper stage that opens like a
  pop-up: a floor whose two side walls fold up (valley folds, 90 degrees), and cut-out flats hinged on the floor at different depths: a sky wall,
  a sun and two clouds each on a stem, far mountains, mid hills and near hills with pines in their silhouette. Closed (`open` 0) every flat lies
  folded back towards the rear, stacked front-on-top; `open` runs the walls first (0 to 0.3), then the flats rise front to back (each over a quarter
  of `open`), because a rear flat lies under the ones in front and cannot rise first. Each flat is one `Sheet`: a tab on the floor, a fold, and the
  silhouette panel, whose angle is the only thing that changes, so a glued edge cannot drift. Pines are cut into the silhouette (never touching one
  another or the ends); tested for 12 seeds at 6 stages of opening. Stage space: x centred, z from the rear wall (-depth/2) to the open front, y up.
* *Limits.* `topAt` follows the height function, so beside a step's edge it can differ from the cut by one layer. Props come as
  prefabs only (no custom outline from a script yet).
* Tests: `paper_world` (CPU): contour areas within 3-5 %, a ring's lake, closed borders, each layer on the one below, `topAt`,
  a vertex budget. Examples: `examples/scripts/paper_landscape.as`, `paper_diorama.as`.

### Paper look for any scene

`g3d::applyScenePaperLook(scene, look)` (`paper.hpp`); script `int world.paperLook(bands, fibre, lines)` (call it after building
the scene, every frame); JSON scene spec `"paperLook": {}` (keys `bands softness fibre matte lines lineWidth wobble` for the
materials, `cut flatten levels shadow reach grain lift layerStep` for the picture). It works in two layers.

**Materials.** Every ordinary lit opaque mesh gets rough, unmetallic, flat lighting steps (Toon), the paper tooth and hand-cut ink
outlines. Left alone: unlit and see-through materials, model files, grass fields and instanced trees (their own shaders), Sheets
(already paper) and materials with their own shading. A scene with grass or instanced trees gets no outlines (they would cover every
blade); the planet's surface never gets them (its tiles are added during the render and each would be traced).

**The cut-paper filter** (`Scene::cutPaper`, on by default with the look) re-cuts the finished 3D picture, so it reaches what the
materials cannot: grass, leaves, the planet, clouds and sky.
* Each patch is flattened to one colour (Kuwahara, `flatten` px), the darks are lifted (`lift`), lightness is stepped (`levels`),
  nearer layers throw a small shadow and show a lit edge (`shadow`, `reach`), and a still grain is laid over (`grain`).
* On the planet's ground the terrain is also cut into contour sheets, `layerStep` (80) metres thick close up and thicker further
  off (octaves cross-faded, so nothing pops as the camera moves).
* It reads only the frame's own colour and depth. 2D drawn after the scene is not touched.
* *Limits.* The grain is fixed to the screen, so it does not travel with the surfaces. The flattening can shimmer on fine moving
  detail (grass, leaves): check the video, not just a still. It softens small text or thin lines that are part of the 3D picture.

### Paper city and people

`addPaperBuilding`, `addPaperPerson` and `addPaperCity` (same header). Script: `world.addPaperCity(width, depth, seed, seconds, people)`,
`world.addPaperBuilding(width, depth, height, roof, seed)`, `world.addPaperPerson(height, seed, seconds, stride, wave)`.

* **Building.** One sheet: a strip of four walls and a glue tab, with a roof panel hinged on the top of the front wall (flat, or a gable
  whose triangular ends are cut into the side walls). All folds are fixed mountain folds, so the print is the outside. Windows are a
  drawn print (lit or dark panes), the arched door and the round attic windows are cut holes, and the sheet's back colour is the glow
  inside. Windows are printed, not cut, because the sheet triangulator fails on many holes in one outline (a tall wall with six windows).
  Origin: the footprint centre on the ground; the front wall faces -z.
* **Person.** A paper doll in profile (faces +x): head with eyes and hair (short, long or bun), torso, skirt or trousers, two arms and two
  legs with shoes, each a cut-out hinged on a pivot group at the shoulder or hip. `seconds` times the stride (1.3 steps a second), `stride`
  0..1 blends from standing to walking, `wave` raises the near arm. The body drops as the legs spread so the feet stay on the ground.
  It is a flat doll: seen end-on from the front it is a thin edge, as a cut-out would be. Turn the group 180 about y to face -x.
* **City.** A board (grey streets with dashed middles, tan kerbs, lawns), a 2 x 2 lot grid in every block, buildings taller towards
  the middle (tall ones get flat roofs), pines in empty lots, and people pacing the pavements: each walks to the end of a street, turns
  smoothly and walks back; place and yaw are pure functions of `seconds`. Needs blocks of at least 16 cm.
* Test `paper_world`: 32 buildings (flat and gable, varied sizes), 18 dolls at three times, 4 cities, plus refusals.
  Examples: `examples/scripts/paper_city.as`.

## Limits in one place

* A loop pattern needs `drive` and a crease assignment; keep drivers below about 170 degrees; at most 64 driving folds and
  256 folds from a script.
* A fold that ends inside the sheet must end at another fold (a vertex); a fold with several hinges on a loop must be
  split (`splitAtVertices`).
* A trapped fold: a crease crossing nothing, a self-crossing outline, panels cut apart.
* `curl` only on a leaf panel or a lone panel. The contact shadow only works on a horizontal surface.
* Pop-up cards: see "Mechanisms" for what each can reach; a v-fold glued on anything but a step is refused; the nest is one level.
* Pop-up books: see "Pop-up books"; neighbouring leaves overlap near the spine, a spread opens at most 180 - (N - 1) * fan, spreads must lie flat at `fan`.
* Paper models: at most 4000 triangles; non-manifold edges refused; glued corners close to within 2 thicknesses.
* Thick paper never closes exactly; loops close exactly only because they use thin hinges.
* The crane prefab is a posed model, not a folding sequence.
* Script prefab calls are bounded: `addGreetingCard` 0.05..2 m wide and 0.04..2 m deep, texts of 64 and 128 characters;
  `addPaperHouse` scale 0.05..100; `addPaperBox` sizes 0.01..5 m; `addOrigamiCrane` size 0.01..5 m, flap -60..120 degrees.

## Tests and examples

`tests/paper_tests.cpp` covers each part above; the loop numbers are printed under `[loop]` and the prefab numbers under
`[prefab]`. The prefab silhouette check renders the crane from the side and requires the neck and tail columns above the
body, the head below the neck tip, the wings above the ridge and no background pixel inside the body block. Examples: `examples/scripts/folding_box.as`,
`paper_sampler.as`, `popup_card.as`, `papercraft_model.as`, `origami.as`, `paper_prefabs.as`.
