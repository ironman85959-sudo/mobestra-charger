static void loadTextures() {
    for (int i = 0; i < 5; i++) photos[i] = texture("/tmp/shot/tex" + std::to_string(i) + ".raw");
}
static void frame(const char* name) { draw(); save(name); }
static void scenes() {
    game.restart = true; game.update(0.01f);
    game.aim = 3.14159f;
    game.loot.push_back({AMMO, -1.2f, -3}); game.loot.push_back({AMMO_R, 0.3f, -3}); game.loot.push_back({AMMO_S, 1.8f, -3});
    frame("/tmp/shot/ammo.ppm");
}
