// OpenGL ES 2 renderer aur Kotlin se jodne wala JNI.
#include <GLES2/gl2.h>
#include <jni.h>
#include <chrono>
#include <cmath>
#include "game.h"
#include "net.h"

namespace {

Game game;
GLuint program = 0;
GLint posLoc = -1, matrixLoc = -1, colorLoc = -1;
std::chrono::steady_clock::time_point last;
bool hasLast = false;

// online: ye sab sirf GL thread chhoota hai, neeche ke atomic HUD padhta hai
bool online = false;
Snapshot prevSnap, snap;
std::vector<Wall> netWalls;
float mapRadius = 150;
std::chrono::steady_clock::time_point snapAt;
std::atomic<int> netHp{100}, netAlive{0}, netRadius{150};

struct Mat { float m[16]; };  // column-major, jaisa OpenGL chahta hai
Mat projection{}, viewProjection{};

Mat multiply(const Mat& a, const Mat& b) {
    Mat r{};
    for (int c = 0; c < 4; c++)
        for (int row = 0; row < 4; row++)
            for (int k = 0; k < 4; k++) r.m[c * 4 + row] += a.m[k * 4 + row] * b.m[c * 4 + k];
    return r;
}

Mat perspective(float fovDeg, float aspect, float zNear, float zFar) {
    float f = 1.0f / std::tan(fovDeg * 3.14159265f / 360.0f);
    Mat r{};
    r.m[0] = f / aspect;
    r.m[5] = f;
    r.m[10] = (zFar + zNear) / (zNear - zFar);
    r.m[11] = -1;
    r.m[14] = 2 * zFar * zNear / (zNear - zFar);
    return r;
}

// camera player ke peeche, yaw ki taraf dekhta hua
Mat camera(float x, float z, float yaw) {
    const float sy = std::sin(yaw), cy = std::cos(yaw);
    const float ex = x - sy * 7, ey = 4.5f, ez = z - cy * 7;
    float fx = x + sy * 6 - ex, fy = 1.2f - ey, fz = z + cy * 6 - ez;
    const float fl = std::sqrt(fx * fx + fy * fy + fz * fz);
    fx /= fl; fy /= fl; fz /= fl;
    float sx = -fz, sz = fx;  // daayan = aage x upar
    const float sl = std::sqrt(sx * sx + sz * sz);
    sx /= sl; sz /= sl;
    const float ux = -sz * fy, uy = sz * fx - sx * fz, uz = sx * fy;
    Mat r{{sx, ux, -fx, 0, 0, uy, -fy, 0, sz, uz, -fz, 0,
           -(sx * ex + sz * ez), -(ux * ex + uy * ey + uz * ez), fx * ex + fy * ey + fz * ez, 1}};
    return r;
}

// 5 face: upar, saamne, bayein, dayein, peeche
const float faces[5][12] = {
    {-1, 1, -1, -1, 1, 1, 1, 1, 1, 1, 1, -1},
    {-1, -1, 1, 1, -1, 1, 1, 1, 1, -1, 1, 1},
    {-1, -1, -1, -1, -1, 1, -1, 1, 1, -1, 1, -1},
    {1, -1, 1, 1, -1, -1, 1, 1, -1, 1, 1, 1},
    {1, -1, -1, -1, -1, -1, -1, 1, -1, 1, 1, -1},
};
const float shades[5] = {1.0f, 0.78f, 0.6f, 0.68f, 0.72f};
float cube[5 * 6 * 3];

void buildCube() {
    const int order[6] = {0, 1, 2, 0, 2, 3};
    int n = 0;
    for (const auto& f : faces)
        for (int i : order)
            for (int k = 0; k < 3; k++) cube[n++] = f[i * 3 + k] / 2;
}

GLuint shader(GLenum type, const char* code) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &code, nullptr);
    glCompileShader(s);
    return s;
}

