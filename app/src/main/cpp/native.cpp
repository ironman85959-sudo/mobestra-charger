// OpenGL ES 2 renderer aur Kotlin se jodne wala JNI.
#include <GLES2/gl2.h>
#include <jni.h>
#include <chrono>
#include <cmath>
#include <cstring>
#include "game.h"
#include "net.h"

namespace {

Game game;
GLuint program = 0;
GLint posLoc = -1, colLoc = -1, matrixLoc = -1, colorLoc = -1;

// models.bin: tools/make_models.py banata hai; ids ka order wahi hai
enum Model { WALL, DOORWAY, WINDOW, FLOOR, ROOF, BED, CHAIR, TABLE, CABINET, CRATE, GUN_PISTOL, GUN_RIFLE, GUN_SHOTGUN, AMMOBOX, UNUSED, CHARACTERS };
enum Who { MYSELF, MATE, ENEMY };
std::vector<std::vector<uint8_t>> meshData;  // har vertex 16 byte: x y z float, r g b a
std::vector<GLuint> meshBuffer;
std::chrono::steady_clock::time_point last;
bool hasLast = false;

// online: ye sab sirf GL thread chhoota hai, neeche ke atomic HUD padhta hai
std::atomic<bool> online{false};
Snapshot prevSnap, snap;
std::vector<Rect> netCrates;
std::vector<Spot> netHouses;
float mapRadius = 150;
std::chrono::steady_clock::time_point snapAt;
std::atomic<int> netHp{100}, netAlive{0}, netRadius{150}, netWeapon{0}, netAmmo{24};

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
Mat camera(float x, float z, float yaw, bool indoors) {
    const float sy = std::sin(yaw), cy = std::cos(yaw);
    const float back = indoors ? 3.5f : 7.0f;
    const float ex = x - sy * back, ey = indoors ? 6.5f : 4.5f, ez = z - cy * back;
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

Mat placed(float x, float y, float z, float w, float h, float d, float angle) {
    const float s = std::sin(angle), c = std::cos(angle);
    return Mat{{c * w, 0, -s * w, 0, 0, h, 0, 0, s * d, 0, c * d, 0, x, y, z, 1}};
}

void box(float x, float y, float z, float w, float h, float d, unsigned color, float angle = 0) {
    Mat mvp = multiply(viewProjection, placed(x, y, z, w, h, d, angle));
    glUniformMatrix4fv(matrixLoc, 1, GL_FALSE, mvp.m);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glVertexAttribPointer(posLoc, 3, GL_FLOAT, GL_FALSE, 0, cube);
    glDisableVertexAttribArray(colLoc);
    glVertexAttrib4f(colLoc, 1, 1, 1, 1);
    const float r = ((color >> 16) & 255) / 255.0f, g = ((color >> 8) & 255) / 255.0f, b = (color & 255) / 255.0f;
    for (int i = 0; i < 5; i++) {
        glUniform4f(colorLoc, r * shades[i], g * shades[i], b * shades[i], 1);
        glDrawArrays(GL_TRIANGLES, i * 6, 6);
    }
}

void model(size_t id, float x, float y, float z, float angle = 0, float sx = 1, float sy = 1, float sz = 1) {
    if (id >= meshBuffer.size()) return;
    Mat mvp = multiply(viewProjection, placed(x, y, z, sx, sy, sz, angle));
    glUniformMatrix4fv(matrixLoc, 1, GL_FALSE, mvp.m);
    glUniform4f(colorLoc, 1, 1, 1, 1);
    glBindBuffer(GL_ARRAY_BUFFER, meshBuffer[id]);
    glVertexAttribPointer(posLoc, 3, GL_FLOAT, GL_FALSE, 16, nullptr);
    glEnableVertexAttribArray(colLoc);
    glVertexAttribPointer(colLoc, 4, GL_UNSIGNED_BYTE, GL_TRUE, 16, reinterpret_cast<const void*>(12));
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(meshData[id].size() / 16));
}

float seconds() {
    static const auto begin = std::chrono::steady_clock::now();
    return std::chrono::duration<float>(std::chrono::steady_clock::now() - begin).count();
}

void soldier(float x, float z, float angle, Who who, int weapon, bool moving) {
    const int frame = moving ? 1 + static_cast<int>(seconds() * 10) % 6 : 0;
    model(CHARACTERS + who * 7 + frame, x, 0, z, angle);
    // bandook daayein haath me
    const float gx = moving ? -0.52f : -0.25f, gy = moving ? 0.75f : 0.94f, gz = moving ? 0.21f : 0.66f;
    const float s = std::sin(angle), c = std::cos(angle);
    model(GUN_PISTOL + weapon, x + gx * c + gz * s, gy, z - gx * s + gz * c, angle);
}

void house(const Spot& h, bool roof) {
    const float quarter = 1.5707963f;
    for (int i = 0; i < 4; i++)
        for (int k = 0; k < 3; k++) {
            const float x = h.x - 4.5f + i * 3, z = h.z - 3 + k * 3;
            model(FLOOR, x, -0.17f, z);
            if (roof) model(ROOF, h.x - 4.5f + i * 3, 3.6f, z, 0, 0.84f, 1, 0.84f);
        }
    const int front[4] = {WINDOW, DOORWAY, WINDOW, WALL}, back[4] = {WALL, WINDOW, DOORWAY, WINDOW};
    for (int i = 0; i < 4; i++) {
        model(front[i], h.x - 4.5f + i * 3, 0, h.z + 4.5f, quarter);
        model(back[i], h.x - 4.5f + i * 3, 0, h.z - 4.5f, quarter);
    }
    for (int k = 0; k < 3; k++) {
        const int piece = k == 1 ? WINDOW : WALL;
        model(piece, h.x - 6, 0, h.z - 3 + k * 3);
        model(piece, h.x + 6, 0, h.z - 3 + k * 3);
    }
    model(BED, h.x - 4.9f, 0, h.z - 2.7f);
    model(CABINET, h.x + 4.2f, 0, h.z - 3.8f);
    model(TABLE, h.x + 3.9f, 0, h.z + 2.0f);
    model(CHAIR, h.x + 2.5f, 0, h.z + 2.0f, quarter);
}

void item(const Loot& l) {
    const float spin = seconds() * 1.5f;
    if (l.type <= SHOTGUN) model(GUN_PISTOL + l.type, l.x, 0.7f, l.z, spin);
    else if (l.type == AMMO) model(AMMOBOX, l.x, 0.1f, l.z, spin);
    else {
        box(l.x, 0.45f, l.z, 0.6f, 0.4f, 0.4f, 0xF4F4F4, spin);
        box(l.x, 0.68f, l.z, 0.36f, 0.06f, 0.12f, 0xE0243A, spin);
        box(l.x, 0.68f, l.z, 0.12f, 0.07f, 0.36f, 0xE0243A, spin);
    }
}

void ring(float radius, int posts) {
    for (int i = 0; i < posts; i++) {
        const float a = i * 6.283f / posts;
        box(std::cos(a) * radius, 1.5f, std::sin(a) * radius, 0.25f, 3, 0.25f, 0x2AA8FF);
    }
}

// zameen, ghar, crate: dono mode me ek jaisa. (px, pz) = player
void scenery(float px, float pz, float size, const std::vector<Spot>& houses, const std::vector<Rect>& crates) {
    box(0, -0.5f, 0, size, 1, size, 0x4F9D55);
    for (const auto& h : houses)
        if (std::fabs(h.x - px) < 70 && std::fabs(h.z - pz) < 70) house(h, !insideHouse(h, px, pz));
    for (const auto& c : crates)
        if (std::fabs(c.x - px) < 60 && std::fabs(c.z - pz) < 60) model(CRATE, c.x, 0, c.z, 0, c.w / 0.46f, 4, c.d / 0.46f);
}

bool indoors(const std::vector<Spot>& houses, float x, float z) {
    for (const auto& h : houses)
        if (insideHouse(h, x, z)) return true;
    return false;
}

void drawOnline() {
    const float age = std::chrono::duration<float>(std::chrono::steady_clock::now() - snapAt).count();
    const float t = std::min(1.0f, age / 0.1f);  // server 10 snapshot har second bhejta hai
    float px = 0, pz = 0;
    for (const auto& u : snap.units)
        if (u.id == snap.me) { NetUnit m = between(prevSnap, u, t); px = m.x; pz = m.z; }
    viewProjection = multiply(projection, camera(px, pz, game.aim, indoors(netHouses, px, pz)));
    scenery(px, pz, mapRadius * 2 + 20, netHouses, netCrates);
    ring(snap.radius, 180);
    for (const auto& l : snap.loot) item(l);
    for (const auto& u : snap.units) {
        const NetUnit n = between(prevSnap, u, t);
        const bool mine = u.id == snap.me;
        soldier(n.x, n.z, mine ? game.aim.load() : n.angle, mine ? MYSELF : (u.mate ? MATE : ENEMY), u.weapon, u.moving);
    }
    for (const auto& k : snap.shots) box(k.x, 1.15f, k.z, 0.2f, 0.2f, 0.2f, k.mine ? 0xFFF176 : 0xFF5252);
}

void drawPractice() {
    const float px = game.me.x, pz = game.me.z;
    viewProjection = multiply(projection, camera(px, pz, game.aim, indoors(game.houses, px, pz)));
    scenery(px, pz, 120, game.houses, game.crates);
    ring(game.radius, 72);
    for (const auto& l : game.loot) item(l);
    soldier(px, pz, game.me.angle, MYSELF, game.weapon, game.me.moving);
    for (const auto& b : game.bots) soldier(b.x, b.z, b.angle, ENEMY, PISTOL, b.moving);
    for (const auto& k : game.shots) box(k.x, 1.15f, k.z, 0.2f, 0.2f, 0.2f, k.mine ? 0xFFF176 : 0xFF5252);
}

}  // namespace

