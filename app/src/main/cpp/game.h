// Practice mode ka poora logic. Android se azad, taaki computer par test ho sake.
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <random>
#include <vector>
#include "world.h"

struct Soldier {
    float x, z, hp, angle = 0, cool = 1; bool moving = false; float vx = 0, vz = 0; int skin = 0, stance = 0; float flash = 0;
    float jump = 0, reload = 0, picking = 0, dead = 0;
};
struct Shot { float x, y, z, vx, vy, vz; bool mine; float life; };
struct Hit { float x, z, damage; bool kill, head; };
const float PRACTICE_MAP = 90, SPEED[3] = {1, 0.55f, 0.25f}, TRACER = 90;

enum State { START = 0, PLAYING = 1, WON = 2, LOST = 3 };

struct Game {
    // UI thread likhta hai, GL thread padhta hai
    std::atomic<float> moveX{0}, moveZ{0}, aim{0}, pitch{-0.04f};
    std::atomic<bool> firing{false}, restart{false}, switchGun{false}, useMed{false}, pickUp{false}, jumpNow{false}, reloadNow{false};
    std::atomic<int> skin{0}, stance{0};
    std::atomic<int> medsShown{1}, healShown{0}, reserveShown{24}, reloadShown{0};
    std::atomic<float> myX{0}, myZ{0};
    std::atomic<int> ownedShown{1};
    // GL thread likhta hai, HUD padhta hai
    std::atomic<int> state{START}, hpShown{100}, radiusShown{85}, botsShown{0}, weaponShown{0}, ammoShown{12};