void box(float x, float y, float z, float w, float h, float d, unsigned color, float angle = 0) {
    const float s = std::sin(angle), c = std::cos(angle);
    Mat model{{c * w, 0, -s * w, 0, 0, h, 0, 0, s * d, 0, c * d, 0, x, y, z, 1}};
    Mat mvp = multiply(viewProjection, model);
    glUniformMatrix4fv(matrixLoc, 1, GL_FALSE, mvp.m);
    const float r = ((color >> 16) & 255) / 255.0f, g = ((color >> 8) & 255) / 255.0f, b = (color & 255) / 255.0f;
    for (int i = 0; i < 5; i++) {
        glUniform4f(colorLoc, r * shades[i], g * shades[i], b * shades[i], 1);
        glDrawArrays(GL_TRIANGLES, i * 6, 6);
    }
}

void soldier(const Soldier& u, unsigned shirt) {
    const float s = std::sin(u.angle), c = std::cos(u.angle);
    auto part = [&](float dx, float y, float dz, float w, float h, float d, unsigned color) {
        box(u.x + dx * c + dz * s, y, u.z - dx * s + dz * c, w, h, d, color, u.angle);
    };
    part(0, 1.1f, 0, 0.9f, 1, 0.6f, shirt);
    part(0, 1.95f, 0, 0.6f, 0.6f, 0.6f, 0xF1C7A0);
    part(-0.23f, 0.35f, 0, 0.28f, 0.7f, 0.3f, 0x222A3A);
    part(0.23f, 0.35f, 0, 0.28f, 0.7f, 0.3f, 0x222A3A);
    part(0.45f, 1.15f, 0.55f, 0.16f, 0.16f, 1.1f, 0x111111);
}

void ring(float radius, int posts) {
    for (int i = 0; i < posts; i++) {
        const float a = i * 6.283f / posts;
        box(std::cos(a) * radius, 1.5f, std::sin(a) * radius, 0.25f, 3, 0.25f, 0x2AA8FF);
    }
}

void drawOnline() {
    const float age = std::chrono::duration<float>(std::chrono::steady_clock::now() - snapAt).count();
    const float t = std::min(1.0f, age / 0.1f);  // server 10 snapshot har second bhejta hai
    float camX = 0, camZ = 0;
    for (const auto& u : snap.units)
        if (u.id == snap.me) { NetUnit m = between(prevSnap, u, t); camX = m.x; camZ = m.z; }
    viewProjection = multiply(projection, camera(camX, camZ, game.aim));

    box(0, -0.5f, 0, mapRadius * 2 + 20, 1, mapRadius * 2 + 20, 0x4F9D55);
    for (const auto& w : netWalls)
        if (std::fabs(w.x - camX) < 70 && std::fabs(w.z - camZ) < 70)
            box(w.x, 1.3f, w.z, w.size, 2.6f, w.size, 0xB9815A);
    ring(snap.radius, 180);
    for (const auto& u : snap.units) {
        const NetUnit n = between(prevSnap, u, t);
        soldier(Soldier{n.x, n.z, 1, u.id == snap.me ? game.aim.load() : n.angle}, u.id == snap.me ? 0xFFB703 : 0xD62839);
    }
    for (const auto& k : snap.shots) box(k.x, 1.15f, k.z, 0.25f, 0.25f, 0.25f, k.mine ? 0xFFF176 : 0xFF5252);
}

}  // namespace

#define JNI(ret, name) extern "C" JNIEXPORT ret JNICALL Java_com_neolab_zonebattle_Native_##name

JNI(void, newGame)(JNIEnv*, jobject) {
    game.moveX = 0; game.moveZ = 0;
    game.firing = false; game.restart = false;
    game.state = START;
    game.hpShown = 100; game.radiusShown = 55; game.botsShown = 0;
    online = false;
    netHp = 100; netAlive = 0; netRadius = 150;
}

JNI(void, surfaceCreated)(JNIEnv*, jobject) {
    buildCube();
    program = glCreateProgram();
    glAttachShader(program, shader(GL_VERTEX_SHADER, "uniform mat4 m; attribute vec3 p; void main(){gl_Position=m*vec4(p,1.0);}"));
    glAttachShader(program, shader(GL_FRAGMENT_SHADER, "precision mediump float; uniform vec4 c; void main(){gl_FragColor=c;}"));
    glLinkProgram(program);
    posLoc = glGetAttribLocation(program, "p");
    matrixLoc = glGetUniformLocation(program, "m");
    colorLoc = glGetUniformLocation(program, "c");
    glEnable(GL_DEPTH_TEST);
    glClearColor(0.53f, 0.77f, 1.0f, 1.0f);
    hasLast = false;
}

