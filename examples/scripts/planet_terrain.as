// Planet terrain -- A descent from 80 km onto a mountain range: ridged peaks, snow caps, rock on the steep faces and grass in the valleys, drawn by cube-sphere tiles that refine with no cracks and no pop.
// Category: 3D

// The surface is a quadtree of tiles over the sphere (docs/planet.md, "S3"). With no DEM given, the heights
// are the procedural relief: ridged multifractal ranges (peaks of 2 to 4.5 km) in regions picked by a
// low-frequency mask, rolling plains elsewhere. It is illustrative, not a survey. To draw real terrain, add
// world.planetDem("path/to/xyz-folder", "terrarium") (or "mapbox"), or world.planetDemAscii("grid.asc"),
// before planetTiles; world.planetRaster("folder") lays your own imagery over it.

float smooth(float a, float b, float x) {
    float t = (x - a) / (b - a);
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return t * t * (3.0f - 2.0f * t);
}

void configure(Composition &inout c) {
    c.name = "planet-terrain";
    c.w = 1280; c.h = 720; c.fps = 30; c.duration = 300;
    c.background = 0x000000;
    scene(0, c.duration, "draw");
}

string readout(double d) {
    if (d >= 10000.0) return formatFloat(d / 1000.0, "", 0, 0) + " km";
    return formatFloat(d, "", 0, 0) + " m";
}

void draw(int frame) {
    g3d::Scene3D@ world = g3d::scene();
    float u = float(frame) / 299.0f;

    world.planetTerrain(1.0, true, 1);                      // true heights
    world.planetTiles(3.0, 17);                             // split a tile while it is 3 pixels off

    // The camera descends over the range and levels out 2.5 km above a valley floor, looking east across the peaks.
    double endLon = 24.01, endLat = 45.96;
    double valley = world.planetHeight(endLon, endLat);
    double s = smooth(0.0f, 0.78f, u);
    double lon = endLon + 0.6 * (1.0 - s);
    double lat = endLat - 1.1 * (1.0 - s);
    double ground = world.planetHeight(lon, lat);
    double altitude = valley + 2500.0 + 80000.0 * pow(1.0 - s, 2.4);
    if (altitude < ground + 1000.0) altitude = ground + 1000.0;      // never into a hill
    double pitch = -30.0 + 28.0 * smooth(0.3f, 0.95f, u);
    world.planetCamera(lon, lat, altitude, 100.0 - 60.0 * (1.0 - s), pitch, 0.0, 55.0f);
    world.planetDepth(true);
    world.planetNearest(1.0);

    world.addDirectional(1, 1, 1, 0xffffff, 1.3f, true);
    world.planetSun(25.0, -13.0, 0);                       // the sun about 30 degrees up, from the south: the slopes shade
    world.ambient(0.35f);
    world.planetAtmosphere(true, 1.0, 1.0, 1.0);
    world.planetStars(1.0, 1.0);

    world.render(frame, 0, 0, 1280, 720);
    draw::text("ABOVE SEA LEVEL  " + readout(altitude), 38, 676, 20, 0xe8e2d5);
}
