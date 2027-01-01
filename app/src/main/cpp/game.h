// Practice mode ka poora logic. Android se azad, taaki computer par test ho sake.
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <random>
#include <vector>
#include "world.h"
#include "vehicle.h"

struct Soldier {
    float x, z, hp, angle = 0, cool = 1; bool moving = false; float vx = 0, vz = 0; int skin = 0, stance = 0; float flash = 0;
    float jump = 0, reload = 0, picking = 0, dead = 0;
};
struct Shot { float x, y, z, vx, vy, vz; bool mine; float life; };
struct Hit { float x, z, damage; bool kill, head; };
const float PRACTICE_MAP = 105, SPEED[3] = {1, 0.55f, 0.25f}, TRACER = 90;

enum State { START = 0, PLAYING = 1, WON = 2, LOST = 3 };

struct Game {
    // UI thread likhta hai, GL thread padhta hai
    std::atomic<float> moveX{0}, moveZ{0}, aim{0}, pitch{-0.04f};
    std::atomic<bool> firing{false}, restart{false}, useMed{false}, pickUp{false}, jumpNow{false}, reloadNow{false};
    std::atomic<int> skin{0}, stance{0}, wantSlot{-1};
    std::atomic<int> slotsShown{0}, curShown{2}, nearShown{-1};
    std::atomic<int> medsShown{1}, healShown{0}, reserveShown{24}, reloadShown{0};
    std::atomic<float> myX{0}, myZ{0};
    // GL thread likhta hai, HUD padhta hai
    std::atomic<int> state{START}, hpShown{100}, radiusShown{105}, botsShown{0}, weaponShown{0}, ammoShown{12};

    Soldier me{0, 0, 100};
    Arsenal bag;
    std::vector<Soldier> bots;
    std::vector<Shot> shots;
    std::vector<Spot> houses{{-18, 12}, {18, 12}, {-88, 0}, {88, 0}, {0, -88}};
    std::vector<Rect> crates, solids;
    std::vector<Loot> loot;
    float radius = 105, healing = 0;
    int meds = 1;
    std::vector<Prop> props;
    std::vector<Area> areas{{BAZAAR, 0, 0}, {FOREST, 0, 72}};
    std::vector<Hit> hits;  // GL thread banata aur padhta hai
    std::minstd_rand rng{std::random_device{}()};

    Game() {
        for (const auto& h : houses) addHouse(solids, h);
        for (int i = 0; i < 26; i++) {
            float a = i * 2.4f, r = 8.0f + (i * 7) % 46, s = 1.5f + i % 3 * 0.6f;
            float x = std::cos(a) * r, z = std::sin(a) * r;
            bool clash = false;
            for (const auto& h : houses) clash |= std::fabs(x - h.x) < 11.5f && std::fabs(z - h.z) < 8.5f;
            if (!clash && !inCity(x, z)) crates.push_back({x, z, s, s, std::min(s, 1.4f)});
        }
        solids.insert(solids.end(), crates.begin(), crates.end());
        addCity(solids);
        scatter();
        fillLoot();
    }

    // ped-paudhe aur patthar; har ilaake ka apna roop
    void scatter() {
        std::minstd_rand fixed(7);
        std::uniform_real_distribution<float> u(0, 1);
        auto place = [&](int type, float x, float z, float s) {
            if (std::hypot(x, z) > PRACTICE_MAP - 2 || inWall(x, z, 1.0f)) return;
            if (inCity(x, z) && !cityClear(x, z, PROP_SOLID[type] * s)) return;
            for (const auto& h : houses)
                if (std::fabs(x - h.x) < HOUSE_W + 1.5f && std::fabs(z - h.z) < HOUSE_D + 1.5f) return;
            props.push_back({type, x, z, s});
            addProp(solids, props.back());
        };
        const int park[] = {TREE_A, GRASS, FLOWER, BUSH, GRASS}, jungle[] = {TREE_A, PINE, TREE_B, BUSH, GRASS, TREE_A, PINE};
        for (int i = 0; i < 160; i++) place(park[i % 5], u(fixed) * 62 - 31, 39 + u(fixed) * 10, 0.8f + u(fixed) * 0.4f);
        for (int i = 0; i < 300; i++) place(jungle[i % 7], u(fixed) * 150 - 75, 60 + u(fixed) * 26, 0.8f + u(fixed) * 0.4f);
        for (int i = 0; i < 260; i++) {  // city ke bahar
            const float t = u(fixed) * 6.283f, r = 80 + u(fixed) * 24, x = std::cos(t) * r, z = std::sin(t) * r;
            if (!inCity(x, z)) place(i % 3 == 0 ? ROCK_BIG : i % 3 == 1 ? PINE : TREE_A, x, z, 0.8f + u(fixed) * 0.5f);
        }
    }

