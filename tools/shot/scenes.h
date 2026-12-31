static void loadTextures() {
    for (int i = 0; i < 5; i++) photos[i] = texture("/tmp/shot/tex" + std::to_string(i) + ".raw");
    atlasTex = texture("/tmp/shot/atlas.raw");
    skyTex = texture("/tmp/shot/sky.raw");
}
static void frame(const char* name) { draw(); save(name); }
// character ko paas se dikhane ke liye alag camera
static void lineup(const char* name, const std::vector<Look>& looks, const std::vector<Loot>& loot = {}) {
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    camFov = 34; camDir[0] = 0; camDir[1] = -0.1f; camDir[2] = -0.995f;
    viewProjection = multiply(perspective(34, 0.3f, 240), lookAt(20, 1.9f, 8.6f, 20, 1.0f, 0));
    scenery(20, 0, 200, {}, {}, {}, {});
    for (const auto& l : looks) soldier(l);
    for (const auto& l : loot) item(l);
    save(name);
}
static Look pose(float x, int skin, int action = NOTHING, float progress = 0, float y = 0, float vx = 0, float vz = 0, bool flash = false, int stance = 0, int weapon = RIFLE, float angle = 0.6f) {
    return {20 + x, y, 0, angle, skin, weapon, vx, vz, 0, stance, flash, action, progress};
}
static void scenes() {
    lineup("/tmp/shot/anim_move.ppm", {pose(-4, 0), pose(-2.4f, 1, NOTHING, 0, 0, 0.6f, 0.8f), pose(-0.8f, 2, NOTHING, 0, 0.8f),
                                       pose(0.8f, 3, NOTHING, 0, 0, 0, 0, true, 0, PISTOL, 1.3f), pose(2.4f, 4, RELOADING, 0.45f), pose(4, 0, NOTHING, 0, 0, 0, 0, false, 1)});
    lineup("/tmp/shot/anim_pick_death.ppm", {pose(-3.6f, 0, PICKING, 0.5f), pose(-1.4f, 1, DEAD, 0.35f), pose(0.8f, 2, DEAD, 1.0f), pose(3.4f, 3, NOTHING, 0, 0, 0, 0, false, 2)});
    lineup("/tmp/shot/ammo_guns.ppm", {pose(-4, 0)}, {{AMMO, 18.2f, 2}, {AMMO_R, 19.2f, 2}, {AMMO_S, 20.2f, 2}, {PISTOL, 21.3f, 2}, {RIFLE, 22.2f, 2}, {SHOTGUN, 23.3f, 2}});
    game.restart = true; game.update(0.01f);
    game.aim = 3.14159f;
    for (int i = 0; i < 30; i++) game.update(0.03f);
    frame("/tmp/shot/play.ppm");
    game.me.x = -18; game.me.z = 10; game.aim = 2.4f; game.update(0.001f);
    frame("/tmp/shot/nature.ppm");
    // ghar ke andar: hall, aur bina chhat ke upar se naksha
    game.me.x = -22; game.me.z = -15; game.aim = 3.14159f; game.update(0.001f);
    frame("/tmp/shot/indoor.ppm");
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    camFov = 40; camDir[0] = 0; camDir[1] = -0.85f; camDir[2] = -0.52f;
    viewProjection = multiply(perspective(40, 0.3f, 240), lookAt(0, 22, 13.5f, 0, 0, 0.5f));
    scenery(0, 0, 100, {}, {}, {}, {});
    house({0, 0}, false);
    soldier({0, 0, 1, 3.14f, 0, RIFLE, 0, 0, 0xFFD23F, 0, false, NOTHING, 0});
    for (const auto& l : HOUSE_LOOT) item(l);
    save("/tmp/shot/house_top.ppm");
}