JNI(void, surfaceChanged)(JNIEnv*, jobject, jint width, jint height) {
    glViewport(0, 0, width, height);
    projection = perspective(55, static_cast<float>(width) / height, 0.5f, 200);
}

JNI(void, drawFrame)(JNIEnv*, jobject) {
    const auto now = std::chrono::steady_clock::now();
    const float dt = hasLast ? std::min(0.05f, std::chrono::duration<float>(now - last).count()) : 0;
    last = now;
    hasLast = true;
    game.update(dt);

    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glUseProgram(program);
    glEnableVertexAttribArray(posLoc);
    glVertexAttribPointer(posLoc, 3, GL_FLOAT, GL_FALSE, 0, cube);
    if (online) { drawOnline(); return; }
    viewProjection = multiply(projection, camera(game.me.x, game.me.z, game.aim));

    box(0, -0.5f, 0, 120, 1, 120, 0x4F9D55);
    for (const auto& w : game.walls) box(w.x, 1.3f, w.z, w.size, 2.6f, w.size, 0xB9815A);
    ring(game.radius, 72);
    soldier(game.me, 0xFFB703);
    for (const auto& b : game.bots) soldier(b, 0xD62839);
    for (const auto& s : game.shots) box(s.x, 1.15f, s.z, 0.25f, 0.25f, 0.25f, s.mine ? 0xFFF176 : 0xFF5252);
}

JNI(void, setMove)(JNIEnv*, jobject, jfloat x, jfloat z) { game.moveX = x; game.moveZ = z; }
JNI(void, setAim)(JNIEnv*, jobject, jfloat yaw) { game.aim = yaw; }
JNI(void, setFiring)(JNIEnv*, jobject, jboolean on) { game.firing = on; }
JNI(void, restart)(JNIEnv*, jobject) { game.restart = true; }
JNI(jint, state)(JNIEnv*, jobject) { return game.state; }
JNI(jint, hp)(JNIEnv*, jobject) { return game.hpShown; }
JNI(jint, radius)(JNIEnv*, jobject) { return game.radiusShown; }
JNI(jint, botCount)(JNIEnv*, jobject) { return game.botsShown; }

// server se map aaya: har deewar ke 3 number (x, z, size)
JNI(void, joinWorld)(JNIEnv* env, jobject, jfloatArray data, jfloat radius) {
    const jsize n = env->GetArrayLength(data);
    std::vector<float> v(n);
    env->GetFloatArrayRegion(data, 0, n, v.data());
    netWalls.clear();
    for (jsize i = 0; i + 2 < n; i += 3) netWalls.push_back({v[i], v[i + 1], v[i + 2]});
    mapRadius = radius;
    snap = Snapshot{}; prevSnap = Snapshot{};
    netHp = 100; netAlive = 50; netRadius = static_cast<int>(radius);
    online = true;
}

JNI(void, snapshot)(JNIEnv* env, jobject, jbyteArray data) {
    const jsize n = env->GetArrayLength(data);
    std::vector<uint8_t> v(n);
    env->GetByteArrayRegion(data, 0, n, reinterpret_cast<jbyte*>(v.data()));
    Snapshot next;
    if (!parseSnapshot(v.data(), v.size(), next)) return;
    prevSnap = std::move(snap);
    snap = std::move(next);
    snapAt = std::chrono::steady_clock::now();
    netHp = snap.hp; netAlive = snap.alive; netRadius = static_cast<int>(snap.radius);
}

JNI(jint, netHp)(JNIEnv*, jobject) { return netHp; }
JNI(jint, netAlive)(JNIEnv*, jobject) { return netAlive; }
JNI(jint, netRadius)(JNIEnv*, jobject) { return netRadius; }