    void fillLoot() {
        loot.clear();
        int n = 0;
        for (const auto& h : houses)
            for (const auto& l : HOUSE_LOOT) { loot.push_back({n % LOOT_TYPES, h.x + l.x, h.z + l.z}); n++; }
        for (const auto& l : CITY_LOOT) { loot.push_back({n % LOOT_TYPES, l.x, l.z}); n++; }
    }

    float random01() { return std::uniform_real_distribution<float>(0, 1)(rng); }

    bool inWall(float x, float z, float pad) const {
        for (const auto& w : solids)
            if (std::fabs(x - w.x) < w.w / 2 + pad && std::fabs(z - w.z) < w.d / 2 + pad) return true;
        return false;
    }

    int botsAlive() const { return static_cast<int>(std::count_if(bots.begin(), bots.end(), [](const Soldier& b) { return b.hp > 0; })); }

    std::vector<Vehicle> cars;
    int driving = -1;

    // PICK se baitho / utro; baithe ho to joystick = gaadi
    void vehicles(float dt) {
        if (pickUp.exchange(false)) {
            if (driving >= 0) {
                Vehicle& v = cars[driving];
                for (float side : {2.0f, -2.0f, 3.5f, -3.5f}) {
                    const float x = v.x + std::cos(v.heading) * side, z = v.z - std::sin(v.heading) * side;
                    if (!inWall(x, z, 0.4f)) { me.x = x; me.z = z; driving = -1; v.speed = 0; stance = 0; break; }
                }
            } else {
                int found = -1;
                for (size_t i = 0; i < cars.size(); i++)
                    if (cars[i].hp > 0 && std::hypot(cars[i].x - me.x, cars[i].z - me.z) < 3) found = static_cast<int>(i);
                if (found >= 0) { driving = found; stance = 0; healing = 0; me.reload = 0; }
                else pickUp = true;  // gaadi paas nahi, loot uthao
            }
        }
        if (driving < 0) return;
        Vehicle& v = cars[driving];
        // joystick duniya ki disha me aata hai; camera ke hisaab se wapas throttle / steer banao
        const float yaw = aim, wx = moveX, wz = moveZ, before = v.hp;
        v.drive(dt, std::sin(yaw) * wx + std::cos(yaw) * wz, -std::cos(yaw) * wx + std::sin(yaw) * wz, firing, stance == 1,
                [&](float x, float z) {
                    for (const auto& o : cars)
                        if (&o != &v && std::hypot(x - o.x, z - o.z) < 1.8f) return true;
                    return std::hypot(x, z) > PRACTICE_MAP || inWall(x, z, 0.9f);
                });
        me.x = v.x; me.z = v.z;
        if (v.hp <= 0 && before > 0) { me.hp -= 40; v.speed = 0; }  // dhamaka
    }

    // ---------- race map: andaakaar track, city se alag ----------
    std::atomic<bool> raceMode{false};
    float lapTurn = 0, lastAngle = 0;
    static bool offTrack(float x, float z) {
        const float out = x * x / (92.0f * 92) + z * z / (58.0f * 58), in = x * x / (66.0f * 66) + z * z / (32.0f * 32);
        return out > 1 || in < 1;
    }
    void raceStart() {
        cars = {{79, 0, 0, 4}, {84, 5, 0, 4}, {74, 5, 0, 4}, {84, -6, 0, 4}};
        driving = 0; lapTurn = 0; lastAngle = 0; me = {79, 0, 100};
        bots.clear(); loot.clear(); shots.clear(); hits.clear();
    }
    void race(float dt) {
        const float yaw = aim, wx = moveX, wz = moveZ;
        for (size_t i = 0; i < cars.size(); i++) {
            Vehicle& v = cars[i];
            float gas = std::sin(yaw) * wx + std::cos(yaw) * wz, steer = -std::cos(yaw) * wx + std::sin(yaw) * wz;
            bool boost = firing, hand = stance == 1;
            if (i > 0) {  // saamne wale: track ke beech ka peecha karte hain
                const float lane = i == 2 ? -5.0f : 5.0f, t = std::atan2(v.z / 45, v.x / 79) + 0.18f;
                const float want = std::atan2((79 + lane) * std::cos(t) - v.x, (45 + lane) * std::sin(t) - v.z);
                steer = std::max(-1.0f, std::min(1.0f, -std::remainder(want - v.heading, 6.2831853f) * 2.5f));
                gas = 0.62f + i * 0.07f; boost = false; hand = false; v.fuel = 100;
            }
            v.drive(dt, gas, steer, boost, hand, [&](float x, float z) {
                for (const auto& o : cars)
                    if (&o != &v && std::hypot(x - o.x, z - o.z) < 1.7f) return true;
                return offTrack(x, z);
            });
        }
        me.x = cars[0].x; me.z = cars[0].z; me.hp = std::max(1.0f, cars[0].hp);
        const float angle = std::atan2(me.z / 45, me.x / 79);
        lapTurn += std::remainder(angle - lastAngle, 6.2831853f); lastAngle = angle;
        pickUp = false; useMed = false; jumpNow = false; reloadNow = false;
        if (lapTurn >= 3 * 6.2831853f) state = WON;
        publish();
        radiusShown = 999; botsShown = std::min(3, 1 + static_cast<int>(std::max(0.0f, lapTurn) / 6.2831853f));  // lap
    }

