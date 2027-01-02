// ULTRA / MAX ke liye zyada triangle wale model: har tikon ke 4, naye bindu gol satah par (Phong tessellation).
// download nahi hota; zaroorat par phone me hi banta hai. do paas wale tikon ka kinaara ek jaisa hi mudta hai,
// isliye satah me daraar nahi aati.
#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <vector>

namespace gfx {

inline std::vector<uint8_t> refine(const std::vector<uint8_t>& in) {
    const size_t stride = 24, count = in.size() / stride / 3 * 3;
    struct Vert { float p[3], n[3], uv[2], c[4]; };
    std::vector<Vert> v(count);
    for (size_t i = 0; i < count; i++) {
        const uint8_t* s = &in[i * stride];
        std::memcpy(v[i].p, s, 12);
        for (int k = 0; k < 4; k++) v[i].c[k] = s[12 + k];
        for (int k = 0; k < 3; k++) v[i].n[k] = static_cast<int8_t>(s[16 + k]) / 127.0f;
        uint16_t uv[2];
        std::memcpy(uv, s + 20, 4);
        v[i].uv[0] = uv[0]; v[i].uv[1] = uv[1];
    }
    auto unit = [](float* n) {
        const float l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        if (l > 0) for (int k = 0; k < 3; k++) n[k] /= l;
    };
    auto key = [&](size_t i) { return std::array<int, 3>{static_cast<int>(std::lround(v[i].p[0] * 2000)), static_cast<int>(std::lround(v[i].p[1] * 2000)), static_cast<int>(std::lround(v[i].p[2] * 2000))}; };
    std::map<std::array<int, 3>, std::vector<size_t>> same;  // ek hi jagah wale kone
    for (size_t i = 0; i < count; i++) same[key(i)].push_back(i);
    std::vector<std::array<float, 3>> shape(count), shade(count);
    for (const auto& group : same) {
        float all[3] = {0, 0, 0};
        for (size_t i : group.second) for (int k = 0; k < 3; k++) all[k] += v[i].n[k];
        unit(all);
        for (size_t i : group.second) {
            float soft[3] = {0, 0, 0};
            for (size_t j : group.second)
                if (v[i].n[0] * v[j].n[0] + v[i].n[1] * v[j].n[1] + v[i].n[2] * v[j].n[2] > 0.35f)  // tez kinaara tez hi rahe
                    for (int k = 0; k < 3; k++) soft[k] += v[j].n[k];
            unit(soft);
            shape[i] = {all[0], all[1], all[2]};
            shade[i] = {soft[0], soft[1], soft[2]};
        }
    }
    auto middle = [&](size_t a, size_t b) {
        Vert m{};
        float q[3], da = 0, db = 0;
        for (int k = 0; k < 3; k++) q[k] = (v[a].p[k] + v[b].p[k]) / 2;
        for (int k = 0; k < 3; k++) { da += (q[k] - v[a].p[k]) * shape[a][k]; db += (q[k] - v[b].p[k]) * shape[b][k]; }
        for (int k = 0; k < 3; k++) {
            const float curved = ((q[k] - da * shape[a][k]) + (q[k] - db * shape[b][k])) / 2;
            m.p[k] = q[k] + (curved - q[k]) * 0.6f;
            m.n[k] = shade[a][k] + shade[b][k];
        }
        unit(m.n);
        m.uv[0] = (v[a].uv[0] + v[b].uv[0]) / 2; m.uv[1] = (v[a].uv[1] + v[b].uv[1]) / 2;
        for (int k = 0; k < 4; k++) m.c[k] = (v[a].c[k] + v[b].c[k]) / 2;
        return m;
    };
    std::vector<uint8_t> out(count * 4 * stride, 0);
    uint8_t* d = out.data();
    auto put = [&](const Vert& x) {
        std::memcpy(d, x.p, 12);
        for (int k = 0; k < 4; k++) d[12 + k] = static_cast<uint8_t>(x.c[k] + 0.5f);
        for (int k = 0; k < 3; k++) d[16 + k] = static_cast<uint8_t>(static_cast<int8_t>(std::lround(x.n[k] * 127)));
        const uint16_t uv[2] = {static_cast<uint16_t>(x.uv[0] + 0.5f), static_cast<uint16_t>(x.uv[1] + 0.5f)};
        std::memcpy(d + 20, uv, 4);
        d += stride;
    };
    for (size_t t = 0; t < count; t += 3) {
        Vert c[3] = {v[t], v[t + 1], v[t + 2]};
        for (int i = 0; i < 3; i++) for (int k = 0; k < 3; k++) c[i].n[k] = shade[t + i][k];
        const Vert ab = middle(t, t + 1), bc = middle(t + 1, t + 2), ca = middle(t + 2, t);
        const Vert* order[12] = {&c[0], &ab, &ca, &ab, &c[1], &bc, &ca, &bc, &c[2], &ab, &bc, &ca};
        for (const Vert* x : order) put(*x);
    }
    return out;
}

}  // namespace gfx
