// Ghar, loot, bandookein aur goli ka hisaab. server/world.js se hamesha milna chahiye
// (server/test.js is file ki tables padh kar milata hai).
#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

struct Rect { float x, z, w, d, h; };  // h = oonchai, goli iske upar se nikal jaati hai
struct Spot { float x, z; };
struct Loot { int type; float x, z; };
enum LootType { PISTOL = 0, RIFLE = 1, SHOTGUN = 2, AMMO = 3, HEALTH = 4, AMMO_R = 5, AMMO_S = 6, LOOT_TYPES = 7 };
struct Weapon { float damage, cool, range; int pellets; float spread; };
const Weapon WEAPONS[3] = {{20, 0.35f, 38, 1, 0}, {18, 0.15f, 42, 1, 0}, {12, 0.9f, 16, 5, 0.045f}};
// har bandook ki apni goliyan (AMMO = pistol wali), magazine aur reload ka samay
const int AMMO_MAX[3] = {60, 120, 30}, AMMO_PACK[3] = {12, 30, 8}, MAG[3] = {12, 30, 6};
const float RELOAD_TIME[3] = {1.4f, 2.0f, 2.4f};
inline int ammoGun(int type) { return type == AMMO ? PISTOL : type == AMMO_R ? RIFLE : type == AMMO_S ? SHOTGUN : -1; }

const float JUMP_TIME = 0.7f, JUMP_HEIGHT = 0.8f, PICK_TIME = 0.7f, DEAD_TIME = 3.0f, HEAD_BONUS = 2.5f;
enum Action { NOTHING = 0, RELOADING = 1, PICKING = 2, DEAD = 3 };
inline float jumpHeight(float left) {  // left = jump ka bacha samay
    if (left <= 0) return 0;
    const float f = 1 - left / JUMP_TIME;
    return 4 * JUMP_HEIGHT * f * (1 - f);
}

// ghar 18 x 12 m: beech me hall, bayein do sone ke kamre, daayein khana kamra
const float HOUSE_W = 9, HOUSE_D = 6, WALL_H = 3.6f;
enum Piece { SOLID_WALL = 0, DOOR = 1, WINDOWED = 2 };
struct WallPiece { float x, z; int turned, kind; };  // 3 m ka tukda; turned 1 = x ki disha me
const WallPiece HOUSE_WALLS[] = {
    {-7.5f, 6, 1, 2}, {-4.5f, 6, 1, 0}, {-1.5f, 6, 1, 1}, {1.5f, 6, 1, 2}, {4.5f, 6, 1, 0}, {7.5f, 6, 1, 2},
    {-7.5f, -6, 1, 0}, {-4.5f, -6, 1, 2}, {-1.5f, -6, 1, 2}, {1.5f, -6, 1, 1}, {4.5f, -6, 1, 2}, {7.5f, -6, 1, 0},
    {-9, -4.5f, 0, 0}, {-9, -1.5f, 0, 2}, {-9, 1.5f, 0, 2}, {-9, 4.5f, 0, 0},
    {9, -4.5f, 0, 0}, {9, -1.5f, 0, 2}, {9, 1.5f, 0, 2}, {9, 4.5f, 0, 0},
    {-3, -4.5f, 0, 0}, {-3, -1.5f, 0, 1}, {-3, 1.5f, 0, 1}, {-3, 4.5f, 0, 0},
    {3, -4.5f, 0, 0}, {3, -1.5f, 0, 1}, {3, 1.5f, 0, 0}, {3, 4.5f, 0, 0},
    {-7.5f, 0, 1, 0}, {-4.5f, 0, 1, 0},
};
// furniture: model (native.cpp ka Model), jagah, chauthai ghumav, takkar ka naap
struct Furniture { int model; float x, z; int turn; float w, d, h; };
const Furniture HOUSE_ITEMS[] = {
    {5, -7.4f, 4.8f, 0, 2.7f, 1.7f, 0.9f}, {8, -8.55f, 1.4f, 0, 0.5f, 0.9f, 2.0f}, {17, -3.6f, 5.5f, 0, 0.4f, 0.4f, 1.6f},
    {5, -7.4f, -4.8f, 0, 2.7f, 1.7f, 0.9f}, {15, -8.55f, -1.4f, 0, 0.6f, 1.0f, 1.9f}, {18, -3.6f, -5.3f, 0, 0.5f, 1.0f, 0.9f},
    {14, 2.25f, 3.6f, 2, 1.15f, 2.1f, 0.95f}, {16, 0.5f, 3.6f, 0, 1.0f, 1.65f, 0.45f}, {15, -2.55f, -4.5f, 0, 0.6f, 1.0f, 1.9f},
    {7, 6.0f, 0.5f, 0, 1.45f, 1.35f, 0.8f}, {6, 6.0f, -0.7f, 0, 0.45f, 0.45f, 1.0f}, {6, 6.0f, 1.7f, 2, 0.45f, 0.45f, 1.0f},
    {8, 8.55f, 4.4f, 2, 0.5f, 0.9f, 2.0f}, {15, 8.55f, -4.0f, 2, 0.6f, 1.0f, 1.9f}, {14, 5.6f, 5.3f, 1, 2.1f, 1.15f, 0.95f},
};
const Loot HOUSE_LOOT[] = {{0, -5.5f, 3}, {0, -5.5f, -3}, {0, 0, -1}, {0, 6, -3}, {0, 7, 2.6f}};

