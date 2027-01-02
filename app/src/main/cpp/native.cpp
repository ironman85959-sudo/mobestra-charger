// OpenGL ES 2 renderer aur Kotlin se jodne wala JNI.
#include <GLES3/gl3.h>
#ifdef __ANDROID__
#include <android/log.h>
#endif
#include <jni.h>
#include <chrono>
#include <cmath>
#include <cstring>
#include <array>
#include <map>
#include <mutex>
#include "anim_data.h"
#include "game.h"
#include "gfx.h"
#include "car_data.h"
#include "japan_data.h"
#include "town_data.h"
#include "city_mesh.h"
#include "refine.h"
#include "anim_mesh.h"
#include "net.h"

namespace {

// tools/make_models.py ka order; ped-patthar PROPS_AT se (anim_data.h)
enum Model { WALL, DOORWAY, WINDOW, FLOOR, ROOF, BED, CHAIR, TABLE, CLOSET, CRATE, GUN_PISTOL, GUN_RIFLE, GUN_SHOTGUN, AMMOBOX, SOFA, BOOKCASE, COFFEE, LAMP, PLANT };
const int STRIDE = 24;

Game game;
GLuint program = 0;
GLint posLoc = -1, colLoc = -1, matrixLoc = -1, colorLoc = -1;
std::vector<std::vector<uint8_t>> meshData;  // har vertex 24 byte: pos, rgba, normal, uv
std::vector<GLuint> meshBuffer;
std::chrono::steady_clock::time_point last;
bool hasLast = false;
GLint worldLoc = -1, detailLoc = -1;
GLuint noiseTex = 0;
GLint photoLoc = -1, wallLoc = -1;
GLuint photos[5] = {0, 0, 0, 0, 0};  // eent, plaster, concrete, jung laga lohaa, sadak
GLuint atlasTex = 0, skyTex = 0, skyProgram = 0, charTex = 0, fabricTex = 0, cityTex = 0, townTex = 0;
GLint camoLoc = -1, stripeLoc = -1;
GLint nrmLoc = -1, uvLoc = -1, palLoc = -1, usePalLoc = -1;
float camDir[3] = {0, 0, 1}, camFov = 55;
float eye[3] = {0, 2, 0};
float aspect = 2;
std::atomic<bool> scoped{false};

// online: ye sab sirf GL thread chhoota hai, neeche ke atomic HUD padhta hai
std::atomic<bool> online{false};
Snapshot prevSnap, snap;
float snapGap = 0.1f;
std::vector<Rect> netCrates;
std::vector<Spot> netHouses;
float mapRadius = 150;
std::chrono::steady_clock::time_point snapAt;
std::atomic<int> netHp{100}, netAlive{0}, netRadius{150}, netWeapon{0}, netAmmo{12}, netReserve{24}, netReload{0}, netSlots{0}, netCur{2}, netNear{-1}, netMeds{1}, netHeal{0};
std::atomic<float> netX{0}, netZ{0};
std::vector<Prop> netProps;
std::vector<Area> netAreas;

// goli lagne ki chingari, aur screen par damage number ke liye jaankari
struct Spark { float x, z, born; };
std::vector<Spark> sparks;
struct Puff { float x, y, z, born; };
std::vector<Puff> smokes;      // nali se nikla dhuan
std::vector<float> dusts;      // is frame ki pairon ki dhool: x, y, z, size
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

// camera "pivot" (kandhe ke upar) ke peeche, usi lakeer par jis par goli jaati hai
float focusX = 0, focusZ = 0;  // apna sipahi kahan hai
void setCamera(float x, float y, float z, float yaw, float pitch, int stance, bool inside, const std::vector<Rect>& walls) {
    focusX = x; focusZ = z;
    const Ray r = aimRay(x, y, z, yaw, pitch, stance);
    float back = scoped ? -0.5f : inside ? 2.4f : 4.8f;
    // deewar ke peeche camera na jaaye
    if (back > 0) {
        float free = 0.3f;
        for (; free < back; free += 0.2f) {
            const float cx = r.x - r.dx * (free + 0.2f), cz = r.z - r.dz * (free + 0.2f), cy = r.y - r.dy * (free + 0.2f);
            bool hit = false;
            for (const auto& w : walls) hit |= std::fabs(cx - w.x) < w.w / 2 + 0.1f && std::fabs(cz - w.z) < w.d / 2 + 0.1f && cy < w.h;
            if (hit) break;
        }
        back = std::min(back, std::max(1.1f, free));
    }
    const float ex = r.x - r.dx * back, ey = std::max(0.3f, r.y - r.dy * back), ez = r.z - r.dz * back;
    const int level = ((online ? netSlots.load() : game.bag.packed()) >> (8 * (online ? netCur.load() : game.bag.cur) + 4)) & 15;
    const float zoom[5] = {46, 40, 30, 16, 9};  // bina scope, red dot, 2x, 4x, 8x
    camFov = scoped ? zoom[std::min(level, 4)] : 58;
    camDir[0] = r.dx; camDir[1] = r.dy; camDir[2] = r.dz;
    eye[0] = ex; eye[1] = ey; eye[2] = ez;
    viewProjection = multiply(perspective(camFov, 0.3f, 420), lookAt(ex, ey, ez, ex + r.dx, ey + r.dy, ez + r.dz));
}

// 5 face: upar, saamne, bayein, dayein, peeche
const float faces[5][12] = {
    {-1, 1, -1, -1, 1, 1, 1, 1, 1, 1, 1, -1},
    {-1, -1, 1, 1, -1, 1, 1, 1, 1, -1, 1, 1},
    {-1, -1, -1, -1, -1, 1, -1, 1, 1, -1, 1, -1},
    {1, -1, 1, 1, -1, -1, 1, 1, -1, 1, 1, 1},
    {1, -1, -1, -1, -1, -1, -1, 1, -1, 1, 1, -1},
};
const float normals[5][3] = {{0, 1, 0}, {0, 0, 1}, {-1, 0, 0}, {1, 0, 0}, {0, 0, -1}};
float cube[5 * 6 * 3];

void buildCube() {
    const int order[6] = {0, 1, 2, 0, 2, 3};
    int n = 0;
    for (const auto& f : faces)
        for (int i : order)
            for (int k = 0; k < 3; k++) cube[n++] = f[i * 3 + k] / 2;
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

GLint matLoc, eyeLoc, lightLoc, clipLoc, shadowOnLoc, reflOnLoc, screenLoc, timeLoc, wetLoc, rainLoc, sunLoc; GLint windLoc = 0, lampLoc = 0, duskLoc = -1;
GLuint postProgram = 0, dotProgram = 0;
gfx::Target shadowMap, mirror, scene;
int screenW = 2, screenH = 2;
std::atomic<int> quality{0};  // 0 smooth, 1 medium, 2 high, 3 ultra, 4 max
int level = 0;                 // is frame ka graphics level
bool lite = true;             // is frame me SMOOTH (draw() tay karta hai)
GLuint fullProgram = 0, liteProgram = 0, cubeBuffer = 0;
std::vector<std::array<float, 4>> bounds;
int gunsAt = 0;  // guns.bin ke mesh: SMG, sniper, chaaku, scope x3
size_t gunModel(int gun) { return gun <= SHOTGUN ? GUN_PISTOL + gun : gunsAt + gun - G_SMG; }  // har mesh ka gola: beech x y z, naap
float planes[6][4];                        // camera ke bahar wali cheezein mat banao
int carBodyId = 0, carGlassId = 0, wheelId = 0, mountainId = 0, hyperBodyId = 0, hyperGlassId = 0, sedanBodyId = 0, sedanGlassId = 0, alloyId = 0, suvId = 0, muscleId = 0;
std::vector<float> skids;  // drift ke nishaan: x, z, disha
int pass = 0;  // 0 asli, 1 shadow, 2 parchhai
float raining = 0, wetness = 0;

void upload(size_t i) {
    glBindBuffer(GL_ARRAY_BUFFER, meshBuffer[i]);
    glBufferData(GL_ARRAY_BUFFER, meshData[i].size(), meshData[i].data(), GL_STATIC_DRAW);
}

void useShader(GLuint next) {
    program = next;
    auto at = [](const char* name) { return glGetUniformLocation(program, name); };
    posLoc = glGetAttribLocation(program, "p"); colLoc = glGetAttribLocation(program, "col");
    nrmLoc = glGetAttribLocation(program, "nrm"); uvLoc = glGetAttribLocation(program, "tc");
    matrixLoc = at("m"); colorLoc = at("c"); worldLoc = at("w"); detailLoc = at("k");
    palLoc = at("pal"); usePalLoc = at("usePal"); photoLoc = at("h"); wallLoc = at("u");
    windLoc = at("wind"); lampLoc = at("lamp"); matLoc = at("mat"); eyeLoc = at("eye"); lightLoc = at("lightVP"); clipLoc = at("clipY"); shadowOnLoc = at("shadowOn");
    camoLoc = at("camo"); reflOnLoc = at("reflOn"); stripeLoc = at("stripe"); glUseProgram(program); glUniform1f(stripeLoc, -1); screenLoc = at("screen"); timeLoc = at("time"); wetLoc = at("wet"); rainLoc = at("rain"); sunLoc = at("sunDir"); duskLoc = at("dusk");
    glUseProgram(program);
    glUniform1i(at("noiseT"), 0); glUniform1i(at("photoT"), 1); glUniform1i(at("atlasT"), 2);
    glUniform1i(at("charT"), 6); glUniform1i(at("fabricT"), 7); glUniform1i(at("shadowT"), 3); glUniform1i(at("reflT"), 4); glUniform1i(at("envT"), 5); glUniform1i(at("cityT"), 8);
}

void appendMeshes(const std::vector<uint8_t>& v) {
    size_t o = 0;
    auto u32 = [&]() { uint32_t n = 0; if (o + 4 <= v.size()) std::memcpy(&n, &v[o], 4); o += 4; return n; };
    for (uint32_t i = 0, count = u32(); i < count && o < v.size(); i++) {
        const size_t bytes = static_cast<size_t>(u32()) * STRIDE;
        if (o + bytes > v.size()) break;
        meshData.emplace_back(v.begin() + o, v.begin() + o + bytes);
        o += bytes;
    }
}

struct Fine { GLuint buffer = 0; GLsizei vertices = 0; };
std::map<size_t, Fine> fine[2];  // [0] = 4x tikon, [1] = 16x
void splitLegs();
std::vector<size_t> houseId;  // har imarat ka mesh
size_t animId[4] = {};       // chhatri, plane, pankha, panchhi ka pankh
size_t interiorId = 0;
void buildHouses() {
    // CITY_BUILDINGS ke kram me: kis jagah kaisi basti
    using namespace gfx;
    const int looks[12] = {HOMES, FLATS, SHOPS, WORKSITE, FLATS, HOMES, FLATS, COLONY, SHOPS, HOMES, TEMPLE_LOT, HOMES};
    int i = 0;
    for (const auto& b : CITY_BUILDINGS) {
        auto bytes = house(b.w, b.d, b.h, looks[i % 12], i).bytes;
        if (i < static_cast<int>(houseId.size()) && houseId[i] < meshData.size()) meshData[houseId[i]] = std::move(bytes);
        else { houseId.resize(i + 1); houseId[i] = meshData.size(); meshData.push_back(std::move(bytes)); }
        i++;
    }
    const Mesh extra[4] = {canopy(), airplane(), propeller(), wing()};
    for (int k = 0; k < 4; k++) {
        if (animId[k] && animId[k] < meshData.size()) meshData[animId[k]] = extra[k].bytes;
        else { animId[k] = meshData.size(); meshData.push_back(extra[k].bytes); }
    }
    auto inside = interior().bytes;
    if (interiorId && interiorId < meshData.size()) meshData[interiorId] = std::move(inside);
    else { interiorId = meshData.size(); meshData.push_back(std::move(inside)); }
}
void setupGl() {
    for (auto& set : fine) set.clear();  // naya context: purane buffer khatam
    buildCube();
    fullProgram = gfx::link(gfx::WORLD_VS, gfx::WORLD_FS);
    liteProgram = gfx::link(gfx::WORLD_VS, gfx::LITE_FS);
    skyProgram = gfx::link(gfx::SCREEN_VS, gfx::SKY_FS);
    postProgram = gfx::link(gfx::SCREEN_VS, gfx::POST_FS);
    dotProgram = gfx::link(gfx::DOT_VS, gfx::DOT_FS);
    useShader(fullProgram);
    // dibba ek hi baar GPU par: jagah aur normal
    std::vector<float> solid;
    for (int i = 0; i < 30; i++)
        solid.insert(solid.end(), {cube[i * 3], cube[i * 3 + 1], cube[i * 3 + 2], normals[i / 6][0], normals[i / 6][1], normals[i / 6][2]});
    glGenBuffers(1, &cubeBuffer);
    glBindBuffer(GL_ARRAY_BUFFER, cubeBuffer);
    glBufferData(GL_ARRAY_BUFFER, solid.size() * sizeof(float), solid.data(), GL_STATIC_DRAW);
    buildNoise();
    // sky.jpg ke mipmap (environment map) Kotlin banata hai
    // code se bane mesh models ke peeche jodo (context dobara bane to na doharayein)
    static size_t loaded = 0;
    if (!loaded || meshData.size() < loaded + 13) {
        loaded = meshData.size();
        for (const auto& m : {gfx::carBody(), gfx::carGlass(), gfx::wheel(), gfx::mountains(), gfx::hyperBody(), gfx::cabin(-1.45f, 0.85f, 0.86f, 0.88f, 1.2f), gfx::sedanBody(), gfx::cabin(-1.6f, 1.0f, 0.9f, 1.05f, 1.53f), gfx::alloyWheel(), gfx::suvBody(), gfx::cabin(-2.05f, 0.9f, 0.96f, 1.33f, 1.9f), gfx::muscleBody(), gfx::cabin(-1.55f, 0.45f, 0.86f, 1.02f, 1.47f)}) meshData.push_back(m.bytes);
    }
    carBodyId = loaded; carGlassId = loaded + 1; wheelId = loaded + 2; mountainId = loaded + 3;
    hyperBodyId = loaded + 4; hyperGlassId = loaded + 5;
    sedanBodyId = loaded + 6; sedanGlassId = loaded + 7; alloyId = loaded + 8;
    suvId = loaded + 9; muscleId = loaded + 11;
    // purane ped-ghaas ki jagah code se bane
    meshData[PROPS_AT + TREE_A] = gfx::broadTree(11, 6.5f, 2.6f, 0xD8E8B8).bytes;
    meshData[PROPS_AT + TREE_B] = gfx::broadTree(29, 7.8f, 2.2f, 0xF0E8A8).bytes;
    meshData[PROPS_AT + PINE] = gfx::pineTree(5, 8.0f).bytes;
    meshData[PROPS_AT + BUSH] = gfx::bush(3).bytes;
    meshData[PROPS_AT + GRASS] = gfx::grassClump(9).bytes;
    splitLegs();
    buildHouses();
    meshBuffer.assign(meshData.size(), 0);
    glGenBuffers(static_cast<GLsizei>(meshBuffer.size()), meshBuffer.data());
    for (size_t i = 0; i < meshData.size(); i++) upload(i);
    bounds.clear();
    for (const auto& mesh : meshData) {
        float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
        for (size_t o = 0; o + STRIDE <= mesh.size(); o += STRIDE) {
            float p[3];
            std::memcpy(p, &mesh[o], 12);
            for (int k = 0; k < 3; k++) { lo[k] = std::min(lo[k], p[k]); hi[k] = std::max(hi[k], p[k]); }
        }
        bounds.push_back({(lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, (lo[2] + hi[2]) / 2,
                          std::hypot(std::hypot(hi[0] - lo[0], hi[1] - lo[1]), hi[2] - lo[2]) / 2});
    }
    shadowMap = mirror = scene = gfx::Target{};  // naya context
    glEnable(GL_DEPTH_TEST);
    hasLast = false;
}

void drawSky() {
    if (!skyTex || pass == 1) return;
    const float t = std::tan(camFov * 3.14159265f / 360.0f);
    const float fx = camDir[0], fy = camDir[1], fz = camDir[2], l = std::sqrt(fx * fx + fz * fz);
    const float rx = -fz / l, rz = fx / l, flip = pass == 2 ? -1.0f : 1.0f;
    glUseProgram(skyProgram);
    glUniform3f(glGetUniformLocation(skyProgram, "fw"), fx, fy * flip, fz);
    glUniform3f(glGetUniformLocation(skyProgram, "rt"), rx * t * aspect, 0, rz * t * aspect);
    glUniform3f(glGetUniformLocation(skyProgram, "up"), -rz * fy * t, (rz * fx - rx * fz) * t * flip, rx * fy * t);
    glUniform1f(glGetUniformLocation(skyProgram, "rain"), raining);
    glUniform1f(glGetUniformLocation(skyProgram, "dusk"), game.raceMode ? 1.0f : 0.0f);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, skyTex);
    glDisable(GL_DEPTH_TEST);
    glDrawArrays(GL_TRIANGLES, 0, 3);  // bina attribute ke
    glEnable(GL_DEPTH_TEST);
}

Mat placed(float x, float y, float z, float w, float h, float d, float angle) {
    const float s = std::sin(angle), c = std::cos(angle);
    return Mat{{c * w, 0, -s * w, 0, 0, h, 0, 0, s * d, 0, c * d, 0, x, y, z, 1}};
}

const float WATER_Y = -0.3f;
float mirrorY = WATER_Y;  // race me sadak ki satah
const Mat* lightOverride = nullptr;
bool reflecting = false;

void setMatrix(const Mat& world) {
    Mat vp = lightOverride ? *lightOverride : viewProjection;
    if (reflecting) {  // y ko paani ki satah par palto
        const Mat flip{{1, 0, 0, 0, 0, -1, 0, 0, 0, 0, 1, 0, 0, 2 * mirrorY, 0, 1}};
        vp = multiply(viewProjection, flip);
    }
    const Mat mvp = multiply(vp, world);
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

void updatePlanes() {
    const float* m = viewProjection.m;
    for (int i = 0; i < 6; i++) {
        const float sign = i % 2 ? -1.0f : 1.0f;
        for (int k = 0; k < 4; k++) planes[i][k] = m[k * 4 + 3] + sign * m[k * 4 + i / 2];
        const float l = std::sqrt(planes[i][0] * planes[i][0] + planes[i][1] * planes[i][1] + planes[i][2] * planes[i][2]);
        for (float& v : planes[i]) v /= l > 0 ? l : 1;
    }
}

// sirf asli pass me: gola camera ke daayre se bahar ho to chhod do
bool hidden(float x, float y, float z, float r) {
    if (pass != 0) return false;
    for (const auto& p : planes)
        if (p[0] * x + p[1] * y + p[2] * z + p[3] < -r) return true;
    return false;
}

void cubeState() {
    glBindBuffer(GL_ARRAY_BUFFER, cubeBuffer);
    glVertexAttribPointer(posLoc, 3, GL_FLOAT, GL_FALSE, 24, nullptr);
    glVertexAttribPointer(nrmLoc, 3, GL_FLOAT, GL_FALSE, 24, reinterpret_cast<const void*>(12));
    glEnableVertexAttribArray(posLoc);
    glEnableVertexAttribArray(nrmLoc);
    glDisableVertexAttribArray(colLoc);
    glDisableVertexAttribArray(uvLoc);
    glVertexAttrib4f(colLoc, 1, 1, 1, 0);
    glVertexAttrib2f(uvLoc, 4.0f / 1024, 4.0f / 1024);  // atlas ka safed hissa
}

void box(float x, float y, float z, float w, float h, float d, unsigned color, float angle = 0) {
    if (hidden(x, y, z, std::sqrt(w * w + h * h + d * d) / 2)) return;
    setMatrix(placed(x, y, z, w, h, d, angle));
    cubeState();
    glUniform4f(colorLoc, ((color >> 16) & 255) / 255.0f, ((color >> 8) & 255) / 255.0f, (color & 255) / 255.0f, 1);
    glDrawArrays(GL_TRIANGLES, 0, 30);
}

void blob(float x, float z, float r) {
    if (!lite || pass != 0 || hidden(x, 0.1f, z, r * 2)) return;
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glUniform1f(usePalLoc, 0);
    glUniform1f(detailLoc, 0);
    glUniform1f(photoLoc, 0);
    GLint material = 0;
    glGetUniformiv(program, matLoc, &material);
    glUniform1i(matLoc, gfx::PLAIN);
    cubeState();
    glVertexAttrib3f(colLoc, 1, 1, 1);
    for (int i = 0; i < 2; i++) {  // do tirche chaukor = lagbhag gol
        setMatrix(placed(x, 0.098f + i * 0.002f, z, r * 1.7f, 0.002f, r * 1.7f, i * 0.785f));
        glUniform4f(colorLoc, 0, 0, 0, 0.22f);
        glDrawArrays(GL_TRIANGLES, 0, 6);
    }
    glUniform1i(matLoc, material);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

// ULTRA/MAX: character ke bhaari model, pehli baar dikhne par bante hain
int detail = 0;                  // abhi jo ban raha hai uska: 0, 1, 2
int fineMade = 0, fineUsed = 0;  // is frame me kitne naye bane / kitne sipahi bhaari

const Fine* finer(size_t id, int steps) {
    auto found = fine[steps - 1].find(id);
    if (found != fine[steps - 1].end()) return &found->second;
    if (fineMade >= 1 || id >= meshData.size()) return nullptr;  // ek frame me ek hi, taaki atke nahi
    fineMade++;
    auto bytes = gfx::refine(meshData[id]);
    if (steps == 2) bytes = gfx::refine(bytes);
    Fine f;
    glGenBuffers(1, &f.buffer);
    glBindBuffer(GL_ARRAY_BUFFER, f.buffer);
    glBufferData(GL_ARRAY_BUFFER, bytes.size(), bytes.data(), GL_STATIC_DRAW);
    f.vertices = static_cast<GLsizei>(bytes.size() / STRIDE);
    return &(fine[steps - 1][id] = f);
}
void dropFine() {
    for (auto& set : fine) {
        for (auto& f : set) glDeleteBuffers(1, &f.second.buffer);
        set.clear();
    }
}

float seconds();
void draw3d(size_t id, const Mat& world, unsigned tint = 0xFFFFFF) {
    if (id >= meshBuffer.size()) return;
    if (id < bounds.size()) {
        const float* m = world.m;
        const auto& b = bounds[id];
        const float grow = std::sqrt(std::max({m[0] * m[0] + m[1] * m[1] + m[2] * m[2], m[4] * m[4] + m[5] * m[5] + m[6] * m[6], m[8] * m[8] + m[9] * m[9] + m[10] * m[10]}));
        if (hidden(m[0] * b[0] + m[4] * b[1] + m[8] * b[2] + m[12], m[1] * b[0] + m[5] * b[1] + m[9] * b[2] + m[13],
                   m[2] * b[0] + m[6] * b[1] + m[10] * b[2] + m[14], b[3] * grow)) return;
    }
    setMatrix(world);
    float sway = 0;
    if (id >= PROPS_AT && id < PROPS_AT + PROP_TYPES) {
        const int type = static_cast<int>(id - PROPS_AT);
        sway = type <= PINE ? 0.0028f : type == GRASS || type == FLOWER ? 0.22f : 0.0f;
    }
    glUniform2f(windLoc, sway * (1.0f + raining * 2.0f), seconds());
    glUniform4f(colorLoc, ((tint >> 16) & 255) / 255.0f, ((tint >> 8) & 255) / 255.0f, (tint & 255) / 255.0f, 1);
    const Fine* heavy = nullptr;
    if (detail > 0) {
        heavy = finer(id, detail);
        if (!heavy && detail > 1) heavy = finer(id, 1);
    }
    glBindBuffer(GL_ARRAY_BUFFER, heavy ? heavy->buffer : meshBuffer[id]);
    glVertexAttribPointer(posLoc, 3, GL_FLOAT, GL_FALSE, STRIDE, nullptr);
    glEnableVertexAttribArray(colLoc);
    glEnableVertexAttribArray(nrmLoc);
    glEnableVertexAttribArray(uvLoc);
    glVertexAttribPointer(colLoc, 4, GL_UNSIGNED_BYTE, GL_TRUE, STRIDE, reinterpret_cast<const void*>(12));
    glVertexAttribPointer(nrmLoc, 3, GL_BYTE, GL_TRUE, STRIDE, reinterpret_cast<const void*>(16));
    glVertexAttribPointer(uvLoc, 2, GL_UNSIGNED_SHORT, GL_TRUE, STRIDE, reinterpret_cast<const void*>(20));
    glDrawArrays(GL_TRIANGLES, 0, heavy ? heavy->vertices : static_cast<GLsizei>(meshData[id].size() / STRIDE));
}

void model(size_t id, float x, float y, float z, float angle = 0, float sx = 1, float sy = 1, float sz = 1, unsigned tint = 0xFFFFFF, const Mat* ready = nullptr) {
    draw3d(id, ready ? *ready : placed(x, y, z, sx, sy, sz, angle), tint);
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

// har character ka libaas: shirt, pant, joote, chamdi, dhad, baal, dastane, helmet, backpack, vest, pouch, knee, topi
// NONE = wo cheez is character ne nahi pehni
const unsigned NONE = 0xFF000000u;
const unsigned OUTFITS[5][13] = {
    {0x5C6638, 0x4E5636, 0x2E241A, 0xB97E56, 0x525C34, 0x1C140E, 0x2A2C22, 0x55603A, 0x4A4C30, 0x3E452A, 0x565032, 0x33362A, NONE},  // SIPAHI
    {0x2A2E34, 0x23262B, 0x101012, 0x9A6444, 0x262A30, 0x0E0B0A, 0x141416, 0x1E2126, NONE, 0x2E3238, 0x1A1C20, 0x18191C, NONE},      // COMMANDO
    {0x9A8058, 0x6E5E42, 0x46301E, 0xC89068, 0x8A7450, 0x3B2615, 0x4A3524, NONE, 0x5C4A30, NONE, 0x4A3A26, NONE, 0x7A6642},          // SHIKARI
    {0x8E2F28, 0x2A3C58, 0x1D1A18, 0xB97E56, 0x8E2F28, 0x140E0A, 0x252528, NONE, NONE, NONE, 0x2A2018, 0x222226, 0x1A1A1E},          // RIDER
    {0x3A5A7E, 0x6E6A60, 0x3A2C20, 0xD6A27C, 0x35546F, 0x6A4420, 0x2E2E30, 0xB8BCC2, 0x6A4E30, 0x2E3A46, 0x3A3026, NONE, NONE},      // PILOT
};
const float CAMO[5] = {1, 0, 1, 0, 0};

struct Look { float x, y, z, angle; int skin, weapon; float vx, vz; unsigned marker; int stance; bool flash; int action; float progress; };

Mat rolled(float a) {
    const float s = std::sin(a), c = std::cos(a);
    return Mat{{c, s, 0, 0, -s, c, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};
}

// letkar rengne ke liye khade pairon ke do hisse: baayan aur daayan
int legAt[2] = {-1, -1};
void splitLegs() {
    const std::vector<uint8_t> both = meshData[L_IDLE_AT];
    for (int side = 0; side < 2; side++) {
        std::vector<uint8_t> half;
        for (size_t o = 0; o + 3 * STRIDE <= both.size(); o += 3 * STRIDE) {
            float x = 0, v;
            for (int i = 0; i < 3; i++) { std::memcpy(&v, &both[o + i * STRIDE], 4); x += v; }
            if ((x > 0) == (side == 1)) half.insert(half.end(), both.begin() + o, both.begin() + o + 3 * STRIDE);
        }
        if (legAt[side] >= 0 && legAt[side] < static_cast<int>(meshData.size())) meshData[legAt[side]] = std::move(half);  // context dobara bana
        else { legAt[side] = static_cast<int>(meshData.size()); meshData.push_back(std::move(half)); }
    }
}

void soldier(const Look& s) {
    if (s.y < 1.5f) blob(s.x, s.z, s.stance == 2 ? 0.9f : 0.5f);
    glUniform1f(detailLoc, 0.3f);
    float palette[14 * 3] = {1, 1, 1};
    for (int i = 0; i < 13; i++) {
        const unsigned color = OUTFITS[s.skin % 5][i];
        for (int k = 0; k < 3; k++) palette[(i + 1) * 3 + k] = color == NONE ? -1.0f : ((color >> (16 - 8 * k)) & 255) / 255.0f;
    }
    glUniform3fv(palLoc, 14, palette);
    glUniform1f(camoLoc, CAMO[s.skin % 5]);
    glActiveTexture(GL_TEXTURE6); glBindTexture(GL_TEXTURE_2D, charTex);
    glActiveTexture(GL_TEXTURE7); glBindTexture(GL_TEXTURE_2D, fabricTex);
    glActiveTexture(GL_TEXTURE0);
    if (s.marker) box(s.x, 0.03f, s.z, 0.9f, 0.04f, 0.9f, s.marker, s.angle);
    glUniform1f(usePalLoc, 1);
    glUniform1i(matLoc, gfx::CLOTH);
    struct Restore { ~Restore() { glUniform1i(matLoc, gfx::PLAIN); } } restore;
    const Mat root = placed(s.x, s.y, s.z, 1, 1, 1, s.angle);
    if (s.action == DEAD || s.action == PICKING) {  // poore badan ki animation
        const int first = s.action == DEAD ? F_DEATH_AT : F_PICK_AT, count = s.action == DEAD ? F_DEATH_N : F_PICK_N;
        draw3d(first + std::min(count - 1, static_cast<int>(s.progress * count)), root);
        glUniform1f(usePalLoc, 0);
        return;
    }
    // pair: chalne ki disha me ghoomte hain (peeche chalo to ulta), dhad nishane par
    const bool moving = std::hypot(s.vx, s.vz) > 0.001f;
    float twist = 0;
    bool backwards = false;
    if (moving) {
        twist = std::remainder(std::atan2(s.vx, s.vz) - s.angle, 6.2831853f);
        if (std::fabs(twist) > 1.9f) { backwards = true; twist = std::remainder(twist + 3.14159265f, 6.2831853f); }
        twist = std::max(-1.1f, std::min(1.1f, twist));
    }
    auto cycle = [&](int count, float speed) { const int i = static_cast<int>(seconds() * speed) % count; return backwards ? count - 1 - i : i; };
    // apne sipahi ke liye: zameen par utarne aur bandook badalne ka pal yaad rakho
    static float wasY = 0, landed = -9, swapped = -9;
    static int held = -1;
    const bool mine = std::hypot(s.x - focusX, s.z - focusZ) < 0.2f;
    if (mine && pass == 0) {
        if (wasY > 0.25f && s.y <= 0.05f) {
            landed = seconds();
            for (int i = 0; i < 10; i++) smokes.push_back({s.x + std::sin(i * 0.63f) * 0.5f, 0.1f, s.z + std::cos(i * 0.63f) * 0.5f, seconds()});
        }
        if (held >= 0 && held != s.weapon) swapped = seconds();
        wasY = s.y; held = s.weapon;
    }
    const float squat = mine ? std::max(0.0f, 1.0f - (seconds() - landed) / 0.35f) : 0.0f;
    const float draw = mine ? std::max(0.0f, 1.0f - (seconds() - swapped) / 0.35f) : 0.0f;
    const bool falling = s.y > 2.5f;  // plane se koodna
    const bool prone = s.stance == 2, air = s.y > 0.05f, firing = s.flash && s.action != RELOADING;
    const bool blade = s.weapon == G_KNIFE, pistol = s.weapon == PISTOL, heavy = s.weapon == G_SNIPER || s.weapon == SHOTGUN;
    const float t = seconds(), step = std::sin(t * 12 * 0.785f);  // daud ka ek kadam
    int low = L_IDLE_AT;
    if (prone) low = L_IDLE_AT;  // lete hue pair daudte nahi, rengte hain
    else if (air) low = L_JUMP_AT;
    else if (squat > 0.15f && !moving) low = L_SIT_AT;
    else if (s.stance == 1) low = moving ? L_SNEAK_AT + cycle(L_SNEAK_N, 8) : L_SIT_AT;
    else if (moving) low = L_RUN_AT + cycle(L_RUN_N, 12);
    int upper = U_AIM_AT;
    if (s.action == RELOADING) upper = U_RELOAD_AT + std::max(0, std::min(U_RELOAD_N - 1, static_cast<int>(s.progress * U_RELOAD_N)));
    else if (s.flash) upper = U_SHOOT_AT + static_cast<int>(t * 14) % U_SHOOT_N;

    // har haalat me dhad ka jhukaav: aage (lean), bagal me (tilt), ghumaav (turn), upar-neeche (bob)
    float lean = 0, tilt = 0, turn = 0, bob = 0;
    if (!prone) {
        if (s.stance == 1) lean = 0.16f;                                    // baithkar aage jhuko
        else if (moving && !air) {                                          // daudna
            lean = (backwards ? -0.06f : firing ? 0.07f : pistol || blade ? 0.2f : 0.15f);
            tilt = -twist * 0.08f;
            bob = std::fabs(step) * 0.05f;
        } else if (air) lean = 0.1f;
        else { bob = std::sin(t * 2) * 0.008f; turn = std::sin(t * 0.5f + s.x) * 0.06f; }  // saans, idhar udhar dekhna
        lean += squat * 0.4f;
    } else { lean = -0.22f; if (moving) tilt = std::sin(t * 6) * 0.1f; }  // chhati utha kar
    if (firing && !blade) lean -= (heavy ? 0.09f : pistol ? 0.05f : 0.025f) * (prone ? 0.4f : 1.0f);  // jhatka
    if (blade && s.flash) { turn = std::sin(t * 14) * 0.7f; lean += 0.2f; }  // chaaku ka vaar

    // kaunsa model: paas wale bhaari, door wale halke. parchhai/parchhayi-aks me hamesha halka
    if (pass == 0 && level >= 3) {
        const float far = std::hypot(s.x - eye[0], s.z - eye[2]);
        if (far < 25 && fineUsed < (level >= 4 ? 6 : 4)) { detail = level >= 4 && far < 8 ? 2 : 1; fineUsed++; }
    }
    Mat base = root;
    if (falling) {
        // pehle pet ke bal girna, phir chhatri khulte hi seedha latak kar jhoolna
        const float open = std::max(0.0f, std::min(1.0f, (34.0f - s.y) / 4.0f));
        const float swing = std::sin(t * 2.2f) * 0.16f * open;
        base = multiply(multiply(root, pitched(0, 0.9f, 0, 1.25f * (1 - open) + swing * 0.6f)), multiply(rolled(swing), placed(0, -0.9f, 0, 1, 1, 1, 0)));
        lean = 0; turn = 0;
        if (open > 0.05f) {
            glUniform1f(usePalLoc, 0); glUniform1i(matLoc, gfx::PLAIN);
            const float grow = 0.25f + 0.75f * open + std::sin(open * 3.14159f) * 0.18f;  // khulte waqt jhatka
            draw3d(animId[0], multiply(multiply(root, rolled(swing)), placed(0, 4.1f, 0, grow, 0.4f + 0.6f * open, grow, 0)));
            glUniform1f(usePalLoc, 1); glUniform1i(matLoc, gfx::CLOTH);
        }
    }
    if (prone) base = multiply(root, pitched(0, 0.22f, -0.9f, 1.45f));
    const float* hip = PELVIS[low - LOW_AT];
    if (prone && legAt[0] >= 0) {
        // rengna: ek ghutna bahar aakar dhakka deta hai, phir doosra
        for (int side = 0; side < 2; side++) {
            const float push = moving ? std::max(0.0f, std::sin(t * 6 + side * 3.14159f)) : 0.0f;
            const float out = (side ? 1 : -1) * (0.08f + push * 0.6f);
            const Mat leg = multiply(multiply(placed(hip[0], hip[1] + push * 0.14f, hip[2], 1, 1, 1, 0), rolled(out)), placed(-hip[0], -hip[1], -hip[2], 1, 1, 1, 0));
            draw3d(legAt[side], multiply(base, leg));
        }
    } else if (falling && legAt[0] >= 0) {
        // hawa me pair chalte hain
        for (int side = 0; side < 2; side++) {
            const float kickLeg = std::sin(t * 5 + side * 3.14159f) * 0.22f, out = (side ? 1 : -1) * (s.y > 34 ? 0.35f : 0.06f);
            const float* at = PELVIS[L_IDLE_AT - LOW_AT];
            const Mat leg = multiply(multiply(placed(at[0], at[1], at[2], 1, 1, 1, 0), multiply(pitched(0, 0, 0, kickLeg), rolled(out))), placed(-at[0], -at[1], -at[2], 1, 1, 1, 0));
            draw3d(legAt[side], multiply(base, leg));
        }
        hip = PELVIS[L_IDLE_AT - LOW_AT];
    } else draw3d(low, multiply(base, placed(0, bob, 0, 1, 1, 1, twist)));
    const float c = std::cos(twist), n = std::sin(twist);
    Mat torso = multiply(base, placed(c * hip[0] + n * hip[2], hip[1] + bob, -n * hip[0] + c * hip[2], 1, 1, 1, turn));
    torso = multiply(multiply(torso, pitched(0, 0, 0, lean)), rolled(tilt));
    draw3d(upper, torso);
    detail = 0;
    glUniform1f(usePalLoc, 0);
    glUniform1i(matLoc, gfx::PAINT);
    const float* hand = HAND[upper - UP_AT];
    // bandook ki pakad: nali kitni neeche (dip), kitni tirchi (cant), kitni peeche (kick)
    float dip = 0, cant = 0, kick = 0;
    if (s.action == RELOADING) { dip = 0.55f; cant = pistol ? 0.4f : 0.7f; }              // magazine dikhane ko tircha
    else if (blade) dip = s.flash ? 1.3f * std::sin(t * 18) : -0.5f;                       // chaaku upar taana hua
    else if (firing) { kick = heavy ? 0.12f : 0.05f; dip = heavy ? -0.16f : -0.05f; }     // nali upar uchhalti hai
    else if (!prone && moving && s.stance == 0) { dip = pistol ? 0.5f : 0.22f; cant = pistol ? 0 : 0.25f; }  // daudte waqt nali neeche
    else if (air) dip = 0.25f;
    if (prone) dip -= 1.45f + lean;                                                        // lete hue nali seedhi aage
    Mat gun = multiply(multiply(torso, pitched(hand[0], hand[1], hand[2] - kick, dip)), rolled(cant));
    if (falling) return;  // girte waqt bandook peeth par
    if (draw > 0) gun = multiply(gun, pitched(0, -draw * 0.25f, -draw * 0.3f, draw * 1.3f));  // nayi bandook nikaalna
    draw3d(gunModel(s.weapon), gun);
    if (pass == 0) {
        static float smoked = 0;
        const float now = seconds();
        if (firing && !blade && now - smoked > 0.03f && smokes.size() < 40) {
            const float reach = pistol ? 0.34f : 0.85f;
            smokes.push_back({gun.m[12] + gun.m[8] * reach, gun.m[13] + gun.m[9] * reach, gun.m[14] + gun.m[10] * reach, now});
            smoked = now;
        }
        if (moving && !air && s.stance == 0 && dusts.size() < 400)  // daudte pairon se dhool
            for (int i = 0; i < 5; i++) {
                const float life = std::fmod(now * 2.4f + i * 0.2f + s.x * 0.37f, 1.0f), side = (i % 2 ? 0.17f : -0.17f);
                const float back = 0.15f + life * 0.7f, ax = std::sin(s.angle), az = std::cos(s.angle);
                dusts.insert(dusts.end(), {s.x - ax * back + az * side, 0.08f + life * 0.25f, s.z - az * back - ax * side, 0.06f + life * 0.2f});
            }
    }
    if (s.flash && s.action != RELOADING && !blade) {  // muh se aag
        const float muzzle[5] = {0.34f, 0.85f, 0.85f, 0.45f, 0.9f}, z0 = muzzle[s.weapon];
        const float fx = gun.m[8] * z0 + gun.m[12], fy = gun.m[9] * z0 + gun.m[13] + 0.06f, fz = gun.m[10] * z0 + gun.m[14];
        const float spin = seconds() * 40, big = s.weapon == G_SNIPER || s.weapon == SHOTGUN ? 1.6f : 1;
        box(fx, fy, fz, 0.22f * big, 0.07f, 0.22f * big, 0xFF9F1C, spin);
        box(fx, fy, fz, 0.07f, 0.22f * big, 0.07f, 0xFFF3B0, spin);
    }
}

void prop(const Prop& p) {
    if (p.type <= PINE) blob(p.x + 0.5f, p.z - 0.6f, 1.5f * p.s);
    else if (PROP_SOLID[p.type] > 0) blob(p.x, p.z, PROP_SOLID[p.type] * p.s * 1.2f);
    glUniform1f(detailLoc, p.type == ROCK_BIG || p.type == ROCK_TALL ? 0.5f : 0.15f);
    model(PROPS_AT + p.type, p.x, 0, p.z, p.x * 1.7f, p.s, p.s, p.s);
}

// ilaake ke hisaab se zameen ka rang, raaste aur jheel
void terrain(float px, float pz, float size, const std::vector<Area>& areas) {
    glUniform1i(matLoc, gfx::GRASSLAND);
    const float half = size / 2, north = RIVER_Z - RIVER_HALF, south = RIVER_Z + RIVER_HALF, side = half - RIVER_LONG;
    box(0, -1.5f, (north - half) / 2, size, 3, north + half, 0x55663A);
    box(0, -1.5f, (south + half) / 2, size, 3, half - south, 0x55663A);
    if (side > 0)
        for (float x : {-RIVER_LONG - side / 2, RIVER_LONG + side / 2}) box(x, -1.5f, RIVER_Z, side, 3, RIVER_HALF * 2, 0x55663A);
    box(0, -3.2f, RIVER_Z, RIVER_LONG * 2, 0.4f, RIVER_HALF * 2, 0x2A2A22);
    glUniform1i(matLoc, gfx::PLAIN);
    for (const auto& a : areas) {
        if (inCity(a.x, a.z)) continue;
        const float len = std::hypot(a.x, a.z);
        if (len > 130) {
            const float t = 80 / len;  // sadak shehar ke bahar se shuru
            glUniform1i(matLoc, gfx::ASPHALT);
            box(a.x * (1 + t) / 2, 0.010f, a.z * (1 + t) / 2, 4.5f, 0.012f, len * (1 - t), 0x4A4C50, std::atan2(a.x, a.z));
            glUniform1i(matLoc, gfx::PLAIN);
        }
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
    if (pass == 0) model(mountainId, 0, 0, 0, 0, size * 0.5f, size * 0.3f, size * 0.5f);
}

void bullet(float x, float y, float z, float angle, bool mine) {  // lambi lakeer (tracer)
    box(x, y, z, 0.035f, 0.035f, 1.1f, mine ? 0xFFF176 : 0xFF6B4A, angle);
}

void drawSparks() {
    const float now = seconds();
    sparks.erase(std::remove_if(sparks.begin(), sparks.end(), [now](const Spark& k) { return now - k.born > 0.7f; }), sparks.end());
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
        cubeState();
        glDisableVertexAttribArray(nrmLoc);
        glVertexAttrib3f(nrmLoc, 0, 1, 0);
        glUniform4f(colorLoc, 0.2f, 0.65f, 1.0f, pulse);
        glDrawArrays(GL_TRIANGLES, 12, 12);  // bas andar-bahar wale do face
    }
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

void house(const Spot& h, bool roof) {
    // har ghar ka apna rang
    const unsigned wallTint = std::fabs(h.x) > std::fabs(h.z) ? 0xF2D29A : 0xE9B9A4;
    // andar har kamre ka rang: baayan peechhe hara, baayan aage garm, daayan neela
    auto paint = [](float x, float z) -> unsigned { return x <= -3 ? (z < 0 ? 0xB4DDB8 : 0xF2D9B0) : x >= 3 ? 0xCFE0F0 : 0xF4EBD8; };
    const float quarter = 1.5707963f;
    glUniform1f(detailLoc, 0.4f);
    for (int i = 0; i < 6; i++)
        for (int k = 0; k < 4; k++) {
            const float x = h.x - 7.5f + i * 3, z = h.z - 4.5f + k * 3;
            surface(2);
            model(FLOOR, x, -0.09f, z, 0, 1, 1, 1, 0xD9B38C);
            if (roof) { surface(3); model(ROOF, x, WALL_H, z, 0, 0.84f, 1, 0.84f, 0x9A6458); }
        }
    for (const auto& p : HOUSE_WALLS) {
        const bool outer = std::fabs(p.x) == HOUSE_W || std::fabs(p.z) == HOUSE_D;
        surface(1, true);
        glUniform1f(photoLoc, 2);  // rang wala plaster
        glUniform1f(lampLoc, outer ? 0.12f : 0.34f);
        const int piece = p.kind == DOOR ? DOORWAY : p.kind == WINDOWED ? WINDOW : WALL;
        model(piece, h.x + p.x, 0, h.z + p.z, p.turned ? quarter : 0, 1, 1, 1, outer ? wallTint : paint(p.x, p.z));
    }
    surface(-1);
    // photo wala saamaan
    glActiveTexture(GL_TEXTURE8); glBindTexture(GL_TEXTURE_2D, cityTex); glActiveTexture(GL_TEXTURE0);
    glUniform1i(matLoc, gfx::CITY);
    glUniform1f(detailLoc, 0);
    glUniform1f(lampLoc, 0.34f);
    model(interiorId, h.x, 0, h.z);
    glUniform1i(matLoc, gfx::PLAIN);
    if (roof) box(h.x, WALL_H - 0.04f, h.z, HOUSE_W * 2, 0.03f, HOUSE_D * 2, 0xE8E2D4);  // safed chhat
    glUniform1i(matLoc, gfx::PLAIN);
    // chhat ke pankhe
    for (float fx : {-6.0f, 0.0f, 6.0f}) {
        box(h.x + fx, WALL_H - 0.25f, h.z - 1.8f, 0.08f, 0.3f, 0.08f, 0x2A2A2E);
        for (int blade = 0; blade < 2; blade++)
            box(h.x + fx, WALL_H - 0.42f, h.z - 1.8f, 1.5f, 0.02f, 0.17f, 0x4A3628, seconds() * 7 + blade * quarter);
    }
    // kaaleen aur batti
    box(h.x, 0.075f, h.z + 2.6f, 4.2f, 0.02f, 3.0f, 0x6E2F2A);
    box(h.x + 6, 0.075f, h.z + 0.5f, 4.0f, 0.02f, 3.4f, 0x2F4A5A);
    box(h.x, WALL_H - 0.2f, h.z, 0.35f, 0.14f, 0.35f, 0xFFE9A8);
    glUniform1f(detailLoc, 0.15f);
    for (const auto& f : HOUSE_ITEMS) model(f.model, h.x + f.x, 0, h.z + f.z, f.turn * quarter);
    glUniform1f(lampLoc, 0);
}

void item(const Loot& l) {
    const float spin = seconds() * 1.5f;
    // bandook aur scope ke neeche chamakta nishaan, taaki door se dikhe
    if (lootGun(l.type) >= 0) box(l.x, 0.1f, l.z, 0.75f, 0.015f, 0.75f, 0xFFB020, spin);
    else if (l.type >= SCOPE_RED) box(l.x, 0.1f, l.z, 0.55f, 0.015f, 0.55f, 0x27E0C4, spin);
    if (lootGun(l.type) >= 0) model(gunModel(lootGun(l.type)), l.x, 0.7f, l.z, spin);
    else if (ammoKind(l.type) >= 0) {
        // rang se pehchano: peela halki, hara rifle, laal shotgun, neela sniper
        const unsigned tint[4] = {0xFFE070, 0x80E080, 0xFF7060, 0x70B0FF};
        model(AMMOBOX, l.x, 0.1f, l.z, spin, 1, 1, 1, tint[ammoKind(l.type)]);
    }
    else if (l.type >= SCOPE_RED) {
        const int level = l.type - SCOPE_RED;  // 0..3
        const float big = level == 3 ? 1.9f : 1.5f;
        model(gunsAt + 3 + std::min(level, 2), l.x, 0.55f, l.z, spin, big, big, big);
    }
    else {
        box(l.x, 0.45f, l.z, 0.6f, 0.4f, 0.4f, 0xF4F4F4, spin);
        box(l.x, 0.68f, l.z, 0.36f, 0.06f, 0.12f, 0xE0243A, spin);
        box(l.x, 0.68f, l.z, 0.12f, 0.07f, 0.36f, 0xE0243A, spin);
    }
}

// ---------- shehar ----------
void cylinder(float x, float y, float z, float r, float h, unsigned color) {
    for (int i = 0; i < 3; i++) box(x, y + h / 2, z, r * 2 * 0.924f, h, r * 2 * 0.383f, color, i * 1.0472f);
}

void city(float px, float pz) {
    if (std::fabs(px) > 200 || std::fabs(pz) > 200) return;
    const float quarter = 1.5707963f;
    surface(-1);
    glUniform1f(detailLoc, 0);
    // sadak, footpath aur safed-peeli lakeerein
    const float ns[3] = {-36, 0, 36}, ew[3] = {-36, 0, 54};
    glUniform1i(matLoc, gfx::CONCRETE);
    for (float x : ns)
        for (float side : {-5.9f, 5.9f}) {
            box(x + side, 0.03f, (-76 + 23) / 2.0f, 1.8f, 0.08f, 99, 0xA8A49C);
            box(x + side, 0.03f, (37 + 74) / 2.0f, 1.8f, 0.08f, 37, 0xA8A49C);
        }
    for (float z : ew)
        for (float side : {-5.9f, 5.9f}) box(0, 0.035f, z + side, 152, 0.08f, 1.8f, 0xA8A49C);
    glUniform1i(matLoc, gfx::ASPHALT);
    for (float x : ns) {
        box(x, 0.045f, (-76 + 23) / 2.0f, 10, 0.08f, 99, 0x45474C);
        box(x, 0.045f, (37 + 74) / 2.0f, 10, 0.08f, 37, 0x45474C);
    }
    for (float z : ew) box(0, 0.05f, z, 152, 0.08f, 10, 0x45474C);
    glUniform1i(matLoc, gfx::PLAIN);
    if (pass == 0) {
        for (float x : ns)
            for (float z = -72; z < 72; z += 5) {
                if (std::fabs(z - RIVER_Z) < 8 || std::fabs(x - px) > 50 || std::fabs(z - pz) > 50) continue;
                if (std::fabs(z + 36) > 6 && std::fabs(z) > 6 && std::fabs(z - 54) > 6) box(x, 0.09f, z, 0.18f, 0.012f, 2.4f, 0xE8E4D8);
            }
        for (float z : ew)
            for (float x = -72; x < 72; x += 5) {
                if (std::fabs(x - px) > 50 || std::fabs(z - pz) > 50 || std::fabs(std::fabs(x) - 36) < 6 || std::fabs(x) < 6) continue;
                box(x, 0.092f, z, 2.4f, 0.012f, 0.18f, 0xE0B030);
            }
        // chauraahe par zebra
        for (float x : ns)
            for (float z : {-36.0f, 0.0f})
                for (float s = -4; s <= 4; s += 1.6f)
                    for (float side : {-6.2f, 6.2f}) {
                        if (std::fabs(x - px) > 45 || std::fabs(z - pz) > 45) continue;
                        box(x + s, 0.095f, z + side, 0.8f, 0.012f, 2.0f, 0xDAD8D0);
                    }
    }
    // imaratein: photo wale mesh
    glActiveTexture(GL_TEXTURE8); glBindTexture(GL_TEXTURE_2D, cityTex); glActiveTexture(GL_TEXTURE0);
    glUniform1i(matLoc, gfx::CITY);
    glUniform1f(detailLoc, 0); glUniform1f(photoLoc, 0);
    int place = 0;
    for (const auto& b : CITY_BUILDINGS) {
        if (place < static_cast<int>(houseId.size())) model(houseId[place], b.x, 0, b.z);
        place++;
    }
    glUniform1i(matLoc, gfx::PLAIN);
    // gaadiyan
    const unsigned paints[5] = {0xC8202C, 0x1E5AA8, 0xE9E9EC, 0x14161A, 0xF2A900};
    for (const auto& c : CITY_CARS) {
        if (std::fabs(c.x - px) > 75 || std::fabs(c.z - pz) > 75) continue;
        const float a = c.turn ? quarter : 0, sa = std::sin(a), ca = std::cos(a);
        for (float along : {-1.2f, 1.2f}) blob(c.x + sa * along, c.z + ca * along, 1.4f);
        glUniform1i(matLoc, gfx::PAINT);
        model(carBodyId, c.x, 0, c.z, a, 1, 1, 1, paints[c.paint]);
        glUniform1i(matLoc, gfx::GLASS);
        model(carGlassId, c.x, 0, c.z, a);
        glUniform1i(matLoc, gfx::PAINT);
        for (float sx : {-0.92f, 0.92f})
            for (float sz : {-1.45f, 1.45f}) model(wheelId, c.x + ca * sx + sa * sz, 0.38f, c.z - sa * sx + ca * sz, a);
        for (float sx : {-0.65f, 0.65f}) {
            box(c.x + ca * sx + sa * 2.2f, 0.66f, c.z - sa * sx + ca * 2.2f, 0.34f, 0.14f, 0.08f, 0xFFF6D0, a);
            box(c.x + ca * sx - sa * 2.22f, 0.72f, c.z - sa * sx - ca * 2.22f, 0.34f, 0.14f, 0.08f, 0xE0202A, a);
        }
    }
    // pul: deck, railing, khambe
    for (float x : BRIDGES) {
        glUniform1i(matLoc, gfx::ASPHALT);
        box(x, -0.15f, RIVER_Z, BRIDGE_HALF * 2, 0.4f, RIVER_HALF * 2 + 0.2f, 0x45474C);
        glUniform1i(matLoc, gfx::CONCRETE);
        for (float side : {-4.8f, 4.8f}) {
            box(x + side, 1.0f, RIVER_Z, 0.25f, 0.18f, RIVER_HALF * 2, 0xD0CCC2);
            for (float z = -7; z <= 7; z += 2) box(x + side, 0.5f, RIVER_Z + z, 0.22f, 0.9f, 0.22f, 0xC0BCB2);
            for (float z : {-3.0f, 3.0f}) box(x + side * 0.7f, -1.7f, RIVER_Z + z, 1.1f, 2.8f, 1.1f, 0xA8A49C);
        }
    }
    // nadi ke kinaare ki deewar
    glUniform1i(matLoc, gfx::CONCRETE);
    for (float z : {RIVER_Z - RIVER_HALF, RIVER_Z + RIVER_HALF}) box(0, -1.4f, z + (z < RIVER_Z ? 0.15f : -0.15f), RIVER_LONG * 2, 2.9f, 0.3f, 0x8C887E);
    // park: fuhara aur bench
    cylinder(-18, 0, 43, 3.0f, 0.55f, 0xC8C4BA);
    cylinder(-18, 0.55f, 43, 0.6f, 1.6f, 0xC8C4BA);
    glUniform1i(matLoc, gfx::GLASS);
    cylinder(-18, 0.42f, 43, 2.7f, 0.16f, 0x3A8090);
    glUniform1i(matLoc, gfx::PLAIN);
    for (float x : {-24.0f, -12.0f, 10.0f, 20.0f}) {
        box(x, 0.45f, 40.5f, 2.2f, 0.1f, 0.6f, 0x8A5A32);
        box(x, 0.85f, 40.2f, 2.2f, 0.45f, 0.08f, 0x8A5A32);
        for (float s : {-0.9f, 0.9f}) box(x + s, 0.22f, 40.5f, 0.12f, 0.45f, 0.5f, 0x303238);
    }
    // street lamp
    glUniform1i(matLoc, gfx::PAINT);
    for (float z : ew)
        for (float x = -66; x <= 66; x += 22) {
            if (std::fabs(x - px) > 60 || std::fabs(z - pz) > 60) continue;
            cylinder(x, 0, z - 6.6f, 0.1f, 5.2f, 0x2A2E34);
            box(x, 5.2f, z - 6.0f, 0.14f, 0.12f, 1.4f, 0x2A2E34);
            box(x, 5.1f, z - 5.4f, 0.4f, 0.14f, 0.55f, 0xFFF0C0);
        }
    glUniform1i(matLoc, gfx::PLAIN);
}

// nadi ka paani (sirf asli pass me)
void river() {
    glUniform1i(matLoc, gfx::WATER);
    surface(-1);
    box(0, -0.55f, RIVER_Z, RIVER_LONG * 2, 0.5f, RIVER_HALF * 2 - 0.5f, 0xFFFFFF);
    glUniform1i(matLoc, gfx::PLAIN);
}

// zameen, ghar, crate, ped: dono mode me ek jaisa. (px, pz) = player
void meadow(float px, float pz, float size, const std::vector<Spot>& houses);

void scenery(float px, float pz, float size, const std::vector<Spot>& houses, const std::vector<Rect>& crates,
             const std::vector<Prop>& props, const std::vector<Area>& areas) {
    updatePlanes();
    drawSky();
    glUseProgram(program);
    glUniform3f(eyeLoc, eye[0], reflecting ? 2 * mirrorY - eye[1] : eye[1], eye[2]);
    glEnableVertexAttribArray(posLoc);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, atlasTex);
    glActiveTexture(GL_TEXTURE5);
    glBindTexture(GL_TEXTURE_2D, skyTex);
    glUniform1i(matLoc, gfx::PLAIN);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, noiseTex);
    surface(-1);
    glUniform1f(usePalLoc, 0);
    glUniform1f(detailLoc, 0.7f);
    if (pass != 1) terrain(px, pz, size, areas);
    city(px, pz);
    if (pass == 0) river();
    glUniform1f(detailLoc, 0.3f);
    for (const auto& h : houses)
        if (std::fabs(h.x - px) < (pass == 1 ? 35 : level == 0 ? 60 : 80) && std::fabs(h.z - pz) < (pass == 1 ? 35 : level == 0 ? 60 : 80)) house(h, true);
    for (const auto& c : crates)
        if (std::fabs(c.x - px) < 60 && std::fabs(c.z - pz) < 60) surface(3, true), model(CRATE, c.x, 0, c.z, 0, c.w / 0.46f, c.h / 0.51f, c.d / 0.46f, 0xF0C890);
    surface(-1);
    glUniform1f(detailLoc, 0.1f);
    meadow(px, pz, size, houses);
    for (const auto& p : props) {
        if (pass && (p.type == GRASS || p.type == FLOWER)) continue;
        // chhoti ghaas sirf paas me; SMOOTH me door ki cheezein dhundh me
        const float reach = p.type == GRASS || p.type == FLOWER ? (level == 0 ? 18 : level >= 4 ? 40 : 30) : pass == 1 ? 32 : p.type <= PINE ? (level == 0 ? 65 : 90) : (level == 0 ? 45 : 75);
        if (std::fabs(p.x - px) < reach && std::fabs(p.z - pz) < reach) prop(p);
    }
}

// khiladi ke paas khuli zameen par ghaas (jagah tay hai, isliye hilti nahi)
void meadow(float px, float pz, float size, const std::vector<Spot>& houses) {
    if (pass == 1) return;
    const float step = 3.2f, reach = level == 0 ? 17 : level >= 4 ? 30 : 22;
    for (float gx = std::floor((px - reach) / step); gx * step <= px + reach; gx++)
        for (float gz = std::floor((pz - reach) / step); gz * step <= pz + reach; gz++) {
            const float n = std::sin(gx * 127.1f + gz * 311.7f) * 43758.5453f, j = n - std::floor(n);
            const float x = gx * step + j * 2.4f, z = gz * step + (j * 7 - std::floor(j * 7)) * 2.4f;
            if (inCity(x, z) || std::hypot(x, z) > size / 2 - 3 || std::hypot(x - px, z - pz) > reach) continue;
            bool built = false;
            for (const auto& h : houses) built |= std::fabs(x - h.x) < HOUSE_W + 1 && std::fabs(z - h.z) < HOUSE_D + 1;
            const float s = 0.7f + j * 0.7f;
            if (!built) model(PROPS_AT + GRASS, x, 0, z, j * 6.283f, s, s, s);
        }
}

bool indoors(const std::vector<Spot>& houses, float x, float z) {
    for (const auto& h : houses)
        if (insideHouse(h, x, z)) return true;
    return false;
}

// screen ke liye: apni jagah se deewar wali cheezein
std::vector<Rect> houseWalls(const std::vector<Spot>& houses, float x, float z) {
    std::vector<Rect> out;
    for (const auto& h : houses)
        if (std::fabs(h.x - x) < 18 && std::fabs(h.z - z) < 15) addHouse(out, h);
    return out;
}

// ---------- aim lock: fire ya scope ke waqt paas ke dushman par nishana chipke ----------
std::atomic<int> lockOk{0};
std::atomic<float> lockYaw{0}, lockPitch{0};

void findLock() {
    lockOk = 0;
    if (!online && game.state != PLAYING) return;
    static std::vector<Rect> city;
    if (city.empty()) addCity(city);
    float px = game.me.x, pz = game.me.z, py = jumpHeight(game.me.jump), range = 0;
    int stance = game.me.stance, weapon = game.bag.weapon();
    struct Foe { float x, y, z; int stance; };
    std::vector<Foe> foes;
    if (online) {
        for (const auto& u : snap.units) {
            if (u.id == snap.me) { px = u.x; pz = u.z; py = u.y; stance = u.stance; }
            else if (!u.mate && u.action != DEAD) foes.push_back({u.x, u.y, u.z, u.stance});
        }
        weapon = netWeapon;
    } else {
        for (const auto& b : game.bots)
            if (b.hp > 0) foes.push_back({b.x, jumpHeight(b.jump), b.z, b.stance});
    }
    if (weapon == G_KNIFE) return;
    range = WEAPONS[weapon].range;
    std::vector<Rect> near = houseWalls(online ? netHouses : game.houses, px, pz);
    const std::vector<Rect>& crates = online ? netCrates : game.crates;
    near.insert(near.end(), crates.begin(), crates.end());
    near.insert(near.end(), city.begin(), city.end());
    const float yaw = game.aim, pitch = game.pitch;
    const Ray ray = aimRay(px, py, pz, yaw, pitch, stance);
    float best = 0.2f;  // itne ghere (radian) ke andar wala hi pakdo
    for (const auto& f : foes) {
        const float dx = f.x - ray.x, dz = f.z - ray.z, flat = std::hypot(dx, dz);
        const float ty = f.y + HEAD_H[f.stance] * 0.72f;  // seena
        if (flat < 0.8f || flat > range) continue;
        const float turn = std::remainder(std::atan2(dx, dz) - yaw, 6.2831853f), lift = std::atan2(ty - ray.y, flat);
        const float off = std::hypot(turn, (lift - pitch) * 0.6f);
        if (off >= best || clearPath(near, ray.x, ray.y, ray.z, f.x, ty, f.z) < 0.97f) continue;
        best = off;
        lockYaw = yaw + turn; lockPitch = lift; lockOk = 1;
    }
}

// apni jagah server ka intezaar kiye bina aage badhao, phir server ki taraf dheere kheencho
void predict(float& x, float& z, int stance, const std::vector<Rect>& walls) {
    static float px = 0, pz = 0;
    static auto last = std::chrono::steady_clock::now();
    const auto now = std::chrono::steady_clock::now();
    const float dt = std::min(0.1f, std::chrono::duration<float>(now - last).count());
    last = now;
    const float pace[3] = {8 * SPEED[0], 8 * SPEED[1], 8 * SPEED[2]};
    px += game.moveX * pace[stance] * dt; pz += game.moveZ * pace[stance] * dt;
    const float pull = 1 - std::exp(-7 * dt);
    px += (x - px) * pull; pz += (z - pz) * pull;
    bool stuck = std::hypot(x - px, z - pz) > 4;
    for (const auto& w : walls) stuck |= std::fabs(px - w.x) < w.w / 2 + 0.3f && std::fabs(pz - w.z) < w.d / 2 + 0.3f;
    if (stuck) { px = x; pz = z; }
    x = px; z = pz;
}

std::chrono::steady_clock::time_point netDropEnd;  // online parachute kab khatam

void drawDrop(float px, float pz, float remain) {
    // plane koodne ke baad bhi thodi der udta rehta hai; chhatri soldier() banata hai
    static float began = -99;
    static float last = 0;
    if (remain > last + 1.0f) began = seconds();
    last = remain;
    const float since = seconds() - began;
    if (since > 14) return;
    const float ax = px - 12 + since * 4.2f, ay = 52 + std::sin(since * 1.3f) * 0.4f, az = pz - 25 + since * 13.0f;
    const float heading = std::atan2(4.2f, 13.0f), bank = std::sin(since * 0.8f) * 0.08f;
    const Mat body = multiply(placed(ax, ay, az, 1, 1, 1, heading), rolled(bank));
    glUniform1f(usePalLoc, 0); glUniform1i(matLoc, gfx::PAINT); glUniform1f(detailLoc, 0.2f);
    draw3d(animId[1], body);
    for (float side : {-4.2f, 4.2f}) draw3d(animId[2], multiply(multiply(body, placed(side, 0.95f, 2.9f, 1, 1, 1, 0)), rolled(seconds() * 31 + side)));
    glUniform1i(matLoc, gfx::PLAIN);
    if (smokes.size() < 40 && static_cast<int>(since * 12) % 2 == 0)
        for (float side : {-4.2f, 4.2f}) smokes.push_back({ax + std::cos(heading) * side, ay + 0.9f, az - std::sin(side) * 0.1f - 1.0f, seconds()});
}
// panchhiyon ka jhund: pankh phadphadate, chakkar lagate
void birds(float px, float pz) {
    glUniform1f(usePalLoc, 0); glUniform1i(matLoc, gfx::PLAIN); glUniform1f(detailLoc, 0);
    const float t = seconds();
    for (int i = 0; i < 9; i++) {
        const float a = t * 0.16f + i * 0.11f + (i % 3) * 0.04f, r = 34.0f + (i % 4) * 2.5f;
        const float x = px * 0.5f + std::sin(a) * r, z = pz * 0.5f + std::cos(a) * r, y = 21 + (i % 3) * 1.4f + std::sin(t * 0.9f + i) * 0.8f;
        const float flap = std::sin(t * 9 + i * 1.7f) * 0.7f;
        const Mat bird = placed(x, y, z, 1, 1, 1, a + 1.5708f);
        draw3d(animId[3], multiply(bird, rolled(flap)));
        draw3d(animId[3], multiply(bird, rolled(3.14159265f - flap)));
    }
}

void drawOnline() {
    const float age = std::chrono::duration<float>(std::chrono::steady_clock::now() - snapAt).count();
    const float t = std::min(1.2f, age / snapGap);  // snapshot ke beech ka asli antar napa hua
    float px = 0, pz = 0, py = 0;
    int stance = 0;
    for (const auto& u : snap.units)
        if (u.id == snap.me) { NetUnit m = between(prevSnap, u, t); px = m.x; pz = m.z; py = m.y; stance = u.stance; }
    std::vector<Rect> walls = houseWalls(netHouses, px, pz);
    walls.insert(walls.end(), netCrates.begin(), netCrates.end());
    static std::vector<Rect> city;
    if (city.empty()) addCity(city);
    for (const auto& w : city)
        if (std::fabs(w.x - px) < w.w && std::fabs(w.z - pz) < w.d) walls.push_back(w);
    const float remain = std::max(0.0f, std::chrono::duration<float>(netDropEnd - std::chrono::steady_clock::now()).count());
    py += remain * 7;
    if (netHp > 0 && remain <= 0) predict(px, pz, stance, walls);
    setCamera(px, py, pz, game.aim, game.pitch, stance, indoors(netHouses, px, pz), houseWalls(netHouses, px, pz));
    scenery(px, pz, mapRadius * 2 + 20, netHouses, netCrates, netProps, netAreas);
    for (const auto& l : snap.loot) item(l);
    for (const auto& u : snap.units) {
        const bool mine = u.id == snap.me;
        if (mine && scoped) continue;
        NetUnit n = between(prevSnap, u, t);
        if (mine) { n.x = px; n.z = pz; }
        float vx = 0, vz = 0;
        if (u.moving)
            for (const auto& p : prevSnap.units)
                if (p.id == u.id) { vx = u.x - p.x; vz = u.z - p.z; }
        soldier({n.x, n.y + remain * 7, n.z, mine ? game.aim.load() : n.angle, u.skin, u.weapon, vx, vz,
                 u.action == DEAD ? 0u : mine ? 0xFFD23Fu : u.mate ? 0x2D9CFFu : 0u, u.stance, u.flash, u.action, u.progress});
    }
    for (const auto& k : snap.shots) {
        const float ahead = std::min(age, 0.1f) * TRACER;
        bullet(k.x + std::sin(k.angle) * ahead, k.y, k.z + std::cos(k.angle) * ahead, k.angle, k.mine);
    }
    if (pass == 0) { drawDrop(px, pz, remain); birds(px, pz); drawSparks(); zoneWall(snap.radius, px, pz); }
}

void drawSoldier(const Soldier& u, int weapon, int skin, float angle, unsigned marker) {
    int action = NOTHING;
    float progress = 0;
    if (u.hp <= 0) { action = DEAD; progress = std::min(1.0f, u.dead); marker = 0; }
    else if (u.reload > 0 && weapon != G_KNIFE) { action = RELOADING; progress = 1 - u.reload / RELOAD_TIME[weapon]; }
    else if (u.picking > 0) { action = PICKING; progress = 1 - u.picking / PICK_TIME; }
    soldier({u.x, jumpHeight(u.jump) + (static_cast<const void*>(&u) == static_cast<const void*>(&game.me) ? std::max(0.0f, game.drop) * 7 : 0.0f), u.z, angle, skin, weapon, u.moving ? u.vx : 0, u.moving ? u.vz : 0, marker, u.stance, u.flash > 0, action, progress});
}

// asli high-poly concept car (Khronos, CC BY 4.0)
void concept(const Vehicle& v, unsigned paint = 0xB00A12) {
    surface(-1); glUniform1f(detailLoc, 0); glUniform1f(stripeLoc, -1);
    const Mat body = multiply(placed(v.x, 0, v.z, 1, 1, 1, v.heading), pitched(0, 0, 0, v.pitch));
    const unsigned tint[3] = {v.hp <= 0 ? 0x17130F : paint, 0xFFFFFF, 0xFFFFFF};
    const int mats[3] = {gfx::PAINT, gfx::PAINT, gfx::GLASS};
    for (int p = 0; p < 3; p++) { glUniform1i(matLoc, mats[p]); model(CONCEPT_AT + p, 0, 0, 0, 0, 1, 1, 1, tint[p], &body); }
    glUniform1i(matLoc, gfx::PAINT);
    const float sa = std::sin(v.heading), ca = std::cos(v.heading);
    for (float side : {-1.0f, 1.0f})
        for (float along : {-1.0f, 1.0f}) {
            const float lx = side * CONCEPT_X, lz = along * CONCEPT_Z;
            const float turn = (side < 0 ? 3.14159265f : 0) - (along > 0 ? v.wheel * 0.45f : 0);
            const Mat w = multiply(placed(v.x + ca * lx + sa * lz, CONCEPT_Y, v.z - sa * lx + ca * lz, 1, 1, 1, v.heading + turn), pitched(0, 0, 0, side < 0 ? -v.spin : v.spin));
            model(CONCEPT_AT + 3, 0, 0, 0, 0, 1, 1, 1, 0xFFFFFF, &w);
        }
    if (v.boosting) box(v.x - sa * 2.7f, 0.45f, v.z - ca * 2.7f, 0.5f, 0.14f, 1.0f, 0x50B0FF, v.heading);
    glUniform1i(matLoc, gfx::PLAIN);
}

// Japan map: torii, pagoda, Fuji, sakura, lantern aur girti pankhudiyan
void japanScene() {
    surface(-1); glUniform1i(matLoc, gfx::PLAIN); glUniform1f(detailLoc, 0.15f);
    box(0, -1.5f, 0, 40, 3, 20, 0x3A4A34);  // beech ki zameen
    if (pass == 0) {  // textured Japanese town (bhaari hai, isliye parchhai/reflection me nahi)
        glUniform1i(matLoc, gfx::CITY); glUniform1f(detailLoc, 0);
        glActiveTexture(GL_TEXTURE8); glBindTexture(GL_TEXTURE_2D, townTex); glActiveTexture(GL_TEXTURE0);
        model(TOWN_AT, 0, 0.05f, 0);
        glActiveTexture(GL_TEXTURE8); glBindTexture(GL_TEXTURE_2D, cityTex); glActiveTexture(GL_TEXTURE0);
        glUniform1i(matLoc, gfx::PLAIN); glUniform1f(detailLoc, 0.15f);
    }
    const unsigned red = 0xC8261C, dark = 0x24242C, stone = 0x8C8A84, pink[3] = {0xFF8FC0, 0xF56AA8, 0xFFB7D5};
    for (float side : {-1.0f, 1.0f}) {  // sadak ke upar do torii
        const float x = side * 79;
        for (float p : {-13.6f, 13.6f}) { cylinder(x + p, 0, 0, 0.6f, 11, red); cylinder(x + p, 0, 0, 0.8f, 0.9f, dark); }
        box(x, 9.2f, 0, 29, 0.8f, 0.7f, red); box(x, 11.2f, 0, 32, 0.8f, 1.1f, red); box(x, 11.8f, 0, 34, 0.45f, 1.4f, dark);
    }
    for (int f = 0; f < 5; f++) {  // paanch manzil pagoda
        const float y = f * 3.6f, w = 9.0f - f * 1.1f;
        box(-52, y + 1.3f, -6, w * 0.7f, 2.6f, w * 0.7f, red);
        box(-52, y + 1.4f, -6, w * 0.72f, 0.9f, w * 0.4f, 0xFFD27A); box(-52, y + 1.4f, -6, w * 0.4f, 0.9f, w * 0.72f, 0xFFD27A);
        box(-52, y + 2.85f, -6, w * 1.3f, 0.35f, w * 1.3f, dark); box(-52, y + 3.25f, -6, w, 0.45f, w, dark);
    }
    cylinder(-52, 18, -6, 0.18f, 5, 0xD9A63A);
    for (int i = 0; i < 16; i++) {  // Fuji: upar barf
        const float w = 190 - i * 11.0f;
        for (float turn : {0.0f, 0.785f}) box(20, i * 4.0f + 2, -235, w * 0.8f, 4, w * 0.8f, i > 10 ? 0xF2EEF4 : 0x4B4468, turn);
    }
    for (int i = 0; i < 44; i++) {  // asli sakura model: track ke bahar aur andar
        const float t = i * 6.2831853f / 44 + 0.07f, in = i % 4 == 0 ? 1.16f : i % 2 ? 1.08f : 0.99f;
        const float k = 1.0f + (i % 3) * 0.2f;
        model(JAPAN_AT, 101 * in * std::cos(t), 0, 67 * in * std::sin(t), i * 1.9f, k, k, k, 0xFFB4B8);
    }
    for (int i = 0; i < 7; i++) model(JAPAN_AT + 2, -180.0f + i * 62, -1, -205.0f + (i % 2) * 14, 0, 11, 9 + (i % 3) * 3, 8, 0x8A78B0);  // door pahaad
    for (int i = 0; i < 420; i++) {  // ghaas aur phool: camera ke paas hi banao
        const float t = i * 2.39996f, r = 0.2f + (i % 97) / 97.0f;
        const float x = (i % 2 ? 100 + r * 26 : 20 + r * 40) * std::cos(t), z = (i % 2 ? 66 + r * 22 : 10 + r * 17) * std::sin(t);
        if (std::fabs(x - eye[0]) < 45 && std::fabs(z - eye[2]) < 45 && (std::fabs(x) > 22 || std::fabs(z) > 12))
            model(PROPS_AT + (i % 9 ? GRASS : FLOWER), x, 0, z, t, 1.6f, 1.6f, 1.6f);
    }
    for (int i = 0; i < 18; i++) {  // patthar ke lantern
        const float t = i * 6.2831853f / 18, x = 61 * std::cos(t), z = 27.5f * std::sin(t);
        box(x, 0.7f, z, 0.35f, 1.4f, 0.35f, stone); box(x, 1.65f, z, 0.8f, 0.55f, 0.8f, 0xFFC45A); box(x, 2.05f, z, 1.2f, 0.25f, 1.2f, stone);
    }
    if (!game.cars.empty() && pass == 0)  // pankhudiyan gaadi ke aas-paas
        for (int i = 0; i < 90; i++) {
            const float fall = std::fmod(seconds() * 0.9f + i * 0.37f, 6.0f);
            box(game.cars[0].x + std::fmod(i * 7.31f, 30.0f) - 15 + std::sin(seconds() + i) * 0.6f, 6 - fall,
                game.cars[0].z + std::fmod(i * 4.17f, 30.0f) - 15, 0.09f, 0.02f, 0.07f, pink[i % 3], seconds() * 2 + i);
        }
}

void raceScene() {
    drawSky();
    glUseProgram(program);
    glUniform3f(eyeLoc, eye[0], reflecting ? 2 * mirrorY - eye[1] : eye[1], eye[2]);
    glEnableVertexAttribArray(posLoc);
    glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, atlasTex);
    glActiveTexture(GL_TEXTURE0);
    surface(-1); glUniform1f(usePalLoc, 0); glUniform1f(stripeLoc, -1); glUniform1f(detailLoc, 0.6f);
    if (pass != 1) {  // ghaas (beech me talab ki jagah) aur paani
        glUniform1i(matLoc, gfx::GRASSLAND);
        for (float s : {-1.0f, 1.0f}) { box(0, -1.5f, s * 110, 360, 3, 200, 0x2C5A34); box(s * 100, -1.5f, 0, 160, 3, 20, 0x2C5A34); }
    }
    for (int i = 0; i < 72; i++) {
        const float t = i * 6.2831853f / 72, c = std::cos(t), s = std::sin(t);
        const float yaw = std::atan2(-79 * s, 45 * c);
        glUniform1i(matLoc, gfx::ASPHALT);
        if (pass != 1) box(79 * c, 0.02f + (i % 2) * 0.002f, 45 * s, 26, 0.04f, 8.2f, 0x3E4046, yaw);
        glUniform1i(matLoc, gfx::CONCRETE);
        box(93 * c, 0.5f, 59 * s, 0.6f, 1.0f, 8.4f, i % 2 ? 0xD8202C : 0xF0F0F0, std::atan2(-93 * s, 59 * c));
        box(65 * c, 0.3f, 31 * s, 0.5f, 0.6f, 6.2f, i % 2 ? 0xD8202C : 0xF0F0F0, std::atan2(-65 * s, 31 * c));
        glUniform1i(matLoc, gfx::PLAIN); glUniform1f(detailLoc, 0.15f);
        if (i % 3 == 0) model(PROPS_AT + PINE, 118 * c, 0, 82 * s, t);
        if (i % 9 == 4) for (int k = 0; k < 3; k++) box(99 * c, 1 + k * 1.6f, 65 * s, 2.0f + k * 1.4f, 1.6f, 9, k % 2 ? 0x2A5AA8 : 0xC8CCD2, std::atan2(-99 * s, 65 * c));
    }
    glUniform1i(matLoc, gfx::PLAIN);
    for (int i = 0; i < 12; i++) box(68.0f + i * 2, 0.06f, 2.6f, 1.0f, 0.01f, 1.0f, i % 2 ? 0x101010 : 0xF4F4F4);  // start line
    for (float x : {66.5f, 91.5f}) box(x, 4.5f, 14, 0.5f, 9, 0.5f, 0x30343A);
    box(79, 9.2f, 14, 26, 1.2f, 0.5f, 0xFFB020);
    japanScene();
    const unsigned paints[4] = {0xB00A12, 0x0B3C9C, 0xE8A200, 0x1F7A45};
    for (size_t i = 0; i < game.cars.size(); i++) concept(game.cars[i], paints[i % 4]);
}

void vehicle(const Vehicle& v) {
    const float a = v.heading, sa = std::sin(a), ca = std::cos(a);
    if (v.kind == 4) { concept(v); return; }
    const int type = v.kind;
    const int bodies[4] = {hyperBodyId, sedanBodyId, suvId, muscleId}, glass[4] = {hyperGlassId, sedanGlassId, suvId + 1, muscleId + 1};
    const unsigned paints[4] = {0xE8A200, 0x0B3C9C, 0x2F5D3A, 0xA30F14};
    const float noses[4] = {2.22f, 2.23f, 2.23f, 2.33f}, lamp[4] = {0.44f, 0.66f, 0.82f, 0.68f};
    auto at = [&](float side, float along, float& x, float& z) { x = v.x + ca * side + sa * along; z = v.z - sa * side + ca * along; };
    float x, z;
    surface(-1);
    glUniform1f(detailLoc, 0);
    // body suspension par jhoolti hai; pahiye zameen par
    const Mat sway = multiply(placed(v.x, 0, v.z, 1, 1, 1, a), pitched(0, 0, 0, v.pitch));
    const float cr = std::cos(v.roll), sr = std::sin(v.roll);
    const Mat body = multiply(sway, Mat{{cr, sr, 0, 0, -sr, cr, 0, 0, 0, 0, 1, 0, sr * 0.5f, 0.5f - cr * 0.5f, 0, 1}});
    const unsigned paint = v.hp <= 0 ? 0x17130F : paints[type];
    const Mat* parts[2] = {&body, &body};
    for (int p = 0; p < 2; p++) {
        glUniform1i(matLoc, p == 0 ? gfx::PAINT : gfx::GLASS);
        glUniform1f(stripeLoc, p == 0 ? (type == 0 || type == 3 ? 1.0f : 0.0f) : -1.0f);
        model(p == 0 ? bodies[type] : glass[type], 0, 0, 0, 0, 1, 1, 1, p == 0 ? paint : 0xFFFFFF, parts[p]);
    }
    glUniform1f(stripeLoc, -1);
    glUniform1i(matLoc, gfx::PAINT);
    for (float side : {-0.95f, 0.95f})
        for (float along : {-1.45f, 1.45f}) {
            at(side, along, x, z);
            const Mat w = multiply(placed(x, 0.39f, z, 1, 1, 1, a - (along > 0 ? v.wheel * 0.45f : 0)), pitched(0, 0, 0, v.spin));
            model(alloyId, 0, 0, 0, 0, 1, 1, 1, 0xFFFFFF, &w);
        }
    for (float side : {-0.65f, 0.65f}) {
        at(side, noses[type], x, z);
        box(x, lamp[type], z, 0.44f, 0.05f, 0.12f, 0xE8FBFF, a);
        box(x, lamp[type] - 0.09f, z, 0.12f, 0.05f, 0.12f, 0xE8FBFF, a);
        at(side, -2.28f, x, z);
        box(x, lamp[type] + 0.2f, z, 0.46f, v.braking ? 0.14f : 0.06f, 0.08f, v.braking ? 0xFF2020 : 0x9A1018, a);
        if (v.boosting) {
            const float len = 0.8f + 0.4f * std::sin(seconds() * 50 + side);
            at(side * 0.5f, -2.4f - len / 2, x, z);
            box(x, 0.45f, z, 0.16f, 0.16f, len, 0x50B0FF, a);
            box(x, 0.45f, z, 0.08f, 0.08f, len * 1.5f, 0xFFF0C0, a);
        }
    }
    glUniform1i(matLoc, gfx::PLAIN);
    // tyre ke nishaan jab phisle ya zor se brake lage
    if (pass == 0 && std::fabs(v.speed) > 5 && (std::fabs(v.slide) > 0.12f || v.braking)) {
        for (float side : {-0.95f, 0.95f}) { at(side, -1.45f, x, z); skids.insert(skids.end(), {x, z, a - v.slide}); }
        if (skids.size() > 900) skids.erase(skids.begin(), skids.begin() + 6);
    }
}

void drawPractice() {
    const float px = game.me.x, pz = game.me.z;
    setCamera(px, jumpHeight(game.me.jump) + std::max(0.0f, game.drop) * 7, pz, game.aim, game.pitch, game.me.stance, indoors(game.houses, px, pz), houseWalls(game.houses, px, pz));
    if (game.driving >= 0)  // gaadi ke peeche wala camera
        setCamera(px, 0.5f, pz, game.cars[game.driving].heading, -0.1f, 0, false, houseWalls(game.houses, px, pz));
    if (game.raceMode) { setCamera(px, 0.7f, pz, game.cars[0].heading, -0.12f, 0, false, {}); raceScene(); return; }
    scenery(px, pz, PRACTICE_MAP * 2 + 20, game.houses, game.crates, game.props, game.areas);
    drawDrop(px, pz, game.drop);
    if (pass == 0) birds(px, pz);
    for (const auto& v : game.cars)
        if (std::hypot(v.x - px, v.z - pz) < 70) vehicle(v);
    for (size_t i = 0; i < skids.size(); i += 3) box(skids[i], 0.097f, skids[i + 1], 0.24f, 0.006f, 0.55f, 0x101012, skids[i + 2]);
    for (const auto& l : game.loot) item(l);
    if (!scoped && game.driving < 0) drawSoldier(game.me, game.bag.weapon(), game.skin, game.me.angle, 0xFFD23F);
    for (const auto& b : game.bots) drawSoldier(b, PISTOL, b.skin, b.angle, 0);
    for (const auto& k : game.shots) bullet(k.x, k.y, k.z, std::atan2(k.vx, k.vz), k.mine);
    if (pass == 0 && !game.hits.empty()) {
        std::lock_guard<std::mutex> lock(shared);
        for (const auto& h : game.hits) {
            sparks.push_back({h.x, h.z, seconds()});
            newHits.insert(newHits.end(), {h.x, h.z, h.damage, h.kill ? 1.0f : 0.0f, h.head ? 1.0f : 0.0f});
        }
        game.hits.clear();
    }
    if (pass == 0) { drawSparks(); zoneWall(game.radius, px, pz); }
}

// menu ke peeche: chuna hua character saamne khada (screen ke daayein taraf)
void drawShowcase() {
    camFov = 40; camDir[0] = 0; camDir[1] = -0.13f; camDir[2] = -0.99f;
    viewProjection = multiply(perspective(40, 0.3f, 420), lookAt(-1.7f, 1.9f, 5.6f, -1.7f, 1.15f, 0));
    eye[0] = -1.7f; eye[1] = 1.9f; eye[2] = 5.6f;
    scenery(0, 0, PRACTICE_MAP * 2 + 20, game.houses, game.crates, game.props, game.areas);
    soldier({0, 0, 0, -0.45f + std::sin(seconds() * 0.6f) * 0.15f, game.skin, RIFLE, 0, 0, 0, 0, false, NOTHING, 0});
}

// is frame me camera kahan hai aur kya banana hai
void world() {
    if (online) drawOnline();
    else if (game.state == START) drawShowcase();
    else drawPractice();
    if (pass == 0) findLock();
}

Mat orthoLight(float cx, float cz) {
    const float half = 34;
    // sooraj ki taraf se dekho
    const float ex = cx + gfx::SUN[0] * 90, ey = gfx::SUN[1] * 90, ez = cz + gfx::SUN[2] * 90;
    Mat o{};
    o.m[0] = 1 / half; o.m[5] = 1 / half; o.m[10] = -2.0f / 179; o.m[14] = -181.0f / 179; o.m[15] = 1;
    return multiply(o, lookAt(ex, ey, ez, cx, 0, cz));
}

// baarish aur fuhara: points; har frame naye jagah
void particles(const Mat& vp) {
    static std::vector<float> data;
    auto flush = [&](GLenum mode, float r, float g, float b, float a, bool round) {
        glUniform4f(glGetUniformLocation(dotProgram, "c"), r, g, b, a);
        glUniform1f(glGetUniformLocation(dotProgram, "round_"), round);
        const GLint p = glGetAttribLocation(dotProgram, "p"), sz = glGetAttribLocation(dotProgram, "size");
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glEnableVertexAttribArray(p); glEnableVertexAttribArray(sz);
        glVertexAttribPointer(p, 3, GL_FLOAT, GL_FALSE, 16, data.data());
        glVertexAttribPointer(sz, 1, GL_FLOAT, GL_FALSE, 16, data.data() + 3);
        glDrawArrays(mode, 0, static_cast<GLsizei>(data.size() / 4));
        glDisableVertexAttribArray(p); glDisableVertexAttribArray(sz);
        data.clear();
    };
    auto add = [&](float x, float y, float z, float size) { data.insert(data.end(), {x, y, z, size}); };
    auto rnd = [](int i) { const float v = std::sin(i * 12.9898f) * 43758.5453f; return v - std::floor(v); };
    for (GLint i = 0; i < 8; i++) glDisableVertexAttribArray(i);
    glUseProgram(dotProgram);
    glUniformMatrix4fv(glGetUniformLocation(dotProgram, "m"), 1, GL_FALSE, vp.m);
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE);
    const float t = seconds(), px = scene.h * 0.9f;
    for (int i = 0; i < 260; i++) {  // fuhara
        const float life = std::fmod(t * 0.8f + rnd(i), 1.0f), a = rnd(i + 500) * 6.283f, out = life * (0.6f + rnd(i + 900) * 1.6f);
        add(-18 + std::cos(a) * out, 2.2f + life * 3.4f - life * life * 5.0f, 43 + std::sin(a) * out, px * 0.09f);
    }
    flush(GL_POINTS, 0.82f, 0.93f, 1.0f, 0.55f, true);
    for (int i = 0; i < 40; i++) {  // imarat ki chimni se dhuan
        const float life = std::fmod(t * 0.09f + i / 40.0f, 1.0f);
        add(-58 + life * 7 + rnd(i) * 1.5f, 19 + life * 12, -18 + rnd(i + 7) * 1.5f, px * (0.8f + life * 2.5f));
    }
    flush(GL_POINTS, 0.75f, 0.76f, 0.78f, 0.13f, true);
    for (int i = 0; i < 160; i++) {  // hawa me dhool / patte chamakte
        const float x = eye[0] + std::fmod(rnd(i) * 40 + t * 0.5f, 40.0f) - 20, z = eye[2] + rnd(i + 99) * 40 - 20;
        add(x, 0.4f + rnd(i + 33) * 4 + std::sin(t + i) * 0.3f, z, px * 0.02f);
    }
    if (raining < 0.5f) flush(GL_POINTS, 1.0f, 0.93f, 0.7f, 0.5f, true); else data.clear();
    // pairon ki dhool
    for (size_t i = 0; i + 3 < dusts.size(); i += 4) add(dusts[i], dusts[i + 1], dusts[i + 2], px * dusts[i + 3]);
    dusts.clear();
    flush(GL_POINTS, 0.72f, 0.64f, 0.5f, 0.22f, true);
    // nali ka dhuan: phailta aur upar uthta
    smokes.erase(std::remove_if(smokes.begin(), smokes.end(), [t](const Puff& k) { return t - k.born > 0.7f; }), smokes.end());
    for (const auto& k : smokes) {
        const float age = t - k.born;
        add(k.x + rnd(static_cast<int>(k.born * 97)) * age * 0.3f, k.y + age * 0.5f, k.z, px * (0.07f + age * 0.35f));
    }
    flush(GL_POINTS, 0.8f, 0.8f, 0.82f, 0.2f, true);
    // goli lagne par: dhool ka gola, ud-te tukde aur chingariyan
    for (const auto& k : sparks) {
        const float age = t - k.born;
        if (age < 0.5f) for (int i = 0; i < 8; i++) add(k.x + (rnd(i) - 0.5f) * age * 2.2f, 1.25f + (rnd(i + 20) - 0.3f) * age * 1.6f, k.z + (rnd(i + 40) - 0.5f) * age * 2.2f, px * (0.09f + age * 0.4f));
    }
    flush(GL_POINTS, 0.6f, 0.52f, 0.42f, 0.28f, true);
    for (const auto& k : sparks) {
        const float age = t - k.born;
        for (int i = 0; i < 12; i++) add(k.x + (rnd(i + 60) - 0.5f) * age * 5, 1.3f + rnd(i + 70) * age * 3 - age * age * 7, k.z + (rnd(i + 80) - 0.5f) * age * 5, px * 0.035f);
    }
    flush(GL_POINTS, 0.65f, 0.08f, 0.06f, 0.9f, true);
    for (const auto& k : sparks) {
        const float age = t - k.born;
        if (age > 0.22f) continue;
        for (int i = 0; i < 14; i++) {
            const float dx = rnd(i + 100) - 0.5f, dy = rnd(i + 120) - 0.4f, dz = rnd(i + 140) - 0.5f, a = age * 9, b = a + 0.22f;
            add(k.x + dx * a, 1.3f + dy * a, k.z + dz * a, 1); add(k.x + dx * b, 1.3f + dy * b, k.z + dz * b, 1);
        }
    }
    flush(GL_LINES, 1.0f, 0.78f, 0.3f, 0.95f, false);
    if (raining > 0.02f) {
        for (int i = 0; i < static_cast<int>(900 * raining); i++) {
            const float x = eye[0] + rnd(i) * 36 - 18, z = eye[2] + rnd(i + 1000) * 36 - 18;
            const float y = 14 - std::fmod(t * 18 + rnd(i + 2000) * 14, 14.0f);
            add(x, y, z, 1); add(x + 0.05f, y - 0.55f, z, 1);
        }
        flush(GL_LINES, 0.75f, 0.82f, 0.95f, 0.38f, false);
    }
    glDepthMask(GL_TRUE); glDisable(GL_BLEND);
}

float clockNow = -1;  // screenshot ke liye mausam fix kar sakte hain

void draw() {
    GLint screenFbo = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &screenFbo);
    // mausam: har 4 minute me ek baar baarish; ghadi se, taaki sab players ko ek jaisa dikhe
    const float cycle = clockNow >= 0 ? clockNow : std::fmod(std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count(), 240.0);
    level = quality.load();
    fineMade = fineUsed = 0;
    if (level < 3) dropFine();  // halke level par memory wapas
    const bool ultra = level >= 2;  // shadow wala poora shader
    lite = !ultra;
    static auto before = std::chrono::steady_clock::now(), changedAt = before;
    static float average = 0.03f, sharp = 1;
    const auto moment = std::chrono::steady_clock::now();
    average += (std::min(0.1f, std::chrono::duration<float>(moment - before).count()) - average) * 0.05f;
    before = moment;
    if (moment - changedAt > std::chrono::seconds(2)) {
        const float want = average > 0.036f ? sharp - 0.1f : average < 0.022f ? sharp + 0.1f : sharp;
        sharp = std::max(0.6f, std::min(1.0f, want));
        changedAt = moment;
    }
    raining = ultra && (online || game.state != START) ? std::max(0.0f, std::min({1.0f, (cycle - 170) / 12, (230 - cycle) / 12})) : 0.0f;
    wetness = ultra ? std::max(raining, cycle >= 230 ? 1 - (cycle - 230) / 10 : 0.0f) : 0.0f;
    if (program != (ultra ? fullProgram : liteProgram)) useShader(ultra ? fullProgram : liteProgram);
    if (!ultra) {  // ek hi pass, kam resolution, seedha screen par
        const float scale = std::min(1.0f, (level == 0 ? 540.0f : 720.0f) * sharp / screenH);
        const int w = std::max(2, static_cast<int>(screenW * scale)), h = std::max(2, static_cast<int>(screenH * scale));
        gfx::resize(scene, w, h, true);
        glUseProgram(program);
        glUniform1f(timeLoc, std::fmod(seconds(), 100.0f));
        glUniform3fv(sunLoc, 1, gfx::SUN);
        pass = 0;
        glBindFramebuffer(GL_FRAMEBUFFER, scene.fbo);
        glViewport(0, 0, w, h);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glBindTexture(GL_TEXTURE_2D, noiseTex);
        surface(-1);
        world();
        particles(viewProjection);
        const GLenum unused = GL_DEPTH_ATTACHMENT;
        glInvalidateFramebuffer(GL_FRAMEBUFFER, 1, &unused);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, scene.fbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, screenFbo);
        glBlitFramebuffer(0, 0, w, h, 0, 0, screenW, screenH, GL_COLOR_BUFFER_BIT, GL_LINEAR);
        glBindFramebuffer(GL_FRAMEBUFFER, screenFbo);
        std::lock_guard<std::mutex> lock(shared);
        screenMatrix = viewProjection;
        return;
    }
    const float scale = std::min(1.0f, (level == 2 ? 640.0f : level == 3 ? 720.0f : 900.0f) * sharp / screenH);
    const int w = std::max(2, static_cast<int>(screenW * scale)), h = std::max(2, static_cast<int>(screenH * scale));
    gfx::resize(scene, w, h, true);
    gfx::resize(mirror, level >= 4 ? w / 2 : w / 3, level >= 4 ? h / 2 : h / 3, true);
    gfx::resize(shadowMap, level >= 4 ? 2048 : 1024, level >= 4 ? 2048 : 1024, false, true);
    glUseProgram(program);
    glUniform1f(timeLoc, seconds());
    glUniform1f(rainLoc, raining);
    glUniform1f(duskLoc, game.raceMode ? 1.0f : 0.0f);
    glUniform1f(wetLoc, game.raceMode ? 1.0f : wetness);
    glUniform3fv(sunLoc, 1, gfx::SUN);
    glUniform2f(screenLoc, w, h);

    auto unbind = [] {  // jis texture me likh rahe hain wo padhne me na laga ho
        glActiveTexture(GL_TEXTURE3); glBindTexture(GL_TEXTURE_2D, 0);
        glActiveTexture(GL_TEXTURE4); glBindTexture(GL_TEXTURE_2D, 0);
        glActiveTexture(GL_TEXTURE0);
    };
    auto run = [&](int which, const gfx::Target& target, float clip) {
        pass = which;
        glBindFramebuffer(GL_FRAMEBUFFER, target.fbo);
        glViewport(0, 0, target.w, target.h);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glUseProgram(program);
        glUniform1f(clipLoc, clip);
        glBindTexture(GL_TEXTURE_2D, noiseTex);
        surface(-1);
        world();
    };
    // camera pehle tay karo (setCamera world() ke andar hota hai), isliye pichle frame ki aankh se shadow
    static float focusX = 0, focusZ = 0;
    static Mat light;
    static unsigned frame = 0;
    const bool redraw = frame++ % 2 == 0 || level >= 4;  // parchhai har doosre frame (max me har frame)
    if (redraw) light = orthoLight(focusX, focusZ);
    glUseProgram(program);
    glUniformMatrix4fv(lightLoc, 1, GL_FALSE, light.m);
    glUniform1f(shadowOnLoc, 0);
    glUniform1f(reflOnLoc, 0);
    unbind();
    if (redraw) {
        lightOverride = &light;
        run(1, shadowMap, -100);
        lightOverride = nullptr;
    }
    const bool nearRiver = level >= 3 && (game.raceMode || (std::fabs(eye[2] - RIVER_Z) < 70 && std::fabs(eye[0]) < 110));
    mirrorY = game.raceMode ? 0.045f : WATER_Y;
    glUseProgram(program);
    glUniform1f(shadowOnLoc, ultra ? 1 : 0);
    glActiveTexture(GL_TEXTURE3); glBindTexture(GL_TEXTURE_2D, shadowMap.depth); glActiveTexture(GL_TEXTURE0);
    if (nearRiver) {  // planar reflection: paani ki satah par ulta camera
        reflecting = true;
        run(2, mirror, mirrorY);
        reflecting = false;
    }
    glUseProgram(program);
    glUniform1f(reflOnLoc, nearRiver ? (game.raceMode ? 2 : 1) : 0);
    glActiveTexture(GL_TEXTURE4); glBindTexture(GL_TEXTURE_2D, nearRiver ? mirror.color : 0); glActiveTexture(GL_TEXTURE0);
    run(0, scene, -100);
    particles(viewProjection);
    focusX = eye[0] + camDir[0] * 16; focusZ = eye[2] + camDir[2] * 16;

    // post: screen par
    for (GLint i = 0; i < 8; i++) glDisableVertexAttribArray(i);
    glBindFramebuffer(GL_FRAMEBUFFER, screenFbo);
    glViewport(0, 0, screenW, screenH);
    glUseProgram(postProgram);
    auto at = [](const char* n) { return glGetUniformLocation(postProgram, n); };
    const float* m = viewProjection.m;
    const float sw = m[3] * gfx::SUN[0] + m[7] * gfx::SUN[1] + m[11] * gfx::SUN[2];
    float sx = 0.5f, sy = 0.5f, seen = 0;
    if (sw > 0.05f) {
        sx = (m[0] * gfx::SUN[0] + m[4] * gfx::SUN[1] + m[8] * gfx::SUN[2]) / sw * 0.5f + 0.5f;
        sy = (m[1] * gfx::SUN[0] + m[5] * gfx::SUN[1] + m[9] * gfx::SUN[2]) / sw * 0.5f + 0.5f;
        seen = std::min(1.0f, sw * 2) * (1 - raining);
    }
    glUniform1i(at("colorT"), 0); glUniform1i(at("depthT"), 1);
    glUniform2f(at("texel"), 1.0f / w, 1.0f / h);
    glUniform2f(at("sunAt"), sx, sy);
    glUniform1f(at("sunSeen"), seen);
    glUniform1f(at("time"), std::fmod(seconds(), 100.0f));
    glUniform1f(at("rain"), raining);
    glUniform1f(at("quality"), level >= 4 ? 2 : level == 3 ? 1 : 0);
    glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, scene.depth);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, scene.color);
    glDisable(GL_DEPTH_TEST);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glEnable(GL_DEPTH_TEST);
    std::lock_guard<std::mutex> lock(shared);
    screenMatrix = viewProjection;
}

}  // namespace