    Soldier me{0, 0, 100};
    int weapon = PISTOL, owned = 1;  // owned: bit 0 pistol, 1 rifle, 2 shotgun
    int clip[3] = {MAG[0], 0, 0}, ammo[3] = {24, 0, 0};  // magazine aur bachi goliyan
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
            for (const auto& h : houses) clash |= std::fabs(x - h.x) < 11.5f && std::fabs(z - h.z) < 8.5f;
            if (!clash) crates.push_back({x, z, s, s, std::min(s, 1.4f)});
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
            for (const auto& h : houses)
                if (std::fabs(x - h.x) < HOUSE_W + 1.5f && std::fabs(z - h.z) < HOUSE_D + 1.5f) return;
            props.push_back({type, x, z, s});
            addProp(solids, props.back());
        };
        auto cluster = [&](const Area& a, int count, float spread, std::initializer_list<int> types) {
            for (int i = 0; i < count; i++) {
                const float r = std::sqrt(u(fixed)) * spread, t = u(fixed) * 6.283f;
                place(types.begin()[i % types.size()], a.x + std::cos(t) * r, a.z + std::sin(t) * r, 0.8f + u(fixed) * 0.5f);
            }
        };
        cluster(areas[1], 60, 26, {TREE_A, TREE_B, PINE, BUSH});
        cluster(areas[2], 30, 20, {ROCK_BIG, ROCK_TALL, ROCK_BIG});
        cluster(areas[3], 12, 16, {LOG, BUSH});
        cluster(areas[5], 6, 14, {TENT, CAMPFIRE, LOG});
        cluster(areas[4], 6, 16, {TENT, TREE_A, CAMPFIRE});
        cluster({0, 0, 0}, 90, PRACTICE_MAP, {TREE_A, PINE, BUSH, ROCK_BIG, TREE_B});
        cluster({0, 0, 0}, 420, PRACTICE_MAP, {GRASS, GRASS, FLOWER, GRASS, GRASS});
    }

    void fillLoot() {
        loot.clear();
        int n = 0;
        for (const auto& h : houses)
            for (const auto& l : HOUSE_LOOT) { loot.push_back({n % LOOT_TYPES, h.x + l.x, h.z + l.z}); n++; }
        for (int i = 0; i < 14; i++) {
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

    int botsAlive() const { return static_cast<int>(std::count_if(bots.begin(), bots.end(), [](const Soldier& b) { return b.hp > 0; })); }

    void reset() {
        me = {0, 0, 100};
        weapon = PISTOL; owned = 1;
        clip[0] = MAG[0]; clip[1] = clip[2] = 0; ammo[0] = 24; ammo[1] = ammo[2] = 0;
        shots.clear();
        bots.clear();
        fillLoot();
        radius = 85; meds = 1; healing = 0; stance = 0; hits.clear();
        for (int i = 0; i < 9; i++) {
            float a = i / 9.0f * 6.283f;
            while (inWall(std::cos(a) * 30, std::sin(a) * 30, 0.5f)) a += 0.05f;
            bots.push_back({std::cos(a) * 30, std::sin(a) * 30, 100, 0, 1 + random01()});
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

    // ek goli: ray par sabse pehla dushman, beech me deewar na ho to lagti hai
    void bullet(Soldier& u, const Ray& ray, bool mine, float range, float damage) {
        Soldier* victim = nullptr;
        float best = range;
        bool headshot = false;
        auto consider = [&](Soldier& o) {
            bool head = false;
            const float t = hitBody(ray, o.x, jumpHeight(o.jump), o.z, o.stance, head);
            if (o.hp > 0 && t >= 0 && t < best) { best = t; victim = &o; headshot = head; }
        };
        if (mine) for (auto& b : bots) consider(b);
        else consider(me);
        const float fromY = jumpHeight(u.jump) + PIVOT_H[u.stance] - 0.5f;  // bandook ki oonchai
        const float ex = ray.x + ray.dx * best, ey = ray.y + ray.dy * best, ez = ray.z + ray.dz * best;
        const float open = clearPath(solids, u.x, fromY, u.z, ex, ey, ez);
        if (victim && open > 0.98f) {
            const float dmg = headshot ? damage * HEAD_BONUS : damage;
            const bool kill = victim->hp <= dmg;
            victim->hp -= dmg;
            if (mine) hits.push_back({victim->x, victim->z, dmg, kill, headshot});
        }
        const float dx = ex - u.x, dy = ey - fromY, dz = ez - u.z, len = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (len > 0.5f)
            shots.push_back({u.x, fromY, u.z, dx / len * TRACER, dy / len * TRACER, dz / len * TRACER, mine, len * open / TRACER});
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
            clip[l.type] = MAG[l.type];
            if (rank[l.type] > rank[weapon]) { weapon = l.type; me.reload = 0; }
            ammo[l.type] = std::min(AMMO_MAX[l.type], ammo[l.type] + AMMO_PACK[l.type]);
        }
        return true;
    }

    void publish() {
        hpShown = std::max(0, static_cast<int>(std::ceil(me.hp)));
        radiusShown = static_cast<int>(radius);
        botsShown = botsAlive();
        weaponShown = weapon;
        ammoShown = clip[weapon];
        reserveShown = ammo[weapon];
        reloadShown = me.reload > 0 ? static_cast<int>((1 - me.reload / RELOAD_TIME[weapon]) * 99) + 1 : 0;
        ownedShown = owned;
        medsShown = meds;
        healShown = healing > 0 ? static_cast<int>((1 - healing / 3) * 100) + 1 : 0;
        myX = me.x; myZ = me.z;
    }

    static void tick(Soldier& u, float dt) {
        u.cool -= dt;
        u.flash = std::max(0.0f, u.flash - dt);
        u.jump = std::max(0.0f, u.jump - dt);
        u.picking = std::max(0.0f, u.picking - dt);
    }

    void update(float dt) {
        if (restart.exchange(false)) { reset(); state = PLAYING; publish(); }
        if (state != PLAYING) return;

        float mx = moveX, mz = moveZ, len = std::hypot(mx, mz);
        me.moving = false; me.vx = me.vz = 0;
        if (len > 0.1f) {
            float k = 8 * dt / std::max(1.0f, len) * (healing > 0 ? 0.4f : SPEED[me.stance]);
            move(me, mx * k, mz * k);
        }
        me.angle = aim;
        me.stance = std::max(0, std::min(2, stance.load()));
        tick(me, dt);
        if (jumpNow.exchange(false) && me.jump <= 0 && me.stance == 0 && healing <= 0) me.jump = JUMP_TIME;
        if (useMed.exchange(false) && healing <= 0 && meds > 0 && me.hp < 100) healing = 3;
        if (healing > 0) {
            healing -= dt;
            if (healing <= 0) { me.hp = std::min(100.0f, me.hp + 60); meds--; healing = 0; }
        }
        if (switchGun.exchange(false))
            for (int k = 1; k <= 3; k++)
                if (owned & (1 << ((weapon + k) % 3))) { weapon = (weapon + k) % 3; me.reload = 0; break; }
        const bool pick = pickUp.exchange(false);
        loot.erase(std::remove_if(loot.begin(), loot.end(), [&](const Loot& l) {
            const float d = std::hypot(l.x - me.x, l.z - me.z);
            const bool automatic = l.type >= AMMO;
            if (!(automatic ? d < 1.2f : pick && d < 2) || !take(l)) return false;
            if (!automatic) me.picking = PICK_TIME;
            return true;
        }), loot.end());

        // reload
        const bool asked = reloadNow.exchange(false);
        if (me.reload > 0) {
            me.reload -= dt;
            if (me.reload <= 0) {
                const int add = std::min(MAG[weapon] - clip[weapon], ammo[weapon]);
                clip[weapon] += add; ammo[weapon] -= add; me.reload = 0;
            }
        } else if ((asked || clip[weapon] == 0) && clip[weapon] < MAG[weapon] && ammo[weapon] > 0) me.reload = RELOAD_TIME[weapon];

        if (firing && healing <= 0 && me.reload <= 0 && me.cool <= 0 && clip[weapon] > 0) {
            me.flash = 0.1f;
            const Weapon& w = WEAPONS[weapon];
            // bahut halki aim madad: sirf daayein-bayein, oonchai khud sadhni hai
            float yaw = me.angle, best = 0.04f;
            const Ray straight = aimRay(me.x, 0, me.z, yaw, 0, me.stance);
            for (const auto& b : bots) {
                const float off = std::remainder(std::atan2(b.x - straight.x, b.z - straight.z) - me.angle, 6.2831853f);
                if (b.hp > 0 && std::fabs(off) < best) { best = std::fabs(off); yaw = me.angle + off; }
            }
            for (int i = 0; i < w.pellets; i++) {
                const float side = i - (w.pellets - 1) / 2.0f;
                bullet(me, aimRay(me.x, jumpHeight(me.jump), me.z, yaw + side * w.spread, pitch + (i % 2 ? w.spread : -w.spread) * 0.5f, me.stance), true, w.range, w.damage);
            }
            me.cool = w.cool;
            clip[weapon]--;
        }
        radius = std::max(10.0f, radius - dt * 0.6f);
        if (std::hypot(me.x, me.z) > radius) me.hp -= 7 * dt;

        for (auto& b : bots) {
            tick(b, dt);
            if (b.hp <= 0) { b.dead += dt; continue; }
            float d = std::hypot(me.x - b.x, me.z - b.z);
            bool outside = std::hypot(b.x, b.z) > radius - 2;
            b.angle = outside ? std::atan2(-b.x, -b.z) : std::atan2(me.x - b.x, me.z - b.z);
            b.moving = false; b.vx = b.vz = 0;
            if (d > 11 || outside) move(b, std::sin(b.angle) * 3.4f * dt, std::cos(b.angle) * 3.4f * dt);
            if (d < 20 && b.cool <= 0) {
                b.flash = 0.1f;
                const float pitchTo = std::atan2(1.1f - PIVOT_H[0], d) + (random01() - 0.5f) * 0.12f;
                bullet(b, aimRay(b.x, 0, b.z, std::atan2(me.x - b.x, me.z - b.z) + (random01() - 0.5f) * 0.14f, pitchTo, 0, 0), false, 30, 8);
                b.cool = 1.3f + random01();
            }
            if (std::hypot(b.x, b.z) > radius) b.hp -= 7 * dt;
        }

        for (auto& s : shots) { s.life -= dt; s.x += s.vx * dt; s.y += s.vy * dt; s.z += s.vz * dt; }
        shots.erase(std::remove_if(shots.begin(), shots.end(), [](const Shot& s) { return s.life <= 0; }), shots.end());
        bots.erase(std::remove_if(bots.begin(), bots.end(), [](const Soldier& b) { return b.dead > DEAD_TIME; }), bots.end());

        if (me.hp <= 0) state = LOST;
        else if (botsAlive() == 0) state = WON;
        publish();
    }
};
