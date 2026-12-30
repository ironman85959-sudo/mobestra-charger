// Server ka binary snapshot padhna aur beech ki position nikalna (smooth chaal).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

struct NetUnit { int id; float x, z, angle; };
struct NetShot { float x, z; bool mine; };

struct Snapshot {
    float radius = 150;
    int alive = 0, hp = 100, me = 0;
    std::vector<NetUnit> units;
    std::vector<NetShot> shots;
};

inline bool parseSnapshot(const uint8_t* d, size_t n, Snapshot& out) {
    size_t o = 0;
    auto u8 = [&]() -> int { return d[o++]; };
    auto u16 = [&]() -> int { int v = d[o] | (d[o + 1] << 8); o += 2; return v; };
    auto i16 = [&]() -> int { return static_cast<int16_t>(u16()); };
    if (n < 8 || u8() != 1) return false;
    Snapshot s;
    s.radius = u16() / 100.0f;
    s.alive = u8(); s.hp = u8(); s.me = u8();
    int units = u8();
    if (o + units * 6 + 1 > n) return false;
    for (int i = 0; i < units; i++) {
        NetUnit u;
        u.id = u8(); u.x = i16() / 100.0f; u.z = i16() / 100.0f;
        u.angle = u8() * 6.2831853f / 256;
        s.units.push_back(u);
    }
    int shots = u8();
    if (o + shots * 5 > n) return false;
    for (int i = 0; i < shots; i++) {
        NetShot k;
        k.x = i16() / 100.0f; k.z = i16() / 100.0f; k.mine = u8() != 0;
        s.shots.push_back(k);
    }
    out = std::move(s);
    return true;
}

// pichle aur naye snapshot ke beech (t: 0 se 1)
inline NetUnit between(const Snapshot& prev, const NetUnit& now, float t) {
    for (const auto& p : prev.units)
        if (p.id == now.id)
            return {now.id, p.x + (now.x - p.x) * t, p.z + (now.z - p.z) * t, now.angle};
    return now;
}
