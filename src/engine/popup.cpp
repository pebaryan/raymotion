// popup.cpp -- pop-up cards: every page and piece is a g3d::Sheet; poses are solved from the open angle.
// Maths in doubles; a thin V type carries vectors. See include/rmtn/popup.hpp for the model.
#include "rmtn/popup.hpp"
#include <raymath.h>
#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace rmtn {
namespace g3d {

namespace {

constexpr double kPi = 3.14159265358979323846;
struct V { double x = 0, y = 0, z = 0; };
V operator+(V a, V b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
V operator-(V a, V b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
V operator*(V a, double s) { return { a.x * s, a.y * s, a.z * s }; }
V operator*(double s, V a) { return a * s; }
V operator-(V a) { return { -a.x, -a.y, -a.z }; }
double dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V cross(V a, V b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
double len(V a) { return std::sqrt(dot(a, a)); }
V norm(V a) { const double l = len(a); return l > 0 ? a * (1 / l) : a; }
V toV(Vector3 v) { return { v.x, v.y, v.z }; }
Vector3 toF(V v) { return { (float)v.x, (float)v.y, (float)v.z }; }
double deg(double r) { return r * 180.0 / kPi; }
double rad(double d) { return d * kPi / 180.0; }

// A glue surface in doubles.
struct Fr { V o, x, y, n; };
PopupFrame toFrame(const Fr& f) { return { toF(f.o), toF(f.x), toF(f.y), toF(f.n) }; }
V frAt(const Fr& f, double u, double v) { return f.o + f.x * u + f.y * v; }

// raylib matrices: the columns m0..2, m4..6, m8..10 are the images of x, y, z; m12..14 the translation.
Matrix frameMat(V X, V Y, V Z, V T) {
    Matrix m = MatrixIdentity();
    m.m0 = (float)X.x; m.m1 = (float)X.y; m.m2 = (float)X.z;
    m.m4 = (float)Y.x; m.m5 = (float)Y.y; m.m6 = (float)Y.z;
    m.m8 = (float)Z.x; m.m9 = (float)Z.y; m.m10 = (float)Z.z;
    m.m12 = (float)T.x; m.m13 = (float)T.y; m.m14 = (float)T.z;
    return m;
}

[[noreturn]] void refuse(const std::string& what) { throw std::invalid_argument("PopupCard: " + what); }

// The signed fold angle (degrees, + = valley, the child swings to the parent's front) of a child panel about a hinge.
// dP: from the hinge into the parent's body; dC: from the hinge into the child's body (both unit, perpendicular to the
// hinge); nP: the parent's front normal. Flat paper has dC = -dP. The child's front normal comes back in nC.
double foldAngle(V dP, V dC, V nP, V* nC) {
    const double psi = std::atan2(dot(dC, nP), -dot(dC, dP));
    if (nC) *nC = nP * std::cos(psi) + dP * std::sin(psi);
    return deg(psi);
}

// ------------------------------------------------------------------ the v-fold solve
struct VSol {
    V S0, gL, gR, f, hL, hR, tauL, tauR, mL, mR;
    double angGlueL = 0, angCentre = 0, angGlueR = 0;     // fold angles, degrees
    std::string error;
};
// L is the panel on the left of the flat piece (and the root tab), R on the right. sL/sR are the surfaces they are glued on.
VSol solveV(const Fr& sL, const Fr& sR, double x0, double aL, double aR, double pL, double pR, V ref) {
    VSol r;
    const V e = sL.x;
    r.S0 = sL.o + e * x0;
    r.gL = e * std::cos(rad(aL)) + sL.y * std::sin(rad(aL));
    r.gR = e * std::cos(rad(aR)) + sR.y * std::sin(rad(aR));
    const double cL = std::cos(rad(pL)), cR = std::cos(rad(pR));
    const V n = cross(r.gL, r.gR);
    const double g = dot(r.gL, r.gR), den = dot(n, n);
    if (den < 1e-14) { r.error = "the glue lines coincide (the two pages are flat on each other); open the card a little"; return r; }
    const double p = (cL - g * cR) / (1 - g * g), q = (cR - g * cL) / (1 - g * g);
    const double rem = 1 - (p * cL + q * cR);
    if (rem < -1e-9) { r.error = "the piece cannot reach: its paper angles are too small for the glue lines"; return r; }
    const double c = std::sqrt(std::max(rem, 0.0) / den);
    const V base = r.gL * p + r.gR * q, sum = sL.n + sR.n, out = len(sum) > 0.5 ? sum : ref;
    const V f1 = base + n * c, f2 = base - n * c;
    r.f = dot(f1, out) >= dot(f2, out) ? f1 : f2;
    r.f = norm(r.f);
    const double sL_ = std::sin(rad(pL)), sR_ = std::sin(rad(pR));
    r.hL = cross(r.f, r.gL) * (1 / sL_);
    r.hR = cross(r.gR, r.f) * (1 / sR_);
    r.tauL = norm(cross(sL.n, r.gL));
    // a tab must lie on the far side of its glue line from the spine, or it would hang off the page
    if (dot(r.tauL, sL.y * std::cos(rad(aL)) - e * std::sin(rad(aL))) <= 0.05) { r.error = "the tab on the first glue line would lie across the spine"; return r; }
    r.mL = (r.f - r.gL * dot(r.f, r.gL)) * (1 / sL_);
    r.mR = (r.f - r.gR * dot(r.f, r.gR)) * (1 / sR_);
    V nC;
    r.angGlueL = foldAngle(r.tauL, r.mL, sL.n, &nC);
    const V wL = (r.gL - r.f * dot(r.gL, r.f)) * (1 / sL_), wR = (r.gR - r.f * dot(r.gR, r.f)) * (1 / sR_);
    r.angCentre = foldAngle(wL, wR, r.hL, &nC);
    if (dot(nC, r.hR) < 0.99) { r.error = "the piece would be mirrored (its front would face away from the second surface)"; return r; }
    // the tab on R lies in its surface, perpendicular to the glue line, on the side that puts its front on the surface's normal
    const V lam = norm(cross(sR.n, r.gR));
    V best = lam; double bestScore = -2; V bestN;
    for (double sgn : { 1.0, -1.0 }) {
        V nn; foldAngle(r.mR, lam * sgn, r.hR, &nn);
        if (dot(nn, sR.n) > bestScore) { bestScore = dot(nn, sR.n); best = lam * sgn; bestN = nn; }
    }
    r.tauR = best;
    r.angGlueR = foldAngle(r.mR, r.tauR, r.hR, nullptr);
    if (bestScore < 0.98) r.error = "the tab on the second glue line would not lie on its surface";
    else if (dot(r.tauR, sR.y * std::cos(rad(aR)) - e * std::sin(rad(aR))) <= 0.05) r.error = "the tab on the second glue line would lie across the spine";
    return r;
}

// ------------------------------------------------------------------ the step solve (cross-section plane)
struct StepSol {
    V PA, P1, PB;                           // the three fold axes in card space (at x = 0)
    V uA, nA, e;                            // the cross-section frame (page A's)
    V dirTabB;                              // the direction tab B lies in on page B
    double ang1 = 0, ang2 = 0, ang3 = 0;    // fold angles, degrees
    std::string error;
};
StepSol solveStep(const Fr& FA, const Fr& FB, double dA, double dB, double L1, double L2) {
    StepSol r;
    r.e = FA.x; r.uA = FA.y; r.nA = FA.n;
    auto to2 = [&](V p) { return V{ dot(p - FA.o, r.uA), dot(p - FA.o, r.nA), 0 }; };
    auto to3 = [&](V p) { return FA.o + r.uA * p.x + r.nA * p.y; };
    const V pa = V{ dA, 0, 0 }, pb = to2(FB.o + FB.y * dB);
    const V d = pb - pa;
    const double dist = len(d);
    if (dist < 1e-9) { r.error = "the glue lines of the step meet"; return r; }
    if (dist > L1 + L2 + 1e-9 || dist < std::fabs(L1 - L2) - 1e-9) { r.error = "the step cannot reach its second glue line (wall + top too short or too long for the pages' separation)"; return r; }
    const double a = (L1 * L1 - L2 * L2 + dist * dist) / (2 * dist);
    const double h = std::sqrt(std::max(L1 * L1 - a * a, 0.0));
    const V foot = pa + d * (a / dist), perp = V{ -d.y, d.x, 0 } * (1 / dist);
    const V c1 = foot + perp * h, c2 = foot - perp * h;
    const V p1 = len(c1) >= len(c2) ? c1 : c2;       // the far solution: the near one folds the step into the spine
    r.PA = to3(pa); r.P1 = to3(p1); r.PB = to3(pb);
    V nC1, nC2, nC3;
    r.ang1 = foldAngle(r.uA, norm(r.P1 - r.PA), r.nA, &nC1);
    r.ang2 = foldAngle(norm(r.PA - r.P1), norm(r.PB - r.P1), nC1, &nC2);
    const V dP3 = norm(r.P1 - r.PB);
    double bestScore = -2; V bestDir = FB.y;
    for (double sgn : { 1.0, -1.0 }) {
        V nn; foldAngle(dP3, FB.y * sgn, nC2, &nn);
        if (dot(nn, FB.n) > bestScore) { bestScore = dot(nn, FB.n); bestDir = FB.y * sgn; }
    }
    r.dirTabB = bestDir;
    r.ang3 = foldAngle(dP3, r.dirTabB, nC2, &nC3);
    if (bestScore < 0.98) r.error = "tab B would not lie on the turning page";
    return r;
}

// Euler XYZ (degrees) as the engine builds them: raymath's MatrixRotateXYZ.
Vector3 eulerTry(const Matrix& m) {
    const float cy = std::sqrt(m.m0 * m.m0 + m.m1 * m.m1);
    Vector3 e;
    if (cy > 1e-5f) {
        e.y = std::asin(std::max(-1.0f, std::min(1.0f, -m.m2)));
        e.x = std::atan2(m.m6, m.m10);
        e.z = std::atan2(m.m1, m.m0);
    } else {
        e.y = m.m2 < 0 ? (float)(kPi / 2) : (float)(-kPi / 2);
        e.z = 0;
        e.x = std::atan2(-e.y * 0 + (m.m2 < 0 ? m.m4 : -m.m4), m.m5);
    }
    return { e.x * RAD2DEG, e.y * RAD2DEG, e.z * RAD2DEG };
}
float rotDiff(const Matrix& a, const Matrix& b) {
    const float v[9] = { a.m0 - b.m0, a.m1 - b.m1, a.m2 - b.m2, a.m4 - b.m4, a.m5 - b.m5, a.m6 - b.m6, a.m8 - b.m8, a.m9 - b.m9, a.m10 - b.m10 };
    float w = 0;
    for (float x : v) w = std::max(w, std::fabs(x));
    return w;
}

}  // namespace

Vector3 eulerOfMatrix(const Matrix& m) {
    for (int attempt = 0; attempt < 2; attempt++) {
        const Matrix cand = attempt ? MatrixTranspose(m) : m;
        const Vector3 e = eulerTry(cand);
        const Matrix back = MatrixRotateXYZ({ e.x * DEG2RAD, e.y * DEG2RAD, e.z * DEG2RAD });
        if (rotDiff(back, m) < 2e-3f) return e;
    }
    // Near a gimbal pose the closed form can miss: solve MatrixRotateXYZ(e) = m by Gauss-Newton from fixed starts.
    auto resid = [&](const double* e, double* r) {
        const Matrix b = MatrixRotateXYZ({ (float)e[0], (float)e[1], (float)e[2] });
        const float v[9] = { b.m0 - m.m0, b.m1 - m.m1, b.m2 - m.m2, b.m4 - m.m4, b.m5 - m.m5, b.m6 - m.m6, b.m8 - m.m8, b.m9 - m.m9, b.m10 - m.m10 };
        for (int i = 0; i < 9; i++) r[i] = v[i];
    };
    for (int s = 0; s < 27; s++) {
        double e[3] = { (s % 3 - 1) * 1.4, ((s / 3) % 3 - 1) * 1.4, ((s / 9) % 3 - 1) * 1.4 };
        for (int it = 0; it < 30; it++) {
            double r[9], J[9][3];
            resid(e, r);
            for (int k = 0; k < 3; k++) {
                double e2[3] = { e[0], e[1], e[2] }, r2[9];
                e2[k] += 1e-4;
                resid(e2, r2);
                for (int i = 0; i < 9; i++) J[i][k] = (r2[i] - r[i]) / 1e-4;
            }
            double A[3][4] = {};
            for (int a = 0; a < 3; a++) {
                for (int b = 0; b < 3; b++) for (int i = 0; i < 9; i++) A[a][b] += J[i][a] * J[i][b];
                A[a][a] += 1e-9;
                for (int i = 0; i < 9; i++) A[a][3] -= J[i][a] * r[i];
            }
            for (int a = 0; a < 3; a++) {      // Gaussian elimination
                for (int b = a + 1; b < 3; b++) { const double f = A[b][a] / A[a][a]; for (int k = a; k < 4; k++) A[b][k] -= f * A[a][k]; }
            }
            double d[3];
            for (int a = 2; a >= 0; a--) { d[a] = A[a][3]; for (int k = a + 1; k < 3; k++) d[a] -= A[a][k] * d[k]; d[a] /= A[a][a]; }
            for (int k = 0; k < 3; k++) e[k] += d[k];
        }
        double r[9];
        resid(e, r);
        double w = 0;
        for (double q : r) w = std::max(w, std::fabs(q));
        if (w < 2e-3) return { (float)(e[0] * RAD2DEG), (float)(e[1] * RAD2DEG), (float)(e[2] * RAD2DEG) };
    }
    throw std::runtime_error("PopupCard: a pose matrix is not a rotation");
}

Vector3 PopupFrame::at(float u, float v) const {
    return { o.x + u * x.x + v * y.x, o.y + u * x.y + v * y.y, o.z + u * x.z + v * y.z };
}

// ------------------------------------------------------------------ the card
struct PopupCard::Impl {
    struct Part {
        Kind kind = Kind::VFold;
        VFold v; Step s; Pull p;
        bool swapped = false;                           // v-fold: the panel glued on the turning page is on the left of the flat piece
        std::vector<SheetPtr> sheets;
        std::vector<Matrix> world;                      // sheet object -> card space
        std::vector<Fr> surf;                           // step: top and wall1 faces (outward), at x = 0
        std::vector<PopupCard::GlueEdge> glue;          // filled by pose()
        // layout (flat, sheet coordinates)
        double r0 = 0, V0 = 0, tA = 0, L1 = 0, L2 = 0, tB = 0, Wd = 0;
        int tabAPanel = 0, tabBPanel = 0;
    };
    std::vector<Part> parts;
    SheetPtr pages[2];
    Matrix pageW[2];
    bool pagesBuilt = false;
    Fr fa, fb;                                          // the pages' inside faces at the current angle
    double aeff = 180;
};

PopupCard::PopupCard() : impl(std::make_shared<Impl>()) {}
PopupCard::~PopupCard() = default;

int PopupCard::partCount() const { return (int)impl->parts.size(); }
PopupCard::Kind PopupCard::kind(int part) const { return impl->parts.at((size_t)part).kind; }
const PopupCard::VFold& PopupCard::vfold(int part) const { return impl->parts.at((size_t)part).v; }
const PopupCard::Step& PopupCard::step(int part) const { return impl->parts.at((size_t)part).s; }
const PopupCard::Pull& PopupCard::pull(int part) const { return impl->parts.at((size_t)part).p; }
int PopupCard::sheetCount(int part) const { return (int)impl->parts.at((size_t)part).sheets.size(); }
Sheet& PopupCard::sheet(int part, int k) { return *impl->parts.at((size_t)part).sheets.at((size_t)k); }
Matrix PopupCard::sheetMatrix(int part, int k) { return impl->parts.at((size_t)part).world.at((size_t)k); }
Vector3 PopupCard::point(int part, int k, int panel, Vector2 uv, float h) {
    return Vector3Transform(sheet(part, k).point(panel, uv, h), sheetMatrix(part, k));
}
Sheet& PopupCard::page(int which) { pose(open); return *impl->pages[which & 1]; }
Matrix PopupCard::pageMatrix(int which) { pose(open); return impl->pageW[which & 1]; }
PopupFrame PopupCard::pageFrame(int which) const {
    const double a = rad(effectiveOpen());
    Fr f{ {}, { 1, 0, 0 }, { 0, 0, 1 }, { 0, 1, 0 } };
    if (which & 1) { f.y = { 0, std::sin(a), std::cos(a) }; f.n = { 0, -std::cos(a), std::sin(a) }; }
    return toFrame(f);
}
std::vector<PopupFrame> PopupCard::surfacesOf(int part) const {
    std::vector<PopupFrame> out;
    for (const Fr& f : impl->parts.at((size_t)part).surf) out.push_back(toFrame(f));
    return out;
}
std::vector<PopupCard::GlueEdge> PopupCard::glueEdges(int part) { pose(open); return impl->parts.at((size_t)part).glue; }

// ------------------------------------------------------------------ building the sheets
namespace {

SheetPtr newSheet(float T, Color front, Color back) {
    auto s = std::make_shared<Sheet>();
    s->thickness = T;
    s->gap = T * 0.1f;
    s->lift = -T / 2;                                   // the root panel's mid-plane sits at the object's y = 0
    s->paper(front, back, 0.9f);
    s->front.translucency = s->back.translucency = 0;       // stacked card layers must not go dark from light shining through them
    s->front.vertexTranslucency = s->back.vertexTranslucency = false;
    s->lightLayers = false;
    s->contactShadow = 0;
    return s;
}
const Color kPalette[6] = { { 214, 92, 70, 255 }, { 84, 150, 110, 255 }, { 232, 188, 84, 255 }, { 92, 132, 196, 255 }, { 190, 120, 170, 255 }, { 120, 120, 128, 255 } };

void ensurePages(PopupCard& c) {
    auto& m = *c.impl;
    if (m.pagesBuilt) return;
    if (!(c.width > 0 && c.depth > 0 && c.pageThickness > 0 && c.partThickness > 0)) refuse("width, depth and the thicknesses must be positive");
    for (int i = 0; i < 2; i++) {
        m.pages[i] = newSheet(c.pageThickness, i ? c.pageBackColor : c.pageColor, i ? c.pageColor : c.pageBackColor);
        m.pages[i]->rect(0, 0, c.width, c.depth);
        if (c.dressPage) c.dressPage(*m.pages[i], i);
        m.pageW[i] = MatrixIdentity();
    }
    m.pagesBuilt = true;
}

Vector2 v2(double u, double v) { return { (float)u, (float)v }; }

// Ear clipping of an outline whose fold lines run through its vertices can come out differently for different first
// vertices; rotate the outline until the sheet builds (and has `expect` panels, if given). Deterministic.
void settle(Sheet& s, int expect) {
    const std::vector<Vector2> base = s.outline;
    std::string first;
    for (size_t r = 0; r < base.size(); r++) {
        s.outline = base;
        std::rotate(s.outline.begin(), s.outline.begin() + (long)r, s.outline.end());
        s.invalidate();
        try { const int n = s.panelCount(); if (expect < 0 || n == expect) return; if (first.empty()) first = "the piece cut into " + std::to_string(n) + " panels"; }
        catch (const std::invalid_argument& e) { if (first.empty()) first = e.what(); }
    }
    s.outline = base;
    s.invalidate();
    throw std::invalid_argument(first);
}

// Builds the flat v-fold piece. Left panel L (its tab is the root), right panel R.
void buildVFold(PopupCard& c, PopupCard::Impl::Part& pt) {
    const PopupCard::VFold& v = pt.v;
    const bool sw = pt.swapped;
    const double pL = rad(sw ? v.phiB : v.phiA), pR = rad(sw ? v.phiA : v.phiB);
    const std::vector<Vector2>& profL = sw ? v.profile : (v.profileA.empty() ? v.profile : v.profileA);
    const std::vector<Vector2>& profR = sw ? (v.profileA.empty() ? v.profile : v.profileA) : v.profile;
    const double V0 = v.foldLength, Lg = v.glueLength, tw = v.tabWidth;
    pt.V0 = V0;
    if (!(V0 > 0 && Lg > 0 && tw > 0)) refuse("VFold lengths must be positive");
    if (!(v.phiA > 1 && v.phiA < 89 && v.phiB > 1 && v.phiB < 89)) refuse("VFold phiA and phiB must be between 1 and 89 degrees");
    if (!(v.alphaA > 0.5 && v.alphaA < 89.5 && v.alphaB > 0.5 && v.alphaB < 89.5)) refuse("VFold alphaA and alphaB must be between 0.5 and 89.5 degrees");
    auto checkProfile = [&](const std::vector<Vector2>& p, double phi, const char* name) {
        for (const Vector2& q : p)
            if (q.y < -1e-6 || q.y > q.x * std::tan(phi) + 1e-6 || q.x > V0 + 1e-6 || q.x < 0)
                refuse(std::string("VFold ") + name + " has a point outside the panel's wedge (0 <= w <= s tan(phi), s <= foldLength)");
    };
    checkProfile(profL, pL, "profile (left panel)");
    checkProfile(profR, pR, "profile (right panel)");
    const V s0{ 0, V0, 0 };
    const V eL{ -std::sin(pL), -std::cos(pL), 0 }, eR{ std::sin(pR), -std::cos(pR), 0 };
    const V oL{ -std::cos(pL), std::sin(pL), 0 }, oR{ std::cos(pR), std::sin(pR), 0 };
    const V gl = s0 + eL * Lg, gr = s0 + eR * Lg;
    auto P = [](V a) { return Vector2{ (float)a.x, (float)a.y }; };
    auto sw2 = [&](const Vector2& q, double side) { return Vector2{ (float)(side * q.y), (float)(V0 - q.x) }; };
    auto s = newSheet(c.partThickness, kPalette[(pt.kind == PopupCard::Kind::VFold ? c.partCount() : 0) % 6], BLANK);
    std::vector<Vector2> out;
    const double r0 = std::min(std::max((double)v.tabStart, 0.001), Lg * 0.8);   // at least 1 mm: a fold line that starts on the shared apex vertex does not triangulate
    pt.r0 = r0;
    out.push_back(P(s0)); out.push_back(P(s0 + eL * r0)); out.push_back(P(s0 + eL * r0 + oL * tw)); out.push_back(P(gl + oL * tw)); out.push_back(P(gl));
    for (const Vector2& q : profL) out.push_back(sw2(q, -1));
    out.push_back(v2(0, 0));
    for (size_t i = profR.size(); i-- > 0;) out.push_back(sw2(profR[i], 1));
    out.push_back(P(gr)); out.push_back(P(gr + oR * tw)); out.push_back(P(s0 + eR * r0 + oR * tw)); out.push_back(P(s0 + eR * r0));
    s->outline = out;
    s->invalidate();
    const double ov = 1e-4;
    s->addFold(P(s0 + eL * r0), P(gl + eL * ov), 0);
    s->addFold(v2(0, V0), v2(0, -ov), 0);
    s->addFold(P(s0 + eR * r0), P(gr + eR * ov), 0);
    if (v.dress) v.dress(*s);
    settle(*s, 4);
    s->root = s->panelAt(P(s0 + eL * ((r0 + Lg) / 2) + oL * (tw / 2)));
    pt.tabAPanel = s->root;
    pt.tabBPanel = s->panelAt(P(s0 + eR * ((r0 + Lg) / 2) + oR * (tw / 2)));
    if (s->panelCount() != 4 || pt.tabAPanel < 0 || pt.tabBPanel < 0) refuse("VFold piece did not cut into four panels (tab, panel, panel, tab); check its angles and lengths");
    pt.sheets = { s };
}

void buildStep(PopupCard& c, PopupCard::Impl::Part& pt) {
    PopupCard::Step& st = pt.s;
    if (st.wall < 0) st.wall = st.dB;
    if (st.top < 0) st.top = st.dA;
    if (!(st.x1 > st.x0 && st.x0 >= 0 && st.x1 <= c.width + 1e-6)) refuse("Step must span x0 < x1 inside the card's width");
    if (!(st.dA > 0 && st.dB > 0 && st.wall > 0 && st.top > 0 && st.tabA > 0 && st.tabB > 0)) refuse("Step distances, wall, top and tabs must be positive");
    if (st.dA > c.depth || st.dB > c.depth) refuse("Step glue lines lie beyond the pages' free edge");
    pt.Wd = st.x1 - st.x0; pt.tA = st.tabA; pt.L1 = st.wall; pt.L2 = st.top; pt.tB = st.tabB;
    const double Wd = pt.Wd, v1 = pt.tA, v2_ = v1 + pt.L1, v3 = v2_ + pt.L2, vend = v3 + pt.tB;
    auto s = newSheet(c.partThickness, kPalette[(c.partCount() + 2) % 6], BLANK);
    if (!st.outline.empty()) {
        s->outline = st.outline;
        s->invalidate();
    } else if (st.supportWidth > 0) {
        const double w = st.supportWidth;
        if (2 * w >= Wd) refuse("Step supportWidth must be less than half the span");
        const double e = 3e-4;                 // the top starts a hair beyond the fold, so no outline edge lies on a fold line
        s->outline = { v2(0, 0), v2(w, 0), v2(w, v2_ + e), v2(Wd - w, v2_ + e), v2(Wd - w, 0), v2(Wd, 0), v2(Wd, vend), v2(Wd - w, vend),
                       v2(Wd - w, v3 - e), v2(w, v3 - e), v2(w, vend), v2(0, vend) };
        s->invalidate();
    } else {
        s->rect(0, 0, (float)Wd, (float)vend);
    }
    for (const auto& w : st.windows) {
        std::vector<Vector2> hole;
        for (const Vector2& q : w) hole.push_back(v2(Wd - q.x, v2_ + q.y));
        s->addHole(hole);
    }
    const double ov = 1e-3;
    for (double v : { v1, v2_, v3 }) s->addFold(v2(-ov, v), v2(Wd + ov, v), 0);
    if (st.dress) st.dress(*s);
    const double uMid = st.supportWidth > 0 ? st.supportWidth / 2 : Wd / 2;
    const double uA = st.tabAU >= 0 ? st.tabAU : uMid, uB = st.tabBU >= 0 ? st.tabBU : uMid;
    settle(*s, -1);
    s->root = s->panelAt(v2(uA, v1 / 2));
    pt.tabAPanel = s->root;
    pt.tabBPanel = s->panelAt(v2(uB, v3 + pt.tB / 2));
    if (s->panelCount() < 4 || pt.tabAPanel < 0 || pt.tabBPanel < 0)
        refuse("Step did not cut into its panels (check the supports and windows)");
    pt.sheets = { s };
}

void buildPull(PopupCard& c, PopupCard::Impl::Part& pt) {
    const PopupCard::Pull& p = pt.p;
    if (!(p.sliderWidth > 0 && p.sliderLength > 0 && p.crank > 0 && p.link > 0 && p.stroke >= 0)) refuse("Pull dimensions must be positive");
    if (p.flap.size() < 3) refuse("Pull needs a flap outline of at least three points");
    const float T = c.partThickness;
    auto slider = newSheet(T, kPalette[4], BLANK);
    slider->rect(0, 0, p.sliderWidth, p.sliderLength);
    auto link = newSheet(T, kPalette[5], BLANK);
    const float lw = 0.006f;
    link->rect(-lw / 2, -lw / 2, lw / 2, p.link + lw / 2);
    auto flap = newSheet(T, kPalette[0], BLANK);
    flap->outline = p.flap;
    flap->invalidate();
    if (p.dress) { p.dress(*slider, 0); p.dress(*link, 1); p.dress(*flap, 2); }
    pt.sheets = { slider, link, flap };
}

}  // namespace

// ------------------------------------------------------------------ adding parts
namespace {
// Poses at a sweep of open angles to refuse infeasible geometry; the part is the last one added.
void sweepCheck(PopupCard& c, const char* what) {
    const float keep = c.open;
    for (float a = c.closedAngle; a <= 180.0f + 1e-3f; a += 2.5f) {
        try { c.pose(std::min(a, 180.0f)); }
        catch (const std::invalid_argument& e) {
            c.impl->parts.pop_back();
            c.pose(keep);
            refuse(std::string(what) + ": at open angle " + std::to_string((int)std::lround(std::min(a, 180.0f))) + " degrees, " + (std::string(e.what()).substr(11)));
        }
    }
    try { c.pose(180); } catch (const std::invalid_argument& e) { c.impl->parts.pop_back(); c.pose(keep); refuse(std::string(what) + ": at 180 degrees, " + std::string(e.what()).substr(11)); }
    c.pose(keep);
}
}  // namespace

int PopupCard::addVFold(const VFold& v) {
    ensurePages(*this);
    if (v.onPart >= 0) {
        if (v.onPart >= partCount() || impl->parts[(size_t)v.onPart].kind != Kind::Step) refuse("a VFold can only sit on a step (onPart is not one)");
        if (impl->parts[(size_t)v.onPart].s.x0 > v.x || impl->parts[(size_t)v.onPart].s.x1 < v.x) refuse("VFold apex lies outside its step's span");
    } else if (!(v.x > 0 && v.x < width)) refuse("VFold apex x must lie within the card's width");
    Impl::Part pt;
    pt.kind = Kind::VFold; pt.v = v;
    // which labelling puts the piece's front on its surfaces' normals: probe at 90 degrees
    const float keep = open;
    pose(90);
    Fr SA = impl->fa, SB = impl->fb;
    if (v.onPart >= 0) { SA = impl->parts[(size_t)v.onPart].surf.at(0); SB = impl->parts[(size_t)v.onPart].surf.at(1); }
    const VSol a = solveV(SA, SB, v.x, v.alphaA, v.alphaB, v.phiA, v.phiB, SA.n);
    const VSol b = solveV(SB, SA, v.x, v.alphaB, v.alphaA, v.phiB, v.phiA, SA.n);
    pose(keep);
    if (a.error.empty()) pt.swapped = false;
    else if (b.error.empty()) pt.swapped = true;
    else refuse("VFold: " + a.error);
    try { buildVFold(*this, pt); } catch (const std::invalid_argument& e) { if (std::string(e.what()).rfind("PopupCard", 0) == 0) throw; refuse(std::string("VFold piece: ") + e.what()); }
    impl->parts.push_back(std::move(pt));
    sweepCheck(*this, "VFold");
    return partCount() - 1;
}

int PopupCard::addStep(const Step& s) {
    ensurePages(*this);
    Impl::Part pt;
    pt.kind = Kind::Step; pt.s = s;
    try { buildStep(*this, pt); } catch (const std::invalid_argument& e) { if (std::string(e.what()).rfind("PopupCard", 0) == 0) throw; refuse(std::string("Step piece: ") + e.what()); }
    impl->parts.push_back(std::move(pt));
    sweepCheck(*this, "Step");
    return partCount() - 1;
}

int PopupCard::addLayer(Step s) {
    if (s.supportWidth <= 0) s.supportWidth = 0.012f;
    return addStep(s);
}

int PopupCard::addPull(const Pull& p) {
    ensurePages(*this);
    Impl::Part pt;
    pt.kind = Kind::Pull; pt.p = p;
    buildPull(*this, pt);
    impl->parts.push_back(std::move(pt));
    { size_t n = 0; for (auto& q : impl->parts) n += q.kind == Kind::Pull; pulls.resize(std::max(pulls.size(), n)); }
    try {
        for (int i = 0; i <= 20; i++) flapAngle(partCount() - 1, p.stroke * (float)i / 20.0f);
    } catch (const std::invalid_argument&) { impl->parts.pop_back(); throw; }
    return partCount() - 1;
}

float PopupCard::flapAngle(int part, float stroke) const {
    const Pull& p = impl->parts.at((size_t)part).p;
    const double dx = p.sliderX - p.pivot.x, dy = (depth + stroke - p.sliderLength + p.pinOffset) - p.pivot.y;
    const double R = std::sqrt(dx * dx + dy * dy), r = p.crank;
    const double K = (R * R + r * r - (double)p.link * p.link) / (2 * r);
    if (R < 1e-9 || std::fabs(K / R) > 1 + 1e-9) refuse("Pull: the link cannot reach the crank pin at stroke " + std::to_string(stroke) + " m");
    return (float)deg(std::atan2(dy, dx) + std::acos(std::max(-1.0, std::min(1.0, K / R))));
}

// ------------------------------------------------------------------ posing
namespace {
// The ideal solve puts hinges on the paper's mid-surface; a sheet with real thickness hinges (thickness + gap) / 2 off it,
// so the far tab misses its page by up to a few tenths of a millimetre. Three Gauss-Newton steps on the three fold angles
// (finite-difference Jacobian through the sheet's own queries) close that residual; the angles move by a fraction of a degree.
// Damped Gauss-Newton over any number of parameters (finite-difference Jacobian with per-parameter steps); keeps the best point.
template <class F>
void solveLeastSquares(std::vector<double>& p, const std::vector<double>& h, F res, int iterations) {
    const size_t m = p.size();
    auto cost = [](const std::vector<double>& r) { double s = 0; for (double q : r) s += q * q; return s; };
    std::vector<double> r0 = res(p);
    double c0 = cost(r0), lambda = 1e-6;
    for (int it = 0; it < iterations; it++) {
        const size_t n = r0.size();
        std::vector<double> J(n * m);
        for (size_t k = 0; k < m; k++) {
            std::vector<double> q = p;
            q[k] += h[k];
            const std::vector<double> r1 = res(q);
            for (size_t i = 0; i < n; i++) J[i * m + k] = (r1[i] - r0[i]) / h[k];
        }
        std::vector<double> A(m * (m + 1), 0.0);
        for (size_t a = 0; a < m; a++) {
            for (size_t b = 0; b < m; b++) for (size_t i = 0; i < n; i++) A[a * (m + 1) + b] += J[i * m + a] * J[i * m + b];
            for (size_t i = 0; i < n; i++) A[a * (m + 1) + m] -= J[i * m + a] * r0[i];
        }
        bool improved = false;
        for (int tryDamp = 0; tryDamp < 6 && !improved; tryDamp++, lambda *= 10) {
            std::vector<double> M = A;
            for (size_t a = 0; a < m; a++) M[a * (m + 1) + a] *= 1 + lambda;
            bool ok = true;
            for (size_t a = 0; a < m && ok; a++) {            // Gaussian elimination, partial pivoting
                size_t best = a;
                for (size_t b = a + 1; b < m; b++) if (std::fabs(M[b * (m + 1) + a]) > std::fabs(M[best * (m + 1) + a])) best = b;
                if (std::fabs(M[best * (m + 1) + a]) < 1e-300) { ok = false; break; }
                if (best != a) for (size_t k = 0; k <= m; k++) std::swap(M[a * (m + 1) + k], M[best * (m + 1) + k]);
                for (size_t b = a + 1; b < m; b++) {
                    const double f = M[b * (m + 1) + a] / M[a * (m + 1) + a];
                    for (size_t k = a; k <= m; k++) M[b * (m + 1) + k] -= f * M[a * (m + 1) + k];
                }
            }
            if (!ok) continue;
            std::vector<double> x(m);
            for (size_t a = m; a-- > 0;) {
                double s = M[a * (m + 1) + m];
                for (size_t k = a + 1; k < m; k++) s -= M[a * (m + 1) + k] * x[k];
                x[a] = s / M[a * (m + 1) + a];
            }
            std::vector<double> q = p;
            for (size_t k = 0; k < m; k++) q[k] += std::max(-5 * h[k] * 250, std::min(5 * h[k] * 250, x[k]));
            const std::vector<double> r1 = res(q);
            const double c1 = cost(r1);
            if (c1 < c0) { p = q; r0 = r1; c0 = c1; improved = true; lambda = std::max(1e-9, lambda / 10); }
        }
        if (!improved) break;
    }
}

template <class F>
void refineAngles(Sheet& sh, F res) {
    float* ang[3] = { &sh.fold(0).angle, &sh.fold(1).angle, &sh.fold(2).angle };
    for (int it = 0; it < 4; it++) {
        const std::vector<double> r0 = res();
        const size_t n = r0.size();
        std::vector<double> J(n * 3);
        for (int k = 0; k < 3; k++) {
            const float keep = *ang[k];
            *ang[k] = keep + 0.02f;
            const std::vector<double> r1 = res();
            *ang[k] = keep;
            for (size_t i = 0; i < n; i++) J[i * 3 + (size_t)k] = (r1[i] - r0[i]) / 0.02;
        }
        double A[3][3] = {}, b[3] = {};
        for (size_t i = 0; i < n; i++)
            for (int p = 0; p < 3; p++) {
                b[p] -= J[i * 3 + (size_t)p] * r0[i];
                for (int q = 0; q < 3; q++) A[p][q] += J[i * 3 + (size_t)p] * J[i * 3 + (size_t)q];
            }
        const double tr = A[0][0] + A[1][1] + A[2][2];
        for (int p = 0; p < 3; p++) A[p][p] += 1e-9 * tr;
        const double det = A[0][0] * (A[1][1] * A[2][2] - A[1][2] * A[2][1]) - A[0][1] * (A[1][0] * A[2][2] - A[1][2] * A[2][0]) + A[0][2] * (A[1][0] * A[2][1] - A[1][1] * A[2][0]);
        if (!(std::fabs(det) > 1e-12 * tr * tr * tr)) return;
        double x[3];
        for (int c = 0; c < 3; c++) {
            double M[3][3];
            for (int p = 0; p < 3; p++) for (int q = 0; q < 3; q++) M[p][q] = q == c ? b[p] : A[p][q];
            x[c] = (M[0][0] * (M[1][1] * M[2][2] - M[1][2] * M[2][1]) - M[0][1] * (M[1][0] * M[2][2] - M[1][2] * M[2][0]) + M[0][2] * (M[1][0] * M[2][1] - M[1][1] * M[2][0])) / det;
        }
        for (int k = 0; k < 3; k++) *ang[k] += (float)std::max(-5.0, std::min(5.0, x[k]));
    }
}

Matrix objToCard(Sheet& s, const Matrix& flatToCard) {
    return MatrixMultiply(MatrixInvert(s.panelMatrix(s.rootPanel())), flatToCard);
}
}  // namespace

void PopupCard::pose(float openDegrees) {
    open = openDegrees;
    ensurePages(*this);
    auto& m = *impl;
    const double a = rad(effectiveOpen());
    m.aeff = deg(a);
    m.fa = { { 0, 0, 0 }, { 1, 0, 0 }, { 0, 0, 1 }, { 0, 1, 0 } };
    m.fb = { { 0, 0, 0 }, { 1, 0, 0 }, { 0, std::sin(a), std::cos(a) }, { 0, -std::cos(a), std::sin(a) } };
    const double Tp = pageThickness, Tq = partThickness;
    const V e{ 1, 0, 0 };
    m.pageW[0] = objToCard(*m.pages[0], frameMat(e, m.fa.n, m.fa.y, m.fa.n * (-Tp / 2)));
    m.pageW[1] = objToCard(*m.pages[1], frameMat(e, m.fb.n, -m.fb.y, m.fb.y * (double)depth - m.fb.n * (Tp / 2)));
    int pullIndex = 0;
    for (size_t i = 0; i < m.parts.size(); i++) {
        Impl::Part& pt = m.parts[i];
        pt.world.assign(pt.sheets.size(), MatrixIdentity());
        pt.glue.clear();
        if (pt.kind == Kind::VFold) {
            const VFold& v = pt.v;
            Fr SA = m.fa, SB = m.fb;
            if (v.onPart >= 0) { SA = m.parts[(size_t)v.onPart].surf.at(0); SB = m.parts[(size_t)v.onPart].surf.at(1); }
            const Fr& sL = pt.swapped ? SB : SA;
            const Fr& sR = pt.swapped ? SA : SB;
            const double aL = pt.swapped ? v.alphaB : v.alphaA, aR = pt.swapped ? v.alphaA : v.alphaB;
            const double pL = pt.swapped ? v.phiB : v.phiA, pR = pt.swapped ? v.phiA : v.phiB;
            const VSol r = solveV(sL, sR, v.x, aL, aR, pL, pR, SA.n);
            if (!r.error.empty()) refuse(r.error);
            Sheet& sh = *pt.sheets[0];
            sh.fold(0).angle = (float)r.angGlueL; sh.fold(1).angle = (float)r.angCentre; sh.fold(2).angle = (float)r.angGlueR;
            const double c = std::cos(rad(pL)), s = std::sin(rad(pL));
            const V uh = -(r.gL * s + r.tauL * c), vh = -(r.gL * c - r.tauL * s);
            pt.world[0] = objToCard(sh, frameMat(uh, sL.n, vh, r.S0 + sL.n * (Tq / 2) - vh * pt.V0));
            {   // Thick paper cannot close both glue lines exactly with rigid panels and three hinge angles: fit the three fold
                // angles and the root's pose (nine numbers) so both tabs lie flat on their surfaces with their glue lines on the wanted lines.
                const double cr = std::cos(rad(pR)), sr = std::sin(rad(pR));
                const double tw = v.tabWidth;
                const Vector2 s0u = v2(pt.r0 * sr, pt.V0 - pt.r0 * cr), gru = v2(v.glueLength * sr, pt.V0 - v.glueLength * cr);
                const Vector2 cu = v2(gru.x + cr * tw, gru.y + sr * tw), du = v2(s0u.x + cr * tw, s0u.y + sr * tw);
                const Vector2 s0l = v2(-pt.r0 * s, pt.V0 - pt.r0 * c), grl = v2(-v.glueLength * s, pt.V0 - v.glueLength * c);
                const Vector2 cl = v2(grl.x - c * tw, grl.y + s * tw), dl = v2(s0l.x - c * tw, s0l.y + s * tw);
                const V waR = frAt(sR, v.x + pt.r0 * std::cos(rad(aR)), pt.r0 * std::sin(rad(aR))), wbR = frAt(sR, v.x + v.glueLength * std::cos(rad(aR)), v.glueLength * std::sin(rad(aR)));
                const V waL = frAt(sL, v.x + pt.r0 * std::cos(rad(aL)), pt.r0 * std::sin(rad(aL))), wbL = frAt(sL, v.x + v.glueLength * std::cos(rad(aL)), v.glueLength * std::sin(rad(aL)));
                const int tb = pt.tabBPanel, ta = pt.tabAPanel;
                // Tab L is the root, placed exactly. Tab R is glued exactly too: its hinge gives (Fold::give, six numbers) by whatever the
                // three rigid panels cannot reach, and the three fold angles are chosen so that give is as small as possible.
                const int fg = sh.panelFold(tb);
                std::vector<double> prm(15, 0.0);
                prm[0] = r.angGlueL; prm[1] = r.angCentre; prm[2] = r.angGlueR;
                const std::vector<double> step = { 0.02, 0.02, 0.02, 2e-6, 2e-6, 2e-6, 2e-5, 2e-5, 2e-5, 2e-6, 2e-6, 2e-6, 2e-5, 2e-5, 2e-5 };
                auto residual = [&](const std::vector<double>& p) {
                    sh.fold(0).angle = (float)p[0]; sh.fold(1).angle = (float)p[1]; sh.fold(2).angle = (float)p[2];
                    for (int k = 0; k < 6; k++) { sh.fold(fg).give[k] = (float)p[3 + (size_t)k]; sh.fold(0).give[k] = (float)p[9 + (size_t)k]; }
                    std::vector<double> rr;
                    const double W = 1e4;                                     // glue is a hard constraint, the give a soft one
                    const V q0 = toV(point((int)i, 0, tb, s0u, (float)-Tq / 2)), q1 = toV(point((int)i, 0, tb, gru, (float)-Tq / 2));
                    for (const V& d : { q0 - waR, q1 - wbR }) { rr.push_back(W * d.x); rr.push_back(W * d.y); rr.push_back(W * d.z); }
                    for (Vector2 q : { cu, du }) rr.push_back(W * dot(toV(point((int)i, 0, tb, q, (float)-Tq / 2)) - sR.o, sR.n));
                    for (int k = 0; k < 3; k++) rr.push_back(p[3 + (size_t)k]);
                    for (int k = 0; k < 3; k++) rr.push_back(p[6 + (size_t)k] * 0.05);
                    for (int k = 0; k < 3; k++) rr.push_back(p[9 + (size_t)k]);
                    for (int k = 0; k < 3; k++) rr.push_back(p[12 + (size_t)k] * 0.05);
                    return rr;
                };
                solveLeastSquares(prm, step, residual, 30);
                residual(prm);
                (void)cl; (void)dl; (void)grl; (void)s0l; (void)waL; (void)wbL; (void)ta;
            }
            // glue edges: on the root tab (left) and on tab R
            const double cR = std::cos(rad(pR)), sR_ = std::sin(rad(pR));
            const Vector2 s0L = v2(-pt.r0 * s, pt.V0 - pt.r0 * c), s0R = v2(pt.r0 * sR_, pt.V0 - pt.r0 * cR);
            const Vector2 gLf = v2(-v.glueLength * s, pt.V0 - v.glueLength * c), gRf = v2(v.glueLength * sR_, pt.V0 - v.glueLength * cR);
            auto edge = [&](int panel, Vector2 a0, Vector2 a1, const Fr& surf, double alpha) {
                GlueEdge g;
                g.panel = panel; g.uvA = a0; g.uvB = a1;
                g.a = point((int)i, 0, panel, a0, -Tq / 2); g.b = point((int)i, 0, panel, a1, -Tq / 2);
                g.wantA = toF(frAt(surf, v.x + pt.r0 * std::cos(rad(alpha)), pt.r0 * std::sin(rad(alpha))));
                g.wantB = toF(frAt(surf, v.x + v.glueLength * std::cos(rad(alpha)), v.glueLength * std::sin(rad(alpha))));
                g.surface = toFrame(surf);
                pt.glue.push_back(g);
            };
            edge(pt.tabAPanel, s0L, gLf, sL, aL);
            edge(pt.tabBPanel, s0R, gRf, sR, aR);
        } else if (pt.kind == Kind::Step) {
            const Step& st = pt.s;
            const StepSol r = solveStep(m.fa, m.fb, st.dA, st.dB, st.wall, st.top);
            if (!r.error.empty()) refuse(r.error);
            Sheet& sh = *pt.sheets[0];
            sh.fold(0).angle = (float)r.ang1; sh.fold(1).angle = (float)r.ang2; sh.fold(2).angle = (float)r.ang3;
            const V B0 = m.fa.o + e * (double)st.x1 + r.uA * (double)st.dA + r.nA * (Tq / 2);
            pt.world[0] = objToCard(sh, frameMat(-e, r.nA, -r.uA, B0 + r.uA * pt.tA));
            const double vA = pt.tA, vB = pt.tA + pt.L1 + pt.L2;
            {   // close the thickness residual on tab B (see refineAngles)
                const int tb = pt.tabBPanel;
                const V wa = frAt(m.fb, st.x1, st.dB), wb = frAt(m.fb, st.x0, st.dB);
                refineAngles(sh, [&] {
                    std::vector<double> rr;
                    const V a0 = toV(point((int)i, 0, tb, v2(0, vB), (float)-Tq / 2)), a1 = toV(point((int)i, 0, tb, v2(pt.Wd, vB), (float)-Tq / 2));
                    for (const V& d : { a0 - wa, a1 - wb }) { rr.push_back(d.x); rr.push_back(d.y); rr.push_back(d.z); }
                    for (double u : { 0.0, pt.Wd }) rr.push_back(dot(toV(point((int)i, 0, tb, v2(u, vB + pt.tB), (float)-Tq / 2)) - m.fb.o, m.fb.n));
                    return rr;
                });
            }
            for (int side = 0; side < 2; side++) {
                GlueEdge g;
                const double vv = side ? vB : vA;
                g.panel = side ? pt.tabBPanel : pt.tabAPanel;
                g.uvA = v2(0, vv); g.uvB = v2(pt.Wd, vv);
                g.a = point((int)i, 0, g.panel, g.uvA, -Tq / 2); g.b = point((int)i, 0, g.panel, g.uvB, -Tq / 2);
                const Fr& surf = side ? m.fb : m.fa;
                const double d = side ? st.dB : st.dA;
                g.wantA = toF(frAt(surf, st.x1, d)); g.wantB = toF(frAt(surf, st.x0, d));
                g.surface = toFrame(surf);
                pt.glue.push_back(g);
            }
            // faces offered to children: the top and the first wall, outward
            const V cen = (m.fa.o + r.PA + r.P1 + r.PB) * 0.25;
            auto face = [&](V towards, V from) {
                Fr f; f.o = r.P1; f.x = e; f.y = norm(towards - from);
                V n = norm(cross(e, f.y));
                const V mid = (from + towards) * 0.5;
                if (dot(n, mid - cen) < 0) n = -n;
                f.n = n;
                return f;
            };
            pt.surf = { face(r.PB, r.P1), face(r.PA, r.P1) };
            {   // the children glue on the strip's outer faces: planes of the panels as built (half a thickness off their mid-planes), meeting where the strip folds
                Sheet& ps = *pt.sheets[0];
                const double um = std::min(0.003, pt.Wd * 0.25), hh = 0.002;
                const double vt = pt.tA + pt.L1 + pt.L2 * 0.5, vw = pt.tA + pt.L1 * 0.5;
                auto plane = [&](int panel, double um, double vm, const Fr& old, V& onPlane) {
                    const Vector2 q0 = v2(um, vm);
                    const V a0 = toV(point((int)i, 0, panel, q0, 0)), a1 = toV(point((int)i, 0, panel, v2(um + hh, vm), 0)), a2 = toV(point((int)i, 0, panel, v2(um, vm + hh), 0));
                    V n = norm(cross(a1 - a0, a2 - a0));
                    if (dot(n, old.n) < 0) n = -n;
                    onPlane = a0 + n * (Tq / 2);
                    return n;
                };
                const double umA = pt.s.tabAU >= 0 ? pt.s.tabAU : um, umB = pt.s.tabBU >= 0 ? pt.s.tabBU : um;
                const int pTop = ps.panelAt(v2(umB, vt)), pWall = ps.panelAt(v2(umA, vw));
                V oT, oW;
                const V nT = plane(pTop, umB, vt, pt.surf[0], oT), nW = plane(pWall, umA, vw, pt.surf[1], oW);
                // the corner: on both planes and in the plane through the old corner perpendicular to the spine
                const double d1 = dot(nT, oT), d2 = dot(nW, oW), d3 = dot(e, r.P1);
                const double det = dot(nT, cross(nW, e));
                if (std::fabs(det) > 1e-9) {
                    const V corner = (cross(nW, e) * d1 + cross(e, nT) * d2 + cross(nT, nW) * d3) * (1.0 / det);
                    Fr& f0 = pt.surf[0]; Fr& f1 = pt.surf[1];
                    f0.n = nT; f1.n = nW; f0.o = corner; f1.o = corner;
                    f0.y = norm(cross(nT, e)); if (dot(f0.y, r.PB - r.P1) < 0) f0.y = -f0.y;
                    f1.y = norm(cross(nW, e)); if (dot(f1.y, r.PA - r.P1) < 0) f1.y = -f1.y;
                }
            }
        } else {
            const Pull& p = pt.p;
            const double s = (size_t)pullIndex < pulls.size() ? pulls[(size_t)pullIndex] : 0.0;
            pullIndex++;
            const double th = rad(flapAngle((int)i, (float)s));
            const Fr& A = m.fa;
            auto at = [&](double x, double y) { return A.o + A.x * x + A.y * y; };
            const V n = A.n;
            const double hS = Tq * 1.5, hL = Tq * 4.0, hF = Tq * 6.5;
            const V sliderO = at(p.sliderX - p.sliderWidth / 2, depth + s - p.sliderLength);
            pt.world[0] = objToCard(*pt.sheets[0], frameMat(A.x, n, A.y, sliderO + n * hS));
            const V P = at(p.sliderX, depth + s - p.sliderLength + p.pinOffset);
            const V Q = at(p.pivot.x + p.crank * std::cos(th), p.pivot.y + p.crank * std::sin(th));
            const V vh = norm(Q - P);
            pt.world[1] = objToCard(*pt.sheets[1], frameMat(cross(n, vh), n, vh, P + n * hL));
            const V uf = A.x * std::cos(th) + A.y * std::sin(th), vf = A.y * std::cos(th) - A.x * std::sin(th);
            pt.world[2] = objToCard(*pt.sheets[2], frameMat(uf, n, vf, at(p.pivot.x, p.pivot.y) + n * hF));
        }
    }
}

// ------------------------------------------------------------------ the scene
Object3D* addPopupCard(Object3D& parent, PopupCardPtr card) {
    if (!card) throw std::invalid_argument("PopupCard: addPopupCard needs a card");
    card->pose(card->open);
    Object3D* g = parent.add();
    g->name = "popup-card";
    auto objs = std::make_shared<std::vector<Object3D*>>();
    for (int i = 0; i < 2; i++) objs->push_back(addSheet(*g, card->impl->pages[i]));
    for (auto& pt : card->impl->parts) for (auto& s : pt.sheets) objs->push_back(addSheet(*g, s));
    auto apply = [card, objs] {
        size_t k = 0;
        auto set = [&](const Matrix& m) {
            Object3D* o = (*objs)[k++];
            o->position = { m.m12, m.m13, m.m14 };
            o->rotation = eulerOfMatrix(m);
        };
        set(card->impl->pageW[0]); set(card->impl->pageW[1]);
        for (auto& pt : card->impl->parts) for (auto& m : pt.world) set(m);
    };
    apply();
    g->up = [card, apply](int t, Object3D&) {
        if (card->up) card->up(t, *card);
        card->pose(card->open);
        apply();
    };
    return g;
}
Object3D* addPopupCard(Scene& scene, PopupCardPtr card) {
    Object3D* o = scene.add();
    Object3D* g = addPopupCard(*o, std::move(card));
    (void)g;
    return o;
}

}  // namespace g3d
}  // namespace rmtn

namespace rmtn {
namespace g3d {
// Paper for a page (part -2 fixed, -1 turning) or a piece: the paper look with the settings stacked card layers need. Sheet::paper turns the
// light-through-layers share and the contact skirt on; a card's stacked flat layers must stay opaque and as bright as the page beside them.
void PopupCard::paper(int part, int k, Color front, Color back) {
    Sheet& s = part < 0 ? page(part + 2) : sheet(part, k);
    s.paper(front, back, 0.9f);
    s.front.translucency = s.back.translucency = 0; s.front.vertexTranslucency = s.back.vertexTranslucency = false; s.lightLayers = false; s.contactShadow = 0;
}
}  // namespace g3d
}  // namespace rmtn