    void reset() {
        cars = {{3, -7, 3.14159f, 4}, {3, 8, 0, 1}, {-3, -20, 0, 2}, {-9, 3, 1.5708f, 3}, {11, -3, -1.5708f, 0}, {-18, -3, 1.5708f, 2}};
        driving = -1;
        me = {0, 0, 100};
        bag = Arsenal{};
        wantSlot = -1;
        shots.clear();
        bots.clear();
        fillLoot();
        radius = 105; meds = 1; healing = 0; stance = 0; hits.clear();
        for (int i = 0; i < 9; i++) {
            float a = i / 9.0f * 6.283f;
            while (inWall(std::cos(a) * 30, std::sin(a) * 30, 0.5f)) a += 0.05f;
            bots.push_back({std::cos(a) * 30, std::sin(a) * 30, 100, 0, 1 + random01()});
            bots.back().skin = 1 + i % 4;
        }
    }

    void move(Soldier& u, float dx, float dz) {
        float x = u.x, z = u.z;
        for (const auto& v : cars) {  // khadi gaadi ke aar-paar mat jao
            const float now = std::hypot(u.x - v.x, u.z - v.z), next = std::hypot(u.x + dx - v.x, u.z + dz - v.z);
            if (next < 1.5f && next < now) { u.moving = false; return; }
        }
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
        if (len > 0.5f && !(mine && bag.weapon() == G_KNIFE))
            shots.push_back({u.x, fromY, u.z, dx / len * TRACER, dy / len * TRACER, dz / len * TRACER, mine, len * open / TRACER});
    }

    // loot uthao; true = zameen se hata do. drops = jo haath se chhoota
    bool take(const Loot& l, std::vector<int>& drops) {
        if (l.type == HEALTH) {
            if (meds >= 3) return false;
            meds++;
            return true;
        }
        const int before = bag.cur, held = bag.weapon();
        if (!bag.take(l.type, drops)) return false;
        if (bag.cur != before || bag.weapon() != held) me.reload = 0;
        return true;
    }

    // uthane layak sabse paas ki bandook
    int nearestGun() const {
        int found = -1;
        float best = 2;
        for (const auto& l : loot) {
            const float d = std::hypot(l.x - me.x, l.z - me.z);
            if (lootGun(l.type) >= 0 && d < best) { best = d; found = l.type; }
        }
        return found;
    }

    void publish() {
        hpShown = std::max(0, static_cast<int>(std::ceil(me.hp)));
        radiusShown = static_cast<int>(radius);
        botsShown = botsAlive();
        weaponShown = bag.weapon();
        ammoShown = bag.clip[bag.cur];
        reserveShown = bag.reserve();
        reloadShown = me.reload > 0 ? static_cast<int>((1 - me.reload / RELOAD_TIME[bag.weapon()]) * 99) + 1 : 0;
        slotsShown = bag.packed();
        curShown = bag.cur;
        nearShown = nearestGun();
        medsShown = meds;
        healShown = healing > 0 ? static_cast<int>((1 - healing / 3) * 100) + 1 : 0;
        myX = me.x; myZ = me.z;
        if (driving >= 0) {  // bandook wale dibbe me: fuel % aur raftaar km/h
            ammoShown = static_cast<int>(cars[driving].fuel);
            reserveShown = static_cast<int>(std::fabs(cars[driving].speed) * 3.6f);
        }
    }

    static void tick(Soldier& u, float dt) {
        u.cool -= dt;
        u.flash = std::max(0.0f, u.flash - dt);
        u.jump = std::max(0.0f, u.jump - dt);
        u.picking = std::max(0.0f, u.picking - dt);
    }

    float drop = 0;  // parachute: zameen tak bache second

