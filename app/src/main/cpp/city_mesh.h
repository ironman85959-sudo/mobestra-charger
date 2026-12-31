// shehar ki imaratein aur saamaan: photo wale atlas (city.webp) par chadhe halke mesh.
// detail photo me hai, isliye tikon bahut kam lagte hain.
#pragma once
#include <algorithm>
#include "city_atlas.h"
#include "gfx.h"

namespace gfx {

// ek chaukor: a neeche-baayen, b neeche-daayen, c upar-daayen, d upar-baayen (bahar se dekhne par)
inline void photo(Mesh& m, const float* a, const float* b, const float* c, const float* d, const Cut& t,
                  float s0 = 0, float s1 = 1, float t0 = 0, float t1 = 1, unsigned rgb = 0xFFFFFF) {
    const size_t from = m.bytes.size();
    m.quad(a, b, c, d, rgb);
    const float u0 = t.u0 + (t.u1 - t.u0) * s0, u1 = t.u0 + (t.u1 - t.u0) * s1;
    const float top = t.v0 + (t.v1 - t.v0) * t0, low = t.v0 + (t.v1 - t.v0) * t1;
    const float uv[6][2] = {{u0, low}, {u1, low}, {u1, top}, {u0, low}, {u1, top}, {u0, top}};
    for (int i = 0; i < 6; i++) {
        const uint16_t q[2] = {static_cast<uint16_t>(uv[i][0] * 65535), static_cast<uint16_t>(uv[i][1] * 65535)};
        memcpy(&m.bytes[from + i * 24 + 20], q, 4);
    }
}

// deewar ka frame: u = deewar ke saath, y = oonchai, o = bahar ki taraf
struct Side {
    float hx, hz;
    int face;
    float length() const { return face < 2 ? hx * 2 : hz * 2; }
    void at(float u, float y, float o, float* p) const {
        p[0] = face == 0 ? u : face == 1 ? -u : face == 2 ? hx + o : -(hx + o);
        p[1] = y;
        p[2] = face == 0 ? hz + o : face == 1 ? -(hz + o) : face == 2 ? -u : u;
    }
    void flat(Mesh& m, float u0, float u1, float y0, float y1, float o, const Cut& t, unsigned rgb = 0xFFFFFF) const {
        float p[4][3];
        at(u0, y0, o, p[0]); at(u1, y0, o, p[1]); at(u1, y1, o, p[2]); at(u0, y1, o, p[3]);
        photo(m, p[0], p[1], p[2], p[3], t, 0, 1, 0, 1, rgb);
    }
    // deewar se bahar nikla dibba (chhajja, AC): saamne, upar, neeche, dono bagal
    void slab(Mesh& m, float u0, float u1, float y0, float y1, float depth, const Cut& t, unsigned rgb = 0xFFFFFF) const {
        float p[8][3];
        for (int i = 0; i < 8; i++) at(i & 1 ? u1 : u0, i & 2 ? y1 : y0, i & 4 ? depth : 0.0f, p[i]);
        const int q[5][4] = {{4, 5, 7, 6}, {6, 7, 3, 2}, {0, 1, 5, 4}, {5, 1, 3, 7}, {0, 4, 6, 2}};
        for (const auto& s : q) photo(m, p[s[0]], p[s[1]], p[s[2]], p[s[3]], t, 0, 1, 0, 1, rgb);
    }
};

// seedha dibba (peti, barrier); front wali photo chaaron taraf
inline void crateBox(Mesh& m, float x, float y, float z, float w, float h, float d, const Cut& t) {
    float p[8][3];
    for (int i = 0; i < 8; i++) { p[i][0] = x + (i & 1 ? w : -w) / 2; p[i][1] = y + (i & 2 ? h : 0); p[i][2] = z + (i & 4 ? d : -d) / 2; }
    const int q[5][4] = {{4, 5, 7, 6}, {1, 0, 2, 3}, {5, 1, 3, 7}, {0, 4, 6, 2}, {6, 7, 3, 2}};
    for (const auto& s : q) photo(m, p[s[0]], p[s[1]], p[s[2]], p[s[3]], t);
}
// gol saamaan (drum, tanki, post box)
inline void drum(Mesh& m, float x, float y, float z, float r, float h, const Cut& t) {
    const int parts = 10;
    for (int i = 0; i < parts; i++) {
        const float a = i * 6.2831853f / parts, b = (i + 1) * 6.2831853f / parts;
        const float p0[3] = {x + std::sin(a) * r, y, z + std::cos(a) * r}, p1[3] = {x + std::sin(b) * r, y, z + std::cos(b) * r};
        const float p2[3] = {p1[0], y + h, p1[2]}, p3[3] = {p0[0], y + h, p0[2]}, top[3] = {x, y + h, z};
        const float s = (i % (parts / 2)) / (parts / 2.0f);
        photo(m, p0, p1, p2, p3, t, s, s + 2.0f / parts);
        photo(m, p3, p2, top, top, t, 0.3f, 0.7f, 0.0f, 0.15f);
    }
}

enum Look5 { HOMES = 0, FLATS = 1, SHOPS = 2, WORKSITE = 3, COLONY = 4, TEMPLE_LOT = 5 };

// ek imarat: chaaron taraf ghar ki photo, chhat, mundher, tanki aur sadak kinaare ka saamaan
inline Mesh house(float width, float depth, float height, int style, int seed) {
    static const Cut* const SETS[6][3] = {
        {&CUT_MODERN, &CUT_OLD, &CUT_APART}, {&CUT_APART, &CUT_OLD, &CUT_MODERN}, {&CUT_SHOP, &CUT_VILLAGE, &CUT_SHOP},
        {&CUT_BUILD, &CUT_OLD, &CUT_APART}, {&CUT_PINK, &CUT_VILLAGE, &CUT_SHOP}, {&CUT_TEMPLE, &CUT_PINK, &CUT_WALL}};
    Mesh m;
    const float hx = width / 2, hz = depth / 2;
    for (int face = 0; face < 4; face++) {
        const Side side{hx, hz, face};
        const float len = side.length();
        // kitne ghar is deewar par aayenge: photo ka aakaar na bigde
        const Cut* pick[8];
        float natural = 0;
        int count = 0;
        while (count < 8) {
            const Cut* next = SETS[style][(count + face + seed) % 3];
            const float w = height * next->aspect;
            if (count > 0 && natural + w * 0.6f > len) break;
            pick[count++] = next;
            natural += w;
        }
        float u = -len / 2;
        for (int i = 0; i < count; i++) {
            const float w = len * (height * pick[i]->aspect) / natural;
            const bool open = pick[i] == &CUT_TEMPLE || pick[i] == &CUT_BUILD || pick[i] == &CUT_PINK || pick[i] == &CUT_MODERN || pick[i] == &CUT_VILLAGE || pick[i] == &CUT_WALL;
            if (open) {  // photo ke khaali hisse ke peeche deewar, 3m ke tukdon me taaki khinche nahi
                const int cols = std::max(1, static_cast<int>(w / 3)), rows = std::max(1, static_cast<int>(height / 3));
                for (int cx = 0; cx < cols; cx++)
                    for (int cy = 0; cy < rows; cy++)
                        side.flat(m, u + w * cx / cols, u + w * (cx + 1) / cols, height * 0.86f * cy / rows, height * 0.86f * (cy + 1) / rows, -0.5f, CUT_PLASTER, 0xB0AAA0);
            }
            side.flat(m, u, u + w, 0, height, 0.02f, *pick[i]);
            if (pick[i] == &CUT_SHOP) {  // asli ubhra hua chhajja
                float p[4][3];
                const float y = height * 0.66f;
                side.at(u + w * 0.02f, y - 0.5f, 1.0f, p[0]); side.at(u + w * 0.92f, y - 0.5f, 1.0f, p[1]);
                side.at(u + w * 0.92f, y, 0.02f, p[2]); side.at(u + w * 0.02f, y, 0.02f, p[3]);
                photo(m, p[0], p[1], p[2], p[3], CUT_AWNING);
                photo(m, p[1], p[0], p[3], p[2], CUT_AWNING, 0, 1, 0, 1, 0x808080);
            } else if (height > 8) {
                side.slab(m, u + w * 0.04f, u + w * 0.96f, height * 0.315f, height * 0.335f, 0.35f, CUT_CONCRETE);
                if ((i + face + seed) % 2 == 0) side.slab(m, u + w * 0.72f, u + w * 0.72f + 0.95f, height * 0.56f, height * 0.56f + 0.62f, 0.36f, CUT_AC);
            }
            if (i > 0 && len > 9) side.slab(m, u - 0.07f, u + 0.07f, 0, height, 0.1f, CUT_PIPE);
            u += w;
        }
        side.slab(m, -len / 2, len / 2, height, height + 0.28f, 0.18f, CUT_PLASTER);  // mundher
        // sadak kinaare ka saamaan, deewar se sata hua
        for (int i = 0; i < 2; i++) {
            const int what = (seed * 3 + face * 5 + i * 2) % 7;
            float p[3];
            side.at((i ? 0.36f : -0.4f) * len, 0, 0.55f, p);
            if (what == 0) { crateBox(m, p[0], 0, p[2], 0.8f, 0.8f, 0.8f, CUT_CRATE); crateBox(m, p[0], 0.8f, p[2], 0.55f, 0.55f, 0.55f, CUT_CRATE); }
            else if (what == 1) drum(m, p[0], 0, p[2], 0.34f, 0.98f, CUT_BARREL);
            else if (what == 2) crateBox(m, p[0], 0, p[2], 0.6f, 1.05f, 0.6f, CUT_BIN);
            else if (what == 3) drum(m, p[0], 0, p[2], 0.27f, 1.2f, CUT_POST);
            else if (what == 4) crateBox(m, p[0], 0, p[2], face < 2 ? 1.5f : 0.45f, 0.75f, face < 2 ? 0.45f : 1.5f, CUT_BARRIER);
        }
    }
    // chhat: farsh ke tukde, ek chhoda ek ulta taaki jod na dikhe
    const int nx = std::max(1, static_cast<int>(width / 4)), nz = std::max(1, static_cast<int>(depth / 4));
    for (int i = 0; i < nx; i++)
        for (int j = 0; j < nz; j++) {
            const float x0 = -hx + width * i / nx, x1 = -hx + width * (i + 1) / nx, z0 = -hz + depth * j / nz, z1 = -hz + depth * (j + 1) / nz;
            const float a[3] = {x0, height, z1}, b[3] = {x1, height, z1}, c[3] = {x1, height, z0}, d[3] = {x0, height, z0};
            photo(m, a, b, c, d, CUT_CONCRETE, i % 2, 1 - i % 2, j % 2, 1 - j % 2);
        }
    // chhat par kaali tanki, stand ke saath
    const float tx = hx * (seed % 2 ? 0.5f : -0.5f), tz = -hz * 0.4f;
    for (float sx : {-0.6f, 0.6f}) for (float sz : {-0.6f, 0.6f}) crateBox(m, tx + sx, height, tz + sz, 0.14f, 1.1f, 0.14f, CUT_PIPE);
    drum(m, tx, height + 1.1f, tz, 0.95f, 1.6f, CUT_TANK);
    return m;
}

// ghar ke andar: farsh, tasveerein, TV, rasoi. naap world.h ke HOUSE_WALLS ke hisaab se
inline Mesh interior() {
    Mesh m;
    // farsh: har kamre ka apna
    auto floor = [&](float x0, float x1, float z0, float z1, const Cut& t) {
        const int nx = std::max(1, static_cast<int>((x1 - x0) / 1.5f)), nz = std::max(1, static_cast<int>((z1 - z0) / 1.5f));
        for (int i = 0; i < nx; i++)
            for (int j = 0; j < nz; j++) {
                const float a0 = x0 + (x1 - x0) * i / nx, a1 = x0 + (x1 - x0) * (i + 1) / nx, b0 = z0 + (z1 - z0) * j / nz, b1 = z0 + (z1 - z0) * (j + 1) / nz;
                const float a[3] = {a0, 0.066f, b1}, b[3] = {a1, 0.066f, b1}, c[3] = {a1, 0.066f, b0}, d[3] = {a0, 0.066f, b0};
                photo(m, a, b, c, d, t, i % 2, 1 - i % 2, j % 2, 1 - j % 2);
            }
    };
    floor(-9, -3, 0, 6, CUT_WOOD);     // sone ka kamra
    floor(-9, -3, -6, 0, CUT_TILE);    // padhai ka kamra
    floor(-3, 3, -6, 6, CUT_ROOF);     // baithak: chaukhana
    floor(3, 9, -6, 6, CUT_TILE);      // rasoi aur khaane ki jagah
    // x-deewar par tasveer: side = kamra kis taraf hai (+1 ya -1)
    auto hang = [&](float wall, float side, float z, float y, float w, float h, const Cut& t) {
        const float x = wall + side * 0.19f, back = wall + side * 0.17f;
        const float z0 = z + side * w / 2, z1 = z - side * w / 2;
        const float a[3] = {x, y - h / 2, z0}, b[3] = {x, y - h / 2, z1}, c[3] = {x, y + h / 2, z1}, d[3] = {x, y + h / 2, z0};
        const float f = 0.05f * side;
        const float e[3] = {back, y - h / 2 - 0.05f, z0 + f}, g[3] = {back, y - h / 2 - 0.05f, z1 - f},
                    i[3] = {back, y + h / 2 + 0.05f, z1 - f}, j[3] = {back, y + h / 2 + 0.05f, z0 + f};
        photo(m, e, g, i, j, CUT_WOOD, 0, 1, 0, 1, 0x40281A);  // chaukhat
        photo(m, a, b, c, d, t);
    };
    hang(-9, 1, 3.9f, 2.2f, 0.75f, 1.15f, CUT_POSTER1);
    hang(-9, 1, 5.1f, 2.2f, 0.75f, 1.15f, CUT_POSTER2);
    hang(-9, 1, -4.5f, 2.2f, 0.9f, 1.0f, CUT_POSTER4);
    hang(-3, 1, 4.5f, 1.55f, 1.9f, 1.15f, CUT_TV);
    hang(3, -1, 4.5f, 2.35f, 0.8f, 1.05f, CUT_POSTER3);
    hang(3, -1, -4.5f, 2.1f, 0.75f, 1.0f, CUT_POSTER1);
    hang(9, -1, 4.5f, 2.2f, 0.8f, 1.05f, CUT_POSTER3);
    // rasoi: z = -6 wali deewar se lagi slab, upar almari, fridge
    crateBox(m, 5.6f, 0.066f, -5.53f, 3.0f, 0.86f, 0.6f, CUT_KITCHEN);
    crateBox(m, 7.6f, 2.0f, -5.67f, 1.5f, 0.75f, 0.34f, CUT_CABINET);
    crateBox(m, 8.4f, 0.066f, -5.45f, 0.75f, 1.9f, 0.7f, CUT_FRIDGE);
    return m;
}

}  // namespace gfx
