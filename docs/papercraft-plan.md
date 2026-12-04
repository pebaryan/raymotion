# Papercraft release plan

Status: 0.15. Approved 2026-12-03. Scope chosen by the owner: folding sheets, pop-up
mechanisms, a paper look, and papercraft models — all four, as an engine feature (not a reel)
— plus fixing the sprite stack (P0). The `papercraft-popup` reel is deleted (brief removed,
code archived at `out/attic/papercraft_popup.cpp`, out of the build); papercraft is remade
from scratch and reuses none of it.

Release order: 0.15 papercraft and sprite stacks, then zooming from space to street, speaking
characters, and audio and subtitles.

**Status (2026-12-03): P0 to P5 done.** P0 sprite stacks `b7048b1`; P1 folding sheets `c9c62e6`; P2 the paper look `a21dd49`;
P3 pop-up cards `ebacde5`; P4 models from meshes `00076e5`; P5 rigid origami with loops, the four prefabs, scripting, examples and
the complete docs page: this commit. The crane is the finished model posed from hinges (no loops), not a folding sequence.

## Why the reel attempt failed

Rendered on 2026-12-03 (frames 60, 300 and 560):

- **The pages fold down through the desk.** The left page spans x < 0 and turns by +θ about z,
  so its outer edge goes to y = −W·sinθ; the right page mirrors it. From 6 s on the pages are
  hidden under the desk slab. The code comment says "Verified" but checks the +x edge, which
  the left page does not have.
- **The pop-up is not attached to anything.** It is a coral tent whose base is fixed on the
  desk and whose ridge rises by a made-up `TAB_D·sin(fold/2)`. It is emissive, so it is not
  lit like paper.
- **The mechanism runs backwards.** A v-fold lies flat when the card is closed and stands as
  the card opens. The film starts from a flat open sheet and closes it.
- **The flat sheet is a checkerboard.** Half its triangles are missing. The most likely cause
  is z-fighting with the desk top 1 mm below; the printed art is also mirrored.

The general lesson: hand-placed rotations and made-up formulas don't keep paper attached.
Every paper part must be **solved from the geometry** (hinges and glued edges), and tests must
check that glued edges stay together and nothing passes through anything.

## What exists already

- `g3d::Geometry` from a custom mesh, and `Geometry::update` to move vertices per frame.
- `Object3D` hierarchies (a child moves with its parent), so hinged panels can be a tree.
- `Material`: `translucency`/`translucencyColor` (light shining through thin surfaces),
  `doubleSided`, normal maps from code (`dynamicNormalMap`), per-frame textures
  (`dynamicMap`), alpha cut-outs, toon shading.
- Ink: `Scene::lines` draws crease and silhouette lines (`creaseAngle`); `g3d::Lines` draws
  strokes.
- Shadows, including soft ones, and contact with a ground.

What's missing:
- a sheet that folds along lines, with thickness and two printed sides;
- any notion of glued parts or linkages;
- a paper material (fibre, edges, light through it);
- turning a mesh into a net and folding it back up.

## Rules for every item

- Frames are pure functions of `t`. A fold angle is a value at `t`, never accumulated.
- Paper is rigid between folds (folding, not bending) in P1–P3. Curling a panel is an option
  added in P2, never needed for a mechanism to work.
- Attachments are solved, not placed: a pop-up part's pose comes from the card's open angle
  by closed-form geometry, so a glued edge cannot drift.
- Tests check the visible defects: a glued edge that separates, paper passing through paper or
  the ground, a part not flat when the card is closed, a missing face, mirrored print,
  z-fighting with the surface it lies on.
- New GL tests go in their own `raymotion_paper_tests` executable with the `gl` label, and stay
  cheap under Mesa.
- Script bindings and docs ship with each item.

## P0. Sprite stacks, fixed

The owner's uncommitted `g3d::SpriteStack` (rendered 2026-12-03 in `spritestack-demo`) shows
towers as floating plates about a metre apart, with window art painted on the floor plates and
no walls. Causes:

- the layers are upright quads spaced along local z, so the demo tips the whole city by −90°
  about x to lay them flat, and every stack, car and prop needs a counter-rotation;
- one slice per 1.1 m, at most 24 per tower; sprite stacking reads as solid only when the gap
  between slices is under a pixel;
- `parallax` is stored but unused, and `layerLocal` ignores its camera;
- the script binding names a parameter `cast`, a reserved word in AngelScript, so the whole
  script API fails to register (error −10) and every script run fails.

The fix:

- Slices are horizontal (in the stack's local xz plane), stacked up local y. No tipping.
- No gaps from any view, including side-on. A stack is drawn as one solid: either as dense
  slices or by marching a box through the slice images (the builder chooses, and says why).
  The slices' edges form the walls, and the stack writes depth and casts and receives shadows
  like a solid.
- Slice art comes from image files, from dynamic textures, or from a painter function
  `paint(i, n)` called per slice, with a slice count chosen by the author (64–256 typical).
- Pop-in per slice and per-slice offsets remain, as pure functions of `t`.
- The script binding is fixed and covers the same API.
- `spritestack-demo` is rebuilt on the fixed API, so the city reads as solid buildings with
  walls and windows, at the isometric and the low angle.

Tests: no gap between slices seen side-on (a scanline through a tower's side is continuous); a
stack's silhouette from the side matches its slices' outline; shadows cast; the script API
registers (`script_runtime` passes); pop-in pure in `t`.

## P1. Folding sheets

`g3d::Sheet`: a flat outline (a polygon, with holes and cuts) plus fold lines, each a segment
across the sheet.

- The fold lines split the sheet into panels; one panel is the root and the rest form a hinge
  tree. Every fold has an angle at `t` (mountain or valley, in degrees, 0 = flat) set from
  `up`.
- Meshing: each panel is a polygon with a front and a back face and a thin edge strip (paper
  thickness, default 0.3 mm at scene scale, configurable). There's a small gap at each fold so
  the faces don't overlap when folded 180°.
- Print: separate `front` and `back` textures (file or dynamic), mapped in sheet coordinates,
  so the art is never mirrored and lines up across folds.
- CPU queries: a panel's transform at `t`, and where a sheet point (u, v) is in the world.
  Pop-ups, glue and cameras use these.
- Lying on a surface: a sheet placed on the ground gets a depth offset, so it never z-fights.

Tests: a sheet folded 180° twice is the original rectangle in a quarter of the area; a point
on a fold line is the same in both panels at every angle; front art reads correctly from the
front, back art from the back; no missing triangles on a sheet lying on a slab.

## P2. The paper look

`Material::paper(color)` preset plus sheet options:

- matte roughness, a fibre normal map made in code (fine, directional, tileable);
- light through the paper (`translucency`), stronger for thin paper; folds and the overlap of
  two layers block more light;
- cut edges: the edge strip takes a slightly darker or lighter paper colour, so a card's
  thickness reads at a glance;
- ink: fold lines and cut edges can carry ink lines (existing crease lines, or a per-sheet
  stroke). Mountain and valley folds can be drawn the origami way (dash-dot vs dash);
- curl: an optional gentle bend across a panel (cylindrical, set per panel), for paper that
  is not perfectly flat;
- soft contact shadows where paper lies on paper or the ground.

Tests: a back-lit sheet is brighter than a front-lit one's back side by a measured margin; a
double layer passes less light than a single one; edges visible in a close-up at 1080p.

## P3. Pop-up mechanisms

`g3d::PopupCard`: a base card (two panels on a spine) with an open angle 0–180° at `t`, and
parts glued to it. Each part's pose is solved from the open angle.

- **V-fold:** a piece glued across the spine at two angles; it stands up as the card opens and
  lies flat when it's closed.
- **Parallel fold (box or step):** a piece whose two glue tabs are parallel to the spine; it
  forms a box or step that rises as the card opens.
- **Floating layer:** a flat piece held parallel to the base by two side supports (a stage
  set).
- **Pull tab:** a strip slid out from the card's edge at `t` that turns or lifts a piece
  through a linkage.
- Parts can sit on other parts (a v-fold on a box), solved in order.
- Printing and cut-out silhouettes (alpha) on every part.

Tests: at every open angle, each glue edge is within 0.1 mm of where it's glued; when closed,
every part lies within the card's thickness (flat); at 90° and 180°, no part passes through
another or through the base. Each mechanism is tested at 0, 30, 60, 90, 120, 150 and 180°.

## P4. Papercraft models

Turn a mesh into a paper model:

- **Unfold:** pick a spanning tree of the faces and lay it flat as a net (no overlapping
  pieces; split into more pieces where needed). Glue tabs go on the cut edges.
- **Fold up:** the net is a P1 sheet whose fold angles are the mesh's dihedral angles, so
  `assemble = 0..1` folds the flat net into the model at `t`, with print and tabs.
- **Papercraft look for any mesh:** flat facets, visible fold seams and tabs, a slight
  imperfection per facet (tiny offsets and bends, deterministic by seed), in the P2 material.
  This gives the paper-model style for props and characters without unfolding animation.
- Works on low-poly meshes (up to a few thousand faces). Higher counts are simplified first or
  refused with a clear error.

Tests: the assembled net matches the mesh's vertices within 0.1 mm; the flat net has no
overlapping pieces; every cut edge has exactly one tab; unfolding is deterministic.

Note from P1 (2026-12-03): P1 rejects cycles in the crease pattern (a sheet folded into quarters,
an origami vertex). P1's cube net and P4's nets are trees, so they don't need cycles, but the
origami crane in P5 does. P5 (or a P1 follow-up before it) adds consistent cycles: rigid-origami
vertices whose fold angles are solved together.

## P5. Example scenes, prefabs, scripting, docs

- One short example per item in `examples/`, each a scene (not a film): a folding box, a
  pop-up card opening, a paper material sampler, and a model assembling from its net.
- Prefabs: a greeting card, a paper house, a crane (origami, from fold-line data), a box.
- AngelScript bindings for `Sheet`, `PopupCard` and the paper material; docs page
  `docs/papercraft.md`; tests listed per item.

## Order and orchestration

P0 → P1 → P2 → P3 → P4 → P5, one at a time. P0 goes first because its uncommitted code sits
in the same engine files the papercraft items touch. As in 0.13/0.14, Sonnet/Haiku agents build each item;
Claude reviews renders and tests, and commits. Each item is looked at in frames (front, back,
grazing, and close-up) before it's accepted.

## Owner's answers (2026-12-03)

1. Approved, as 0.15.
2. Delete the reel's brief and remake papercraft from scratch.
3. Fix the sprite stack (P0).
