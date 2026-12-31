// Practice mode ka poora logic. Android se azad, taaki computer par test ho sake.
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <random>
#include <vector>
#include "world.h"

struct Soldier { float x, z, hp, angle = 0, cool = 1; bool moving = false; float vx = 0, vz = 0; int skin = 0, stance = 0; float flash = 0; };
struct Shot { float x, z, vx, vz; bool mine; float damage, life; };
struct Hit { float x, z, damage; bool kill; };
const float PRACTICE_MAP = 90, SPEED[3] = {1, 0.55f, 0.25f}, BODY[3] = {0.7f, 0.55f, 0.4f};

enum State { START = 0, PLAYING = 1, WON = 2, LOST = 3 };

struct Game {
    // UI thread likhta hai, GL thread padhta hai
    std::atomic<float> moveX{0}, moveZ{0}, aim{0};
    std::atomic<bool> firing{false}, restart{false}, switchGun{false};
    std::atomic<int> skin{0}, stance{0};
    std::atomic<bool> useMed{false}, pickUp{false};
    std::atomic<int> medsShown{1}, healShown{0};
    std::atomic<float> myX{0}, myZ{0};
    std::atomic<int> ownedShown{1};
    // GL thread likhta hai, HUD padhta hai
    std::atomic<int> state{START}, hpShown{100}, radiusShown{55}, botsShown{0}, weaponShown{0}, ammoShown{24};

    Soldier me{0, 0, 100};
    int weapon = PISTOL, ammo[3] = {24, 0, 0}, owned = 1;  // owned: bit 0 pistol, 1 rifle, 2 shotgun
    std::vector<Soldier> bots;
    std::vector<Shot> shots;
    std::vector<Spot> houses{{-22, -20}, {24, -18}, {-24, 22}, {22, 24}, {0, -36}, {60, -14}, {-62, 16}, {0, -68}, {-18, 62}};
    std::vector<Rect> crates, solids;
    std::vector<Loot> loot;
    float radius = 85, healing = 0;
    int meds = 1;
    std::vector<Prop> props;
    std::vector<Area> areas{{BAZAAR, 0, 0}, {FOREST, 0, 60}, {ROCKS, -60, 0}, {DEPOT, 60, 0}, {LAKE, 45, 48}, {CAMP, -45, -48}};
    std::vector<Hit> hits;  // GL thread banata aur padhta hai
    std::minstd_rand rng{std::random_device{}()};

    Game() {
        for (const auto& h : houses) addHouse(solids, h);
        for (int i = 0; i < 26; i++) {
            float a = i * 2.4f, r = 8.0f + (i * 7) % 46, s = 1.5f + i % 3 * 0.6f;
            float x = std::cos(a) * r, z = std::sin(a) * r;
            bool clash = false;
            for (const auto& h : houses) clash |= std::fabs(x - h.x) < 8.5f && std::fabs(z - h.z) < 7;
            if (!clash) crates.push_back({x, z, s, s});
        }
        solids.insert(solids.end(), crates.begin(), crates.end());
        scatter();
        fillLoot();
    }

    // ped-paudhe aur patthar; har ilaake ka apna roop
    void scatter() {
        std::minstd_rand fixed(7);
        std::uniform_real_distribution<float> u(0, 1);
        auto place = [&](int type, float x, float z, float s) {
            if (std::hypot(x, z) > PRACTICE_MAP - 2 || std::hypot(x, z) < 6 || inWall(x, z, 1.8f)) return;
            props.push_back({type, x, z, s});
            addProp(solids, props.back());
        };
        auto cluster = [&](const Area& a, int count, float spread, std::initializer_list<int> types) {
            for (int i = 0; i < count; i++) {
                const float r = std::sqrt(u(fixed)) * spread, t = u(fixed) * 6.283f;
                place(types.begin()[i % types.size()], a.x + std::cos(t) * r, a.z + std::sin(t) * r, 0.8f + u(fixed) * 0.5f);
            }
        };
        cluster(areas[1], 70, 24, {TREE_A, TREE_B, PINE, BUSH});
        cluster(areas[2], 30, 20, {ROCK_BIG, ROCK_TALL, ROCK_BIG});
        cluster(areas[3], 12, 16, {LOG, BUSH});
        cluster(areas[5], 6, 14, {TENT, CAMPFIRE, LOG});
        cluster(areas[4], 6, 16, {TENT, TREE_A, CAMPFIRE});
        cluster({0, 0, 0}, 110, PRACTICE_MAP, {TREE_A, PINE, BUSH, ROCK_BIG, TREE_B});
        cluster({0, 0, 0}, 420, PRACTICE_MAP, {GRASS, GRASS, FLOWER, GRASS, BUSH});
    }

