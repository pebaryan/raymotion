// Planet orbit -- Sunrise over the limb from 400 km, then the same sky seen from a Vienna street: one atmosphere model draws the thin blue line, the clouds, the stars fading out and the blue sky at 2 m.
// Category: 3D

// The air is single scattering (Rayleigh + Mie + ozone) from one transmittance table: the limb glow,
// the red terminator, the daytime sky and the aerial perspective all come from it, so nothing pops on the
// way down. The far clouds on a shell give way to the volumetric ones between 150 and 60 km
// (docs/planet.md, "S2"). Illustrative: the cloud cover is procedural, not a weather record.

float site_lon() { return 16.3738f; }       // the cube stands here
float site_lat() { return 48.2082f; }

float smooth(float a, float b, float x) {
    float t = (x - a) / (b - a);
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return t * t * (3.0f - 2.0f * t);
}

void configure(Composition &inout c) {
    c.name = "planet-orbit";
    c.w = 1280; c.h = 720; c.fps = 30; c.duration = 420;
    c.background = 0x000000;
    scene(0, c.duration, "draw");
}

// Angle (degrees) by which the horizon is below the level at this altitude.
double dip(double altitude) {
    return acos(6371000.0 / (6371000.0 + altitude)) * 180.0 / 3.14159265358979;
}

string readout(double d) {
    if (d >= 10000.0) return formatFloat(d / 1000.0, "", 0, 0) + " km";
    if (d >= 100.0) return formatFloat(d, "", 0, 0) + " m";
    return formatFloat(d, "", 0, 1) + " m";
}

void draw(int frame) {
    g3d::Scene3D@ world = g3d::scene();
    float u = float(frame) / 419.0f;
    float rise = smooth(0.0f, 0.30f, u);                    // the sun clears the limb
    float fall = smooth(0.26f, 1.0f, u);                    // the descent, steady on a log scale

    // Altitude: 400 km down to 2 m.
    double altitude = pow(4.0e5, 1.0 - fall) * pow(2.0, fall);
    double lon = 10.0 + (site_lon() - 10.0) * fall;
    double lat = 40.0 + (site_lat() - 40.0) * fall;
    double heading = 90.0 - 70.0 * fall;                    // east at the limb, north-east in the street
    double pitch = 1.5 - dip(altitude) * (1.0 - smooth(0.7f, 1.0f, u)) + 6.0 * smooth(0.7f, 1.0f, u);
    world.planetCamera(lon, lat, altitude, heading, pitch, 0.0, 50.0f);
    world.planetDepth(true);
    world.planetNearest(0.05);

    // The sun: on the limb at the start (110 degrees from the camera's nadir), then high over Europe.
    world.addDirectional(1, 1, 1, 0xfff4e0, 1.4f, true);
    world.lightConfig(0, 0, 1, 1, 1, 0, 0, 0, 0xfff4e0, 1.4f, 0, 0, 0, true, 6.0f, 0.01f);
    double sunLon = 126.0 - 21.0 * rise + (site_lon() + 50.0 - 105.0) * fall;
    double sunLat = 0.0 + 28.0 * fall;
    world.planetSun(sunLon, sunLat, 0);
    world.ambient(0.5f);

    world.planetGround(true);
    world.planetAtmosphere(true, 1.0, 1.0, 1.0);            // the sky from the same table as the limb
    world.planetStars(1.0, 1.0);                             // fade out as the sky brightens
    world.planetSunDisc(0.27, 1.0);
    world.planetNightLights(1.0, "");                        // Natural Earth cities on the dark side
    world.planetSea(1.0, -1.0);
    world.planetClouds(1.0, 0.38, 3, 2000.0, 150000.0, 60000.0);
    world.planetCloudLayer(true, 0.55, 1500.0, 3200.0, true);  // the volumetric clouds the shell hands over to

    Object3D@ spot = world.planetPlace(site_lon(), site_lat(), 0.0);
    Material3D@ red = g3d::material();
    red.configure("{\"color\":\"#d94a3a\",\"roughness\":0.6}");
    spot.add(g3d::box(1, 1, 1), red).position(0, 0.5f, 0);  // 1 m cube, standing on the ground

    world.render(frame, 0, 0, 1280, 720);
    draw::text("ALTITUDE  " + readout(altitude), 38, 676, 20, 0xe8e2d5);
}