struct Prop { int type; float x, z, s; };
struct Area { int kind; float x, z; };
enum PropType { TREE_A, TREE_B, PINE, ROCK_BIG, ROCK_TALL, BUSH, GRASS, FLOWER, LOG, TENT, CAMPFIRE, PROP_TYPES };
enum AreaKind { BAZAAR, VILLAGE, ROCKS, FOREST, DEPOT, LAKE, CAMP };
// takkar ka aadha naap (0 = aar-paar ja sakte hain) aur oonchai
const float PROP_SOLID[PROP_TYPES] = {0.35f, 0.4f, 0.4f, 1.3f, 1.1f, 0, 0, 0, 1.1f, 1.4f, 0};
const float PROP_TALL[PROP_TYPES] = {99, 99, 99, 1.7f, 2.4f, 0, 0, 0, 0.6f, 2.0f, 0};

inline void addProp(std::vector<Rect>& solids, const Prop& p) {
    const float half = PROP_SOLID[p.type] * p.s;
    if (half > 0) solids.push_back({p.x, p.z, half * 2, half * 2, PROP_TALL[p.type] * p.s});
}

inline bool insideHouse(const Spot& h, float x, float z) { return std::fabs(x - h.x) < HOUSE_W && std::fabs(z - h.z) < HOUSE_D; }

inline void addHouse(std::vector<Rect>& solids, const Spot& h) {
    for (const auto& p : HOUSE_WALLS) {
        auto part = [&](float along, float len) {
            if (p.turned) solids.push_back({h.x + p.x + along, h.z + p.z, len, 0.3f, WALL_H});
            else solids.push_back({h.x + p.x, h.z + p.z + along, 0.3f, len, WALL_H});
        };
        if (p.kind == DOOR) { part(-1.3f, 0.4f); part(1.3f, 0.4f); }
        else part(0, 3);
    }
    for (const auto& f : HOUSE_ITEMS) solids.push_back({h.x + f.x, h.z + f.z, f.w, f.d, f.h});
}

// ---------- goli ----------
// nishana: camera kandhe ke upar ek "pivot" ke peeche hai; goli usi lakeer par jaati hai
const float PIVOT_H[3] = {1.95f, 1.4f, 0.7f}, SIDE = 0.9f;
const float HEAD_H[3] = {1.66f, 1.15f, 0.42f}, HEAD_R = 0.2f, BODY_TOP[3] = {1.46f, 0.95f, 0.36f}, BODY_R[3] = {0.42f, 0.45f, 0.6f};
struct Ray { float x, y, z, dx, dy, dz; };
inline Ray aimRay(float x, float y, float z, float yaw, float pitch, int stance, float side = SIDE) {
    const float c = std::cos(pitch);
    return {x - std::cos(yaw) * side, PIVOT_H[stance] + y, z + std::sin(yaw) * side, std::sin(yaw) * c, std::sin(pitch), std::cos(yaw) * c};
}
// ray target ko kitni door par chhoota hai (-1 = nahi); head batata hai sar par laga ya nahi
inline float hitBody(const Ray& r, float x, float y, float z, int stance, bool& head) {
    const float ox = x - r.x, oy = y + HEAD_H[stance] - r.y, oz = z - r.z;
    const float t = ox * r.dx + oy * r.dy + oz * r.dz;
    const float miss = ox * ox + oy * oy + oz * oz - t * t;
    head = t > 0 && miss < HEAD_R * HEAD_R;
    if (head) return t;
    const float a = r.dx * r.dx + r.dz * r.dz, b = ox * r.dx + oz * r.dz, c = ox * ox + oz * oz - BODY_R[stance] * BODY_R[stance];
    const float disc = b * b - a * c;
    if (disc < 0) return -1;
    const float in = (b - std::sqrt(disc)) / a, out = (b + std::sqrt(disc)) / a;
    const float low = y, high = y + BODY_TOP[stance];
    for (float s = std::max(0.0f, in); s <= out; s += 0.05f) {
        const float at = r.y + r.dy * s;
        if (at >= low && at <= high) return s;
    }
    return -1;
}
// a se b tak seedhi lakeer kahan rukti hai (0..1; 1 = koi rukawat nahi)
inline float clearPath(const std::vector<Rect>& solids, float ax, float ay, float az, float bx, float by, float bz) {
    float stop = 1;
    const float dx = bx - ax, dy = by - ay, dz = bz - az;
    for (const auto& w : solids) {
        float in = 0, out = stop;
        auto slab = [&](float from, float d, float lo, float hi) {
            if (std::fabs(d) < 1e-6f) return from >= lo && from <= hi;
            float a = (lo - from) / d, b = (hi - from) / d;
            if (a > b) std::swap(a, b);
            in = std::max(in, a); out = std::min(out, b);
            return in <= out;
        };
        if (slab(ax, dx, w.x - w.w / 2, w.x + w.w / 2) && slab(az, dz, w.z - w.d / 2, w.z + w.d / 2) && slab(ay, dy, -1, w.h)) stop = in;
    }
    if (by < 0 && dy < 0) stop = std::min(stop, ay / -dy);  // zameen
    return stop;
}