    void fillLoot() {
        loot.clear();
        int n = 0;
        for (const auto& h : houses)
            for (const auto& l : HOUSE_LOOT) { loot.push_back({n % LOOT_TYPES, h.x + l.x, h.z + l.z}); n++; }
        for (int i = 0; i < 10; i++) {
            float a = i * 0.63f, r = 6.0f + i * 4;
            if (!inWall(std::cos(a) * r, std::sin(a) * r, 0.5f))
                loot.push_back({i % LOOT_TYPES, std::cos(a) * r, std::sin(a) * r});
        }
    }

    float random01() { return std::uniform_real_distribution<float>(0, 1)(rng); }

    bool inWall(float x, float z, float pad) const {
        for (const auto& w : solids)
            if (std::fabs(x - w.x) < w.w / 2 + pad && std::fabs(z - w.z) < w.d / 2 + pad) return true;
        return false;
    }

    void reset() {
        me = {0, 0, 100};
        weapon = PISTOL; ammo[0] = 24; ammo[1] = ammo[2] = 0; owned = 1;
        shots.clear();
        bots.clear();
        fillLoot();
        radius = 85; meds = 1; healing = 0; stance = 0; hits.clear();
        for (int i = 0; i < 9; i++) {
            float a = i / 9.0f * 6.283f;
            while (inWall(std::cos(a) * 30, std::sin(a) * 30, 0.5f)) a += 0.05f;
            bots.push_back({std::cos(a) * 30, std::sin(a) * 30, 60, 0, 1 + random01()});
            bots.back().skin = 1 + i % 4;
        }
    }

    void move(Soldier& u, float dx, float dz) {
        float x = u.x, z = u.z;
        if (std::hypot(u.x + dx, u.z) < PRACTICE_MAP && !inWall(u.x + dx, u.z, 0.4f)) u.x += dx;
        if (std::hypot(u.x, u.z + dz) < PRACTICE_MAP && !inWall(u.x, u.z + dz, 0.4f)) u.z += dz;
        u.moving = u.x != x || u.z != z;
        u.vx = u.x - x; u.vz = u.z - z;
    }

    // goli (ya shotgun ke chharre); raaste me deewar ho to wahin rukegi
    void shoot(const Soldier& u, float angle, bool mine, const Weapon& w, float damage) {
        for (int i = 0; i < w.pellets; i++) {
            float a = angle + (i - (w.pellets - 1) / 2.0f) * w.spread;
            shots.push_back({u.x, u.z, std::sin(a) * 38, std::cos(a) * 38, mine, damage, w.life});
        }
    }

    // loot uthao; true = zameen se hata do
    bool take(const Loot& l) {
        if (l.type == HEALTH) {
            if (meds >= 3) return false;
            meds++;
        } else if (const int g = ammoGun(l.type); g >= 0) {
            if (ammo[g] >= AMMO_MAX[g]) return false;
            ammo[g] = std::min(AMMO_MAX[g], ammo[g] + AMMO_PACK[g]);
        } else {
            static const int rank[3] = {0, 2, 1};  // pistol < shotgun < rifle
            if (owned & (1 << l.type)) return false;
            owned |= 1 << l.type;
            if (rank[l.type] > rank[weapon]) weapon = l.type;
            ammo[l.type] = std::min(AMMO_MAX[l.type], ammo[l.type] + AMMO_PACK[l.type]);
        }
        return true;
    }

    void publish() {
        hpShown = std::max(0, static_cast<int>(std::ceil(me.hp)));
        radiusShown = static_cast<int>(radius);
        botsShown = static_cast<int>(bots.size());
        weaponShown = weapon;
        ammoShown = ammo[weapon];
        ownedShown = owned;
        medsShown = meds;
        healShown = healing > 0 ? static_cast<int>((1 - healing / 3) * 100) + 1 : 0;
        myX = me.x; myZ = me.z;
    }

