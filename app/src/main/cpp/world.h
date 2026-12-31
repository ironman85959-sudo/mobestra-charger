// Ghar, loot, bandookein aur goli ka hisaab. server/world.js se hamesha milna chahiye
// (server/test.js is file ki tables padh kar milata hai).
#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

struct Rect { float x, z, w, d, h; };  // h = oonchai, goli iske upar se nikal jaati hai
struct Spot { float x, z; };
struct Loot { int type; float x, z; };
enum LootType { PISTOL = 0, RIFLE = 1, SHOTGUN = 2, AMMO = 3, HEALTH = 4, AMMO_R = 5, AMMO_S = 6,
                SMG = 7, SNIPER = 8, AMMO_SN = 9, SCOPE_RED = 10, SCOPE_2X = 11, SCOPE_4X = 12, SCOPE_8X = 13, LOOT_TYPES = 14 };
// bandook ka number (pehle teen loot jaise hi): PISTOL, RIFLE, SHOTGUN, phir ye
enum Gun { G_SMG = 3, G_SNIPER = 4, G_KNIFE = 5, GUNS = 6 };
struct Weapon { float damage, cool, range; int pellets; float spread; };
const Weapon WEAPONS[GUNS] = {{20, 0.35f, 38, 1, 0}, {18, 0.15f, 42, 1, 0}, {12, 0.9f, 16, 5, 0.045f},
                              {14, 0.09f, 30, 1, 0}, {75, 1.5f, 60, 1, 0}, {40, 0.6f, 2.4f, 1, 0}};
const int MAG[GUNS] = {12, 30, 6, 25, 5, 0};
const float RELOAD_TIME[GUNS] = {1.4f, 2.0f, 2.4f, 1.6f, 2.8f, 0};
// goli ki kism: 0 halki (pistol, SMG), 1 rifle, 2 shotgun, 3 sniper
const int AMMO_KIND[GUNS] = {0, 1, 2, 0, 3, -1};
const int AMMO_MAX[4] = {150, 120, 30, 20}, AMMO_PACK[4] = {30, 30, 8, 5};
// kis bandook par kaunsa scope lagta hai: bit 0 red dot, 1 2x, 2 4x, 3 8x
const int SCOPE_FITS[GUNS] = {0, 7, 1, 3, 14, 0};
inline int ammoKind(int type) { return type == AMMO ? 0 : type == AMMO_R ? 1 : type == AMMO_S ? 2 : type == AMMO_SN ? 3 : -1; }
inline int lootGun(int type) { return type <= SHOTGUN ? type : type == SMG ? G_SMG : type == SNIPER ? G_SNIPER : -1; }
inline int gunLoot(int gun) { return gun <= SHOTGUN ? gun : gun == G_SMG ? SMG : SNIPER; }

// jhola: slot 0 aur 1 badi bandook, 2 pistol, 3 chaaku
struct Arsenal {
    int gun[4] = {-1, -1, PISTOL, G_KNIFE}, scope[4] = {0, 0, 0, 0}, clip[4] = {0, 0, 12, 0}, ammo[4] = {36, 0, 0, 0}, cur = 2;
    int weapon() const { return gun[cur]; }
    int reserve() const { return AMMO_KIND[weapon()] < 0 ? 0 : ammo[AMMO_KIND[weapon()]]; }
    int packed() const { int v = 0; for (int i = 0; i < 4; i++) v |= ((gun[i] + 1) | (scope[i] << 4)) << (8 * i); return v; }
    bool select(int slot) {
        if (slot < 0 || slot > 3 || slot == cur || gun[slot] < 0) return false;
        cur = slot;
        return true;
    }
    // zameen se uthao; drops me wo loot jo haath se chhoota. true = uth gaya
    bool take(int type, std::vector<int>& drops) {
        if (const int kind = ammoKind(type); kind >= 0) {
            if (ammo[kind] >= AMMO_MAX[kind]) return false;
            ammo[kind] = std::min(AMMO_MAX[kind], ammo[kind] + AMMO_PACK[kind]);
            return true;
        }
        if (type >= SCOPE_RED) {
            const int level = type - SCOPE_RED + 1;
            const int order[4] = {cur, 0, 1, 2};
            for (int slot : order)
                if (gun[slot] >= 0 && (SCOPE_FITS[gun[slot]] & (1 << (level - 1))) && scope[slot] < level) {
                    if (scope[slot]) drops.push_back(SCOPE_RED + scope[slot] - 1);
                    scope[slot] = level;
                    return true;
                }
            return false;
        }
        const int g = lootGun(type);
        if (g < 0) return false;
        int slot = 2;
        if (g == PISTOL) { if (gun[2] >= 0) return false; }
        else {
            if (gun[0] == g || gun[1] == g) return false;
            slot = gun[0] < 0 ? 0 : gun[1] < 0 ? 1 : cur < 2 ? cur : 0;
        }
        if (gun[slot] >= 0) drops.push_back(gunLoot(gun[slot]));
        if (scope[slot] && !(SCOPE_FITS[g] & (1 << (scope[slot] - 1)))) { drops.push_back(SCOPE_RED + scope[slot] - 1); scope[slot] = 0; }
        gun[slot] = g;
        clip[slot] = MAG[g];
        ammo[AMMO_KIND[g]] = std::min(AMMO_MAX[AMMO_KIND[g]], ammo[AMMO_KIND[g]] + AMMO_PACK[AMMO_KIND[g]]);
        if (cur >= 2) cur = slot;
        return true;
    }
};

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

