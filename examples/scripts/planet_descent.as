// Planet descent -- One unbroken camera move from orbit over Europe to a street in Vienna, with the sky going from black to blue, cloud, wind and map labels.
// Category: 3D

// The space-to-street flight (docs/planet.md, "S7"). One call, planetSpaceToStreet, builds the whole descent for a place:
// the planet, air, stars, clouds, tiles, the street city and the labels where data covers it, and puts the camera on a
// van Wijk and Nuij path: equal perceived speed from 16 000 km to 2 m, it never goes through the ground or a roof, banks
// into turns, shakes in the cloud layer and draws speed lines on the fast part. The wind you hear is synthesised from
// the same path (air density times speed) by assets(); the film is a pure function of the frame, so any frame can be
// rendered alone. Run from the repository folder: the DEM and the city are read by path.

void configure(Composition &inout c) {
    c.name = "planet-descent";
    c.w = 1280; c.h = 720; c.fps = 30; c.duration = 720;
    c.background = 0x000000;
    scene(0, c.duration, "draw");
    media::audio(0, c.duration, "out/script-assets/planet-descent-wind.wav", 0, 0, 1, true, 0.9f);
}

void assets() {
    assets::spaceToStreetWind("out/script-assets/planet-descent-wind.wav", "Vienna", 24.0);
}

void draw(int frame) {
    g3d::Scene3D@ world = g3d::scene();
    double u = double(frame) / double(719);
    world.planetSpaceToStreet("Vienna", u, 24.0);
    world.render(frame, 0, 0, 1280, 720);
}
