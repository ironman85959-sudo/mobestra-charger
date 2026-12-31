// OpenGL ES 2 renderer aur Kotlin se jodne wala JNI.
#include <GLES2/gl2.h>
#include <jni.h>
#include <chrono>
#include <cmath>
#include <cstring>
#include <mutex>
#include "anim_data.h"
#include "game.h"
#include "net.h"

namespace {

// models.bin ke pehle 14; uske baad characters (anim_data.h)
enum Model { WALL, DOORWAY, WINDOW, FLOOR, ROOF, BED, CHAIR, TABLE, CABINET, CRATE, GUN_PISTOL, GUN_RIFLE, GUN_SHOTGUN, AMMOBOX, PROPS };

Game game;
GLuint program = 0;
GLint posLoc = -1, colLoc = -1, matrixLoc = -1, colorLoc = -1;
std::vector<std::vector<uint8_t>> meshData;  // har vertex 16 byte: x y z float, r g b a
std::vector<GLuint> meshBuffer;
std::chrono::steady_clock::time_point last;
bool hasLast = false;
GLint worldLoc = -1, detailLoc = -1;
GLuint noiseTex = 0;
GLint photoLoc = -1, wallLoc = -1;
GLuint photos[5] = {0, 0, 0, 0, 0};  // eent, plaster, concrete, jung laga lohaa, sadak
float aspect = 2;
std::atomic<bool> scoped{false};

// online: ye sab sirf GL thread chhoota hai, neeche ke atomic HUD padhta hai
std::atomic<bool> online{false};
Snapshot prevSnap, snap;
std::vector<Rect> netCrates;
std::vector<Spot> netHouses;
float mapRadius = 150;
std::chrono::steady_clock::time_point snapAt;
std::atomic<int> netHp{100}, netAlive{0}, netRadius{150}, netWeapon{0}, netAmmo{24}, netOwned{1}, netMeds{1}, netHeal{0};
std::atomic<float> netX{0}, netZ{0};
std::vector<Prop> netProps;
std::vector<Area> netAreas;

// goli lagne ki chingari, aur screen par damage number ke liye jaankari
struct Spark { float x, z, born; };
std::vector<Spark> sparks;
std::mutex shared;          // neeche ki do cheezein UI thread bhi padhta hai
std::vector<float> newHits;  // x, z, damage, kill

struct Mat { float m[16]; };  // column-major, jaisa OpenGL chahta hai
Mat viewProjection{}, screenMatrix{};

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
    const float back = inside ? 2.2f : 6.0f, side = 0.9f, rx = -c * side, rz = s * side;
    viewProjection = multiply(perspective(55, 0.5f, 220),
                              lookAt(x - s * back + rx, inside ? 2.8f : 3.9f, z - c * back + rz,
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

// tileable noise texture: mitti, ghaas, deewar par daane
void buildNoise() {
    static uint8_t px[256 * 256];
    auto rnd = [](int x, int y, int p) { uint32_t h = (x % p) * 374761393u + (y % p) * 668265263u + p * 2246822519u; h = (h ^ (h >> 13)) * 1274126177u; return (h >> 24) / 255.0f; };
    for (int y = 0; y < 256; y++)
        for (int x = 0; x < 256; x++) {
            float n = 0, amp = 0.5f;
            for (int p = 8; p <= 128; p *= 2, amp *= 0.6f) {
                const float fx = x * p / 256.0f, fy = y * p / 256.0f;
                const int ix = static_cast<int>(fx), iy = static_cast<int>(fy);
                const float a = fx - ix, b = fy - iy;
                const float top = rnd(ix, iy, p) * (1 - a) + rnd(ix + 1, iy, p) * a;
                const float low = rnd(ix, iy + 1, p) * (1 - a) + rnd(ix + 1, iy + 1, p) * a;
                n += (top * (1 - b) + low * b - 0.5f) * amp;
            }
            px[y * 256 + x] = static_cast<uint8_t>(std::max(0.0f, std::min(255.0f, 128 + n * 255)));
        }
    glGenTextures(1, &noiseTex);
    glBindTexture(GL_TEXTURE_2D, noiseTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE, 256, 256, 0, GL_LUMINANCE, GL_UNSIGNED_BYTE, px);
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
}

void setupGl() {
    buildCube();
    program = glCreateProgram();
    glAttachShader(program, shader(GL_VERTEX_SHADER, "uniform mat4 m; uniform mat4 w; attribute vec3 p; attribute vec4 col; varying lowp vec4 v; varying vec2 uv; varying float f; uniform float u; void main(){v=col; gl_Position=m*vec4(p,1.0); vec3 q=(w*vec4(p,1.0)).xyz; uv=mix((q.xz+q.yy)*0.22, vec2(q.x+q.z,-q.y)*0.4, u); f=clamp((gl_Position.w-35.0)/190.0,0.0,0.85);}"));
    glAttachShader(program, shader(GL_FRAGMENT_SHADER, "#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#else\nprecision mediump float;\n#endif\nuniform vec4 c; uniform sampler2D t; uniform float k; uniform float h; uniform sampler2D s; varying lowp vec4 v; varying vec2 uv; varying float f; void main(){float n=texture2D(t,uv).r*0.6+texture2D(t,uv*0.11).r*0.4; vec4 b=v*c; vec3 a=mix(b.rgb*mix(1.0,n*2.0,k), texture2D(s,uv).rgb*clamp(dot(b.rgb,vec3(0.6)),0.45,1.15), h); gl_FragColor=vec4(mix(a,vec3(0.64,0.69,0.72),f),b.a);}"));
    glLinkProgram(program);
    posLoc = glGetAttribLocation(program, "p");
    colLoc = glGetAttribLocation(program, "col");
    matrixLoc = glGetUniformLocation(program, "m");
    colorLoc = glGetUniformLocation(program, "c");
    worldLoc = glGetUniformLocation(program, "w");
    detailLoc = glGetUniformLocation(program, "k");
    buildNoise();
    photoLoc = glGetUniformLocation(program, "h");
    wallLoc = glGetUniformLocation(program, "u");
    glUseProgram(program);
    glUniform1i(glGetUniformLocation(program, "s"), 1);
    meshBuffer.assign(meshData.size(), 0);
    glGenBuffers(static_cast<GLsizei>(meshBuffer.size()), meshBuffer.data());
    for (size_t i = 0; i < meshData.size(); i++) {
        glBindBuffer(GL_ARRAY_BUFFER, meshBuffer[i]);
        glBufferData(GL_ARRAY_BUFFER, meshData[i].size(), meshData[i].data(), GL_STATIC_DRAW);
    }
    glEnable(GL_DEPTH_TEST);
    glClearColor(0.64f, 0.69f, 0.72f, 1.0f);
    hasLast = false;
}

Mat placed(float x, float y, float z, float w, float h, float d, float angle) {
    const float s = std::sin(angle), c = std::cos(angle);
    return Mat{{c * w, 0, -s * w, 0, 0, h, 0, 0, s * d, 0, c * d, 0, x, y, z, 1}};
}

void setMatrix(const Mat& world) {
    const Mat mvp = multiply(viewProjection, world);
    glUniformMatrix4fv(matrixLoc, 1, GL_FALSE, mvp.m);
    glUniformMatrix4fv(worldLoc, 1, GL_FALSE, world.m);
}

// photo texture chuno (-1 = koi nahi); wall = khadi satah
void surface(int id, bool wall = false) {
    const bool on = id >= 0 && photos[id] != 0;
    glActiveTexture(GL_TEXTURE1);
    if (on) glBindTexture(GL_TEXTURE_2D, photos[id]);
    glActiveTexture(GL_TEXTURE0);
    glUniform1f(photoLoc, on ? 1.0f : 0.0f);
    glUniform1f(wallLoc, wall ? 1.0f : 0.0f);
}

void box(float x, float y, float z, float w, float h, float d, unsigned color, float angle = 0) {
    setMatrix(placed(x, y, z, w, h, d, angle));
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

void draw3d(size_t id, const Mat& world, unsigned tint = 0xFFFFFF) {
    if (id >= meshBuffer.size()) return;
    setMatrix(world);
    glUniform4f(colorLoc, ((tint >> 16) & 255) / 255.0f, ((tint >> 8) & 255) / 255.0f, (tint & 255) / 255.0f, 1);
    glBindBuffer(GL_ARRAY_BUFFER, meshBuffer[id]);
    glVertexAttribPointer(posLoc, 3, GL_FLOAT, GL_FALSE, 16, nullptr);
    glEnableVertexAttribArray(colLoc);
    glVertexAttribPointer(colLoc, 4, GL_UNSIGNED_BYTE, GL_TRUE, 16, reinterpret_cast<const void*>(12));
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(meshData[id].size() / 16));
}

void model(size_t id, float x, float y, float z, float angle = 0, float sx = 1, float sy = 1, float sz = 1, unsigned tint = 0xFFFFFF) {
    draw3d(id, placed(x, y, z, sx, sy, sz, angle), tint);
}

// X-axis par jhukav (letne ke liye)
Mat pitched(float x, float y, float z, float p) {
    const float s = std::sin(p), c = std::cos(p);
    return Mat{{1, 0, 0, 0, 0, c, s, 0, 0, -s, c, 0, x, y, z, 1}};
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

// stance: 0 khada, 1 baitha, 2 leta
void soldier(float x, float z, float angle, int skin, int weapon, float vx, float vz, unsigned marker, int stance = 0, bool flash = false) {
    glUniform1f(detailLoc, 0.25f);
    int frame = legFrame(angle, vx, vz);
    const int hold = weapon == PISTOL ? 0 : 1;
    float lift = 0;
    if (stance == 1) {
        if (frame == 0) frame = LEG_FRAMES - 1;  // baithne wala frame
        else lift = -0.3f;
    }
    const size_t base = STATIC_MODELS + (skin % HEROES) * HERO_MODELS;
    if (marker) box(x, 0.03f, z, 0.9f, 0.04f, 0.9f, marker, angle);
    Mat root = placed(x, lift, z, 1, 1, 1, angle);
    const float tip = stance == 2 ? 1.45f : 0;
    if (stance == 2) root = multiply(root, pitched(0, 0.35f, -1.0f, tip));
    const float* hip = HIP_SHIFT[frame];
    const float* hand = HAND[hold];
    draw3d(base + frame, root);
    draw3d(base + LEG_FRAMES + hold, multiply(root, placed(hip[0], hip[1], hip[2], 1, 1, 1, 0)));
    const Mat gun = multiply(root, pitched(hand[0] + hip[0], hand[1] + hip[1], hand[2] + hip[2], -tip));
    draw3d(GUN_PISTOL + weapon, gun);
    if (flash) {  // muh se aag
        const float z0 = weapon == PISTOL ? 0.85f : 1.35f;
        const float fx = gun.m[8] * z0 + gun.m[12], fy = gun.m[9] * z0 + gun.m[13] + 0.1f, fz = gun.m[10] * z0 + gun.m[14];
        const float spin = seconds() * 40;
        box(fx, fy, fz, 0.34f, 0.12f, 0.34f, 0xFF9F1C, spin);
        box(fx, fy, fz, 0.12f, 0.34f, 0.12f, 0xFFF3B0, spin);
        box(fx, fy, fz, 0.2f, 0.2f, 0.2f, 0xFFD23F, -spin);
    }
}

void prop(const Prop& p) {
    glUniform1f(detailLoc, 0.7f);
    // model ke neele-hare rang ko asli patton aur patthar jaisa karo
    const unsigned tint = p.type == ROCK_BIG || p.type == ROCK_TALL ? 0xB4AC9C : p.type == TENT || p.type == FLOWER || p.type == CAMPFIRE ? 0xFFFFFF : 0xB8AE6A;
    model(PROPS + p.type, p.x, 0, p.z, p.x * 1.7f, p.s, p.s, p.s, tint);
}

// ilaake ke hisaab se zameen ka rang, raaste aur jheel
void terrain(float px, float pz, float size, const std::vector<Area>& areas) {
    box(0, -0.5f, 0, size, 1, size, 0x56663A);
    for (int i = -12; i <= 16; i++)  // ghaas ke halke-gehre tukde
        for (int k = -16; k <= 16; k++) {
            const float x = i * 19.0f + ((i * 7 + k * 13) % 5), z = k * 19.0f + ((i * 3 + k * 11) % 7);
            if ((i + k * 3) % 3 == 0 && std::fabs(x - px) < 70 && std::fabs(z - pz) < 70)
                box(x, 0.002f, z, 11, 0.004f, 9, (i + k) % 2 ? 0x4A5A32 : 0x6E7044, (i * k) * 0.3f);
        }
    for (const auto& a : areas) {
        const float len = std::hypot(a.x, a.z);
        if (len > 1) { surface(4); box(a.x / 2, 0.010f, a.z / 2, 4.5f, 0.012f, len, 0xB0B0B0, std::atan2(a.x, a.z)); surface(-1); }
        const unsigned ground = a.kind == ROCKS ? 0x8D8F86 : a.kind == FOREST ? 0x35482C : a.kind == DEPOT ? 0x9C8B6E
                              : a.kind == CAMP ? 0xB59A6A : a.kind == LAKE ? 0xD9C98F : 0xB8A17A;
        const float wide = a.kind == BAZAAR ? 22 : 34;
        box(a.x, 0.018f, a.z, wide, 0.012f, wide, ground);
        box(a.x, 0.020f, a.z, wide, 0.012f, wide, ground, 0.785f);
        if (a.kind == LAKE) {
            box(a.x, 0.032f, a.z, 20, 0.014f, 20, 0x2C5466);
            box(a.x, 0.034f, a.z, 20, 0.014f, 20, 0x35606F, 0.785f);
        }
    }
    // door ke pahaad, taaki kinara khaali na lage
    for (int i = 0; i < 28; i++) {
        const float t = i * 0.2244f, r = size * 0.56f, h = 14 + (i * 7) % 13;
        box(std::cos(t) * r, h / 2 - 1, std::sin(t) * r, 26, h, 26, i % 2 ? 0x4C5A50 : 0x5B675C, t + 0.6f);
    }
}

void bullet(float x, float z, float angle, bool mine) {  // lambi lakeer (tracer)
    box(x, 1.15f, z, 0.07f, 0.07f, 1.3f, mine ? 0xFFF176 : 0xFF6B4A, angle);
}

void drawSparks() {
    const float now = seconds();
    for (const auto& k : sparks) {
        const float age = now - k.born, size = 0.2f * (1 - age / 0.4f);
        if (size <= 0) continue;
        for (int i = 0; i < 7; i++) {
            const float t = i * 0.9f + k.x, out = age * 4;
            box(k.x + std::cos(t) * out, 1.3f + std::sin(i * 2.1f) * out * 0.6f, k.z + std::sin(t) * out, size, size, size, i % 2 ? 0xE0243A : 0xFFB703, t);
        }
    }
    sparks.erase(std::remove_if(sparks.begin(), sparks.end(), [now](const Spark& k) { return now - k.born > 0.4f; }), sparks.end());
}

// safe zone ki neeli paardarshi deewar (sabse aakhir me draw karo)
void zoneWall(float radius, float px, float pz) {
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    const int parts = 120;
    const float len = 6.2831853f * radius / parts;
    for (int i = 0; i < parts; i++) {
        const float a = i * 6.2831853f / parts, x = std::cos(a) * radius, z = std::sin(a) * radius;
        if (std::fabs(x - px) > 90 || std::fabs(z - pz) > 90) continue;
        const float pulse = 0.22f + 0.07f * std::sin(seconds() * 3 + i * 0.4f);
        setMatrix(placed(x, 4, z, 0.06f, 8, len, -a));
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glVertexAttribPointer(posLoc, 3, GL_FLOAT, GL_FALSE, 0, cube);
        glDisableVertexAttribArray(colLoc);
        glVertexAttrib4f(colLoc, 1, 1, 1, 1);
        glUniform4f(colorLoc, 0.2f, 0.65f, 1.0f, pulse);
        glDrawArrays(GL_TRIANGLES, 12, 12);  // bas andar-bahar wale do face
    }
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

void house(const Spot& h, bool roof) {
    // har ghar ka apna rang
    const unsigned wallTint = std::fabs(h.x) > std::fabs(h.z) ? 0xC9BCA4 : 0xB0A093;
    const float quarter = 1.5707963f;
    for (int i = 0; i < 4; i++)
        for (int k = 0; k < 3; k++) {
            const float x = h.x - 4.5f + i * 3, z = h.z - 3 + k * 3;
            surface(2);
            model(FLOOR, x, -0.17f, z, 0, 1, 1, 1, 0xD9B38C);
            if (roof) { surface(3); model(ROOF, x, 3.6f, z, 0, 0.84f, 1, 0.84f, 0x7A463A); }
        }
    surface(std::fabs(h.x) > std::fabs(h.z) ? 0 : 1, true);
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
    surface(-1);
    // andar ki sajawat: kaaleen, shelf, batti
    box(h.x, 0.02f, h.z, 3.6f, 0.02f, 2.6f, 0x6E2F2A);
    box(h.x - 5.75f, 1.5f, h.z + 1.5f, 0.25f, 0.08f, 2.2f, 0x5A4028);
    box(h.x - 5.75f, 2.1f, h.z + 1.5f, 0.25f, 0.08f, 2.2f, 0x5A4028);
    box(h.x + 5.8f, 2.0f, h.z - 1.0f, 0.08f, 0.9f, 1.3f, 0x2E4A5A);
    box(h.x, 3.0f, h.z, 0.35f, 0.18f, 0.35f, 0xFFE9A8);
    model(BED, h.x - 4.9f, 0, h.z - 2.7f);
    model(CABINET, h.x + 4.2f, 0, h.z - 3.8f);
    model(TABLE, h.x + 3.9f, 0, h.z + 2.0f);
    model(CHAIR, h.x + 2.5f, 0, h.z + 2.0f, quarter);
}

void item(const Loot& l) {
    const float spin = seconds() * 1.5f;
    if (l.type <= SHOTGUN) model(GUN_PISTOL + l.type, l.x, 0.7f, l.z, spin);
    else if (ammoGun(l.type) >= 0) {
        // rang se pehchano: peela pistol, hara rifle, laal shotgun
        const unsigned tint[3] = {0xFFE070, 0x80E080, 0xFF7060};
        model(AMMOBOX, l.x, 0.1f, l.z, spin, 1, 1, 1, tint[ammoGun(l.type)]);
    }
    else {
        box(l.x, 0.45f, l.z, 0.6f, 0.4f, 0.4f, 0xF4F4F4, spin);
        box(l.x, 0.68f, l.z, 0.36f, 0.06f, 0.12f, 0xE0243A, spin);
        box(l.x, 0.68f, l.z, 0.12f, 0.07f, 0.36f, 0xE0243A, spin);
    }
}

// zameen, ghar, crate, ped: dono mode me ek jaisa. (px, pz) = player
void scenery(float px, float pz, float size, const std::vector<Spot>& houses, const std::vector<Rect>& crates,
             const std::vector<Prop>& props, const std::vector<Area>& areas) {
    terrain(px, pz, size, areas);
    for (const auto& h : houses)
        if (std::fabs(h.x - px) < 70 && std::fabs(h.z - pz) < 70) house(h, true);
    for (const auto& c : crates)
        if (std::fabs(c.x - px) < 60 && std::fabs(c.z - pz) < 60) surface(3, true), model(CRATE, c.x, 0, c.z, 0, c.w / 0.46f, 4, c.d / 0.46f, 0xC48A52);
    surface(-1);
    for (const auto& p : props) {
        const float reach = p.type == GRASS || p.type == FLOWER ? 30 : 75;  // chhoti ghaas sirf paas me
        if (std::fabs(p.x - px) < reach && std::fabs(p.z - pz) < reach) prop(p);
    }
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
    scenery(px, pz, mapRadius * 2 + 20, netHouses, netCrates, netProps, netAreas);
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
                mine ? 0xFFD23F : (u.mate ? 0x2D9CFF : 0xE63946), u.stance, u.flash);
    }
    for (const auto& k : snap.shots) bullet(k.x, k.z, k.angle, k.mine);
    drawSparks();
    zoneWall(snap.radius, px, pz);
}

void drawPractice() {
    const float px = game.me.x, pz = game.me.z;
    setCamera(px, pz, game.aim, indoors(game.houses, px, pz));
    scenery(px, pz, PRACTICE_MAP * 2 + 20, game.houses, game.crates, game.props, game.areas);
    for (const auto& l : game.loot) item(l);
    if (!scoped) soldier(px, pz, game.me.angle, game.skin, game.weapon, game.me.vx, game.me.vz, 0xFFD23F, game.me.stance, game.me.flash > 0);
    for (const auto& b : game.bots)
        soldier(b.x, b.z, b.angle, b.skin, PISTOL, b.moving ? b.vx : 0, b.moving ? b.vz : 0, 0xE63946, 0, b.flash > 0);
    for (const auto& k : game.shots) bullet(k.x, k.z, std::atan2(k.vx, k.vz), k.mine);
    if (!game.hits.empty()) {
        std::lock_guard<std::mutex> lock(shared);
        for (const auto& h : game.hits) {
            sparks.push_back({h.x, h.z, seconds()});
            newHits.insert(newHits.end(), {h.x, h.z, h.damage, h.kill ? 1.0f : 0.0f});
        }
        game.hits.clear();
    }
    drawSparks();
    zoneWall(game.radius, px, pz);
}

// menu ke peeche: chuna hua character saamne khada (screen ke daayein taraf)
void drawShowcase() {
    viewProjection = multiply(perspective(40, 0.3f, 220), lookAt(-1.7f, 1.9f, 5.6f, -1.7f, 1.15f, 0));
    scenery(0, 0, PRACTICE_MAP * 2 + 20, game.houses, game.crates, game.props, game.areas);
    soldier(0, 0, -0.95f + std::sin(seconds() * 0.6f) * 0.15f, game.skin, RIFLE, 0, 0, 0xFFD23F);
}

void draw() {
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glUseProgram(program);
    glEnableVertexAttribArray(posLoc);
    glBindTexture(GL_TEXTURE_2D, noiseTex);
    glUniform1f(detailLoc, 0.7f);
    surface(-1);
    if (online) drawOnline();
    else if (game.state == START) drawShowcase();
    else drawPractice();
    std::lock_guard<std::mutex> lock(shared);
    screenMatrix = viewProjection;
}

}  // namespace

#define JNI(ret, name) extern "C" JNIEXPORT ret JNICALL Java_com_neolab_zonebattle_Native_##name

JNI(void, newGame)(JNIEnv*, jobject) {
    game.moveX = 0; game.moveZ = 0;
    game.firing = false; game.restart = false; game.switchGun = false;
    game.state = START;
    game.hpShown = 100; game.radiusShown = 55; game.botsShown = 0;
    online = false; scoped = false;
    netHp = 100; netAlive = 0; netRadius = 150; netWeapon = 0; netAmmo = 24; netOwned = 1; netMeds = 1; netHeal = 0;
    game.stance = 0; game.useMed = false;
    std::lock_guard<std::mutex> lock(shared);
    newHits.clear();
}

JNI(void, setTextures)(JNIEnv* env, jobject, jintArray ids) {
    jint v[5] = {0, 0, 0, 0, 0};
    env->GetIntArrayRegion(ids, 0, 5, v);
    for (int i = 0; i < 5; i++) photos[i] = static_cast<GLuint>(v[i]);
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
JNI(void, joinWorld)(JNIEnv* env, jobject, jfloatArray crates, jfloatArray houses, jfloatArray props, jfloatArray areas, jfloat radius) {
    auto read = [env](jfloatArray data) {
        std::vector<float> v(env->GetArrayLength(data));
        env->GetFloatArrayRegion(data, 0, static_cast<jsize>(v.size()), v.data());
        return v;
    };
    const auto c = read(crates), h = read(houses), p = read(props), ar = read(areas);
    netProps.clear(); netAreas.clear(); sparks.clear();
    for (size_t i = 0; i + 3 < p.size(); i += 4) netProps.push_back({static_cast<int>(p[i]) % PROP_TYPES, p[i + 1], p[i + 2], p[i + 3]});
    for (size_t i = 0; i + 2 < ar.size(); i += 3) netAreas.push_back({static_cast<int>(ar[i]), ar[i + 1], ar[i + 2]});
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
    netMeds = snap.meds; netHeal = snap.heal; netX = snap.myX; netZ = snap.myZ;
}

JNI(jint, netHp)(JNIEnv*, jobject) { return netHp; }
JNI(jint, netAlive)(JNIEnv*, jobject) { return netAlive; }
JNI(jint, netRadius)(JNIEnv*, jobject) { return netRadius; }
JNI(jint, weapon)(JNIEnv*, jobject) { return online ? netWeapon.load() : game.weaponShown.load(); }
JNI(jint, ammo)(JNIEnv*, jobject) { return online ? netAmmo.load() : game.ammoShown.load(); }
JNI(jint, owned)(JNIEnv*, jobject) { return online ? netOwned.load() : game.ownedShown.load(); }
JNI(void, setStance)(JNIEnv*, jobject, jint stance) { game.stance = stance; }
JNI(void, pickUp)(JNIEnv*, jobject) { game.pickUp = true; }
JNI(void, useMed)(JNIEnv*, jobject) { game.useMed = true; }
JNI(jint, meds)(JNIEnv*, jobject) { return online ? netMeds.load() : game.medsShown.load(); }
JNI(jint, heal)(JNIEnv*, jobject) { return online ? netHeal.load() : game.healShown.load(); }
JNI(jfloat, myX)(JNIEnv*, jobject) { return online ? netX.load() : game.myX.load(); }
JNI(jfloat, myZ)(JNIEnv*, jobject) { return online ? netZ.load() : game.myZ.load(); }

// online me server batata hai ki goli kahan lagi
JNI(void, addSpark)(JNIEnv*, jobject, jfloat x, jfloat z) { sparks.push_back({x, z, seconds()}); }

// practice ke naye hit: x, z, damage, kill
JNI(jfloatArray, takeHits)(JNIEnv* env, jobject) {
    std::lock_guard<std::mutex> lock(shared);
    jfloatArray out = env->NewFloatArray(static_cast<jsize>(newHits.size()));
    env->SetFloatArrayRegion(out, 0, static_cast<jsize>(newHits.size()), newHits.data());
    newHits.clear();
    return out;
}

// duniya ka point screen par kahan hai (0..1); peeche ho to -1
JNI(jfloatArray, project)(JNIEnv* env, jobject, jfloat x, jfloat y, jfloat z) {
    float out[2] = {-1, -1};
    {
        std::lock_guard<std::mutex> lock(shared);
        const float* m = screenMatrix.m;
        const float w = m[3] * x + m[7] * y + m[11] * z + m[15];
        if (w > 0.1f) {
            out[0] = (m[0] * x + m[4] * y + m[8] * z + m[12]) / w * 0.5f + 0.5f;
            out[1] = 0.5f - (m[1] * x + m[5] * y + m[9] * z + m[13]) / w * 0.5f;
        }
    }
    jfloatArray result = env->NewFloatArray(2);
    env->SetFloatArrayRegion(result, 0, 2, out);
    return result;
}
