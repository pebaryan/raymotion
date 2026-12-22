// OSM city -- A low flight over the Innere Stadt of Vienna by day, then street level at dusk with the lamps and the windows lit, all extruded from OpenStreetMap vector tiles.
// Category: 3D

// The street (docs/planet.md, "S5"). Buildings are footprints extruded to their tagged height (Protomaps tiles carry
// `height` only on some; the rest get a deterministic estimate), standing on the DEM. Roads are ribbons on the
// ground, the Danube Canal is water, parks have lawns and trees, lamps stand along the streets and light at dusk.
// The credit "(c) OpenStreetMap contributors" is drawn by the scene. Run from the repository folder.

float smooth(float a, float b, float x) {
    float t = (x - a) / (b - a);
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return t * t * (3.0f - 2.0f * t);
}


// The point on the Earth where the sun is overhead, for a sun `el` degrees above the horizon at azimuth `az` seen from (lon, lat).
void sunPoint(double lon, double lat, double az, double el, double &out sl, double &out sb) {
    double z = (90.0 - el) * 0.017453292519943295, a = az * 0.017453292519943295, p = lat * 0.017453292519943295;
    double q = asin(sin(p) * cos(z) + cos(p) * sin(z) * cos(a));
    double l = lon * 0.017453292519943295 + atan2(sin(a) * sin(z) * cos(p), cos(z) - sin(p) * sin(q));
    sl = l / 0.017453292519943295; sb = q / 0.017453292519943295;
}
void configure(Composition &inout c) {
    c.name = "osm-city";
    c.w = 1280; c.h = 720; c.fps = 30; c.duration = 300;
    c.background = 0x000000;
    scene(0, c.duration, "draw");
}

void draw(int frame) {
    g3d::Scene3D@ world = g3d::scene();
    bool dusk = frame >= 150;
    float u = dusk ? float(frame - 150) / 149.0f : float(frame) / 149.0f;

    world.planetDem("assets/data/geo/vienna/dem");
    world.planetCity("assets/data/geo/vienna/vienna.pmtiles");        // buildings, roads, the canal, parks, lamps
    world.planetCityLook(-1.0, 0.45, 6, true, 3.2, 500.0, false);     // night from the sun; 45% of windows lit; 6 real lamp lights; edge 500 > 0 continues the city past the data by rule (procedural suburb)
    world.planetTiles(3.0, 17);

    double lon; double lat; double alt; double heading; double pitch;
    double sunElevation;
    if (!dusk) {
        // 40 m up, rising to 90 m, from the Graben side toward Stephansplatz
        lon = 16.3698 + 0.0046 * smooth(0.0f, 1.0f, u);
        lat = 48.2058 + 0.0026 * smooth(0.0f, 1.0f, u);
        alt = 30.0 + 60.0 * smooth(0.0f, 1.0f, u);
        heading = 50.0; pitch = -9.0 - 7.0 * smooth(0.0f, 1.0f, u);
        sunElevation = 40.0;
    } else {
        // down Kärntner Straße at eye height, facades both sides, the lamps in view
        lon = 16.37130 - 0.00012 * u;
        lat = 48.20600 - 0.00012 * u;
        alt = 2.0;
        heading = 198.0; pitch = 14.0;                                  // tilted up: the blue-hour sky shows between the facades
        sunElevation = -3.0 - 11.0 * smooth(0.0f, 1.0f, u);            // dusk, then night
    }
    world.planetCamera(lon, lat, world.planetHeight(lon, lat) + alt, heading, pitch, 0.0, 60.0f);
    world.planetDepth(true);
    world.planetNearest(0.3);

    float day = smooth(-5.0f, 8.0f, float(sunElevation));
    world.addDirectional(1, 1, 1, 0xfff1dc, 1.4f * day + 0.02f, true);
    double sl; double sb; sunPoint(lon, lat, dusk ? 205.0 : 300.0, sunElevation, sl, sb);   // the sun at an azimuth and elevation seen from the camera
    world.planetSun(sl, sb, 0);
    float blue = 1.0f - smooth(-18.0f, -3.0f, float(sunElevation));      // 0 at dusk .. 1 at night
    if (day < 0.3f) world.hemisphere(blue > 0.5f ? 0x24325a : 0x7088c8, blue > 0.5f ? 0x0c0e14 : 0x30303c);   // cool blue-grey fill after dark: the light comes from the lamps and windows
    else world.hemisphere(0xc8d6ff, 0x3c3430);                           // the default sky and ground colours
    world.ambient(day > 0.3f ? 0.07f + 0.28f * day : (blue > 0.5f ? 0.30f : 0.34f));
    float duskK = smooth(-9.0f, -1.0f, float(sunElevation)) * (1.0f - smooth(0.0f, 4.0f, float(sunElevation)));
    world.planetAtmosphere(true, 1.0, 1.0, 1.0 + 19.0 * duskK);   // a deep-blue sky needs the exposure up once the sun is under the horizon
    world.planetNightLights(0.0, "");
    world.weather("{\"sky\":{\"enabled\":true,\"sunLight\":0,\"show\":false,\"sunSize\":0}}");   // the water reflects the atmosphere's sky through the scene sky

    world.render(frame, 0, 0, 1280, 720);
}