#define JNI(ret, name) extern "C" JNIEXPORT ret JNICALL Java_com_neolab_zonebattle_Native_##name

JNI(void, newGame)(JNIEnv*, jobject) {
    game.moveX = 0; game.moveZ = 0;
    game.firing = false; game.restart = false; game.wantSlot = -1; game.bag = Arsenal{};
    game.state = START;
    game.hpShown = 100; game.radiusShown = 55; game.botsShown = 0;
    online = false; scoped = false;
    netHp = 100; netAlive = 0; netRadius = 150; netWeapon = 0; netAmmo = 12; netReserve = 36; netReload = 0; netCur = 2; netSlots = (PISTOL + 1) << 16 | (G_KNIFE + 1) << 24; netNear = -1; netMeds = 1; netHeal = 0;
    game.stance = 0; game.useMed = false;
    std::lock_guard<std::mutex> lock(shared);
    newHits.clear();
}

JNI(void, setTextures)(JNIEnv* env, jobject, jintArray ids) {
    jint v[11] = {0};
    env->GetIntArrayRegion(ids, 0, 11, v);
    for (int i = 0; i < 5; i++) photos[i] = static_cast<GLuint>(v[i]);
    atlasTex = static_cast<GLuint>(v[5]);
    skyTex = static_cast<GLuint>(v[6]);
    charTex = static_cast<GLuint>(v[7]);
    fabricTex = static_cast<GLuint>(v[8]);
    cityTex = static_cast<GLuint>(v[9]);
    townTex = static_cast<GLuint>(v[10]);
}