#define JNI(ret, name) extern "C" JNIEXPORT ret JNICALL Java_com_neolab_zonebattle_Native_##name

JNI(void, newGame)(JNIEnv*, jobject) {
    game.moveX = 0; game.moveZ = 0;
    game.firing = false; game.restart = false;
    game.state = START;
    game.hpShown = 100; game.radiusShown = 55; game.botsShown = 0;
    online = false;
    netHp = 100; netAlive = 0; netRadius = 150; netWeapon = 0; netAmmo = 24;
    game.reset();
}

JNI(void, surfaceCreated)(JNIEnv*, jobject) {
    buildCube();
    program = glCreateProgram();
    glAttachShader(program, shader(GL_VERTEX_SHADER, "uniform mat4 m; attribute vec3 p; attribute vec4 col; varying lowp vec4 v; void main(){v=col; gl_Position=m*vec4(p,1.0);}"));
    glAttachShader(program, shader(GL_FRAGMENT_SHADER, "precision mediump float; uniform vec4 c; varying lowp vec4 v; void main(){gl_FragColor=v*c;}"));
    glLinkProgram(program);
    posLoc = glGetAttribLocation(program, "p");
    matrixLoc = glGetUniformLocation(program, "m");
    colorLoc = glGetUniformLocation(program, "c");
    colLoc = glGetAttribLocation(program, "col");
    meshBuffer.assign(meshData.size(), 0);
    glGenBuffers(static_cast<GLsizei>(meshBuffer.size()), meshBuffer.data());
    for (size_t i = 0; i < meshData.size(); i++) {
        glBindBuffer(GL_ARRAY_BUFFER, meshBuffer[i]);
        glBufferData(GL_ARRAY_BUFFER, meshData[i].size(), meshData[i].data(), GL_STATIC_DRAW);
    }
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
    if (online) drawOnline();
    else drawPractice();
}

