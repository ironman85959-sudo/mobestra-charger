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
GLuint atlasTex = 0, skyTex = 0, skyProgram = 0;
GLint nrmLoc = -1, uvLoc = -1, palLoc = -1, usePalLoc = -1;
float camDir[3] = {0, 0, 1}, camFov = 55;
float aspect = 2;
std::atomic<bool> scoped{false};

// online: ye sab sirf GL thread chhoota hai, neeche ke atomic HUD padhta hai
std::atomic<bool> online{false};
Snapshot prevSnap, snap;
std::vector<Rect> netCrates;
std::vector<Spot> netHouses;
float mapRadius = 150;
std::chrono::steady_clock::time_point snapAt;
std::atomic<int> netHp{100}, netAlive{0}, netRadius{150}, netWeapon{0}, netAmmo{12}, netReserve{24}, netReload{0}, netOwned{1}, netMeds{1}, netHeal{0};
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

// camera "pivot" (kandhe ke upar) ke peeche, usi lakeer par jis par goli jaati hai
void setCamera(float x, float y, float z, float yaw, float pitch, int stance, bool inside, const std::vector<Rect>& walls) {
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
    camFov = scoped ? 22 : 58;
    camDir[0] = r.dx; camDir[1] = r.dy; camDir[2] = r.dz;
    viewProjection = multiply(perspective(camFov, 0.3f, 240), lookAt(ex, ey, ez, ex + r.dx, ey + r.dy, ez + r.dz));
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

GLuint link(const char* vs, const char* fs) {
    GLuint p = glCreateProgram();
    glAttachShader(p, shader(GL_VERTEX_SHADER, vs));
    glAttachShader(p, shader(GL_FRAGMENT_SHADER, fs));
    glLinkProgram(p);
    return p;
}

void setupGl() {
    buildCube();
    // roshni HDRI aasmaan jaisi: upar se neela-safed, neeche se zameen ki, aur sooraj
    program = link(
        "uniform mat4 m; uniform mat4 w; uniform vec4 c; uniform float u; uniform float usePal; uniform vec3 pal[8];"
        "attribute vec3 p; attribute vec4 col; attribute vec3 nrm; attribute vec2 tc;"
        "varying vec3 v; varying vec2 uv; varying vec2 at; varying float f;"
        "void main(){vec3 base=col.rgb; if(usePal>0.5){int i=int(col.a*255.0+0.5); if(i>0) base=pal[i];}"
        "vec3 n=normalize((w*vec4(nrm,0.0)).xyz);"
        "vec3 light=mix(vec3(0.42,0.38,0.32),vec3(0.66,0.70,0.78),n.y*0.5+0.5)+vec3(0.52,0.47,0.38)*max(dot(n,vec3(0.35,0.83,0.42)),0.0);"
        "v=base*c.rgb*light; at=tc; gl_Position=m*vec4(p,1.0); vec3 q=(w*vec4(p,1.0)).xyz;"
        "uv=mix((q.xz+q.yy)*0.22, vec2(q.x+q.z,-q.y)*0.4, u); f=clamp((gl_Position.w-40.0)/200.0,0.0,0.85);}",
        "#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#else\nprecision mediump float;\n#endif\n"
        "uniform vec4 c; uniform sampler2D t; uniform sampler2D s; uniform sampler2D a; uniform float k; uniform float h;"
        "varying vec3 v; varying vec2 uv; varying vec2 at; varying float f;"
        "void main(){vec4 x=texture2D(a,at); if(x.a<0.45) discard;"
        "float n=texture2D(t,uv).r*0.6+texture2D(t,uv*0.11).r*0.4;"
        "vec3 r=mix(v*x.rgb*mix(1.0,n*2.0,k), texture2D(s,uv).rgb*clamp(dot(v,vec3(0.45)),0.4,1.2), h);"
        "gl_FragColor=vec4(mix(r,vec3(0.82,0.83,0.86),f),c.a);}");
    posLoc = glGetAttribLocation(program, "p");
    colLoc = glGetAttribLocation(program, "col");
    nrmLoc = glGetAttribLocation(program, "nrm");
    uvLoc = glGetAttribLocation(program, "tc");
    matrixLoc = glGetUniformLocation(program, "m");
    colorLoc = glGetUniformLocation(program, "c");
    worldLoc = glGetUniformLocation(program, "w");
    detailLoc = glGetUniformLocation(program, "k");
    palLoc = glGetUniformLocation(program, "pal");
    usePalLoc = glGetUniformLocation(program, "usePal");
    // HDRI aasmaan: poori screen ka ek triangle
    skyProgram = link(
        "attribute vec2 p; uniform vec3 fw; uniform vec3 rt; uniform vec3 up; varying vec3 d;"
        "void main(){d=fw+rt*p.x+up*p.y; gl_Position=vec4(p,0.0,1.0);}",
        "precision mediump float; uniform sampler2D t; varying vec3 d;"
        "void main(){vec3 n=normalize(d); vec2 uv=vec2(atan(n.x,-n.z)*0.15915+0.5, clamp(1.0-asin(clamp(n.y,0.0,1.0))*0.63662,0.01,0.975));"
        "gl_FragColor=vec4(mix(texture2D(t,uv).rgb, vec3(0.82,0.83,0.86), clamp(1.0-n.y*9.0,0.0,1.0)),1.0);}");
    buildNoise();
    photoLoc = glGetUniformLocation(program, "h");
    wallLoc = glGetUniformLocation(program, "u");
    glUseProgram(program);
    glUniform1i(glGetUniformLocation(program, "s"), 1);
    glUniform1i(glGetUniformLocation(program, "a"), 2);
    meshBuffer.assign(meshData.size(), 0);
    glGenBuffers(static_cast<GLsizei>(meshBuffer.size()), meshBuffer.data());
    for (size_t i = 0; i < meshData.size(); i++) {
        glBindBuffer(GL_ARRAY_BUFFER, meshBuffer[i]);
        glBufferData(GL_ARRAY_BUFFER, meshData[i].size(), meshData[i].data(), GL_STATIC_DRAW);
    }
    glEnable(GL_DEPTH_TEST);
    glClearColor(0.82f, 0.83f, 0.86f, 1.0f);
    hasLast = false;
}

void drawSky() {
    if (!skyTex) return;
    const float t = std::tan(camFov * 3.14159265f / 360.0f);
    const float fx = camDir[0], fy = camDir[1], fz = camDir[2], l = std::sqrt(fx * fx + fz * fz);
    const float rx = -fz / l, rz = fx / l;
    glUseProgram(skyProgram);
    glUniform3f(glGetUniformLocation(skyProgram, "fw"), fx, fy, fz);
    glUniform3f(glGetUniformLocation(skyProgram, "rt"), rx * t * aspect, 0, rz * t * aspect);
    glUniform3f(glGetUniformLocation(skyProgram, "up"), -rz * fy * t, (rz * fx - rx * fz) * t, rx * fy * t);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, skyTex);
    const float corners[6] = {-1, -1, 3, -1, -1, 3};
    const GLint p = glGetAttribLocation(skyProgram, "p");
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glDisable(GL_DEPTH_TEST);
    glEnableVertexAttribArray(p);
    glVertexAttribPointer(p, 2, GL_FLOAT, GL_FALSE, 0, corners);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glDisableVertexAttribArray(p);
    glEnable(GL_DEPTH_TEST);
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

void cubeState() {
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glVertexAttribPointer(posLoc, 3, GL_FLOAT, GL_FALSE, 0, cube);
    glDisableVertexAttribArray(colLoc);
    glDisableVertexAttribArray(nrmLoc);
    glDisableVertexAttribArray(uvLoc);
    glVertexAttrib4f(colLoc, 1, 1, 1, 0);
    glVertexAttrib2f(uvLoc, 4.0f / 1024, 4.0f / 1024);  // atlas ka safed hissa
}

void box(float x, float y, float z, float w, float h, float d, unsigned color, float angle = 0) {
    setMatrix(placed(x, y, z, w, h, d, angle));
    cubeState();
    glUniform4f(colorLoc, ((color >> 16) & 255) / 255.0f, ((color >> 8) & 255) / 255.0f, (color & 255) / 255.0f, 1);
    for (int i = 0; i < 5; i++) {
        glVertexAttrib3fv(nrmLoc, normals[i]);
        glDrawArrays(GL_TRIANGLES, i * 6, 6);
    }
}

void draw3d(size_t id, const Mat& world, unsigned tint = 0xFFFFFF) {
    if (id >= meshBuffer.size()) return;
    setMatrix(world);
    glUniform4f(colorLoc, ((tint >> 16) & 255) / 255.0f, ((tint >> 8) & 255) / 255.0f, (tint & 255) / 255.0f, 1);
    glBindBuffer(GL_ARRAY_BUFFER, meshBuffer[id]);
    glVertexAttribPointer(posLoc, 3, GL_FLOAT, GL_FALSE, STRIDE, nullptr);
    glEnableVertexAttribArray(colLoc);
    glEnableVertexAttribArray(nrmLoc);
    glEnableVertexAttribArray(uvLoc);
    glVertexAttribPointer(colLoc, 4, GL_UNSIGNED_BYTE, GL_TRUE, STRIDE, reinterpret_cast<const void*>(12));
    glVertexAttribPointer(nrmLoc, 3, GL_BYTE, GL_TRUE, STRIDE, reinterpret_cast<const void*>(16));
    glVertexAttribPointer(uvLoc, 2, GL_UNSIGNED_SHORT, GL_TRUE, STRIDE, reinterpret_cast<const void*>(20));
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(meshData[id].size() / STRIDE));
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

// har character ka libaas: shirt, pant, joote, chamdi, vest, baal, dastane
const unsigned OUTFITS[5][7] = {
    {0x5B6B3A, 0x474F34, 0x2A2118, 0xC68C64, 0x3A4228, 0x1C140E, 0x22251C},  // SIPAHI
    {0x2E3338, 0x25282C, 0x121212, 0xA86F4C, 0x4A4F55, 0x0E0B0A, 0x151515},  // COMMANDO
    {0xA8895C, 0x6B5A3E, 0x3A2A1C, 0xD19A72, 0x7A6238, 0x3B2615, 0x4A3524},  // SHIKARI
    {0x8E2F28, 0x23324A, 0x1D1A18, 0xC68C64, 0x1F1F22, 0x140E0A, 0x2B2B2E},  // RIDER
    {0x35577A, 0x8A8578, 0x33261C, 0xE0AC86, 0x2B3A4A, 0x5A3A1E, 0x2A2A2A},  // PILOT
};

struct Look { float x, y, z, angle; int skin, weapon; float vx, vz; unsigned marker; int stance; bool flash; int action; float progress; };

void soldier(const Look& s) {
    glUniform1f(detailLoc, 0.3f);
    float palette[8 * 3] = {0};
    for (int i = 0; i < 7; i++)
        for (int k = 0; k < 3; k++) palette[(i + 1) * 3 + k] = ((OUTFITS[s.skin % 5][i] >> (16 - 8 * k)) & 255) / 255.0f;
    glUniform3fv(palLoc, 8, palette);
    if (s.marker) box(s.x, 0.03f, s.z, 0.9f, 0.04f, 0.9f, s.marker, s.angle);
    glUniform1f(usePalLoc, 1);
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
    int low = L_IDLE_AT;
    if (s.y > 0.05f) low = L_JUMP_AT;
    else if (s.stance == 1) low = moving ? L_SNEAK_AT + cycle(L_SNEAK_N, 8) : L_SIT_AT;
    else if (moving) low = L_RUN_AT + cycle(L_RUN_N, 12);
    int upper = U_AIM_AT;
    if (s.action == RELOADING) upper = U_RELOAD_AT + std::min(U_RELOAD_N - 1, static_cast<int>(s.progress * U_RELOAD_N));
    else if (s.flash) upper = U_SHOOT_AT + static_cast<int>(seconds() * 14) % U_SHOOT_N;
    Mat base = root;
    const bool prone = s.stance == 2;
    if (prone) base = multiply(root, pitched(0, 0.22f, -0.9f, 1.45f));
    draw3d(low, multiply(base, placed(0, 0, 0, 1, 1, 1, prone ? 0 : twist)));
    const float* hip = PELVIS[low - LOW_AT];
    const float c = std::cos(twist), n = std::sin(twist);
    const Mat torso = multiply(base, placed(c * hip[0] + n * hip[2], hip[1], -n * hip[0] + c * hip[2], 1, 1, 1, 0));
    draw3d(upper, torso);
    glUniform1f(usePalLoc, 0);
    const float* hand = HAND[upper - UP_AT];
    Mat gun = multiply(torso, pitched(hand[0], hand[1], hand[2], prone ? -1.45f : s.action == RELOADING ? -0.6f : 0));
    draw3d(GUN_PISTOL + s.weapon, gun);
    if (s.flash && s.action != RELOADING) {  // muh se aag
        const float z0 = s.weapon == PISTOL ? 0.34f : 0.85f;
        const float fx = gun.m[8] * z0 + gun.m[12], fy = gun.m[9] * z0 + gun.m[13] + 0.06f, fz = gun.m[10] * z0 + gun.m[14];
        const float spin = seconds() * 40;
        box(fx, fy, fz, 0.22f, 0.07f, 0.22f, 0xFF9F1C, spin);
        box(fx, fy, fz, 0.07f, 0.22f, 0.07f, 0xFFF3B0, spin);
    }
}

void prop(const Prop& p) {
    glUniform1f(detailLoc, p.type == ROCK_BIG || p.type == ROCK_TALL ? 0.5f : 0.15f);
    model(PROPS_AT + p.type, p.x, 0, p.z, p.x * 1.7f, p.s, p.s, p.s);
}

// ilaake ke hisaab se zameen ka rang, raaste aur jheel
void terrain(float px, float pz, float size, const std::vector<Area>& areas) {
    box(0, -0.5f, 0, size, 1, size, 0x5C6B3A);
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
    // door ki dhundhli pahadiyan (aasmaan HDRI se hai)
    for (int i = 0; i < 40; i++) {
        const float t = i * 0.157f, r = size * 0.56f, h = 4 + (i * 7) % 6;
        box(std::cos(t) * r, h / 2 - 1, std::sin(t) * r, size * 0.1f, h, 14, i % 2 ? 0x8496A0 : 0x93A4AC, -t + 1.5708f);
    }
}

void bullet(float x, float y, float z, float angle, bool mine) {  // lambi lakeer (tracer)
    box(x, y, z, 0.035f, 0.035f, 1.1f, mine ? 0xFFF176 : 0xFF6B4A, angle);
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
        cubeState();
        glVertexAttrib3f(nrmLoc, 0, 1, 0);
        glUniform4f(colorLoc, 0.2f, 0.65f, 1.0f, pulse);
        glDrawArrays(GL_TRIANGLES, 12, 12);  // bas andar-bahar wale do face
    }
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

void house(const Spot& h, bool roof) {
    // har ghar ka apna rang
    const unsigned wallTint = std::fabs(h.x) > std::fabs(h.z) ? 0xE4D8C2 : 0xD2C4B8;
    const float quarter = 1.5707963f;
    glUniform1f(detailLoc, 0.4f);
    for (int i = 0; i < 6; i++)
        for (int k = 0; k < 4; k++) {
            const float x = h.x - 7.5f + i * 3, z = h.z - 4.5f + k * 3;
            surface(2);
            model(FLOOR, x, -0.09f, z, 0, 1, 1, 1, 0xD9B38C);
            if (roof) { surface(3); model(ROOF, x, WALL_H, z, 0, 0.84f, 1, 0.84f, 0x9A6458); }
        }
    const int photo = std::fabs(h.x) > std::fabs(h.z) ? 0 : 1;
    for (const auto& p : HOUSE_WALLS) {
        const bool outer = std::fabs(p.x) == HOUSE_W || std::fabs(p.z) == HOUSE_D;
        surface(outer ? photo : 1, true);
        const int piece = p.kind == DOOR ? DOORWAY : p.kind == WINDOWED ? WINDOW : WALL;
        model(piece, h.x + p.x, 0, h.z + p.z, p.turned ? quarter : 0, 1, 1, 1, outer ? wallTint : 0xF0E6D2);
    }
    surface(-1);
    // kaaleen aur batti
    box(h.x, 0.075f, h.z + 2.6f, 4.2f, 0.02f, 3.0f, 0x6E2F2A);
    box(h.x + 6, 0.075f, h.z + 0.5f, 4.0f, 0.02f, 3.4f, 0x2F4A5A);
    box(h.x, WALL_H - 0.2f, h.z, 0.35f, 0.14f, 0.35f, 0xFFE9A8);
    glUniform1f(detailLoc, 0.15f);
    for (const auto& f : HOUSE_ITEMS) model(f.model, h.x + f.x, 0, h.z + f.z, f.turn * quarter);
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
    drawSky();
    glUseProgram(program);
    glEnableVertexAttribArray(posLoc);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, atlasTex);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, noiseTex);
    surface(-1);
    glUniform1f(usePalLoc, 0);
    glUniform1f(detailLoc, 0.7f);
    terrain(px, pz, size, areas);
    for (const auto& h : houses)
        if (std::fabs(h.x - px) < 70 && std::fabs(h.z - pz) < 70) house(h, true);
    for (const auto& c : crates)
        if (std::fabs(c.x - px) < 60 && std::fabs(c.z - pz) < 60) surface(3, true), model(CRATE, c.x, 0, c.z, 0, c.w / 0.46f, c.h / 0.51f, c.d / 0.46f, 0xF0C890);
    surface(-1);
    for (const auto& p : props) {
        const float reach = p.type == GRASS || p.type == FLOWER ? 28 : p.type <= PINE ? 65 : 75;  // chhoti ghaas sirf paas me
        if (std::fabs(p.x - px) < reach && std::fabs(p.z - pz) < reach) prop(p);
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

void drawOnline() {
    const float age = std::chrono::duration<float>(std::chrono::steady_clock::now() - snapAt).count();
    const float t = std::min(1.0f, age / 0.1f);  // server 10 snapshot har second bhejta hai
    float px = 0, pz = 0, py = 0;
    int stance = 0;
    for (const auto& u : snap.units)
        if (u.id == snap.me) { NetUnit m = between(prevSnap, u, t); px = m.x; pz = m.z; py = m.y; stance = u.stance; }
    setCamera(px, py, pz, game.aim, game.pitch, stance, indoors(netHouses, px, pz), houseWalls(netHouses, px, pz));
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
        soldier({n.x, n.y, n.z, mine ? game.aim.load() : n.angle, u.skin, u.weapon, vx, vz,
                 u.action == DEAD ? 0u : mine ? 0xFFD23Fu : u.mate ? 0x2D9CFFu : 0u, u.stance, u.flash, u.action, u.progress});
    }
    for (const auto& k : snap.shots) {
        const float ahead = std::min(age, 0.1f) * TRACER;
        bullet(k.x + std::sin(k.angle) * ahead, k.y, k.z + std::cos(k.angle) * ahead, k.angle, k.mine);
    }
    drawSparks();
    zoneWall(snap.radius, px, pz);
}

