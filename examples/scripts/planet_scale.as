// Planet scale -- One scene holds the whole Earth and a 1 m cube: the camera falls from 40 000 km to 3 m above a Vienna street, positions in double precision and depth logarithmic, so nothing jitters or z-fights on the way.
// Category: 3D

// Everything is given as longitude, latitude (degrees) and altitude (metres). The scene's own
// numbers stay small: each frame the camera sits at the origin and every placed object is
// (its position - the camera's) worked out in double before it goes to the GPU. No atmosphere or
// tiles yet: the ground is one polar mesh of rings round the point below the camera (docs/planet.md).

float site_lon() { return 16.3738f; }       // the cube stands here
float site_lat() { return 48.2082f; }

float smooth(float a, float b, float x) {
    float t = (x - a) / (b - a);
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return t * t * (3.0f - 2.0f * t);
}

void configure(Composition &inout c) {
    c.name = "planet-scale";
    c.w = 1280; c.h = 720; c.fps = 30; c.duration = 300;
    c.background = 0x02030a;
    scene(0, c.duration, "draw");
}

// Distance from the cube: 40 000 km down to 3 m, steady on a log scale (u = 0..1 over the film).
double distanceAt(int frame, int duration) {
    double u = double(frame) / double(duration - 1);
    double e = u * u * (3.0 - 2.0 * u);                      // eased
    return pow(4.0e7, 1.0 - e) * pow(3.0, e);
}

string readout(double d) {
    if (d >= 10000.0) return formatFloat(d / 1000.0, "", 0, 0) + " km";
    if (d >= 100.0) return formatFloat(d, "", 0, 0) + " m";
    return formatFloat(d, "", 0, 1) + " m";
}

void draw(int frame) {
    g3d::Scene3D@ world = g3d::scene();
    double d = distanceAt(frame, 300);
    float u = float(frame) / 299.0f;
    // Looking straight down from orbit, tilting to a level view of the cube from its south side.
    double elevation = 90.0 - 80.0 * smooth(0.35f, 1.0f, u);
    world.planetOrbit(site_lon(), site_lat(), 0.5, d, 180.0, elevation, 40.0f);
    world.planetDepth(true);                                 // logarithmic depth: 3 m and 40 000 km in one frame
    world.planetNearest(0.05);

    world.addDirectional(1, 1, 1, 0xfff4e0, 1.4f, true);     // placed by planetSun: it follows the camera
    world.lightConfig(0, 0, 1, 1, 1, 0, 0, 0, 0xfff4e0, 1.4f, 0, 0, 0, true, 6.0f, 0.01f);
    world.planetSun(site_lon() + 50.0, 20.0, 0);             // the point on Earth where the sun is overhead
    world.ambient(0.5f);

    world.planetGround(true);                                // the Earth at its true size
    Object3D@ spot = world.planetPlace(site_lon(), site_lat(), 0.0);
    Material3D@ red = g3d::material();
    red.configure("{\"color\":\"#d94a3a\",\"roughness\":0.6}");
    spot.add(g3d::box(1, 1, 1), red).position(0, 0.5f, 0);   // 1 m cube, standing on the ground

    world.render(frame, 0, 0, 1280, 720);
    draw::text("DISTANCE  " + readout(d), 38, 676, 20, 0xe8e2d5);
}
