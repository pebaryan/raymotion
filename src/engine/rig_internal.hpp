// Shared by the rig's 3D builder and 2D puppet: shape surfaces, limb curves, colours.
#pragma once
#include "rmtn/rig.hpp"
#include <raymath.h>
#include <algorithm>
#include <cmath>
#include <vector>

namespace rmtn {
namespace rig {
namespace detail {

inline float spow(float v, float e) { return (v < 0 ? -1.f : 1.f) * std::pow(std::fabs(v), e); }

// The point of the unit superellipse |x|^(2/e) + |y|^(2/e) = 1 in direction `g` (radians
// from the x axis): (cos g, sin g) scaled onto the curve. Sampling by direction spreads
// vertices evenly round boxy shapes, and it stays exact where cos or sin is ~0 (raising
// those to 1/e directly would fold the surface along its axes).
inline Vector2 superDir(float g, float e) {
    const float c = std::cos(g), s = std::sin(g), q = 2 / e;
    const float n = std::pow(std::pow(std::fabs(c), q) + std::pow(std::fabs(s), q), 1 / q);
    return { c / n, s / n };
}

// A point of a Super prim in its own frame (centred, before at/rot): latitude `lat`
// (-pi/2 bottom .. pi/2 top) and longitude `lon` (0 = +x, pi/2 = +z front), both
// directions from the centre.
inline Vector3 superPoint(const Prim& p, float lat, float lon) {
    const float eV = std::max(0.08f, p.squareV), eH = std::max(0.08f, p.squareH);
    const Vector2 v = superDir(lat, eV), h = superDir(lon, eH);
    const float A = p.size.x / 2, B = p.size.y / 2, C = p.size.z / 2;
    const float y = B * v.y;
    const float k = 1 + (p.taper - 1) * (y / std::max(1e-6f, B) + 1) / 2;   // bottom 1 .. top `taper`
    return { A * v.x * h.x * k, y, C * v.x * h.y * k };
}

// The latitude range a Super covers (from/to are sines).
inline float latFrom(const Prim& p) { return std::asin(std::clamp(p.from, -1.f, 1.f)); }
inline float latTo(const Prim& p) { return std::asin(std::clamp(p.to, -1.f, 1.f)); }

// A prim's frame relative to its joint, scaled about its centre by `pop`.
inline Matrix primMatrix(const Prim& p, float pop) {
    return MatrixMultiply(MatrixMultiply(MatrixScale(pop, pop, pop), MatrixRotateXYZ(Vector3Scale(p.rot, DEG2RAD))),
                          MatrixTranslate(p.at.x, p.at.y, p.at.z));
}

// A limb's centreline from joint a through b to c, `n` + 1 points: a polyline at
// softness 0, the quadratic through b at 1 (it passes b at the same share of its length).
inline std::vector<Vector3> tubeCurve(const Frames& f, const Prim& p, int n) {
    const Vector3 A = position(f, p.a), B = position(f, p.b), C = position(f, p.c);
    const float l1 = Vector3Distance(A, B), l2 = Vector3Distance(B, C);
    const float tau = std::clamp(l1 / std::max(1e-6f, l1 + l2), 0.15f, 0.85f);
    const float w = std::clamp(p.softness, 0.f, 1.f) * 0.9f + 0.1f;
    const Vector3 Q = Vector3Scale(Vector3Subtract(Vector3Subtract(B, Vector3Scale(A, (1 - tau) * (1 - tau))), Vector3Scale(C, tau * tau)),
                                   1 / (2 * tau * (1 - tau)));
    std::vector<Vector3> pts;
    for (int i = 0; i <= n; i++) {
        const float t = (float)i / n, mt = 1 - t;
        const Vector3 bez = Vector3Add(Vector3Add(Vector3Scale(A, mt * mt), Vector3Scale(Q, 2 * mt * t)), Vector3Scale(C, t * t));
        const Vector3 lin = t <= tau ? Vector3Lerp(A, B, t / tau) : Vector3Lerp(B, C, (t - tau) / (1 - tau));
        pts.push_back(Vector3Lerp(lin, bez, w));
    }
    return pts;
}

// ---- locks of hair. A point of the path, `sway` the displacement of its end (joint frame).
inline Vector3 lockPoint(const Prim& p, float t, Vector3 sway) {
    const float m = 1 - t;
    Vector3 q = Vector3Add(Vector3Add(Vector3Scale(p.at, m * m * m), Vector3Scale(p.p1, 3 * m * m * t)),
                           Vector3Add(Vector3Scale(p.p2, 3 * m * t * t), Vector3Scale(p.p3, t * t * t)));
    q = Vector3Add(q, Vector3Scale(sway, t * t));
    if (p.coil > 0) {
        const float a = 2 * PI * p.turns * t, r = p.coil * std::min(1.f, t * 4);
        q.x += r * std::cos(a); q.z += r * std::sin(a);
    }
    return q;
}
// The lock as `rings` + 1 cross-sections of `sides` points, root to tip.
// A coil needs enough sections per turn to stay round.
inline int lockRings(const Prim& p, int plain) { return p.coil > 0 ? plain + (int)std::ceil(p.turns * 12) : plain; }
struct LockShape { std::vector<Vector3> centre, ring; int rings = 0, sides = 0; };
inline LockShape lockShape(const Prim& p, float pop, Vector3 sway, int rings, int sides) {
    LockShape s;
    s.rings = rings; s.sides = std::max(3, sides);
    Vector3 side{ 1, 0, 0 };
    for (int i = 0; i <= rings; i++) {
        const float t = (float)i / rings;
        const Vector3 q = lockPoint(p, t, sway);
        Vector3 d = Vector3Subtract(lockPoint(p, std::min(1.f, t + 0.02f), sway), lockPoint(p, std::max(0.f, t - 0.02f), sway));
        d = Vector3Length(d) > 1e-7f ? Vector3Normalize(d) : Vector3{ 0, -1, 0 };
        Vector3 out = Vector3Subtract(q, p.core);
        out = Vector3Subtract(out, Vector3Scale(d, Vector3DotProduct(out, d)));
        if (Vector3Length(out) < 1e-5f) out = Vector3Perpendicular(d);
        out = Vector3Normalize(out);
        Vector3 across = Vector3CrossProduct(d, out);
        if (i > 0 && Vector3DotProduct(across, side) < 0) { across = Vector3Negate(across); out = Vector3Negate(out); }
        side = across;
        const float width = (1 + (p.tip - 1) * t * t) * (1 + p.belly * std::sin(PI * t)) * (0.25f + 0.75f * std::min(1.f, t * 5));
        const float a = p.size.x / 2 * width * pop, b = p.size.z / 2 * width * pop;
        const Vector3 c = Vector3Scale(q, pop);
        s.centre.push_back(c);
        for (int k = 0; k < s.sides; k++) {
            const float phi = 2 * PI * (k + 0.5f) / s.sides, sn = std::sin(phi);
            // Flatter against the head than on top.
            s.ring.push_back(Vector3Add(c, Vector3Add(Vector3Scale(across, a * std::cos(phi)), Vector3Scale(out, b * sn * (sn < 0 ? 0.55f : 1.f)))));
        }
    }
    return s;
}
// How far a lock's end is from where it would sit rigidly, at `seconds`: it trails the
// head's recent motion, hangs towards the ground when the head tips and stirs a little.
// In the joint's frame; a pure function of the time.
inline Vector3 lockSway(const Character& ch, double seconds, const Prim& p) {
    if (p.sway <= 0) return { 0, 0, 0 };
    const Build& b = ch.lookAt(seconds).build;
    const Matrix now = solve(b, ch.poseAt(seconds))[(size_t)p.joint];
    const Vector3 tipNow = Vector3Transform(p.p3, now);
    Vector3 d{ 0, 0, 0 };
    for (const double lag : { 0.09, 0.18 }) {
        const Matrix then = solve(b, ch.poseAt(std::max(0.0, seconds - lag)))[(size_t)p.joint];
        d = Vector3Add(d, Vector3Scale(Vector3Subtract(Vector3Transform(p.p3, then), tipNow), 0.5f));
    }
    const float length = Vector3Distance(p.at, p.p3);
    const Vector3 o = Vector3Transform({ 0, 0, 0 }, now);
    const Vector3 up = Vector3Subtract(Vector3Transform({ 0, 1, 0 }, now), o);
    d = Vector3Add(d, Vector3Scale(Vector3Subtract(up, { 0, 1, 0 }), length * 0.45f));   // hang
    const float phase = p.p3.x * 40 + p.p3.z * 23;
    d.x += length * 0.03f * std::sin((float)seconds * 1.9f + phase);
    d = Vector3Scale(d, std::min(1.5f, p.sway));
    const float limit = length * 0.45f, len = Vector3Length(d);
    if (len > limit) d = Vector3Scale(d, limit / len);
    // Character space to the joint's frame: the rotation's transpose.
    return Vector3Transform(d, MatrixTranspose(MatrixMultiply(now, MatrixTranslate(-o.x, -o.y, -o.z))));
}

// An outfit's dominant colour over a part's strip (v0..v1 of its region): what a flat fill
// shows when it cannot carry the texture. Cached by outfit id.
Color outfitColor(const Outfit& o, Region r, float v0, float v1);
// A Paint::Label face: `bg` filled over `box` (when `fill`), then `text` (lines split at
// \n) centred and fitted, in ink that reads on `bg`.
void drawLabel(const Ctx& c, Rectangle box, const std::string& text, Color bg, bool fill = true);
// The dominant colour of each of `n` rows down that strip, top first: horizontal stripes
// survive, a small motif does not. Cached by outfit id.
std::vector<Color> outfitRows(const Outfit& o, Region r, float v0, float v1, int n);

// The lit strands of a head of hair: the same hue, brighter (a lift toward white would grey it).
inline Color sheen(Color c) {
    const float lum = (0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b) / 255.f;
    const float k = 1.f + 0.55f - 0.3f * lum - 0.2f * lum * lum;
    const float add = 22.f * (1.f - lum);
    auto up = [&](unsigned char v) { return (unsigned char)std::min(246.f, v * k + add); };
    return Color{ up(c.r), up(c.g), up(c.b), c.a };
}

inline Color paintColor(const Look& l, const Prim& p) {
    switch (p.paint) {
    case Paint::Skin: case Paint::Face: return l.skin;
    case Paint::Hair: return l.hairColor;
    case Paint::HairLight: return sheen(l.hairColor);
    case Paint::Shoes: return l.shoes;
    case Paint::Accent: return l.accent;
    case Paint::Metal: return l.metal;
    case Paint::Dark: return l.dark;
    case Paint::Fixed: case Paint::Label: return p.color;
    case Paint::Outfit:
        return outfitColor(l.outfit, p.region, p.v0, p.v1);
    }
    return WHITE;
}

// ---- props sized to the body that uses them (shared by the parts and the clips that pose
// hands and feet on them). k scales real sizes to the build: 1 for a 1.75 m figure.
inline float propScale(const Build& b) { return b.height() / 1.75f; }
inline float hipHeight(const Build& b) { return b.ankle + b.shin + b.thigh; }
struct BoardGeom { float top, length, width, wheel; };          // skateboard along x
inline BoardGeom boardGeom(const Build& b) {
    const float k = propScale(b);
    return { 0.11f * k, 0.80f * k, 0.21f * k, 0.028f * k };
}
struct ScooterGeom { float top, length, width, wheel, barY, barZ, barW; };   // along +z
inline ScooterGeom scooterGeom(const Build& b) {
    const float k = propScale(b);
    ScooterGeom g{ 0.09f * k, 0.56f * k, 0.13f * k, 0.05f * k, 0, 0, 0 };
    g.barY = g.top + hipHeight(b) + b.torso.y * 0.22f;         // about the navel
    g.barZ = g.length * 0.5f + 0.04f * k;
    g.barW = std::max(b.torso.x * 1.5f, 0.42f * k);
    return g;
}
// A placard: its pole runs up through the fists (the upper fist `grip` from the bottom,
// at height `hand` when held up), long enough that the board clears the bearer's head.
struct SignGeom { float pole, grip, width, height, radius, hand; };
inline SignGeom signGeom(const Build& b) {
    const float k = propScale(b);
    SignGeom g{ 0, 0.30f * k, 0.62f * k, 0.44f * k, 0.016f * k, 0 };
    const float shoulder = hipHeight(b) + b.hips / 2 + b.torso.y - b.armRadius * 1.2f;
    g.hand = shoulder + 0.42f * (b.upperArm + b.forearm);
    g.pole = b.height() + 0.06f * k - g.hand + g.height + g.grip;
    return g;
}
struct ShieldGeom { float width, height, below; };               // `below`: under the fist
inline ShieldGeom shieldGeom(const Build& b) {
    const float k = propScale(b);
    return { 0.56f * k, 1.0f * k, 0.55f * k };
}

// The slot keys in drawing order.
// The animal parts (rig_creature.cpp), added to the registry with the built-ins.
void creatureParts(std::map<std::string, PartDef>& registry);
// A pose carried by a character's mounts (rig_act.cpp).
Pose mounted(const Character& ch, double seconds, Pose p);
// Apes (rig_ape.cpp): their head parts, their looks (false: not an ape) and knuckle-walking.
void apeParts(std::map<std::string, PartDef>& registry);
bool apeLook(const std::string& species, Look& look);
float knuckleCadence(const Build& b);
float knuckleSpeed(const Build& b, float cadence);
// Birds and dinosaurs (rig_bird.cpp).
void birdParts(std::map<std::string, PartDef>& registry);
bool birdLook(const std::string& species, Look& look);
bool isBiped(const Build& b);
float bipedCadence(const Build& b, Gait g);
float bipedSpeed(const Build& b, Gait g, float cadence);
Clip bipedStand(const Build& b);
Clip bipedGait(const Build& b, Gait g, float cadence);
// Snakes and fish (rig_chain.cpp).
void chainParts(std::map<std::string, PartDef>& registry);
bool chainLook(const std::string& species, Look& look);
bool isChain(const Build& b);
float chainCadence(const Build& b, Gait g);
float chainSpeed(const Build& b, Gait g, float cadence);
Clip chainStand(const Build& b);
Clip chainGaitClip(const Build& b, Gait g, float cadence);

inline const std::vector<std::string>& slotKeys() {
    static const std::vector<std::string> keys = { "head", "hair", "hat", "torso", "hips", "armL", "armR", "handL", "handR",
                                                   "legL", "legR", "footL", "footR", "extra", "holdL", "holdR",
                                                   "ride" };
    return keys;
}

} // namespace detail
} // namespace rig
} // namespace rmtn
