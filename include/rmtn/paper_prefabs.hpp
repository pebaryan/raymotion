// rmtn/paper_prefabs.hpp -- papercraft prefabs: ready, printed objects built on g3d::Sheet, PopupCard and PaperNet.
//
//   auto card  = g3d::prefab::greetingCard({});                    // a card with a heart that stands up as it opens
//   auto house = g3d::prefab::paperHouse({});                      // the papercraft house, net -> model by `assemble`
//   auto box   = g3d::prefab::paperBox({});                        // a box net whose walls and lid fold closed
//   auto crane = g3d::prefab::origamiCrane({});                    // a paper crane with flapping wings
//   g3d::addPopupCard(*scene, card);  g3d::addPaperNet(*scene, house);
//   g3d::prefab::addPaperBox(*scene, box);  g3d::prefab::addOrigamiCrane(*scene, crane);
//
// Each is a plain factory: it builds the object, prints it and returns it; the caller sets its pose each frame
// (`card->open`, `house->assemble`, `box->close`, `crane->flap`) like the underlying type, and places the group the
// add function returns. All prefabs are pure in those numbers.
//
// The crane is NOT folded from a flat square. Folding a real crane is a sequence of steps with layers (petal and
// reverse folds) that rigid origami cannot do; the prefab is the finished model, posed from its hinges, one sheet of
// ten rigid panels: a body of two kites (narrow at the keel, widest at the neck and tail roots), a neck and a tail each a
// long thin triangle (two layers, folded up together at about 60 degrees, splaying outward), a head that is a small
// triangle turned down by a slanted crease at the neck's tip, and two wing triangles hinged on the body's top edges.
// `flap` is the wings' fold angle. The back of the sheet is the outside (one colour for the bird), the front shows inside
// the wings. Every pose is solved from the hinge maths; the crane has no loops (the loop solver is shown by the Miura
// patch and waterbomb examples, not used here).
#pragma once
#include "papercraft.hpp"
#include "popup.hpp"

namespace rmtn {
namespace g3d {
namespace prefab {

// ------------------------------------------------------------------ greeting card
struct GreetingCardOptions {
    float width = 0.18f, depth = 0.12f;     // metres: along the spine, and one page's depth
    std::string title = "Hello";            // printed on the cover
    std::string message = "Happy birthday"; // printed inside
    enum class Popup { Heart, Hello, None } popup = Popup::Heart;   // a v-fold heart, or a step printed HELLO
    float open = 180;                       // the open angle at the start, degrees
    Color cover{ 214, 70, 84, 255 };        // cover colour
    Color accent{ 250, 224, 120, 255 };
};
// A PopupCard: a printed cover (the back of the turning page), a printed inside, and one pop-up glued across the spine.
PopupCardPtr greetingCard(const GreetingCardOptions& o = {});

// ------------------------------------------------------------------ paper house
struct PaperHouseOptions {
    float scale = 1;                        // 1 = the 0.22 m house
    float assemble = 1;                     // 0 = the net flat on the desk, 1 = the house
    float thickness = 0.0003f;
    float stagger = 0.4f;
};
// The house mesh unfolded into a printed net with glue tabs. Add it with addPaperNet.
PaperNetPtr paperHouse(const PaperHouseOptions& o = {});

// ------------------------------------------------------------------ paper box
struct PaperBox {
    SheetPtr sheet;
    float width = 0.12f, depth = 0.09f, height = 0.06f;
    float close = 1;                        // 0 = the flat cross-shaped net, 1 = the box with its lid closed
    int bottom = 0, back = 0, front = 0, left = 0, right = 0, lid = 0;      // panel indices (after the sheet is built)
    // Sets every fold angle from `close`: the walls turn first, then the lid; pure in `close`.
    void pose();
};
struct PaperBoxOptions {
    float width = 0.12f, depth = 0.09f, height = 0.06f;
    float close = 1;
    Color colour{ 232, 196, 120, 255 };     // the outside; the inside is a paler tone
    float thickness = 0.0004f;
};
std::shared_ptr<PaperBox> paperBox(const PaperBoxOptions& o = {});
// Adds the box sheet; it stands on y = 0 with its bottom on the ground. Runs `box->pose()` each frame.
Object3D* addPaperBox(Scene& scene, std::shared_ptr<PaperBox> box);

// ------------------------------------------------------------------ origami crane
struct OrigamiCrane {
    SheetPtr sheet;
    float size = 0.2f;                      // metres: the length of the flat model; the finished bird is about 0.7 x size long
    float flap = 25;                        // the wings' fold angle, degrees: 0 = they continue the body planes (a steep V), 50 = well spread
    float keel = 130;                       // the body's fold at the keel: 180 would be flat; 130 is a V of 50 degrees
    float neck = 135, tail = 135, head = 180;   // the neck and tail tongues fold up (the same angle, two layers each); the head folds down at the neck's tip
    int bodyPanel = 0;                      // the root panel
    int wingFold[2] = { -1, -1 };           // the folds that flap the wings
    float closure();                        // the largest loop closure error, metres (0: the crane has no loops)
    void pose();                            // sets the fold angles from the fields
};
struct OrigamiCraneOptions {
    float headSkew = 0.2f;                  // how far the head crease is slanted (a fraction of the head length): the slant turns the beak down within the neck's plane
    float size = 0.2f;
    float flap = 25;
    Color paper{ 232, 112, 120, 255 };      // the sheet's front: it ends up inside (the faces of the wings that look in)
    Color back{ 204, 50, 64, 255 };         // the sheet's back: it ends up outside, one colour for the whole bird
    float thickness = 0.0003f;
};
std::shared_ptr<OrigamiCrane> origamiCrane(const OrigamiCraneOptions& o = {});
// Adds the crane standing on y = 0 (a parent group you can move, turn and scale; the tilt that stands the keel is inside it).
Object3D* addOrigamiCrane(Scene& scene, std::shared_ptr<OrigamiCrane> crane);

}  // namespace prefab
}  // namespace g3d
}  // namespace rmtn
