// Planet labels -- One descent from orbit to the streets of Vienna with map labels that come and go by scale: countries, cities, districts, the Danube, then street names along the roads.
// Category: 3D

// Labels with collision and fade (docs/planet.md, "S6"). Country and city names come from Natural Earth (English); the
// districts, the river, the towns round Vienna and the streets come from the OpenStreetMap vector tiles of the sample, in
// the language set below ("local" is what the places call themselves, "en" asks for name:en where the tiles have it).
// Each label's opacity is a function of the camera alone: countries fade out as one outgrows the screen, cities by their
// size, streets appear below a few kilometres. Names crowd out names of lower priority by fading them, never by flicker.
// (c) OpenStreetMap contributors is drawn by the scene. Run from the repository folder: the DEM is read by path.

float smooth(float a, float b, float x) {
    float t = (x - a) / (b - a);
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return t * t * (3.0f - 2.0f * t);
}

void configure(Composition &inout c) {
    c.name = "planet-labels";
    c.w = 1280; c.h = 720; c.fps = 30; c.duration = 450;
    c.background = 0x000000;
    scene(0, c.duration, "draw");
}

void draw(int frame) {
    g3d::Scene3D@ world = g3d::scene();
    float u = float(frame) / 449.0f;

    world.planetDem("assets/data/geo/vienna/dem");
    world.planetCity("assets/data/geo/vienna/vienna.pmtiles");       // the street layer; its archive also supplies the names
    world.planetCityLook(-1.0, 0.45, 4, true, 3.2, 500.0, false);
    world.planetTiles(3.0, 17);
    world.planetLabels(true, "local");                                // after planetCity: the archive and the terrain are taken from it

    // 12 000 km over Europe down to 110 m over the Graben, equal steps in the logarithm of the altitude, tilting forward
    // as it falls so that the last part looks along the streets.
    double s = smooth(0.0f, 1.0f, u);
    double lon = 12.0 + (16.3718 - 12.0) * smooth(0.15f, 0.55f, u);
    double lat = 49.0 + (48.2090 - 49.0) * smooth(0.15f, 0.55f, u);
    double altitude = pow(1.2e7, 1.0 - s) * pow(110.0, s);
    double ground = world.planetHeight(lon, lat);
    double pitch = -90.0 + 52.0 * smooth(0.45f, 1.0f, u);
    world.planetCamera(lon, lat, ground * smooth(0.6f, 1.0f, u) + altitude, 8.0, pitch, 0.0, 40.0f);
    world.planetDepth(true);
    world.planetNearest(0.5);

    world.addDirectional(1, 1, 1, 0xffffff, 1.4f, true);
    world.planetSun(8.0, 30.0, 0);
    world.ambient(0.4f);
    world.planetAtmosphere(true, 1.0, 1.0, 1.0);
    world.planetStars(1.0, 1.0);
    world.planetClouds(0.3, 0.3, 3, 2000.0, 150000.0, 60000.0);

    world.render(frame, 0, 0, 1280, 720);
}
