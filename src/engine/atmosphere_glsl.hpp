// atmosphere_glsl.hpp -- the shader of Scene::atmosphere (docs/planet.md, S2). Included by scene3d.cpp inside g3d.
//
// One full-screen pass over the finished opaque scene (colour and depth, either kind of depth): for every pixel
// it integrates single scattering (Rayleigh, Mie, ozone) along the view ray from the camera to the surface or
// the scene, or out of the air into space, and returns scene x transmittance + scattered light. Space behind
// the air is a star field, the Milky Way, the sun's disc with its glare and an optional Moon. A cloud shell at
// the cloud layer's height, from a cover map, is composited under the air for the far view.
//
// The planet's centre is at (0, -(R + camAlt), 0) in the render frame, so the camera is at (0, R + camAlt, 0)
// from the centre. Everything big is done in altitudes (stable forms), because a float holds 6 371 km to 0.5 m.
// Units: the scene's lights. A surface lit by the sun at normal incidence returns albedo x sunColour x intensity,
// which is albedo x E / pi for an irradiance E, so the shader's sun carries pi x that (sunPhys).
#pragma once

namespace rmtn {
namespace g3d {
namespace {

const char* ATMOSPHERE_FS_A = R"(#version 330
out vec4 finalColor;
uniform sampler2D sceneTex; uniform sampler2D depthTex; uniform sampler2D transTex; uniform sampler2D cloudTex;
uniform vec2 vpOrigin; uniform vec2 vpSize; uniform vec2 zNF; uniform float logFar;
uniform vec3 camFwd; uniform vec3 camRight; uniform vec3 camUp; uniform vec2 tanHalf;
uniform float planetR; uniform float topH; uniform float camAlt;
uniform vec3 axE; uniform vec3 axU; uniform vec3 axS;              // the render frame's axes as ECEF unit vectors
uniform vec3 sunDir; uniform vec3 sunPhys; uniform float sunR; uniform float glareK;
uniform int moonOn; uniform vec3 moonDir; uniform float moonR;
uniform vec3 betaR; uniform vec3 betaMs; uniform vec3 betaMe; uniform vec3 betaO; uniform float mieG;
uniform float starK; uniform float milkyK; uniform float exposure; uniform float skyGain; uniform vec3 skyTint;
uniform float cloudK; uniform float cloudCover; uniform float cloudH; uniform int compare;
const float PI = 3.14159265;
const float RH = 8000.0; const float MH = 1200.0;

float linz(float d) {
    if (logFar > 0.0) return pow(1.0 + logFar, d) - 1.0;
    return 2.0 * zNF.x * zNF.y / (zNF.y + zNF.x - (d * 2.0 - 1.0) * (zNF.y - zNF.x));
}

// The ray against the sphere `hs` metres above the surface, from the camera: both roots, stable.
bool hitShell(float hs, vec3 d, out float t0, out float t1) {
    float H = planetR + camAlt;
    float b = H * d.y;
    float c = (camAlt - hs) * (2.0 * planetR + camAlt + hs);
    float disc = b * b - c;
    t0 = 0.0; t1 = 0.0;
    if (disc < 0.0) return false;
    float sq = sqrt(disc);
    if (b < 0.0) { t1 = -b + sq; t0 = c / t1; }
    else { t0 = -b - sq; t1 = abs(t0) > 1e-9 ? c / t0 : 0.0; }
    return true;
}

// The transmittance table (Bruneton's parametrisation): the sun's light to the top of the air from altitude h at mu.
vec3 sunTrans(float h, float mu) {
    float R = planetR, Rt = planetR + topH, r = R + h;
    float H = sqrt(Rt * Rt - R * R), rho = sqrt(max(h * (h + 2.0 * R), 0.0));
    float d = -r * mu + sqrt(max(r * r * (mu * mu - 1.0) + Rt * Rt, 0.0));
    float dmin = topH - h, dmax = rho + H;
    float xmu = clamp((d - dmin) / max(dmax - dmin, 1.0), 0.0, 1.0), xr = clamp(rho / H, 0.0, 1.0);
    vec2 uv = vec2(0.5 / 256.0 + xmu * (1.0 - 1.0 / 256.0), 0.5 / 64.0 + xr * (1.0 - 1.0 / 64.0));
    return textureLod(transTex, uv, 0.0).rgb;
}
float sunVisible(float h, float mu) {          // the planet's shadow, soft by the sun's width
    float r = planetR + h;
    float cosHor = -sqrt(max(h * (h + 2.0 * planetR), 0.0)) / r;
    return smoothstep(cosHor - 0.005, cosHor + 0.005, mu);
}

vec3 gT; vec3 gL;                               // running transmittance and scattered light
// One stretch of the ray, 20 steps, finer towards the end nearest the planet's surface (where the air is thick).
void integrate(vec3 d, float ta, float tb, bool fineAtEnd, float phaseR, float phaseM, float cosG) {
    if (tb - ta < 1e-3) return;
    const int N = 20;
    const float K = 4.0;
    float norm = exp(K) - 1.0, len = tb - ta, H = planetR + camAlt;
    for (int i = 0; i < N; i++) {
        float u0 = float(i) / float(N), u1 = float(i + 1) / float(N);
        float f0 = fineAtEnd ? 1.0 - (exp(K * (1.0 - u0)) - 1.0) / norm : (exp(K * u0) - 1.0) / norm;
        float f1 = fineAtEnd ? 1.0 - (exp(K * (1.0 - u1)) - 1.0) / norm : (exp(K * u1) - 1.0) / norm;
        float t0 = ta + len * f0, t1 = ta + len * f1, ds = t1 - t0, tm = 0.5 * (t0 + t1);
        float num = camAlt * (camAlt + 2.0 * planetR) + 2.0 * H * d.y * tm + tm * tm;
        float r = sqrt(max(H * H + 2.0 * H * d.y * tm + tm * tm, 1.0));
        float h = max(num / (r + planetR), 0.0);
        float dR = exp(-h / RH), dM = exp(-h / MH), dO = max(0.0, 1.0 - abs(h - 25000.0) / 15000.0);
        vec3 ext = betaR * dR + betaMe * dM + betaO * dO;
        vec3 stepT = exp(-ext * ds);
        float mus = (H * sunDir.y + tm * cosG) / r;
        float vis = sunVisible(h, mus);
        vec3 S = vec3(0.0);
        if (vis > 0.0) S = sunPhys * sunTrans(h, mus) * vis * (betaR * dR * phaseR + betaMs * dM * phaseM);
        vec3 x = ext * ds;
        vec3 integ = mix((S - S * stepT) / max(ext, vec3(1e-12)), S * ds, step(x, vec3(1e-4)));
        gL += gT * integ;
        gT *= stepT;
    }
}
)";

// Noise on the sphere and the far cloud cover, shared by this pass and the lit shader (the clouds' shadows on the
// ground are cast by the very clouds the shell shows). `cloudTex` is declared by both.
const char* EARTH_SHARED_GLSL = R"(
uint ihash(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16; return x; }
float h01(uint x) { return float(ihash(x) >> 8) * (1.0 / 16777216.0); }
float lat3(ivec3 c) { return h01(uint(c.x + 4096) * 73856093u ^ uint(c.y + 4096) * 19349663u ^ uint(c.z + 4096) * 83492791u); }
float vn3(vec3 p) {
    vec3 f = floor(p), t = p - f; t = t * t * (3.0 - 2.0 * t);
    ivec3 i = ivec3(f);
    float a = mix(mix(lat3(i), lat3(i + ivec3(1, 0, 0)), t.x), mix(lat3(i + ivec3(0, 1, 0)), lat3(i + ivec3(1, 1, 0)), t.x), t.y);
    float b = mix(mix(lat3(i + ivec3(0, 0, 1)), lat3(i + ivec3(1, 0, 1)), t.x), mix(lat3(i + ivec3(0, 1, 1)), lat3(i + ivec3(1, 1, 1)), t.x), t.y);
    return mix(a, b, t.z);
}
float coverAt(vec3 e) {
    float u = atan(e.y, e.x) * 0.15915494 + 0.5, v = 0.5 - asin(clamp(e.z, -1.0, 1.0)) * 0.31830989;
    float c = textureLod(cloudTex, vec2(u, v), 0.0).r;
    // Detail: streaks along the parallels (the noise is squeezed north-south), then finer fibres.
    vec3 s = vec3(e.x, e.y, e.z * 3.5);
    return c + (vn3(s * 70.0) - 0.5) * 0.24 + (vn3(s * 260.0) - 0.5) * 0.16 + (vn3(s * 900.0) - 0.5) * 0.08;
}
// Translucent edges: the alpha ramps over a good part of the cover's range, so the fringe is the noise itself.
float cloudAlpha(float c) { return smoothstep(1.0 - cloudCover - 0.12, 1.0 - cloudCover + 0.42, c) * 0.85; }
)";

const char* ATMOSPHERE_FS_B = R"(
// ---- what is behind the air: stars, the Milky Way, the sun, the Moon (colours are display-linear)
vec3 faceDir(int face, vec2 uv) {
    if (face == 0) return vec3(1.0, uv.x, uv.y);
    if (face == 1) return vec3(-1.0, uv.x, uv.y);
    if (face == 2) return vec3(uv.x, 1.0, uv.y);
    if (face == 3) return vec3(uv.x, -1.0, uv.y);
    if (face == 4) return vec3(uv.x, uv.y, 1.0);
    return vec3(uv.x, uv.y, -1.0);
}
vec3 starField(vec3 e, float pxAng) {
    vec3 a = abs(e);
    int face; vec2 uv;
    if (a.x >= a.y && a.x >= a.z) { face = e.x > 0.0 ? 0 : 1; uv = e.yz / a.x; }
    else if (a.y >= a.z) { face = e.y > 0.0 ? 2 : 3; uv = e.xz / a.y; }
    else { face = e.z > 0.0 ? 4 : 5; uv = e.xy / a.z; }
    const float N = 45.0;
    ivec2 c0 = ivec2(floor(uv * N));
    vec3 col = vec3(0.0);
    for (int j = -1; j <= 1; j++)
        for (int i = -1; i <= 1; i++) {
            ivec2 c = c0 + ivec2(i, j);
            vec2 cc = (vec2(c) + 0.5) / N;
            if (abs(cc.x) > 1.0 || abs(cc.y) > 1.0) continue;
            uint k = ihash(uint(c.x + 1000) * 73856093u ^ uint(c.y + 1000) * 19349663u ^ uint(face + 1) * 83492791u);
            float w = pow(1.0 + dot(cc, cc), -1.5);
            if (h01(k) > 0.31 * w) continue;
            vec2 pos = (vec2(c) + vec2(h01(k * 3u + 1u), h01(k * 3u + 2u))) / N;
            vec3 sd = normalize(faceDir(face, pos));
            float ang = length(e - sd);
            float b = pow(h01(k * 5u + 3u), 5.0) * 0.95 + 0.05;
            float r = pxAng * (0.6 + 1.5 * b);
            float f = exp(-(ang * ang) / (r * r));
            float tint = h01(k * 7u + 5u);
            vec3 tc = mix(vec3(0.75, 0.85, 1.0), vec3(1.0, 0.82, 0.62), tint);
            col += tc * b * f;
        }
    return col;
}
vec3 milkyWay(vec3 e) {
    vec3 gn = normalize(vec3(0.34, -0.88, 0.33));
    float lat = dot(e, gn);
    float band = exp(-(lat * lat) / (0.16 * 0.16));
    float n = 0.55 * vn3(e * 6.0) + 0.3 * vn3(e * 15.0 + 3.0) + 0.15 * vn3(e * 40.0 + 7.0);
    float lane = smoothstep(0.55, 0.75, vn3(e * 11.0 + 9.0) * 0.7 + 0.3 * vn3(e * 29.0));
    vec3 gc = normalize(cross(gn, vec3(0.0, 0.0, 1.0)));
    float bulge = exp(-pow(acos(clamp(dot(e, gc), -1.0, 1.0)), 2.0) / 0.5);
    vec3 col = mix(vec3(0.8, 0.86, 1.0), vec3(1.0, 0.86, 0.66), bulge);
    return col * band * (0.25 + 0.95 * n) * (1.0 - 0.55 * lane * band) * (0.012 + 0.016 * bulge);
}
vec3 spaceColour(vec3 d, float pxAng, float starFade) {
    vec3 e = axE * d.x + axU * d.y + axS * d.z;
    vec3 col = vec3(0.0);
    if (starFade > 0.0 && starK > 0.0) col += (starField(e, pxAng) * starK + milkyWay(e) * milkyK) * starFade;
    float cs = dot(d, sunDir);
    float th = atan(length(cross(d, sunDir)), cs);
    if (sunR > 0.0) {
        float disc = 1.0 - smoothstep(sunR * 0.93, sunR * 1.04, th);
        float mu = sqrt(max(1.0 - (th / sunR) * (th / sunR), 0.0));
        col += sunPhys / PI * disc * (0.35 + 0.65 * mu) * 60.0;
        col += normalize(sunPhys + 1e-5) * glareK * (0.55 * exp(-th / (sunR * 2.4)) + 0.05 * exp(-th / (sunR * 22.0)) + 0.004 * exp(-th / (sunR * 180.0)));
    }
    if (moonOn == 1) {
        float tm = atan(length(cross(d, moonDir)), dot(d, moonDir));
        if (tm < moonR * 1.02) {
            vec3 x = (d - moonDir * dot(d, moonDir)) / sin(moonR);
            float rr = min(dot(x, x), 1.0);
            vec3 n = normalize(-moonDir * sqrt(1.0 - rr) + x);
            float lit = max(dot(n, sunDir), 0.0);
            float maria = 0.72 + 0.28 * vn3(n * 3.1) + 0.12 * (vn3(n * 9.0) - 0.5);
            col += mix(vec3(0.0), vec3(0.95, 0.92, 0.84) * (lit * maria + 0.012), 1.0 - smoothstep(moonR * 0.97, moonR * 1.02, tm));
        }
    }
    return col;
}

// ---- the far cloud shell
// Shades and blends the shell into `base` where the ray meets it before `tStop`.
vec3 farClouds(vec3 d, float tStop, vec3 base) {
    float c0, c1;
    if (!hitShell(cloudH, d, c0, c1)) return base;
    float tc = c0 > 0.0 ? c0 : c1;
    if (tc <= 0.0 || tc >= tStop) return base;
    vec3 pc = vec3(0.0, planetR + camAlt, 0.0) + d * tc;
    vec3 cn = normalize(pc);
    vec3 e = axE * cn.x + axU * cn.y + axS * cn.z;
    float c = coverAt(e);
    float edge = 1.0 - cloudCover;
    float thick = clamp((c - edge) * 2.0, 0.0, 1.0);
    float cosV = max(dot(-d, cn), 0.0);
    float a = cloudAlpha(c) * cloudK;
    a = min(1.0, a * (1.0 + 0.8 * (1.0 - cosV)));
    if (a <= 0.0) return base;
    float ndl = dot(cn, sunDir);
    vec3 E = sunPhys / PI;
    vec3 sunSide = E * sunTrans(cloudH, ndl) * sunVisible(cloudH, ndl) * max(ndl, 0.0);
    vec3 skySide = E * vec3(0.17, 0.25, 0.42) * sqrt(sunTrans(cloudH, max(ndl, 0.02))) * smoothstep(-0.3, 0.3, ndl);
    vec3 sunE = axE * sunDir.x + axU * sunDir.y + axS * sunDir.z;
    float cs = coverAt(normalize(e + (sunE - e * dot(sunE, e)) * 0.004));
    float shade = 1.0 - clamp((cs - c) * 2.5, 0.0, 0.45);
    // White, not cream: the light through the air above is only warm when the sun is low.
    vec3 st = sunTrans(cloudH, max(ndl, 0.02));
    float stL = dot(st, vec3(0.3, 0.59, 0.11));
    vec3 warm = mix(vec3(1.0), st / max(max(st.r, st.g), max(st.b, 1e-4)), smoothstep(0.35, 0.05, ndl));
    vec3 sunW = E * (stL * warm) * sunVisible(cloudH, ndl) * max(ndl, 0.0);
    vec3 col = vec3(0.9) * (sunW * shade * mix(1.0, 0.8, thick) + skySide * mix(1.0, 0.75, thick));
    return mix(base, col, a);
}

void main() {
    vec2 uv = (gl_FragCoord.xy - vpOrigin) / vpSize, ndc = uv * 2.0 - 1.0;
    vec3 d = normalize(camFwd + camRight * (ndc.x * tanHalf.x) + camUp * (ndc.y * tanHalf.y));
    ivec2 px = ivec2(gl_FragCoord.xy);
    vec4 src = texelFetch(sceneTex, px, 0);
    float dep = texelFetch(depthTex, px, 0).r;
    bool hasScene = dep < 0.99999;
    float tScene = hasScene ? linz(dep) / dot(d, camFwd) : 1e30;

    float a0, a1;
    bool inAir = hitShell(topH, d, a0, a1) && a1 > 0.0;
    float g0, g1;
    float tGround = 1e30;
    if (hitShell(0.0, d, g0, g1) && g1 > 0.0) tGround = g0 > 0.0 ? g0 : (camAlt < 0.0 ? g1 : 1e30);
    float tStart = max(a0, 0.0), tEnd = min(min(a1, tGround), tScene);
    float cosG = dot(d, sunDir);
    float phaseR = 3.0 / (16.0 * PI) * (1.0 + cosG * cosG);
    float g2 = mieG * mieG;
    float phaseM = (1.0 - g2) / (4.0 * PI * pow(1.0 + g2 - 2.0 * mieG * cosG, 1.5));
    gT = vec3(1.0); gL = vec3(0.0);
    if (inAir && tEnd > tStart) {
        float tc = clamp(-(planetR + camAlt) * d.y, tStart, tEnd);
        integrate(d, tStart, tc, true, phaseR, phaseM, cosG);
        integrate(d, tc, tEnd, false, phaseR, phaseM, cosG);
    }
    // The sky is tone-mapped with a gain calibrated against Sky::at(12); a surface seen through little air (a nadir view from
    // orbit, a field a kilometre away) is not: its haze keeps a physical share of the surface's own light. The gain rises with
    // the ray's optical depth (a ray that ends in space has the whole of it), so the horizon has no seam.
    float tau = -log(max(dot(gT, vec3(0.3, 0.59, 0.11)), 1e-4));
    float skyW = (tEnd >= 1e29 || !(hasScene || tGround < 1e29)) ? 1.0 : smoothstep(0.15, 1.2, tau);
    // A low sun: less gain (the bright part of the sky would clip to yellow), and the blue boost only for the upper sky.
    float gain = mix(1.0, skyGain, skyW) * mix(0.4, 1.0, smoothstep(0.0, 0.4, sunDir.y));
    float tintW = max(smoothstep(0.0, 0.4, sunDir.y), 0.75 * smoothstep(0.05, 0.7, d.y));
    vec3 tintV = mix(vec3(1.0), skyTint, skyW * tintW);
    float lowSun = 1.0 - smoothstep(0.0, 0.4, sunDir.y);      // the ozone layer keeps the zenith blue at dusk
    tintV *= vec3(1.0, 1.0 - 0.15 * lowSun * (1.0 - smoothstep(0.0, 0.5, d.y)), 1.0 + 1.6 * lowSun * smoothstep(0.05, 0.6, d.y));
    vec3 Lt = vec3(1.0) - exp(-gL * exposure * gain * tintV);
    float skyL = dot(Lt, vec3(0.3, 0.59, 0.11));
    float starFade = compare == 3 ? 1.0 : 1.0 - smoothstep(0.004, 0.06, skyL);
    float pxAng = 2.0 * tanHalf.y / vpSize.y;
    vec3 base = pow(src.rgb, vec3(2.2));
    if (!hasScene) {
        bool blocked = tGround < 1e29;
        if (!blocked) base += (1.0 - src.a) * spaceColour(d, pxAng, starFade);
    }
    if (cloudK > 0.0) base = farClouds(d, min(tScene, tGround), base);
    vec3 lin = base * gT + Lt;
    float dn = fract(52.9829189 * fract(dot(floor(gl_FragCoord.xy), vec2(0.06711056, 0.00583715)))) - 0.5;
    finalColor = vec4(pow(clamp(lin, 0.0, 1.0), vec3(1.0 / 2.2)) + vec3(dn / 255.0), 1.0);
}
)";

} // namespace
} // namespace g3d
} // namespace rmtn
