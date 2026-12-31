// Server ka binary snapshot padhna aur beech ki position nikalna (smooth chaal).
#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>
#include "world.h"

struct NetUnit { int id; float x, z, angle; int weapon; bool mate, moving; int skin; bool flash; int stance; float y; int action; float progress; };
struct NetShot { float x, y, z; bool mine; float angle; };

struct Snapshot {
    float radius = 150;
    int alive = 0, hp = 100, me = 0, weapon = 0, ammo = 12, reserve = 36, cur = 2, slots = 0, meds = 1, heal = 0;
    float myX = 0, myZ = 0;
    std::vector<NetUnit> units;
    std::vector<NetShot> shots;
    std::vector<Loot> loot;
};

inline bool parseSnapshot(const uint8_t* d, size_t n, Snapshot& out) {
    size_t o = 0;
    auto u8 = [&]() -> int { return d[o++]; };
    auto u16 = [&]() -> int { int v = d[o] | (d[o + 1] << 8); o += 2; return v; };
    auto i16 = [&]() -> int { return static_cast<int16_t>(u16()); };
    if (n < 17 || u8() != 7) return false;
    Snapshot s;
    s.radius = u16() / 100.0f;
    s.alive = u8(); s.hp = u8(); s.me = u8(); s.weapon = u8(); s.ammo = u8(); s.reserve = u8(); s.cur = u8(); for (int i = 0; i < 4; i++) s.slots |= u8() << (8 * i); s.meds = u8(); s.heal = u8();
    auto count = [&](size_t each) -> int {
        if (o >= n) return -1;
        int c = u8();
        return o + c * each <= n ? c : -1;
    };
    int units = count(10);
    if (units < 0) return false;
    for (int i = 0; i < units; i++) {
        NetUnit u;
        u.id = u8(); u.x = i16() / 100.0f; u.z = i16() / 100.0f;
        u.angle = u8() * 6.2831853f / 256;
        int f = u8();
        u.mate = f & 4; u.moving = f & 8; u.skin = (f >> 4) & 7; u.flash = f & 128;
        const int pose = u8(); u.stance = pose & 3; u.weapon = pose >> 2;
        u.y = u8() / 100.0f;
        const int a = u8();
        u.action = a & 7; u.progress = (a >> 3) / 31.0f;
        if (u.id == s.me) { s.myX = u.x; s.myZ = u.z; }
        s.units.push_back(u);
    }
    int shots = count(6);
    if (shots < 0) return false;
    for (int i = 0; i < shots; i++) {
        NetShot k;
        k.x = i16() / 100.0f; k.z = i16() / 100.0f; k.y = u8() / 20.0f; const int m = u8();
        k.mine = m & 1; k.angle = (m >> 1) * 6.2831853f / 128;
        s.shots.push_back(k);
    }
    int items = count(5);
    if (items < 0) return false;
    for (int i = 0; i < items; i++) {
        Loot l;
        l.type = u8(); l.x = i16() / 100.0f; l.z = i16() / 100.0f;
        s.loot.push_back(l);
    }
    out = std::move(s);
    return true;
}

// pichle aur naye snapshot ke beech (t: 0 se 1)
inline NetUnit between(const Snapshot& prev, const NetUnit& now, float t) {
    for (const auto& p : prev.units)
        if (p.id == now.id) {
            NetUnit r = now;
            r.x = p.x + (now.x - p.x) * t;
            r.z = p.z + (now.z - p.z) * t;
            r.y = p.y + (now.y - p.y) * t;
            return r;
        }
    return now;
}
