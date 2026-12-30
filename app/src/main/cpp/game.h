// Game ka poora logic. Android se azad, taaki computer par test ho sake.
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <random>
#include <vector>

struct Soldier { float x, z, hp, angle = 0, cool = 1; };
struct Shot { float x, z, vx, vz; bool mine; float life = 1.1f; };
struct Wall { float x, z, size; };

enum State { START = 0, PLAYING = 1, WON = 2, LOST = 3 };

struct Game {
    // UI thread likhta hai, GL thread padhta hai
    std::atomic<float> moveX{0}, moveZ{0};
    std::atomic<float> aim{0};  // camera kis taraf dekh raha hai
    std::atomic<bool> firing{false}, restart{false};
    // GL thread likhta hai, HUD padhta hai
    std::atomic<int> state{START}, hpShown{100}, radiusShown{55}, botsShown{0};

    Soldier me{0, 0, 100};
    std::vector<Soldier> bots;
    std::vector<Shot> shots;
    std::vector<Wall> walls;
    float radius = 55;
    std::minstd_rand rng{std::random_device{}()};

    Game() {
        for (int i = 0; i < 26; i++) {
            float a = i * 2.4f, r = 8.0f + (i * 7) % 46;
            walls.push_back({std::cos(a) * r, std::sin(a) * r, 2.0f + i % 3});
        }
    }

    float random01() { return std::uniform_real_distribution<float>(0, 1)(rng); }

    bool inWall(float x, float z, float pad) const {
        for (const auto& w : walls)
            if (std::fabs(x - w.x) < w.size / 2 + pad && std::fabs(z - w.z) < w.size / 2 + pad) return true;
        return false;
    }

    void reset() {
        me = {0, 0, 100};
        shots.clear();
        bots.clear();
        radius = 55;
        for (int i = 0; i < 9; i++) {
            float a = i / 9.0f * 6.283f;
            // bot deewar ke andar na paida ho
            while (inWall(std::cos(a) * 30, std::sin(a) * 30, 0.5f)) a += 0.05f;
            bots.push_back({std::cos(a) * 30, std::sin(a) * 30, 60, 0, 1 + random01()});
        }
    }

    void move(Soldier& u, float dx, float dz) {
        if (std::hypot(u.x + dx, u.z) < 59 && !inWall(u.x + dx, u.z, 0.4f)) u.x += dx;
        if (std::hypot(u.x, u.z + dz) < 59 && !inWall(u.x, u.z + dz, 0.4f)) u.z += dz;
    }

    void shoot(const Soldier& u, float angle, bool mine) {
        float s = std::sin(angle), c = std::cos(angle);
        shots.push_back({u.x + s, u.z + c, s * 38, c * 38, mine});
    }

    void publish() {
        hpShown = std::max(0, static_cast<int>(me.hp));
        radiusShown = static_cast<int>(radius);
        botsShown = static_cast<int>(bots.size());
    }

    void update(float dt) {
        if (restart.exchange(false)) { reset(); state = PLAYING; publish(); }
        if (state != PLAYING) return;

        float mx = moveX, mz = moveZ, len = std::hypot(mx, mz);
        if (len > 0.1f) {
            float k = 8 * dt / std::max(1.0f, len);
            move(me, mx * k, mz * k);
        }
        me.angle = aim;
        me.cool -= dt;
        if (firing && me.cool <= 0) {
            // halki aim madad: sirf crosshair ke paas wale dushman par
            float shotAngle = me.angle, best = 28;
            for (const auto& b : bots) {
                float d = std::hypot(b.x - me.x, b.z - me.z);
                float to = std::atan2(b.x - me.x, b.z - me.z);
                if (d < best && std::fabs(std::remainder(to - me.angle, 6.2831853f)) < 0.15f) { best = d; shotAngle = to; }
            }
            shoot(me, shotAngle, true);
            me.cool = 0.25f;
        }
        radius = std::max(8.0f, radius - dt * 0.7f);
        if (std::hypot(me.x, me.z) > radius) me.hp -= 7 * dt;

        for (auto& b : bots) {
            float d = std::hypot(me.x - b.x, me.z - b.z);
            bool outside = std::hypot(b.x, b.z) > radius - 2;
            b.angle = outside ? std::atan2(-b.x, -b.z) : std::atan2(me.x - b.x, me.z - b.z);
            if (d > 11 || outside) move(b, std::sin(b.angle) * 3.4f * dt, std::cos(b.angle) * 3.4f * dt);
            b.cool -= dt;
            if (d < 20 && b.cool <= 0) {
                shoot(b, std::atan2(me.x - b.x, me.z - b.z) + (random01() - 0.5f) * 0.18f, false);
                b.cool = 1.3f + random01();
            }
            if (std::hypot(b.x, b.z) > radius) b.hp -= 7 * dt;
        }

        for (auto& s : shots) {
            s.life -= dt;
            s.x += s.vx * dt;
            s.z += s.vz * dt;
            bool hit = inWall(s.x, s.z, 0);
            if (!hit && s.mine)
                for (auto& b : bots)
                    if (std::hypot(s.x - b.x, s.z - b.z) < 0.8f) { b.hp -= 20; hit = true; break; }
            if (!hit && !s.mine && std::hypot(s.x - me.x, s.z - me.z) < 0.7f) { me.hp -= 8; hit = true; }
            if (hit) s.life = 0;
        }
        shots.erase(std::remove_if(shots.begin(), shots.end(), [](const Shot& s) { return s.life <= 0; }), shots.end());
        bots.erase(std::remove_if(bots.begin(), bots.end(), [](const Soldier& b) { return b.hp <= 0; }), bots.end());

        if (me.hp <= 0) state = LOST;
        else if (bots.empty()) state = WON;
        publish();
    }
};