void drawSoldier(const Soldier& u, int weapon, int skin, float angle, unsigned marker) {
    int action = NOTHING;
    float progress = 0;
    if (u.hp <= 0) { action = DEAD; progress = std::min(1.0f, u.dead); marker = 0; }
    else if (u.reload > 0) { action = RELOADING; progress = 1 - u.reload / RELOAD_TIME[weapon]; }
    else if (u.picking > 0) { action = PICKING; progress = 1 - u.picking / PICK_TIME; }
    soldier({u.x, jumpHeight(u.jump), u.z, angle, skin, weapon, u.moving ? u.vx : 0, u.moving ? u.vz : 0, marker, u.stance, u.flash > 0, action, progress});
}

void drawPractice() {
    const float px = game.me.x, pz = game.me.z;
    setCamera(px, jumpHeight(game.me.jump), pz, game.aim, game.pitch, game.me.stance, indoors(game.houses, px, pz), houseWalls(game.houses, px, pz));
    scenery(px, pz, PRACTICE_MAP * 2 + 20, game.houses, game.crates, game.props, game.areas);
    for (const auto& l : game.loot) item(l);
    if (!scoped) drawSoldier(game.me, game.weapon, game.skin, game.me.angle, 0xFFD23F);
    for (const auto& b : game.bots) drawSoldier(b, PISTOL, b.skin, b.angle, 0);
    for (const auto& k : game.shots) bullet(k.x, k.y, k.z, std::atan2(k.vx, k.vz), k.mine);
    if (!game.hits.empty()) {
        std::lock_guard<std::mutex> lock(shared);
        for (const auto& h : game.hits) {
            sparks.push_back({h.x, h.z, seconds()});
            newHits.insert(newHits.end(), {h.x, h.z, h.damage, h.kill ? 1.0f : 0.0f, h.head ? 1.0f : 0.0f});
        }
        game.hits.clear();
    }
    drawSparks();
    zoneWall(game.radius, px, pz);
}