JNI(void, surfaceCreated)(JNIEnv*, jobject) { setupGl(); }

JNI(void, setQuality)(JNIEnv*, jobject, jint level) { quality = level; }

JNI(void, surfaceChanged)(JNIEnv*, jobject, jint width, jint height) {
    screenW = width; screenH = height;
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
JNI(void, setAim)(JNIEnv*, jobject, jfloat yaw, jfloat pitch) { game.aim = yaw; game.pitch = pitch; }
JNI(void, setRace)(JNIEnv*, jobject, jboolean on) { game.raceMode = on != 0; }
JNI(void, jump)(JNIEnv*, jobject) { game.jumpNow = true; }
JNI(void, reload)(JNIEnv*, jobject) { game.reloadNow = true; }
JNI(jint, reserve)(JNIEnv*, jobject) { return online ? netReserve.load() : game.reserveShown.load(); }
JNI(jint, reloading)(JNIEnv*, jobject) { return online ? netReload.load() : game.reloadShown.load(); }
JNI(void, setFiring)(JNIEnv*, jobject, jboolean on) { game.firing = on; }
JNI(void, setScope)(JNIEnv*, jobject, jboolean on) { scoped = on; }
JNI(void, setSkin)(JNIEnv*, jobject, jint skin) { game.skin = skin; }
// {pakda?, yaw, pitch}
JNI(jfloatArray, lock)(JNIEnv* env, jobject) {
    const jfloat v[3] = {static_cast<float>(lockOk.load()), lockYaw.load(), lockPitch.load()};
    jfloatArray out = env->NewFloatArray(3);
    env->SetFloatArrayRegion(out, 0, 3, v);
    return out;
}

JNI(void, selectSlot)(JNIEnv*, jobject, jint slot) { game.wantSlot = slot; }
JNI(void, restart)(JNIEnv*, jobject) { game.restart = true; game.state = PLAYING; }
JNI(jint, state)(JNIEnv*, jobject) { return game.state; }
JNI(jint, hp)(JNIEnv*, jobject) { return game.hpShown; }
JNI(jint, radius)(JNIEnv*, jobject) { return game.radiusShown; }
JNI(jint, botCount)(JNIEnv*, jobject) { return game.botsShown; }

// server se map aaya: crates = (x, z, size)..., houses = (x, z)...
JNI(void, joinWorld)(JNIEnv* env, jobject, jfloatArray crates, jfloatArray houses, jfloatArray props, jfloatArray areas, jfloat radius) {
    netDropEnd = std::chrono::steady_clock::now() + std::chrono::seconds(6);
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
    netHp = 100; netAlive = 50; netRadius = static_cast<int>(radius); netWeapon = 0; netAmmo = 12; netReserve = 36; netReload = 0; netCur = 2; netSlots = (PISTOL + 1) << 16 | (G_KNIFE + 1) << 24; netNear = -1;
    online = true;
}

// assets/guns.bin: models.bin jaisa hi, uske baad jodo
JNI(void, loadGuns)(JNIEnv* env, jobject, jbyteArray data) {
    std::vector<uint8_t> v(env->GetArrayLength(data));
    env->GetByteArrayRegion(data, 0, static_cast<jsize>(v.size()), reinterpret_cast<jbyte*>(v.data()));
    gunsAt = static_cast<int>(meshData.size());
    appendMeshes(v);
}

// assets/models.bin
JNI(void, loadModels)(JNIEnv* env, jobject, jbyteArray data) {
    std::vector<uint8_t> v(env->GetArrayLength(data));
    env->GetByteArrayRegion(data, 0, static_cast<jsize>(v.size()), reinterpret_cast<jbyte*>(v.data()));
    meshData.clear();
    appendMeshes(v);
}

JNI(void, snapshot)(JNIEnv* env, jobject, jbyteArray data) {
    const jsize n = env->GetArrayLength(data);
    std::vector<uint8_t> v(n);
    env->GetByteArrayRegion(data, 0, n, reinterpret_cast<jbyte*>(v.data()));
    Snapshot next;
    if (!parseSnapshot(v.data(), v.size(), next)) return;
    prevSnap = std::move(snap);
    snap = std::move(next);
    const auto now = std::chrono::steady_clock::now();
    const float gap = std::chrono::duration<float>(now - snapAt).count();
    if (gap < 0.5f) snapGap += (std::max(0.07f, gap) - snapGap) * 0.15f;
    snapAt = now;
    netHp = snap.hp; netAlive = snap.alive; netRadius = static_cast<int>(snap.radius);
    netWeapon = snap.weapon; netAmmo = snap.ammo; netReserve = snap.reserve; netSlots = snap.slots; netCur = snap.cur;
    int found = -1;
    float best = 2;
    for (const auto& l : snap.loot) {
        const float d = std::hypot(l.x - snap.myX, l.z - snap.myZ);
        if (lootGun(l.type) >= 0 && d < best) { best = d; found = l.type; }
    }
    netNear = found;
    netReload = 0;
    for (const auto& u : snap.units)
        if (u.id == snap.me && u.action == RELOADING) netReload = static_cast<int>(u.progress * 99) + 1;
    netMeds = snap.meds; netHeal = snap.heal; netX = snap.myX; netZ = snap.myZ;
}

JNI(jint, netHp)(JNIEnv*, jobject) { return netHp; }
JNI(jint, netAlive)(JNIEnv*, jobject) { return netAlive; }
JNI(jint, netRadius)(JNIEnv*, jobject) { return netRadius; }
JNI(jint, weapon)(JNIEnv*, jobject) { return online ? netWeapon.load() : game.weaponShown.load(); }
JNI(jint, ammo)(JNIEnv*, jobject) { return online ? netAmmo.load() : game.ammoShown.load(); }
JNI(jint, slots)(JNIEnv*, jobject) { return online ? netSlots.load() : game.slotsShown.load(); }
JNI(jint, current)(JNIEnv*, jobject) { return online ? netCur.load() : game.curShown.load(); }
JNI(jint, nearby)(JNIEnv*, jobject) { return online ? netNear.load() : game.nearShown.load(); }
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
