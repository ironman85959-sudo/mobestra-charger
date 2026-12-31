static void loadTextures() {
    for (int i = 0; i < 5; i++) photos[i] = texture("/tmp/shot/tex" + std::to_string(i) + ".raw");
    atlasTex = texture("/tmp/shot/atlas.raw");
    skyTex = texture("/tmp/shot/sky.raw");
    // setupGl ke baad texture aaye, isliye env map ke mipmap yahan
    glBindTexture(GL_TEXTURE_2D, skyTex); glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
}
// practice me khiladi ko rakho, do frame banao (shadow pichle camera se) aur save karo
static void view(const char* name, float x, float z, float yaw, float pitch, float weather = 30) {
    clockNow = weather;
    game.me.x = x; game.me.z = z; game.aim = yaw; game.pitch = pitch; game.update(0.001f); game.me.hp = 100;
    draw(); draw(); save(name);
}
static void scenes() {
    game.restart = true; game.update(0.01f);
    for (auto& b : game.bots) b.cool = 1e9f;
    view("/tmp/shot/city_street.ppm", 0, -4, 3.14159f, 0.07f);
    view("/tmp/shot/city_river.ppm", -33, 37.9f, 2.2f, -0.2f);
    view("/tmp/shot/city_bridge.ppm", 1.5f, 40, 3.14159f, 0.05f);
    view("/tmp/shot/city_park.ppm", -8, 54, -2.3f, -0.02f);
    view("/tmp/shot/city_cars.ppm", -6, 6, 2.5f, -0.1f);
    view("/tmp/shot/city_rain.ppm", -2, 4, 3.3f, 0.03f, 200);
}