JNI(void, setMove)(JNIEnv*, jobject, jfloat x, jfloat z) { game.moveX = x; game.moveZ = z; }
JNI(void, setAim)(JNIEnv*, jobject, jfloat yaw) { game.aim = yaw; }
JNI(void, setFiring)(JNIEnv*, jobject, jboolean on) { game.firing = on; }
JNI(void, restart)(JNIEnv*, jobject) { game.restart = true; }
JNI(jint, state)(JNIEnv*, jobject) { return game.state; }
JNI(jint, hp)(JNIEnv*, jobject) { return game.hpShown; }
JNI(jint, radius)(JNIEnv*, jobject) { return game.radiusShown; }
JNI(jint, botCount)(JNIEnv*, jobject) { return game.botsShown; }

// server se map aaya: crates = (x, z, size)..., houses = (x, z)...
JNI(void, joinWorld)(JNIEnv* env, jobject, jfloatArray crates, jfloatArray houses, jfloat radius) {
    auto read = [env](jfloatArray data) {
        std::vector<float> v(env->GetArrayLength(data));
        env->GetFloatArrayRegion(data, 0, static_cast<jsize>(v.size()), v.data());
        return v;
    };
    const auto c = read(crates), h = read(houses);
    netCrates.clear(); netHouses.clear();
    for (size_t i = 0; i + 2 < c.size(); i += 3) netCrates.push_back({c[i], c[i + 1], c[i + 2], c[i + 2]});
    for (size_t i = 0; i + 1 < h.size(); i += 2) netHouses.push_back({h[i], h[i + 1]});
    mapRadius = radius;
    snap = Snapshot{}; prevSnap = Snapshot{};
    netHp = 100; netAlive = 50; netRadius = static_cast<int>(radius); netWeapon = 0; netAmmo = 24;
    online = true;
}

// assets/models.bin
JNI(void, loadModels)(JNIEnv* env, jobject, jbyteArray data) {
    std::vector<uint8_t> v(env->GetArrayLength(data));
    env->GetByteArrayRegion(data, 0, static_cast<jsize>(v.size()), reinterpret_cast<jbyte*>(v.data()));
    size_t o = 0;
    auto u32 = [&]() { uint32_t n = 0; if (o + 4 <= v.size()) std::memcpy(&n, &v[o], 4); o += 4; return n; };
    meshData.clear();
    for (uint32_t i = 0, count = u32(); i < count && o < v.size(); i++) {
        const size_t bytes = static_cast<size_t>(u32()) * 16;
        if (o + bytes > v.size()) break;
        meshData.emplace_back(v.begin() + o, v.begin() + o + bytes);
        o += bytes;
    }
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
    netWeapon = snap.weapon; netAmmo = snap.ammo;
}

JNI(jint, netHp)(JNIEnv*, jobject) { return netHp; }
JNI(jint, netAlive)(JNIEnv*, jobject) { return netAlive; }
JNI(jint, netRadius)(JNIEnv*, jobject) { return netRadius; }
JNI(jint, weapon)(JNIEnv*, jobject) { return online ? netWeapon.load() : game.weaponShown.load(); }
JNI(jint, ammo)(JNIEnv*, jobject) { return online ? netAmmo.load() : game.ammoShown.load(); }
