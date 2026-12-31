// OpenGL ES 2 renderer aur Kotlin se jodne wala JNI.
#include <GLES2/gl2.h>
#include <jni.h>
#include <chrono>
#include <cmath>
#include <cstring>
#include <map>
#include "anim_data.h"
#include "game.h"
#include "net.h"

namespace {

// models.bin ke pehle 14; uske baad characters (anim_data.h)
enum Model { WALL, DOORWAY, WINDOW, FLOOR, ROOF, BED, CHAIR, TABLE, CABINET, CRATE, GUN_PISTOL, GUN_RIFLE, GUN_SHOTGUN, AMMOBOX };

Game game;
GLuint program = 0;
GLint posLoc = -1, colLoc = -1, matrixLoc = -1, colorLoc = -1;
std::vector<std::vector<uint8_t>> meshData;  // har vertex 16 byte: x y z float, r g b a
std::vector<GLuint> meshBuffer;
std::chrono::steady_clock::time_point last;
bool hasLast = false;
float aspect = 2;
std::atomic<bool> scoped{false};

// online: ye sab sirf GL thread chhoota hai, neeche ke atomic HUD padhta hai
std::atomic<bool> online{false};
Snapshot prevSnap, snap;
std::vector<Rect> netCrates;
std::vector<Spot> netHouses;
float mapRadius = 150;
std::chrono::steady_clock::time_point snapAt;
std::atomic<int> netHp{100}, netAlive{0}, netRadius{150}, netWeapon{0}, netAmmo{24}, netOwned{1};

struct Mat { float m[16]; };  // column-major, jaisa OpenGL chahta hai
Mat viewProjection{};

Mat multiply(const Mat& a, const Mat& b) {
    Mat r{};
    for (int c = 0; c < 4; c++)
        for (int row = 0; row < 4; row++)
            for (int k = 0; k < 4; k++) r.m[c * 4 + row] += a.m[k * 4 + row] * b.m[c * 4 + k];
    return r;
}

Mat perspective(float fovDeg, float zNear, float zFar) {
    float f = 1.0f / std::tan(fovDeg * 3.14159265f / 360.0f);
    Mat r{};
    r.m[0] = f / aspect;
    r.m[5] = f;
    r.m[10] = (zFar + zNear) / (zNear - zFar);
    r.m[11] = -1;
    r.m[14] = 2 * zFar * zNear / (zNear - zFar);
    return r;
}

// aankh (ex,ey,ez) se nishane (tx,ty,tz) ki taraf
Mat lookAt(float ex, float ey, float ez, float tx, float ty, float tz) {
    float fx = tx - ex, fy = ty - ey, fz = tz - ez;
    const float fl = std::sqrt(fx * fx + fy * fy + fz * fz);
    fx /= fl; fy /= fl; fz /= fl;
    float sx = -fz, sz = fx;  // daayan = aage x upar
    const float sl = std::sqrt(sx * sx + sz * sz);
    sx /= sl; sz /= sl;
    const float ux = -sz * fy, uy = sz * fx - sx * fz, uz = sx * fy;
    return Mat{{sx, ux, -fx, 0, 0, uy, -fy, 0, sz, uz, -fz, 0,
                -(sx * ex + sz * ez), -(ux * ex + uy * ey + uz * ez), fx * ex + fy * ey + fz * ez, 1}};
}

void setCamera(float x, float z, float yaw, bool inside) {
    const float s = std::sin(yaw), c = std::cos(yaw);
    if (scoped) {  // scope: aankh se, zoom ke saath
        viewProjection = multiply(perspective(22, 0.3f, 220),
                                  lookAt(x + s * 0.4f, 1.9f, z + c * 0.4f, x + s * 20, 1.2f, z + c * 20));
        return;
    }
    // thoda daayein kandhe ke upar se, taaki + ke aage apna sir na aaye
    const float back = inside ? 3.6f : 6.0f, side = 0.9f, rx = -c * side, rz = s * side;
    viewProjection = multiply(perspective(55, 0.5f, 220),
                              lookAt(x - s * back + rx, inside ? 6.2f : 3.9f, z - c * back + rz,
                                     x + s * 6 + rx, 1.2f, z + c * 6 + rz));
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

void setupGl() {
    buildCube();
    program = glCreateProgram();
    glAttachShader(program, shader(GL_VERTEX_SHADER, "uniform mat4 m; attribute vec3 p; attribute vec4 col; varying lowp vec4 v; void main(){v=col; gl_Position=m*vec4(p,1.0);}"));
    glAttachShader(program, shader(GL_FRAGMENT_SHADER, "precision mediump float; uniform vec4 c; varying lowp vec4 v; void main(){gl_FragColor=v*c;}"));
    glLinkProgram(program);
    posLoc = glGetAttribLocation(program, "p");
    colLoc = glGetAttribLocation(program, "col");
    matrixLoc = glGetUniformLocation(program, "m");
    colorLoc = glGetUniformLocation(program, "c");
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

void model(size_t id, float x, float y, float z, float angle = 0, float sx = 1, float sy = 1, float sz = 1, unsigned tint = 0xFFFFFF) {
    if (id >= meshBuffer.size()) return;
    Mat mvp = multiply(viewProjection, placed(x, y, z, sx, sy, sz, angle));
    glUniformMatrix4fv(matrixLoc, 1, GL_FALSE, mvp.m);
    glUniform4f(colorLoc, ((tint >> 16) & 255) / 255.0f, ((tint >> 8) & 255) / 255.0f, (tint & 255) / 255.0f, 1);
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

// (vx, vz) = chalne ki disha; isse aage/peeche/side ka animation chunte hain
int legFrame(float angle, float vx, float vz) {
    if (std::hypot(vx, vz) < 0.001f) return 0;
    const float forward = vx * std::sin(angle) + vz * std::cos(angle);
    const float right = -vx * std::cos(angle) + vz * std::sin(angle);
    const float t = seconds();
    if (std::fabs(forward) >= std::fabs(right))
        return forward >= 0 ? 1 + static_cast<int>(t * 10) % 6 : 7 + static_cast<int>(t * 7) % 4;
    return (right < 0 ? 11 : 15) + static_cast<int>(t * 8) % 4;
}

void soldier(float x, float z, float angle, int skin, int weapon, float vx, float vz, unsigned marker) {
    const int frame = legFrame(angle, vx, vz), hold = weapon == PISTOL ? 0 : 1;
    const size_t base = STATIC_MODELS + (skin % HEROES) * HERO_MODELS;
    const float s = std::sin(angle), c = std::cos(angle);
    // local point ko duniya me
    auto wx = [&](float lx, float lz) { return x + lx * c + lz * s; };
    auto wz = [&](float lx, float lz) { return z - lx * s + lz * c; };
    const float* hip = HIP_SHIFT[frame];
    if (marker) box(x, 0.03f, z, 0.9f, 0.04f, 0.9f, marker, angle);
    model(base + frame, x, 0, z, angle);
    model(base + LEG_FRAMES + hold, wx(hip[0], hip[2]), hip[1], wz(hip[0], hip[2]), angle);
    const float* hand = HAND[hold];
    model(GUN_PISTOL + weapon, wx(hand[0] + hip[0], hand[2] + hip[2]), hand[1] + hip[1], wz(hand[0] + hip[0], hand[2] + hip[2]), angle);
}

void house(const Spot& h, bool roof) {
    // har ghar ka apna rang
    const unsigned wallTint = std::fabs(h.x) > std::fabs(h.z) ? 0xFFE3B8 : 0xF2C6B4;
    const float quarter = 1.5707963f;
    for (int i = 0; i < 4; i++)
        for (int k = 0; k < 3; k++) {
            const float x = h.x - 4.5f + i * 3, z = h.z - 3 + k * 3;
            model(FLOOR, x, -0.17f, z, 0, 1, 1, 1, 0xD9B38C);
            if (roof) model(ROOF, x, 3.6f, z, 0, 0.84f, 1, 0.84f, 0xC8553D);
        }
    const int front[4] = {WINDOW, DOORWAY, WINDOW, WALL}, back[4] = {WALL, WINDOW, DOORWAY, WINDOW};
    for (int i = 0; i < 4; i++) {
        model(front[i], h.x - 4.5f + i * 3, 0, h.z + 4.5f, quarter, 1, 1, 1, wallTint);
        model(back[i], h.x - 4.5f + i * 3, 0, h.z - 4.5f, quarter, 1, 1, 1, wallTint);
    }
    for (int k = 0; k < 3; k++) {
        const int piece = k == 1 ? WINDOW : WALL;
        model(piece, h.x - 6, 0, h.z - 3 + k * 3, 0, 1, 1, 1, wallTint);
        model(piece, h.x + 6, 0, h.z - 3 + k * 3, 0, 1, 1, 1, wallTint);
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
        if (std::fabs(c.x - px) < 60 && std::fabs(c.z - pz) < 60) model(CRATE, c.x, 0, c.z, 0, c.w / 0.46f, 4, c.d / 0.46f, 0xC48A52);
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
    setCamera(px, pz, game.aim, indoors(netHouses, px, pz));
    scenery(px, pz, mapRadius * 2 + 20, netHouses, netCrates);
    ring(snap.radius, 180);
    for (const auto& l : snap.loot) item(l);
    for (const auto& u : snap.units) {
        const bool mine = u.id == snap.me;
        if (mine && scoped) continue;
        const NetUnit n = between(prevSnap, u, t);
        float vx = 0, vz = 0;
        if (u.moving)
            for (const auto& p : prevSnap.units)
                if (p.id == u.id) { vx = u.x - p.x; vz = u.z - p.z; }
        soldier(n.x, n.z, mine ? game.aim.load() : n.angle, u.skin, u.weapon, vx, vz,
                mine ? 0xFFD23F : (u.mate ? 0x2D9CFF : 0xE63946));
    }
    for (const auto& k : snap.shots) box(k.x, 1.15f, k.z, 0.14f, 0.14f, 0.14f, k.mine ? 0xFFF176 : 0xFF5252);
}

void drawPractice() {
    const float px = game.me.x, pz = game.me.z;
    setCamera(px, pz, game.aim, indoors(game.houses, px, pz));
    scenery(px, pz, 120, game.houses, game.crates);
    ring(game.radius, 72);
    for (const auto& l : game.loot) item(l);
    if (!scoped) soldier(px, pz, game.me.angle, game.skin, game.weapon, game.me.vx, game.me.vz, 0xFFD23F);
    for (const auto& b : game.bots)
        soldier(b.x, b.z, b.angle, b.skin, PISTOL, b.moving ? b.vx : 0, b.moving ? b.vz : 0, 0xE63946);
    for (const auto& k : game.shots) box(k.x, 1.15f, k.z, 0.14f, 0.14f, 0.14f, k.mine ? 0xFFF176 : 0xFF5252);
}

// menu ke peeche: chuna hua character saamne khada (screen ke daayein taraf)
void drawShowcase() {
    viewProjection = multiply(perspective(40, 0.3f, 220), lookAt(-1.7f, 1.9f, 5.6f, -1.7f, 1.15f, 0));
    scenery(0, 0, 120, game.houses, game.crates);
    soldier(0, 0, -0.95f + std::sin(seconds() * 0.6f) * 0.15f, game.skin, RIFLE, 0, 0, 0xFFD23F);
}

void draw() {
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glUseProgram(program);
    glEnableVertexAttribArray(posLoc);
    if (online) drawOnline();
    else if (game.state == START) drawShowcase();
    else drawPractice();
}

}  // namespace

#define JNI(ret, name) extern "C" JNIEXPORT ret JNICALL Java_com_neolab_zonebattle_Native_##name

JNI(void, newGame)(JNIEnv*, jobject) {
    game.moveX = 0; game.moveZ = 0;
    game.firing = false; game.restart = false; game.switchGun = false;
    game.state = START;
    game.hpShown = 100; game.radiusShown = 55; game.botsShown = 0;
    online = false; scoped = false;
    netHp = 100; netAlive = 0; netRadius = 150; netWeapon = 0; netAmmo = 24; netOwned = 1;
}

JNI(void, surfaceCreated)(JNIEnv*, jobject) { setupGl(); }

JNI(void, surfaceChanged)(JNIEnv*, jobject, jint width, jint height) {
    glViewport(0, 0, width, height);
    aspect = static_cast<float>(width) / height;
}

JNI(void, drawFrame)(JNIEnv*, jobject) {
    const auto now = std::chrono::steady_clock::now();
    const float dt = hasLast ? std::min(0.05f, std::chrono::duration<float>(now - last).count()) : 0;
    last = now;
    hasLast = true;
    game.update(dt);
    draw();
}

JNI(void, setMove)(JNIEnv*, jobject, jfloat x, jfloat z) { game.moveX = x; game.moveZ = z; }
JNI(void, setAim)(JNIEnv*, jobject, jfloat yaw) { game.aim = yaw; }
JNI(void, setFiring)(JNIEnv*, jobject, jboolean on) { game.firing = on; }
JNI(void, setScope)(JNIEnv*, jobject, jboolean on) { scoped = on; }
JNI(void, setSkin)(JNIEnv*, jobject, jint skin) { game.skin = skin; }
JNI(void, switchGun)(JNIEnv*, jobject) { game.switchGun = true; }
JNI(void, restart)(JNIEnv*, jobject) { game.restart = true; game.state = PLAYING; }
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
    netHp = 100; netAlive = 50; netRadius = static_cast<int>(radius); netWeapon = 0; netAmmo = 24; netOwned = 1;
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
    netWeapon = snap.weapon; netAmmo = snap.ammo; netOwned = snap.owned;
}

JNI(jint, netHp)(JNIEnv*, jobject) { return netHp; }
JNI(jint, netAlive)(JNIEnv*, jobject) { return netAlive; }
JNI(jint, netRadius)(JNIEnv*, jobject) { return netRadius; }
JNI(jint, weapon)(JNIEnv*, jobject) { return online ? netWeapon.load() : game.weaponShown.load(); }
JNI(jint, ammo)(JNIEnv*, jobject) { return online ? netAmmo.load() : game.ammoShown.load(); }
JNI(jint, owned)(JNIEnv*, jobject) { return online ? netOwned.load() : game.ownedShown.load(); }
