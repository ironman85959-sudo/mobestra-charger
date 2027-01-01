static void loadTextures() {
    for (int i = 0; i < 5; i++) photos[i] = texture("/tmp/shot/tex" + std::to_string(i) + ".raw");
    atlasTex = texture("/tmp/shot/atlas.raw");
    skyTex = texture("/tmp/shot/sky.raw");
    charTex = texture("/tmp/shot/char.raw");
    fabricTex = texture("/tmp/shot/fabric.raw");
    cityTex = texture("/tmp/shot/city.raw");
    townTex = texture("/tmp/shot/town.raw");
    // setupGl ke baad texture aaye, isliye env map ke mipmap yahan
    glBindTexture(GL_TEXTURE_2D, skyTex); glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
}
// practice me khiladi ko rakho, do frame banao (shadow pichle camera se) aur save karo
static GLint screen_ = 0;
static void view(const char* name, float x, float z, float yaw, float pitch, float weather = 30) {
    clockNow = weather;
    game.me.x = x; game.me.z = z; game.aim = yaw; game.pitch = pitch; game.update(0.001f); game.me.hp = 100;
    draw(); draw(); save(name);
}
// shehar ki sadak par characters ko paas se dikhao
static void portrait(const char* name, const std::vector<Look>& looks, float ex, float ey, float ez, float ty, float fov) {
    clockNow = 30;
    for (int pass_ = 0; pass_ < 2; pass_++) {
        const Mat light = orthoLight(0, -4);
        glUseProgram(program);
        glUniform3fv(sunLoc, 1, gfx::SUN); glUniform1f(clipLoc, -100); glUniform1f(reflOnLoc, 0);
        glUniform1f(rainLoc, 0); glUniform1f(wetLoc, 0);
        glUniformMatrix4fv(lightLoc, 1, GL_FALSE, light.m);
        camFov = fov; const float dz = -4 - ez, dy = ty - ey, l = std::sqrt(dz * dz + dy * dy);
        camDir[0] = 0; camDir[1] = dy / l; camDir[2] = dz / l;
        eye[0] = ex; eye[1] = ey; eye[2] = ez;
        viewProjection = multiply(perspective(fov, 0.3f, 420), lookAt(ex, ey, ez, ex, ty, -4));
        glActiveTexture(GL_TEXTURE3); glBindTexture(GL_TEXTURE_2D, 0); glActiveTexture(GL_TEXTURE0);
        glUniform1f(shadowOnLoc, 0);
        if (pass_ == 0) { pass = 1; lightOverride = &light; glBindFramebuffer(GL_FRAMEBUFFER, shadowMap.fbo); glViewport(0, 0, shadowMap.w, shadowMap.h); }
        else {
            pass = 0; lightOverride = nullptr; glBindFramebuffer(GL_FRAMEBUFFER, screen_); glViewport(0, 0, W, H);
            glActiveTexture(GL_TEXTURE3); glBindTexture(GL_TEXTURE_2D, shadowMap.depth); glActiveTexture(GL_TEXTURE0);
            glUniform1f(shadowOnLoc, 1); glUniform2f(screenLoc, W, H);
        }
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glBindTexture(GL_TEXTURE_2D, noiseTex);
        scenery(0, -4, 240, {}, {}, {}, {});
        for (const auto& l_ : looks) soldier(l_);
    }
    save(name);
}
static void scenes() {
    quality = 3;  // portrait ULTRA ke buffer use karta hai
    game.restart = true; game.update(0.01f);
    draw();  // buffers banao
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &screen_);
    auto man = [](float x, int skin, float angle = 0.25f, float vx = 0, float vz = 0) {
        return Look{x, 0, -4, angle, skin, RIFLE, vx, vz, 0, 0, false, NOTHING, 0};
    };
    portrait("/tmp/shot/char_squad.ppm", {man(-2.6f, 0, 0.35f), man(-1.3f, 1, 0.2f), man(0, 2, 0.05f), man(1.3f, 3, -0.2f), man(2.6f, 4, -0.35f)}, 0, 1.6f, 1.6f, 0.95f, 40);
    portrait("/tmp/shot/char_close.ppm", {man(-0.75f, 0, 0.5f), man(0.75f, 3, -0.6f)}, 0, 1.65f, -1.6f, 1.45f, 36);
    portrait("/tmp/shot/char_back.ppm", {man(-0.9f, 0, 2.7f), man(0.9f, 4, -2.6f, 0.3f, -0.5f)}, 0, 1.7f, -0.4f, 1.1f, 40);
}