    void update(float dt) {
        if (restart.exchange(false)) { reset(); if (raceMode) raceStart(); drop = raceMode ? 0.0f : 6.0f; state = PLAYING; publish(); }
        if (state != PLAYING) return;
        if (raceMode) { race(dt); return; }
        if (drop > 0) { drop -= dt; me.angle = aim; publish(); return; }  // utarte waqt sab ruke rehte hain

        vehicles(dt);
        float mx = moveX, mz = moveZ, len = std::hypot(mx, mz);
        me.moving = false; me.vx = me.vz = 0;
        if (len > 0.1f && driving < 0) {
            float k = 8 * dt / std::max(1.0f, len) * (healing > 0 ? 0.4f : SPEED[me.stance]);
            move(me, mx * k, mz * k);
        }
        me.angle = aim;
        me.stance = driving >= 0 ? 0 : std::max(0, std::min(2, stance.load()));
        tick(me, dt);
        if (jumpNow.exchange(false) && me.jump <= 0 && me.stance == 0 && healing <= 0) me.jump = JUMP_TIME;
        if (useMed.exchange(false) && healing <= 0 && meds > 0 && me.hp < 100) healing = 3;
        if (healing > 0) {
            healing -= dt;
            if (healing <= 0) { me.hp = std::min(100.0f, me.hp + 60); meds--; healing = 0; }
        }
        if (bag.select(wantSlot.exchange(-1))) { me.reload = 0; me.cool = 0.35f; }
        bool pick = pickUp.exchange(false);
        const int wanted = pick ? nearestGun() : -1;
        std::vector<Loot> dropped;
        std::vector<int> drops;
        loot.erase(std::remove_if(loot.begin(), loot.end(), [&](const Loot& l) {
            const float d = std::hypot(l.x - me.x, l.z - me.z);
            const bool automatic = lootGun(l.type) < 0;
            if (!(automatic ? d < 1.2f : pick && d < 2 && l.type == wanted)) return false;
            drops.clear();
            if (!take(l, drops)) return false;
            for (int type : drops) dropped.push_back({type, me.x, me.z});
            if (!automatic) { pick = false; me.picking = PICK_TIME; }
            return true;
        }), loot.end());
        // chhoota saaman thoda hatkar girao, warna turant wapas uth jaaye
        for (auto& l : dropped) { l.x += std::sin(me.angle) * 1.5f; l.z += std::cos(me.angle) * 1.5f; loot.push_back(l); }

        // reload
        const bool asked = reloadNow.exchange(false);
        const int gun = bag.weapon(), slot = bag.cur, kind = AMMO_KIND[gun];
        const bool blade = gun == G_KNIFE;
        if (me.reload > 0) {
            me.reload -= dt;
            if (me.reload <= 0) {
                const int add = std::min(MAG[gun] - bag.clip[slot], bag.ammo[kind]);
                bag.clip[slot] += add; bag.ammo[kind] -= add; me.reload = 0;
            }
        } else if (!blade && (asked || bag.clip[slot] == 0) && bag.clip[slot] < MAG[gun] && bag.ammo[kind] > 0) me.reload = RELOAD_TIME[gun];

        if (driving < 0 && firing && healing <= 0 && me.reload <= 0 && me.cool <= 0 && (blade || bag.clip[slot] > 0)) {
            me.flash = 0.1f;
            const Weapon& w = WEAPONS[gun];
            // bahut halki aim madad: sirf daayein-bayein, oonchai khud sadhni hai
            float yaw = me.angle, best = blade ? 0.6f : 0.04f;
            const Ray straight = aimRay(me.x, 0, me.z, yaw, 0, me.stance, blade ? 0 : SIDE);
            for (const auto& b : bots) {
                const float off = std::remainder(std::atan2(b.x - straight.x, b.z - straight.z) - me.angle, 6.2831853f);
                if (b.hp > 0 && std::fabs(off) < best) { best = std::fabs(off); yaw = me.angle + off; }
            }
            for (int i = 0; i < w.pellets; i++) {
                const float side = i - (w.pellets - 1) / 2.0f;
                bullet(me, aimRay(me.x, jumpHeight(me.jump), me.z, yaw + side * w.spread, (blade ? -0.2f : pitch.load()) + (i % 2 ? w.spread : -w.spread) * 0.5f, me.stance, blade ? 0 : SIDE), true, w.range, w.damage);
            }
            me.cool = w.cool;
            if (!blade) bag.clip[slot]--;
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
            if (d > 11 || outside) {
                float tx = me.x, tz = me.z;
                bridgeWaypoint(b.x, b.z, tx, tz);
                const float go = outside ? b.angle : std::atan2(tx - b.x, tz - b.z);
                move(b, std::sin(go) * 3.4f * dt, std::cos(go) * 3.4f * dt);
            }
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