    void update(float dt) {
        if (restart.exchange(false)) { reset(); state = PLAYING; publish(); }
        if (state != PLAYING) return;

        float mx = moveX, mz = moveZ, len = std::hypot(mx, mz);
        me.moving = false;
        if (len > 0.1f) {
            float k = 8 * dt / std::max(1.0f, len) * (healing > 0 ? 0.4f : SPEED[me.stance]);
            move(me, mx * k, mz * k);
        }
        me.angle = aim;
        me.stance = std::max(0, std::min(2, stance.load()));
        me.flash = std::max(0.0f, me.flash - dt);
        if (useMed.exchange(false) && healing <= 0 && meds > 0 && me.hp < 100) healing = 3;
        if (healing > 0) {
            healing -= dt;
            if (healing <= 0) { me.hp = std::min(100.0f, me.hp + 60); meds--; healing = 0; }
        }
        if (switchGun.exchange(false))
            for (int k = 1; k <= 3; k++)
                if (owned & (1 << ((weapon + k) % 3))) { weapon = (weapon + k) % 3; break; }
        const bool pick = pickUp.exchange(false);
        loot.erase(std::remove_if(loot.begin(), loot.end(), [&](const Loot& l) {
            const float d = std::hypot(l.x - me.x, l.z - me.z);
            return (l.type >= AMMO ? d < 1.2f : pick && d < 2) && take(l);
        }), loot.end());

        me.cool -= dt;
        if (firing && healing <= 0 && me.cool <= 0 && ammo[weapon] > 0) {
            me.flash = 0.08f;
            const Weapon& w = WEAPONS[weapon];
            // halki aim madad: sirf crosshair ke paas wale dushman par
            float shotAngle = me.angle, best = 35;
            for (const auto& b : bots) {
                float d = std::hypot(b.x - me.x, b.z - me.z);
                float to = std::atan2(b.x - me.x, b.z - me.z);
                if (d < best && std::fabs(std::remainder(to - me.angle, 6.2831853f)) < 0.35f) { best = d; shotAngle = to; }
            }
            shoot(me, shotAngle, true, w, w.damage);
            me.cool = w.cool;
            ammo[weapon]--;
        }
        radius = std::max(10.0f, radius - dt * 0.6f);
        if (std::hypot(me.x, me.z) > radius) me.hp -= 7 * dt;

        for (auto& b : bots) {
            float d = std::hypot(me.x - b.x, me.z - b.z);
            bool outside = std::hypot(b.x, b.z) > radius - 2;
            b.angle = outside ? std::atan2(-b.x, -b.z) : std::atan2(me.x - b.x, me.z - b.z);
            b.moving = false;
            if (d > 11 || outside) move(b, std::sin(b.angle) * 3.4f * dt, std::cos(b.angle) * 3.4f * dt);
            b.cool -= dt;
            b.flash = std::max(0.0f, b.flash - dt);
            if (d < 20 && b.cool <= 0) {
                b.flash = 0.1f;
                shoot(b, b.angle + (random01() - 0.5f) * 0.18f, false, WEAPONS[PISTOL], 8);
                b.cool = 1.3f + random01();
            }
            if (std::hypot(b.x, b.z) > radius) b.hp -= 7 * dt;
        }

        for (auto& s : shots) {
            s.life -= dt;
            for (int step = 0; step < 4 && s.life > 0; step++) {
                s.x += s.vx * dt / 4;
                s.z += s.vz * dt / 4;
                if (inWall(s.x, s.z, 0)) { s.life = 0; break; }
                if (s.mine) {
                    for (auto& b : bots)
                        if (std::hypot(s.x - b.x, s.z - b.z) < 0.8f) {
                            const float dmg = random01() < 0.2f ? s.damage * 2 : s.damage;  // headshot
                            const bool kill = b.hp > 0 && b.hp <= dmg;
                            b.hp -= dmg; s.life = 0;
                            hits.push_back({b.x, b.z, dmg, kill});
                            break;
                        }
                } else if (std::hypot(s.x - me.x, s.z - me.z) < BODY[me.stance]) { me.hp -= s.damage; s.life = 0; }
            }
        }
        shots.erase(std::remove_if(shots.begin(), shots.end(), [](const Shot& s) { return s.life <= 0; }), shots.end());
        bots.erase(std::remove_if(bots.begin(), bots.end(), [](const Soldier& b) { return b.hp <= 0; }), bots.end());

        if (me.hp <= 0) state = LOST;
        else if (bots.empty()) state = WON;
        publish();
    }
};