// ---------- Mobestra City (server/world.js se hamesha milna chahiye) ----------
struct Building { float x, z, w, d, h; int style; };
const Building CITY_BUILDINGS[] = {{-56, -56, 22, 22, 12, 0}, {-18, -56, 18, 18, 12, 1}, {18, -57, 20, 20, 6, 2}, {56, -56, 22, 20, 11, 1}, {-58, -18, 16, 18, 11, 2}, {-19, -19, 16, 16, 11, 0}, {19, -18, 18, 16, 12, 1}, {57, -18, 20, 18, 6, 0}, {-56, 12, 20, 10, 6, 2}, {56, 12, 20, 10, 11, 0}, {-56, 43, 22, 9, 8, 2}, {56, 43, 22, 9, 11, 1}};
struct Car { float x, z; int turn, paint; };  // turn 0 = lambai z me
const Car CITY_CARS[] = {{-2.8f, -12, 0, 0}, {2.8f, -27, 0, 1}, {-38.8f, 14, 0, 2}, {38.8f, -48, 0, 3}, {33.2f, -10, 0, 4}, {-16, -33.2f, 1, 1}, {20, 2.8f, 1, 0}, {-52, -38.8f, 1, 2}, {2.8f, 46, 0, 3}, {-33.2f, -60, 0, 4}, {48, 51.2f, 1, 0}, {-20, 56.8f, 1, 1}};
const Spot CITY_LOOT[] = {{0, -36}, {-36, 0}, {36, 0}, {0, -60}, {-48, -36}, {48, -36}, {-18, 0}, {18, -36}, {0, 18}, {-36, 48}, {36, 48}, {-10, 43}, {14, 43}, {0, 66}, {-24, 70}, {30, 68}, {-60, 0}, {60, 0}};
const float BRIDGES[3] = {-36, 0, 36};
const float RIVER_Z = 30, RIVER_HALF = 7, RIVER_LONG = 90, BRIDGE_HALF = 5;

inline void addCity(std::vector<Rect>& solids) {
    for (const auto& b : CITY_BUILDINGS) solids.push_back({b.x, b.z, b.w, b.d, b.h});
    for (const auto& c : CITY_CARS) solids.push_back({c.x, c.z, c.turn ? 4.4f : 2.0f, c.turn ? 2.0f : 4.4f, 1.5f});
    // nadi: pul ke alawa paani me nahi ja sakte; h = 0, isliye goli upar se nikalti hai
    float from = -RIVER_LONG;
    for (int i = 0; i <= 3; i++) {
        const float to = i < 3 ? BRIDGES[i] - BRIDGE_HALF : RIVER_LONG;
        solids.push_back({(from + to) / 2, RIVER_Z, to - from, RIVER_HALF * 2, 0});
        if (i < 3) from = BRIDGES[i] + BRIDGE_HALF;
    }
}
// sadak, imarat ya nadi par ped na ugen
inline bool cityClear(float x, float z, float pad) {
    for (float road : {-36.0f, 0.0f, 36.0f}) if (std::fabs(x - road) < 6 + pad && std::fabs(z) < 76) return false;
    for (float road : {-36.0f, 0.0f, 54.0f}) if (std::fabs(z - road) < 6 + pad && std::fabs(x) < 76) return false;
    for (const auto& b : CITY_BUILDINGS) if (std::fabs(x - b.x) < b.w / 2 + 1 + pad && std::fabs(z - b.z) < b.d / 2 + 1 + pad) return false;
    return std::fabs(z - RIVER_Z) > RIVER_HALF + 1 + pad;
}
inline bool inCity(float x, float z) { return std::fabs(x) < 80 && z > -80 && z < 86; }
// dushman nadi paar karne ke liye pehle pul par jaaye
inline void bridgeWaypoint(float x, float z, float& tx, float& tz) {
    if ((z - RIVER_Z) * (tz - RIVER_Z) >= 0 || std::fabs(x) > RIVER_LONG) return;
    float best = BRIDGES[0];
    for (float b : BRIDGES) if (std::fabs(x - b) < std::fabs(x - best)) best = b;
    const float side = z > RIVER_Z ? 1.0f : -1.0f;
    tx = best;
    tz = RIVER_Z + (std::fabs(x - best) > 2 ? side : -side) * (RIVER_HALF + 3);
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
    solids.push_back({h.x + 5.6f, h.z - 5.53f, 3.0f, 0.6f, 0.9f});  // rasoi ki slab
    solids.push_back({h.x + 8.4f, h.z - 5.45f, 0.75f, 0.7f, 1.9f});  // fridge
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
