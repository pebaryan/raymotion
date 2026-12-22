// Planet data -- From a coast at 300 km down to the streets of Vienna: Natural Earth 110m and 50m cross-fade as the ground gets close, then OpenStreetMap vector tiles and a DEM take over.
// Category: 3D

// Data at every scale (docs/planet.md, "S4"). The coast is rasterised from Natural Earth into each tile at the
// scale that suits its size (110m, 50m, and 10m when tools/fetch_geo.py ne10 has been run), cross-faded with no
// gap. Below the sample's own area the vector tiles of data/geo/vienna (OpenStreetMap, (c) OpenStreetMap
// contributors, ODbL) are drawn flat over the DEM: water, parks, rail, roads and buildings.
// Run from the repository folder: the DEM is read by path.

float smooth(float a, float b, float x) {
    float t = (x - a) / (b - a);
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return t * t * (3.0f - 2.0f * t);
}

void configure(Composition &inout c) {
    c.name = "planet-data";
    c.w = 1280; c.h = 720; c.fps = 30; c.duration = 360;
    c.background = 0x000000;
    scene(0, c.duration, "draw");
}

void draw(int frame) {
    g3d::Scene3D@ world = g3d::scene();
    float u = float(frame) / 359.0f;

    world.planetDem("assets/data/geo/vienna/dem");                    // Terrarium tiles of the sample (elsewhere: procedural relief)
    world.planetVectorTiles("assets/data/geo/vienna/vienna.pmtiles");  // the sample's map, draped on the ground
    world.planetCoast("auto");                                        // 110m, 50m (and 10m if fetched) by the size of each tile
    world.planetTiles(3.0, 17);

    // Down from 300 km over the Danube valley to 700 m over the cathedral quarter, looking down more and more steeply.
    double lon = 16.3738, lat = 48.2082;
    double s = smooth(0.0f, 0.92f, u);
    double ground = world.planetHeight(lon, lat);
    double altitude = ground + 700.0 + 300000.0 * pow(1.0 - s, 2.6);
    double pitch = -50.0 - 40.0 * s;
    world.planetCamera(lon, lat - 0.15 * (1.0 - s), altitude, 0.0, pitch, 0.0, 45.0f);
    world.planetDepth(true);
    world.planetNearest(1.0);

    world.addDirectional(1, 1, 1, 0xffffff, 1.3f, true);
    world.planetSun(25.0, -13.0, 0);
    world.ambient(0.4f);
    world.planetAtmosphere(true, 1.0, 1.0, 1.0);
    world.planetStars(1.0, 1.0);

    world.render(frame, 0, 0, 1280, 720);
    string scale = altitude > 150000.0 ? "NATURAL EARTH 110m" : (altitude > 25000.0 ? "NATURAL EARTH 50m" : "OPENSTREETMAP  DEM");
    draw::text(scale, 38, 676, 20, 0xe8e2d5);
}
