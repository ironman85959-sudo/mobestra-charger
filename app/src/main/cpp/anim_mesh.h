// plane, parachute aur panchhi ke mesh (code se bane)
#pragma once
#include <cmath>
#include "gfx.h"

namespace gfx {

// beech (x,y,z) aur naap (w,h,d) wala rangeen dibba
inline void block(Mesh& m, float x, float y, float z, float w, float h, float d, unsigned rgb) {
    float p[8][3];
    for (int i = 0; i < 8; i++) { p[i][0] = x + (i & 1 ? w : -w) / 2; p[i][1] = y + (i & 2 ? h : -h) / 2; p[i][2] = z + (i & 4 ? d : -d) / 2; }
    const int q[6][4] = {{4, 5, 7, 6}, {1, 0, 2, 3}, {5, 1, 3, 7}, {0, 4, 6, 2}, {6, 7, 3, 2}, {0, 1, 5, 4}};
    for (const auto& f : q) m.quad(p[f[0]], p[f[1]], p[f[2]], p[f[3]], rgb);
}
inline void spot(float* p, float x, float y, float z) { p[0] = x; p[1] = y; p[2] = z; }

// parachute ki chhatri: 12 phankein, baari baari rang; neeche se bhi dikhe
inline Mesh canopy() {
    Mesh m;
    const int gores = 12, rings = 4;
    auto at = [&](int g, int r, float* p) {
        const float a = g * 6.2831853f / gores, k = static_cast<float>(r) / rings;  // 0 = chhoti, 1 = kinara
        const float puff = (g % 1 == 0 && r == rings) ? 1.0f : 1.04f;
        spot(p, std::sin(a) * 2.7f * std::sin(k * 1.45f) * puff, 1.5f * std::cos(k * 1.45f), std::cos(a) * 2.0f * std::sin(k * 1.45f) * puff);
    };
    for (int g = 0; g < gores; g++)
        for (int r = 0; r < rings; r++) {
            float a[3], b[3], c[3], d[3];
            at(g, r + 1, a); at(g + 1, r + 1, b); at(g + 1, r, c); at(g, r, d);
            const unsigned top = g % 2 ? 0xE8E2D0 : 0xE2601E, under = g % 2 ? 0xA9A496 : 0x9C4216;
            m.quad(a, b, c, d, top);
            for (float* q : {a, b, c, d}) { q[0] *= 0.975f; q[1] -= 0.06f; q[2] *= 0.975f; }  // andar ki parat thoda neeche, warna jhilmil
            m.quad(d, c, b, a, under);
        }
    // rassiyan: kinare se kandhon tak
    for (int g = 0; g < gores; g += 1) {
        float rim[3];
        at(g, rings, rim);
        const float hook[3] = {rim[0] > 0 ? 0.22f : -0.22f, -2.6f, 0};
        const float a[3] = {rim[0] - 0.012f, rim[1], rim[2]}, b[3] = {rim[0] + 0.012f, rim[1], rim[2]};
        const float c[3] = {hook[0] + 0.012f, hook[1], hook[2]}, d[3] = {hook[0] - 0.012f, hook[1], hook[2]};
        m.quad(a, b, c, d, 0x202225);
        m.quad(d, c, b, a, 0x202225);
    }
    return m;
}

// gol dhad wala cargo plane; naak +z ki taraf
inline Mesh airplane() {
    Mesh m;
    const int sides = 12;
    const float body[][3] = {{-8.5f, 0.15f, 1.0f}, {-6.0f, 0.65f, 0.55f}, {-3.0f, 1.35f, 0.05f}, {3.5f, 1.4f, 0}, {5.6f, 1.1f, -0.05f}, {6.9f, 0.6f, -0.2f}, {7.4f, 0.05f, -0.25f}};  // z, radius, uthaan
    for (int s = 0; s + 1 < 7; s++)
        for (int i = 0; i < sides; i++) {
            auto at = [&](int k, int j, float* p) {
                const float a = j * 6.2831853f / sides;
                spot(p, std::sin(a) * body[k][1], body[k][2] + std::cos(a) * body[k][1], body[k][0]);
            };
            float a[3], b[3], c[3], d[3];
            at(s, i, a); at(s, i + 1, b); at(s + 1, i + 1, c); at(s + 1, i, d);
            const unsigned color = s == 4 && (i < 3 || i >= sides - 3) ? 0x1C2A3A : (i >= 4 && i < 8) ? 0x9AA0A8 : s == 3 && (i == 3 || i == 8) ? 0xC0392B : 0xC9CED4;
            m.quad(d, c, b, a, color);
        }
    // patla pankh: upar aur neeche
    auto plate = [&](const float* a, const float* b, const float* c, const float* d, unsigned rgb) { m.quad(a, b, c, d, rgb); m.quad(d, c, b, a, rgb); };
    for (float side : {-1.0f, 1.0f}) {
        const float w1[3] = {side * 1.0f, 1.15f, 1.9f}, w2[3] = {side * 10.5f, 1.55f, 0.9f}, w3[3] = {side * 10.5f, 1.55f, -0.3f}, w4[3] = {side * 1.0f, 1.15f, -0.9f};
        plate(w1, w2, w3, w4, 0x7C848E);
        const float t1[3] = {side * 0.3f, 0.9f, -6.2f}, t2[3] = {side * 4.0f, 1.05f, -7.4f}, t3[3] = {side * 4.0f, 1.05f, -8.2f}, t4[3] = {side * 0.3f, 0.9f, -8.0f};
        plate(t1, t2, t3, t4, 0x7C848E);
        block(m, side * 4.2f, 0.95f, 1.5f, 0.85f, 0.85f, 2.6f, 0x545A63);  // engine
    }
    const float f1[3] = {0, 1.0f, -5.6f}, f2[3] = {0, 3.9f, -8.0f}, f3[3] = {0, 3.9f, -8.9f}, f4[3] = {0, 0.9f, -8.4f};
    plate(f1, f2, f3, f4, 0xB03A2E);
    return m;
}
inline Mesh propeller() {
    Mesh m;
    block(m, 0, 0, 0, 0.16f, 3.0f, 0.08f, 0x17181B);
    block(m, 0, 0, 0, 3.0f, 0.16f, 0.08f, 0x17181B);
    block(m, 0, 0, 0.1f, 0.36f, 0.36f, 0.3f, 0xB03A2E);
    return m;
}
// panchhi ka ek pankh (+x ki taraf); doosra ulta karke lagta hai
inline Mesh wing() {
    Mesh m;
    const float a[3] = {0, 0, 0.14f}, b[3] = {0.62f, 0, -0.02f}, c[3] = {0, 0, -0.14f};
    m.triangle(a, b, c, 0x1E1E22);
    m.triangle(c, b, a, 0x1E1E22);
    return m;
}

}  // namespace gfx
