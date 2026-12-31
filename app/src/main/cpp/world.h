// Ghar, loot aur bandookein. server/world.js se hamesha milna chahiye.
#pragma once
#include <cmath>
#include <vector>

struct Rect { float x, z, w, d; };
struct Spot { float x, z; };
struct Loot { int type; float x, z; };
enum LootType { PISTOL = 0, RIFLE = 1, SHOTGUN = 2, AMMO = 3, HEALTH = 4, AMMO_R = 5, AMMO_S = 6, LOOT_TYPES = 7 };
// har bandook ki apni goliyan (AMMO = pistol wali)
const int AMMO_MAX[3] = {60, 120, 30}, AMMO_PACK[3] = {12, 30, 8};
inline int ammoGun(int type) { return type == AMMO ? PISTOL : type == AMMO_R ? RIFLE : type == AMMO_S ? SHOTGUN : -1; }
struct Weapon { float damage, cool, life; int pellets; float spread; };
const Weapon WEAPONS[3] = {{20, 0.35f, 1.0f, 1, 0}, {18, 0.15f, 1.1f, 1, 0}, {12, 0.9f, 0.4f, 5, 0.09f}};

// ek ghar (12 x 9 m) ki deewar aur furniture, ghar ke beech se naapa hua
const Rect HOUSE_SOLIDS[] = {
    {-4.3f, 4.5f, 3.4f, 0.3f}, {2.8f, 4.5f, 6.4f, 0.3f},    // saamne (darwaza)
    {-2.8f, -4.5f, 6.4f, 0.3f}, {4.3f, -4.5f, 3.4f, 0.3f},  // peeche (darwaza)
    {-6, 0, 0.3f, 9}, {6, 0, 0.3f, 9},                      // bagal
    {-4.9f, -2.7f, 1.5f, 2.9f}, {4.2f, -3.8f, 2.2f, 1.1f}, {3.9f, 2.0f, 1.6f, 1.6f},  // bed, almari, table
};
const Loot HOUSE_LOOT[] = {{0, -1.5f, 0}, {0, 0.5f, -2.4f}, {0, 4.5f, -0.5f}};

struct Prop { int type; float x, z, s; };
struct Area { int kind; float x, z; };
enum PropType { TREE_A, TREE_B, PINE, ROCK_BIG, ROCK_TALL, BUSH, GRASS, FLOWER, LOG, TENT, CAMPFIRE, PROP_TYPES };
enum AreaKind { BAZAAR, VILLAGE, ROCKS, FOREST, DEPOT, LAKE, CAMP };
// takkar ka aadha naap (0 = aar-paar ja sakte hain)
const float PROP_SOLID[PROP_TYPES] = {0.35f, 0.4f, 0.4f, 1.3f, 1.1f, 0, 0, 0, 1.1f, 1.4f, 0};

inline void addProp(std::vector<Rect>& solids, const Prop& p) {
    const float half = PROP_SOLID[p.type] * p.s;
    if (half > 0) solids.push_back({p.x, p.z, half * 2, half * 2});
}

inline bool insideHouse(const Spot& h, float x, float z) { return std::fabs(x - h.x) < 6 && std::fabs(z - h.z) < 4.5f; }

inline void addHouse(std::vector<Rect>& solids, const Spot& h) {
    for (const auto& r : HOUSE_SOLIDS) solids.push_back({h.x + r.x, h.z + r.z, r.w, r.d});
}