// menu ke peeche: chuna hua character saamne khada (screen ke daayein taraf)
void drawShowcase() {
    camFov = 40; camDir[0] = 0; camDir[1] = -0.13f; camDir[2] = -0.99f;
    viewProjection = multiply(perspective(40, 0.3f, 220), lookAt(-1.7f, 1.9f, 5.6f, -1.7f, 1.15f, 0));
    scenery(0, 0, PRACTICE_MAP * 2 + 20, game.houses, game.crates, game.props, game.areas);
    soldier({0, 0, 0, -0.45f + std::sin(seconds() * 0.6f) * 0.15f, game.skin, RIFLE, 0, 0, 0, 0, false, NOTHING, 0});
}

void draw() {
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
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
    netHp = 100; netAlive = 0; netRadius = 150; netWeapon = 0; netAmmo = 12; netReserve = 24; netReload = 0; netOwned = 1; netMeds = 1; netHeal = 0;
    game.stance = 0; game.useMed = false;
    std::lock_guard<std::mutex> lock(shared);
    newHits.clear();
}

JNI(void, setTextures)(JNIEnv* env, jobject, jintArray ids) {
    jint v[7] = {0, 0, 0, 0, 0, 0, 0};
    env->GetIntArrayRegion(ids, 0, 7, v);
    for (int i = 0; i < 5; i++) photos[i] = static_cast<GLuint>(v[i]);
    atlasTex = static_cast<GLuint>(v[5]);
    skyTex = static_cast<GLuint>(v[6]);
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
JNI(void, setAim)(JNIEnv*, jobject, jfloat yaw, jfloat pitch) { game.aim = yaw; game.pitch = pitch; }
JNI(void, jump)(JNIEnv*, jobject) { game.jumpNow = true; }
JNI(void, reload)(JNIEnv*, jobject) { game.reloadNow = true; }
JNI(jint, reserve)(JNIEnv*, jobject) { return online ? netReserve.load() : game.reserveShown.load(); }
JNI(jint, reloading)(JNIEnv*, jobject) { return online ? netReload.load() : game.reloadShown.load(); }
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
    netHp = 100; netAlive = 50; netRadius = static_cast<int>(radius); netWeapon = 0; netAmmo = 12; netReserve = 24; netReload = 0; netOwned = 1;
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
        const size_t bytes = static_cast<size_t>(u32()) * STRIDE;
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
    netWeapon = snap.weapon; netAmmo = snap.ammo; netReserve = snap.reserve; netOwned = snap.owned;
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
