// GLES 3 ke shader, frame buffer aur jod-tod wale mesh (gaadi, pahiya, pahaad).
#pragma once
#include <GLES3/gl3.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace gfx {

const float SUN[3] = {0.377f, 0.743f, -0.553f};  // HDRI me sooraj ki disha
enum Material { PLAIN = 0, FACADE = 1, ASPHALT = 2, GRASSLAND = 3, WATER = 4, PAINT = 5, CONCRETE = 6, GLASS = 7, CLOTH = 8, CITY = 9 };

inline GLuint compile(GLenum type, const char* code) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &code, nullptr);
    glCompileShader(s);
    GLint ok = 0; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2000]; glGetShaderInfoLog(s, sizeof log, nullptr, log);
#ifdef __ANDROID__
        __android_log_print(ANDROID_LOG_ERROR, "gfx", "%s", log);
#else
        fprintf(stderr, "shader: %s\n", log);
#endif
    }
    return s;
}
inline GLuint link(const char* vs, const char* fs) {
    GLuint p = glCreateProgram();
    glAttachShader(p, compile(GL_VERTEX_SHADER, vs));
    glAttachShader(p, compile(GL_FRAGMENT_SHADER, fs));
    glLinkProgram(p);
    GLint ok = 0; glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2000]; glGetProgramInfoLog(p, sizeof log, nullptr, log);
#ifdef __ANDROID__
        __android_log_print(ANDROID_LOG_ERROR, "gfx", "%s", log);
#else
        fprintf(stderr, "link: %s\n", log);
#endif
    }
    return p;
}

// ---------- duniya ka shader ----------
const char* const WORLD_VS = R"(#version 300 es
uniform mat4 m, w; uniform vec4 c; uniform float usePal; uniform vec3 pal[14]; uniform vec2 wind;  // x = jhool, y = samay
in vec3 p; in vec4 col; in vec3 nrm; in vec2 tc;
out vec3 v, P, N, L; out vec2 at; out float depthW; flat out int reg;
void main(){
  vec3 base = col.rgb;
  reg = 0;
  if (usePal > 0.5) { reg = int(col.a * 255.0 + 0.5); if (reg > 0) base = pal[reg]; }
  v = base * c.rgb; at = tc;
  L = p;
  vec3 q = p;
  if (wind.x > 0.0) {
    float phase = w[3].x * 0.31 + w[3].z * 0.23, high = max(p.y, 0.0);
    q.xz += vec2(sin(wind.y * 1.6 + phase + p.y * 0.4), cos(wind.y * 1.15 + phase * 1.7)) * wind.x * high * high
          + vec2(sin(wind.y * 5.0 + p.x * 3.0 + p.z * 2.0)) * wind.x * high * 0.35;  // patton ki thartharahat
  }
  P = (w * vec4(q, 1.0)).xyz;
  // naap badalne par normal sahi rahe
  mat3 r = mat3(w);
  N = r * (nrm / max(vec3(dot(r[0], r[0]), dot(r[1], r[1]), dot(r[2], r[2])), vec3(1e-6)));
  gl_Position = m * vec4(q, 1.0); depthW = gl_Position.w;
})";

const char* const WORLD_FS = R"(#version 300 es
precision highp float; precision highp sampler2DShadow;
uniform vec4 c; uniform sampler2D noiseT, photoT, atlasT, envT, reflT, charT, fabricT, cityT; uniform float usePal, camo; uniform sampler2DShadow shadowT;
uniform float lamp; uniform float k, h, u, time, wet, clipY, shadowOn, reflOn, rain; uniform int mat;
uniform vec3 eye, sunDir; uniform mat4 lightVP; uniform vec2 screen;
in vec3 v, P, N, L; uniform float stripe; in vec2 at; in float depthW; flat in int reg;
out vec4 frag;

float noise(vec2 q) { return texture(noiseT, q).r; }
vec3 dusky(vec3 s, vec3 d) {  // Japan sunset: narangi kinara, gehra neela upar, dhalta sooraj
  float cloud = dot(s, vec3(0.33));
  vec3 t = mix(vec3(1.0, 0.46, 0.16), vec3(0.07, 0.15, 0.42), smoothstep(0.02, 0.5, d.y));
  t *= 0.55 + 0.85 * cloud;
  float a = max(dot(normalize(d), normalize(vec3(0.377, 0.11, -0.553))), 0.0);
  return t + vec3(1.0, 0.72, 0.3) * (pow(a, 900.0) * 2.0 + pow(a, 14.0) * 0.45);
}
uniform float dusk;
vec3 sky(vec3 d, float blur) {
  vec2 uv = vec2(atan(d.x, -d.z) * 0.15915 + 0.5, clamp(1.0 - asin(clamp(d.y, 0.0, 1.0)) * 0.63662, 0.01, 0.975));
  vec3 s = textureLod(envT, uv, blur).rgb;
  if (d.y < 0.0) s = mix(s, vec3(0.22, 0.21, 0.19), clamp(-d.y * 5.0, 0.0, 1.0));
  if (dusk > 0.5) s = dusky(s, d);
  return mix(s, vec3(dot(s, vec3(0.33))) * 0.62, rain);
}
// height ke farq se normal (Mikkelsen)
vec3 bump(vec3 n, float height, float strength) {
  vec3 dx = dFdx(P), dy = dFdy(P);
  vec3 r1 = cross(dy, n), r2 = cross(n, dx);
  float det = dot(dx, r1);
  vec3 g = sign(det) * (dFdx(height) * r1 + dFdy(height) * r2);
  return normalize(abs(det) * n - g * strength);
}
// uv se tangent frame nikaal kar asli normal map lagao
vec3 normalMap(vec3 n, vec2 q, vec3 t, float strength) {
  vec3 dp1 = dFdx(P), dp2 = dFdy(P); vec2 du1 = dFdx(q), du2 = dFdy(q);
  vec3 a = cross(dp2, n), b = cross(n, dp1);
  vec3 T = a * du1.x + b * du2.x, B = a * du1.y + b * du2.y;
  float scale = max(dot(T, T), dot(B, B));
  if (scale < 1e-14) return n;
  float k = inversesqrt(scale);
  t = t * 2.0 - 1.0;
  return normalize(T * k * t.x * strength + B * k * t.y * strength + n * t.z);
}
float shadow(vec3 n) {
  if (shadowOn < 0.5) return 1.0;
  vec4 s = lightVP * vec4(P + n * 0.08, 1.0);
  vec3 q = s.xyz / s.w * 0.5 + 0.5;
  if (q.x < 0.0 || q.x > 1.0 || q.y < 0.0 || q.y > 1.0 || q.z > 1.0) return 1.0;
  float sum = 0.0; vec2 t = 1.3 / vec2(textureSize(shadowT, 0));
  for (int i = -1; i <= 1; i++) for (int j = -1; j <= 1; j++) sum += texture(shadowT, vec3(q.xy + vec2(i, j) * t, q.z - 0.0012));
  return sum / 9.0;
}

void main() {
  if (P.y < clipY) discard;
  vec4 x = mat == 9 ? texture(cityT, at, -0.4) : texture(atlasT, at);
  bool person = usePal > 0.5;
  if (person) { if (v.r < 0.0) discard; x = vec4(1.0); }  // is libaas me ye gear nahi
  if (x.a < 0.45) discard;
  vec3 n = normalize(N);
  vec3 V = normalize(eye - P);
  if (dot(n, V) < 0.0 && mat == 0) n = -n;
  vec2 flatUv = abs(n.y) > 0.5 ? P.xz : vec2(abs(n.x) > abs(n.z) ? P.z : P.x, P.y);
  vec2 uv = mix((P.xz + P.yy) * 0.22, vec2(P.x + P.z, -P.y) * 0.4, u);
  float grain = noise(uv) * 0.6 + noise(uv * 0.11) * 0.4;
  vec3 albedo = v * x.rgb * mix(1.0, grain * 2.0, k);
  float gloss = 0.04, mirror = 0.0, height = 0.0, strength = 0.0, rough = 3.0, glow = 0.0;
  if (h > 0.5) {
    vec3 t = texture(photoT, uv).rgb;
    albedo = h > 1.5 ? t * c.rgb : t * clamp(dot(v, vec3(0.45)), 0.35, 1.2) * 1.05;
    height = dot(t, vec3(0.33)); strength = h > 1.5 ? 0.008 : 0.05;
  }
  if (mat == 1) {  // imarat: khidkiyan, manzil, chhat
    if (n.y > 0.5) { albedo = v * (0.35 + 0.5 * noise(P.xz * 0.3)); height = noise(P.xz * 0.6); strength = 0.03; }
    else {
      vec2 cell = vec2(flatUv.x / 3.0, flatUv.y / 3.2), f = fract(cell), id = floor(cell);
      float win = step(0.16, f.x) * step(f.x, 0.84) * step(0.24, f.y) * step(f.y, 0.86);
      if (P.y < 3.2) win = step(0.06, f.x) * step(f.x, 0.94) * step(0.04, f.y) * step(f.y, 0.8);  // dukaan
      float frame = win * (1.0 - step(0.035, abs(f.x - 0.5)));
      float rnd = fract(sin(dot(id, vec2(12.9898, 78.233))) * 43758.5453);
      vec3 wall = v * (0.78 + 0.45 * noise(flatUv * 0.14)) * (f.y < 0.09 ? 1.25 : 1.0);
      albedo = mix(wall, vec3(0.05, 0.09, 0.13) + rnd * 0.05, win - frame);
      mirror = (win - frame) * (0.25 + 0.6 * pow(1.0 - max(dot(n, V), 0.0), 3.0)); gloss = mix(0.05, 0.9, win - frame); rough = 1.0;
      glow = (win - frame) * step(0.86, rnd) * (0.18 + 0.6 * rain);
      // khidki deewar se andar: kinaare par ubhaar
      float edge = smoothstep(0.1, 0.2, f.x) * smoothstep(0.9, 0.8, f.x) * smoothstep(0.18, 0.28, f.y) * smoothstep(0.92, 0.82, f.y);
      height = (-edge * 0.12 + noise(flatUv * 0.7) * 0.02) * (1.0 - win); strength = 0.5;
    }
  } else if (mat == 2) {
    float g = noise(P.xz * 0.9);
    albedo = v * (0.86 + 0.28 * g) * (0.85 + 0.3 * noise(P.xz * 0.06));
    height = g; strength = 0.006; gloss = 0.08;
    float puddle = smoothstep(0.52, 0.62, noise(P.xz * 0.035)) * wet;
    mirror = puddle * 0.55 + wet * 0.08; gloss = mix(gloss, 0.8, wet); albedo *= 1.0 - wet * 0.4;
  } else if (mat == 3) {
    float a = noise(P.xz * 0.45), b = noise(P.xz * 0.05);
    albedo = v * mix(vec3(0.7, 0.75, 0.55), vec3(1.25, 1.15, 0.75), b) * (0.55 + 0.9 * a);
    height = a; strength = 0.12;
  } else if (mat == 9) {  // photo wali imarat: ubhaar (normal map) aur sheeshe me aasmaan
    float lum = dot(x.rgb, vec3(0.3, 0.59, 0.11));
    height = lum; strength = 0.004; gloss = 0.06;
    mirror = clamp((x.b - x.r) * 1.6, 0.0, 0.18) * step(lum, 0.45);
    gloss = mix(0.08, 0.75, step(0.001, mirror));                    // roughness map: sheesha chikna, plaster khurdura
    if (lamp < 0.01) {                                               // bahar ki deewar: mausam ka asar
      float wall = 1.0 - step(0.5, abs(n.y));
      float streak = noise(vec2(flatUv.x * 1.9, flatUv.y * 0.11)) * noise(vec2(flatUv.x * 5.3, flatUv.y * 0.3 + 0.4));
      float peel = smoothstep(0.62, 0.74, noise(flatUv * 0.33) * 0.7 + noise(flatUv * 2.7) * 0.3) * wall;
      float moss = (1.0 - smoothstep(0.15, 1.5, P.y + noise(flatUv * 1.3) * 0.9)) * wall;
      albedo *= 1.0 - smoothstep(0.24, 0.5, streak) * 0.34 * wall;   // baarish ki kaali dhaariyan
      albedo = mix(albedo, albedo * vec3(0.74, 0.68, 0.6), peel);    // jhadta plaster
      albedo = mix(albedo, vec3(0.09, 0.12, 0.05), moss * 0.5);      // neeche kaai
      albedo *= mix(1.0, mix(0.6, 1.0, smoothstep(0.0, 1.1, P.y)), wall);  // zameen ke paas AO
      height -= peel * 0.25;
    }
  } else if (mat == 5) {
    mirror = 0.04 + 0.35 * pow(1.0 - max(dot(n, V), 0.0), 3.0); gloss = 1.0; rough = 1.5;
    if (stripe > -0.5) {  // chalne wali gaadi: flakes, stripes, darwaze ki lakeer
      albedo *= 0.88 + 0.24 * noise(L.xz * 7.0 + L.y * 3.0);
      if (stripe > 0.5 && abs(abs(L.x) - 0.24) < 0.11) albedo = vec3(0.88);
      float gap = min(abs(L.z - 0.62), abs(L.z + 0.55));
      if (abs(L.x) > 0.7 && L.y > 0.38 && L.y < 0.95 && gap < 0.012) albedo *= 0.25;
      if (L.y < 0.4) { albedo = vec3(0.07) * (0.6 + 0.9 * step(0.5, fract((floor(L.z * 22.0) + floor((L.x + L.y) * 22.0)) * 0.5) * 2.0)); mirror *= 0.5; }
    }
  } else if (mat == 6) {
    vec2 tile = abs(fract(flatUv / 1.5) - 0.5);
    float joint = step(0.482, max(tile.x, tile.y));
    albedo = v * (0.82 + 0.35 * noise(flatUv * 0.3)) * (1.0 - joint * 0.35) * (1.0 - wet * 0.3);
    height = noise(flatUv * 0.8) * 0.3 - joint; strength = 0.02; mirror = wet * 0.1; gloss = 0.05 + wet * 0.5;
  } else if (mat == 7) {
    mirror = 0.65; gloss = 1.0; rough = 0.5;
  } else if (mat == 8) {
    vec3 skinT = texture(charT, at).rgb;
    float lum = dot(skinT, vec3(0.3, 0.59, 0.11));
    if (reg == 0) { albedo = skinT * v; gloss = 0.9; }                       // aankh
    else if (reg == 4) { albedo = v * clamp(skinT / vec3(0.50, 0.34, 0.27), 0.35, 1.7); gloss = 0.16; height = lum; strength = 0.006; }
    else if (reg == 6) { albedo = v * (0.6 + 1.1 * noise(at * 24.0)); gloss = 0.25; }
    else {
      vec2 q = at * 5.0;
      if (camo > 0.5 && (reg == 1 || reg == 2 || reg == 5 || reg == 8 || reg == 13)) {
        float a = noise(at * 2.3), b = noise(at * 3.7 + 0.43);
        albedo = v * (a > 0.56 ? 0.58 : b > 0.57 ? 1.45 : 1.0);
      } else albedo = v;
      albedo *= 0.88 + 0.24 * noise(at * 11.0);
      bool hard = reg == 8 || reg == 12;
      vec3 nt = texture(fabricT, hard ? q * 3.0 : q).rgb;
      n = normalMap(n, q, nt, hard ? 0.25 : reg == 3 ? 0.4 : 0.9);
      albedo *= 0.8 + 0.2 * nt.b * nt.b;                                  // silwat me halka andhera
      gloss = reg == 3 ? 0.3 : hard ? 0.45 : reg == 7 ? 0.2 : 0.06;
    }
  }
  if (mat == 4) {  // paani: lehrein, parchhai (planar reflection), sooraj ki chamak
    vec2 q = P.xz;
    vec2 g = vec2(cos(q.x * 0.9 + time * 1.6) * 0.035 + cos((q.x + q.y) * 2.1 - time * 2.3) * 0.02,
                  cos(q.y * 1.3 - time * 1.1) * 0.045 + cos((q.x - q.y) * 1.7 + time * 1.9) * 0.02);
    g += (vec2(noise(q * 0.13 + time * 0.021), noise(q * 0.13 - time * 0.017 + 0.37)) - 0.5) * 0.22;
    n = normalize(vec3(-g.x, 1.0, -g.y));
    vec3 R = reflect(-V, n);
    vec3 img = sky(R, 0.0);
    if (reflOn > 0.5) img = texture(reflT, clamp(gl_FragCoord.xy / screen + n.xz * 0.06, 0.002, 0.998)).rgb;
    float fres = 0.06 + 0.94 * pow(1.0 - max(dot(n, V), 0.0), 4.0);
    vec3 deep = mix(vec3(0.02, 0.10, 0.11), vec3(0.06, 0.22, 0.20), max(dot(n, V), 0.0));
    vec3 col = mix(deep, img, clamp(fres + 0.12, 0.0, 1.0));
    col += vec3(1.0, 0.92, 0.75) * pow(max(dot(R, sunDir), 0.0), 180.0) * 2.5 * shadow(vec3(0, 1, 0)) * (1.0 - rain);
    frag = vec4(mix(col, sky(vec3(-V.x, 0.02, -V.z), 4.0), clamp(1.0 - exp(-depthW * 0.0035), 0.0, 0.85)), 1.0);
    return;
  }
  if (strength > 0.0 && mirror < 0.2) n = bump(n, height, strength * 14.0 / (1.0 + depthW * 0.05));
  float sun = max(dot(n, sunDir), 0.0) * (0.18 + 0.82 * shadow(normalize(N))) * (1.0 - 0.8 * rain);
  vec3 ambient = mix(vec3(0.30, 0.27, 0.23), vec3(0.52, 0.60, 0.74), n.y * 0.5 + 0.5) * mix(1.0, 0.8, rain);
  vec3 col = albedo * (ambient * (mat == 9 ? 1.3 : 1.0) + lamp * vec3(1.0, 0.88, 0.68) + vec3(1.02, 0.90, 0.70) * sun);
  if (dusk > 0.5) col *= mix(vec3(0.82, 0.76, 1.0), vec3(1.4, 0.96, 0.66), clamp(sun * 1.6, 0.0, 1.0));
  vec3 H = normalize(sunDir + V);
  float a2 = clamp(1.0 - gloss * 0.82, 0.16, 1.0); a2 *= a2 * a2 * a2;          // GGX (PBR)
  float nh = max(dot(n, H), 0.0), vh = max(dot(V, H), 0.0), denom = nh * nh * (a2 - 1.0) + 1.0;
  float F = 0.04 + 0.96 * pow(1.0 - vh, 5.0);
  col += vec3(1.0, 0.9, 0.75) * min(a2 / (denom * denom) * F / max(4.0 * vh * vh, 0.4), 2.5) * sun;
  if (mirror > 0.001) col = mix(col, sky(reflect(-V, n), rough), mirror);
  if (mat == 2 && reflOn > 1.5) {  // geeli race sadak: gaadiyon ki parchhai, paani ke dhabbon me saaf
    vec2 ripple = vec2(noise(P.xz * 0.8), noise(P.xz * 0.8 + 0.37)) - 0.5;
    float pool = smoothstep(0.48, 0.62, noise(P.xz * 0.035));
    vec2 q = clamp(gl_FragCoord.xy / screen + ripple * mix(0.025, 0.006, pool), 0.002, 0.998);
    float fres = pow(1.0 - max(dot(normalize(N), V), 0.0), 3.0);
    col = mix(col, texture(reflT, q).rgb, clamp(0.12 + pool * 0.3 + fres * 0.55, 0.0, 0.8));
  }
  if (mat == 8) col += albedo * vec3(0.6, 0.7, 0.9) * pow(1.0 - max(dot(n, V), 0.0), 3.0) * 0.12;
  col += vec3(1.0, 0.75, 0.4) * glow;
  // door ki cheezein hawa ke rang me; sooraj ki taraf sunehri dhundh
  vec3 haze = sky(vec3(-V.x, 0.02, -V.z), 4.0) + vec3(0.25, 0.16, 0.06) * pow(max(dot(-V, sunDir), 0.0), 6.0) * (1.0 - rain);
  float fog = 1.0 - exp(-max(depthW - 25.0, 0.0) * mix(0.0028, 0.011, rain) * exp(-max(P.y, 0.0) * 0.02));
  frag = vec4(mix(col, haze, clamp(fog, 0.0, 0.92)), c.a);
})";

// SMOOTH mode: wahi uniforms, par bina shadow, bump, reflection aur post ke (3GB phone ke liye)
const char* const LITE_FS = R"(#version 300 es
precision mediump float;
uniform highp vec4 c; uniform highp float usePal; uniform sampler2D noiseT, photoT, atlasT, charT, fabricT, envT, cityT; uniform float camo, k, h, u;
uniform float lamp; uniform highp float time; uniform int mat; uniform highp vec3 eye; uniform vec3 sunDir;
in highp vec3 L; uniform float stripe; in vec3 v; in highp vec3 P; in vec3 N; in highp vec2 at; in highp float depthW; flat in int reg;
out vec4 frag;
// aasmaan ki tasveer hi environment map hai
vec3 sky(vec3 d) {
  vec2 q = vec2(atan(d.x, -d.z) * 0.15915 + 0.5, clamp(1.0 - asin(clamp(d.y, 0.0, 1.0)) * 0.63662, 0.01, 0.975));
  return textureLod(envT, q, 2.0).rgb;
}
// kapde ka normal map (sirf characters par, isliye sasta)
vec3 cloth(vec3 n, highp vec2 q) {
  highp vec3 dp1 = dFdx(P), dp2 = dFdy(P); highp vec2 du1 = dFdx(q), du2 = dFdy(q);
  highp vec3 a = cross(dp2, n), b = cross(n, dp1);
  highp vec3 T = a * du1.x + b * du2.x, B = a * du1.y + b * du2.y;
  highp float scale = max(dot(T, T), dot(B, B));
  if (scale < 1e-14) return n;
  highp float s = inversesqrt(scale);
  vec3 t = texture(fabricT, q).rgb * 2.0 - 1.0;
  return normalize(T * s * t.x * 0.7 + B * s * t.y * 0.7 + n * t.z);
}
void main(){
  bool person = usePal > 0.5;
  if (person && v.r < 0.0) discard;
  vec4 x = person ? vec4(1.0) : mat == 9 ? texture(cityT, at, -0.4) : texture(atlasT, at);
  if (x.a < 0.45) discard;
  vec3 n = normalize(N);
  float mirror = 0.0;
  highp vec2 uv = mix((P.xz + P.yy) * 0.22, vec2(P.x + P.z, -P.y) * 0.4, u);
  vec3 albedo = v * x.rgb;
  if (h > 1.5) albedo = texture(photoT, uv).rgb * c.rgb;  // rangi hui deewar
  else if (h > 0.5) albedo = texture(photoT, uv).rgb * clamp(dot(v, vec3(0.45)), 0.35, 1.2) * 1.05;
  else if (mat == 3) albedo = v * mix(vec3(0.7, 0.75, 0.55), vec3(1.25, 1.15, 0.75), texture(noiseT, P.xz * 0.05).r) * (0.55 + 0.9 * texture(noiseT, P.xz * 0.45).r);
  else if (mat == 8) {
    vec3 skinT = texture(charT, at).rgb;
    if (reg == 0) albedo = skinT * v;
    else if (reg == 4) albedo = v * clamp(skinT / vec3(0.50, 0.34, 0.27), 0.35, 1.7);
    else {
      if (camo > 0.5 && reg != 6) { float a = texture(noiseT, at * 2.3).r; albedo = v * (a > 0.56 ? 0.6 : a < 0.44 ? 1.4 : 1.0); }
      if (reg != 6) n = cloth(n, at * 5.0);
    }
  } else if (mat == 1 && n.y < 0.5) {  // khidkiyan
    highp vec2 f = fract(vec2((abs(n.x) > abs(n.z) ? P.z : P.x) / 3.0, P.y / 3.2));
    float win = step(0.16, f.x) * step(f.x, 0.84) * step(0.24, f.y) * step(f.y, 0.86);
    albedo = mix(v, vec3(0.06, 0.10, 0.15), win);
    mirror = win * 0.4;
  } else if (mat == 2 || mat == 6) albedo = v * (0.82 + 0.35 * texture(noiseT, P.xz * 0.12).r);
  else if (k > 0.0) albedo *= mix(1.0, texture(noiseT, uv).r * 2.0, k);
  highp vec3 V = normalize(eye - P);
  if (mat == 5 && stripe > -0.5) {  // gaadi: flakes, stripes, darwaze ki lakeer, neeche carbon
    albedo *= 0.88 + 0.24 * texture(noiseT, L.xz * 7.0 + L.y * 3.0).r;
    if (stripe > 0.5 && abs(abs(L.x) - 0.24) < 0.11) albedo = vec3(0.88);
    if (abs(L.x) > 0.7 && L.y > 0.38 && L.y < 0.95 && min(abs(L.z - 0.62), abs(L.z + 0.55)) < 0.014) albedo *= 0.25;
    if (L.y < 0.4) albedo = vec3(0.05 + 0.08 * mod(floor(L.z * 22.0) + floor((L.x + L.y) * 22.0), 2.0));
  }
  if (mat == 5) mirror = 0.04 + 0.35 * pow(1.0 - max(dot(n, V), 0.0), 3.0);
  else if (mat == 7) mirror = 0.6;
  else if (mat == 4) {  // paani: lehrein aur aasmaan ki parchhai
    n = normalize(vec3(-cos(P.x * 0.9 + time * 1.6) * 0.07 - cos((P.x + P.z) * 2.1 - time * 2.3) * 0.04, 1.0,
                       -cos(P.z * 1.3 - time * 1.1) * 0.09 - cos((P.x - P.z) * 1.7 + time * 1.9) * 0.04));
    albedo = vec3(0.05, 0.22, 0.24);
    mirror = 0.15 + 0.75 * pow(1.0 - max(dot(n, V), 0.0), 3.0);
  }
  float sun = max(dot(n, sunDir), 0.0);
  vec3 ambient = mix(vec3(0.40, 0.36, 0.31), vec3(0.56, 0.64, 0.78), n.y * 0.5 + 0.5);
  if (mat == 9 && lamp < 0.01 && abs(n.y) < 0.5) {  // kaai, dhaariyan aur zameen ke paas AO
    vec2 w = vec2(abs(n.x) > abs(n.z) ? P.z : P.x, P.y);
    float streak = texture(noiseT, vec2(w.x * 0.03, w.y * 0.002)).r;
    albedo *= (1.0 - smoothstep(0.55, 0.8, streak) * 0.22) * mix(0.66, 1.0, smoothstep(0.0, 1.1, P.y));
  }
  vec3 col = albedo * (ambient * (mat == 9 ? 1.25 : 1.0) + lamp * vec3(1.0, 0.88, 0.68) + vec3(0.92, 0.82, 0.64) * sun);
  // halka ambient occlusion: deewar aur pair zameen ke paas gehre
  if (abs(n.y) < 0.5 && P.y > -0.05) col *= mix(0.68, 1.0, clamp(P.y * 0.8, 0.0, 1.0));
  if (mirror > 0.0) {
    vec3 R = reflect(-V, n);
    col = mix(col, sky(R), mirror) + vec3(1.0, 0.9, 0.7) * pow(max(dot(R, sunDir), 0.0), 60.0) * mirror;
  }
  // dhundh, aur sooraj ki taraf sunehri roshni
  float toSun = max(dot(-V, sunDir), 0.0); toSun *= toSun * toSun;
  float fog = clamp((depthW - 30.0) * 0.014, 0.0, 0.85);
  col = mix(col, vec3(0.68, 0.76, 0.86) + vec3(0.28, 0.14, 0.0) * toSun, fog) + vec3(0.07, 0.05, 0.02) * toSun;
  // color grade
  col = mix(col, col * col * (3.0 - 2.0 * col), 0.3);
  col = mix(vec3(dot(col, vec3(0.299, 0.587, 0.114))), col, 1.12);
  frag = vec4(col, c.a);
})";

// ---------- aasmaan ----------
const char* const SCREEN_VS = R"(#version 300 es
out vec2 uv; void main(){ vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2); uv = p; gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0); })";
const char* const SKY_FS = R"(#version 300 es
precision highp float; uniform sampler2D t; uniform vec3 fw, rt, up; uniform float rain, time, dusk; in vec2 uv; out vec4 frag;
vec3 dusky(vec3 s, vec3 d) {  // Japan sunset: narangi kinara, gehra neela upar, dhalta sooraj
  float cloud = dot(s, vec3(0.33));
  vec3 t = mix(vec3(1.0, 0.46, 0.16), vec3(0.07, 0.15, 0.42), smoothstep(0.02, 0.5, d.y));
  t *= 0.55 + 0.85 * cloud;
  float a = max(dot(normalize(d), normalize(vec3(0.377, 0.11, -0.553))), 0.0);
  return t + vec3(1.0, 0.72, 0.3) * (pow(a, 900.0) * 2.0 + pow(a, 14.0) * 0.45);
}
void main(){
  vec3 d = normalize(fw + rt * (uv.x * 2.0 - 1.0) + up * (uv.y * 2.0 - 1.0));
  vec2 q = vec2(atan(d.x, -d.z) * 0.15915 + 0.5, clamp(1.0 - asin(clamp(d.y, 0.0, 1.0)) * 0.63662, 0.01, 0.975));
  // textureLod: atan ke jod par lakeer na aaye
  vec3 s = textureLod(t, q, 0.0).rgb;
  s = mix(s, textureLod(t, vec2(q.x, 0.97), 5.0).rgb, clamp(1.0 - d.y * 9.0, 0.0, 1.0));
  if (dusk > 0.5) s = dusky(s, d);
  s = mix(s, vec3(dot(s, vec3(0.33))) * 0.6, rain);
  frag = vec4(s, 1.0);
})";

// ---------- aakhri rang: ambient occlusion, volumetric roshni, color grade, film grain ----------
const char* const POST_FS = R"(#version 300 es
precision highp float; uniform sampler2D colorT, depthT; uniform vec2 texel, sunAt; uniform float sunSeen, time, rain, quality;
in vec2 uv; out vec4 frag;
float depth(vec2 q) { float z = texture(depthT, q).r * 2.0 - 1.0; return 2.0 * 0.3 * 420.0 / (420.3 - z * 419.7); }
float rand(vec2 q) { return fract(sin(dot(q, vec2(12.9898, 78.233))) * 43758.5453); }
void main(){
  vec3 col = texture(colorT, uv).rgb;
  if (quality > 0.5) {
    float d = depth(uv);
    if (d < 70.0) {  // SSAO: paas ki cheezein kone me roshni rokti hain
      float occ = 0.0, turn = rand(uv * 917.0) * 6.283;
      float reach = clamp(38.0 / d, 3.0, 36.0);
      int taps = quality > 1.5 ? 8 : 4;
      for (int i = 0; i < taps; i++) {
        float a = turn + float(i) * (quality > 1.5 ? 0.785 : 1.571), r = reach * (0.3 + 0.7 * fract(float(i) * 0.618));
        vec2 o = floor(vec2(cos(a), sin(a)) * r + 0.5) * texel, c0 = (floor(uv / texel) + 0.5) * texel;  // texel ke beech se, warna sadak par dhaariyan
        float d0 = depth(c0), a1 = d0 - depth(c0 + o), a2 = d0 - depth(c0 - o);
        // dono taraf ka ausat: dhalaan par jhootha andhera nahi
        float mid = (a1 + a2) * 0.5;
        occ += smoothstep(0.02 + d * 0.004, 0.35 + d * 0.004, mid) * (1.0 - smoothstep(0.3, 0.8, mid));
      }
      col *= 1.0 - occ / float(taps) * 0.62 * (1.0 - smoothstep(40.0, 70.0, d));
    }
    if (sunSeen > 0.0) {  // volumetric: sooraj se kirnein
      int rays = quality > 1.5 ? 24 : 12;
      vec2 step_ = (sunAt - uv) / float(rays), q = uv + step_ * rand(uv * 311.0 + time);
      float light = 0.0, fade = 1.0;
      for (int i = 0; i < rays; i++) {
        if (q.x > 0.0 && q.x < 1.0 && q.y > 0.0 && q.y < 1.0) light += step(0.99999, texture(depthT, q).r) * fade;
        q += step_; fade *= quality > 1.5 ? 0.95 : 0.9;
      }
      col += vec3(1.0, 0.82, 0.55) * light / float(rays) * 0.55 * sunSeen * (1.0 - smoothstep(0.1, 1.1, distance(uv, sunAt))) * smoothstep(8.0, 45.0, d);  // paas ki cheezon (character) par dhundh nahi
    }
    if (quality > 1.5 && d < 45.0) {  // MAX: aas-paas ki sateh se uchhali hui roshni (path tracing ka halka roop)
      vec3 bounce = vec3(0.0); float total = 0.001, turn = rand(uv * 613.0) * 6.283;
      float reach = clamp(260.0 / d, 8.0, 90.0);
      for (int i = 0; i < 10; i++) {
        float a = turn + float(i) * 2.4, r = reach * sqrt((float(i) + 0.5) / 10.0);
        vec2 q = uv + vec2(cos(a), sin(a)) * r * texel;
        float w = 1.0 - smoothstep(0.5, 3.0, abs(depth(q) - d));
        bounce += texture(colorT, q).rgb * w; total += w;
      }
      col += bounce / total * (col + 0.08) * 0.22 * (1.0 - smoothstep(30.0, 45.0, d));
    }
    vec3 blur = (texture(colorT, uv + texel * vec2(3, 2)).rgb + texture(colorT, uv + texel * vec2(-3, 2)).rgb
               + texture(colorT, uv + texel * vec2(3, -2)).rgb + texture(colorT, uv + texel * vec2(-3, -2)).rgb) * 0.25;
    col += max(blur - 0.78, 0.0) * 0.45 * smoothstep(6.0, 30.0, d);  // chamak (bloom)
  }
  // color grade: filmi curve, thandi parchhai, garm roshni
  col = mix(col, col * col * (3.0 - 2.0 * col), 0.32);
  float l = dot(col, vec3(0.299, 0.587, 0.114));
  col = mix(vec3(l), col, mix(1.14, 0.75, rain));
  col += mix(vec3(-0.012, 0.004, 0.022), vec3(0.028, 0.008, -0.02), smoothstep(0.15, 0.8, l));
  col *= 1.0 - 0.34 * smoothstep(0.35, 0.95, distance(uv, vec2(0.5)));  // vignette
  col += (rand(uv * vec2(1931.0, 1087.0) + fract(time * 7.3)) - 0.5) * 0.018;  // film grain
  frag = vec4(col, 1.0);
})";

// ---------- particles: baarish, fuhara, dhuan ----------
const char* const DOT_VS = R"(#version 300 es
uniform mat4 m; in vec3 p; in float size; void main(){ gl_Position = m * vec4(p, 1.0); gl_PointSize = clamp(size / gl_Position.w, 1.0, 64.0); })";
const char* const DOT_FS = R"(#version 300 es
precision mediump float; uniform vec4 c; uniform float round_; out vec4 frag;
void main(){ float a = c.a; if (round_ > 0.5) a *= 1.0 - smoothstep(0.2, 0.5, length(gl_PointCoord - 0.5)); frag = vec4(c.rgb, a); })";

struct Target { GLuint fbo = 0, color = 0, depth = 0; int w = 0, h = 0; };
inline GLuint makeTexture(int w, int h, GLint internal, GLenum format, GLenum type, GLint filter) {
    GLuint t; glGenTextures(1, &t); glBindTexture(GL_TEXTURE_2D, t);
    glTexImage2D(GL_TEXTURE_2D, 0, internal, w, h, 0, format, type, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return t;
}
// color = false: sirf depth (shadow map)
inline void resize(Target& t, int w, int h, bool color, bool compare = false) {
    if (t.fbo && t.w == w && t.h == h) return;
    if (t.fbo) { glDeleteFramebuffers(1, &t.fbo); glDeleteTextures(1, &t.color); glDeleteTextures(1, &t.depth); }
    t = Target{}; t.w = w; t.h = h;
    glGenFramebuffers(1, &t.fbo); glBindFramebuffer(GL_FRAMEBUFFER, t.fbo);
    if (color) { t.color = makeTexture(w, h, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, GL_LINEAR); glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t.color, 0); }
    else { const GLenum none = GL_NONE; glDrawBuffers(1, &none); glReadBuffer(GL_NONE); }
    t.depth = makeTexture(w, h, GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, compare ? GL_LINEAR : GL_NEAREST);
    if (compare) glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, t.depth, 0);
}

// ---------- code se bane mesh (24 byte vertex, models.bin jaisa) ----------
struct Mesh {
    std::vector<uint8_t> bytes;
    void vertex(float x, float y, float z, unsigned rgb, const float* n) {
        uint8_t v[24] = {0};
        const float p[3] = {x, y, z};
        memcpy(v, p, 12);
        v[12] = rgb >> 16; v[13] = rgb >> 8; v[14] = rgb;
        for (int i = 0; i < 3; i++) v[16 + i] = static_cast<uint8_t>(static_cast<int8_t>(n[i] * 127));
        const uint16_t white = 4 * 65535 / 1024;
        memcpy(v + 20, &white, 2); memcpy(v + 22, &white, 2);
        bytes.insert(bytes.end(), v, v + 24);
    }
    void triangle(const float* a, const float* b, const float* c, unsigned rgb) {
        float n[3] = {(b[1] - a[1]) * (c[2] - a[2]) - (b[2] - a[2]) * (c[1] - a[1]), (b[2] - a[2]) * (c[0] - a[0]) - (b[0] - a[0]) * (c[2] - a[2]),
                      (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])};
        const float l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        for (float& k : n) k /= l > 0 ? l : 1;
        vertex(a[0], a[1], a[2], rgb, n); vertex(b[0], b[1], b[2], rgb, n); vertex(c[0], c[1], c[2], rgb, n);
    }
    void quad(const float* a, const float* b, const float* c, const float* d, unsigned rgb) { triangle(a, b, c, rgb); triangle(a, c, d, rgb); }
};

// bagal se gaadi ka naksha (z, y) ko chaudai me kheencho; kinaare andar ki taraf gol
inline void extrude(Mesh& m, const float (*side)[2], int count, float half, float narrow, unsigned rgb) {
    float lo = side[0][1], hi = side[0][1];
    for (int i = 0; i < count; i++) { lo = std::fmin(lo, side[i][1]); hi = std::fmax(hi, side[i][1]); }
    auto width = [&](int i) { return half - narrow * (side[i][1] - lo) / (hi - lo); };
    for (int i = 0; i < count; i++) {
        const int j = (i + 1) % count;
        const float a[3] = {-width(i), side[i][1], side[i][0]}, b[3] = {width(i), side[i][1], side[i][0]},
                    c[3] = {width(j), side[j][1], side[j][0]}, d[3] = {-width(j), side[j][1], side[j][0]};
        m.quad(a, b, c, d, rgb);
    }
    for (int i = 1; i + 1 < count; i++) {
        const float a[3] = {width(0), side[0][1], side[0][0]}, b[3] = {width(i + 1), side[i + 1][1], side[i + 1][0]}, c[3] = {width(i), side[i][1], side[i][0]};
        m.triangle(a, b, c, rgb);
        const float d[3] = {-width(0), side[0][1], side[0][0]}, e[3] = {-width(i), side[i][1], side[i][0]}, f[3] = {-width(i + 1), side[i + 1][1], side[i + 1][0]};
        m.triangle(d, e, f, rgb);
    }
}
inline Mesh carBody() {
    Mesh m;
    const float body[][2] = {{-2.2f, 0.34f}, {-2.22f, 0.85f}, {-2.05f, 0.98f}, {-1.35f, 1.02f}, {0.85f, 0.98f}, {1.95f, 0.82f}, {2.2f, 0.66f}, {2.2f, 0.34f}};
    extrude(m, body, 8, 1.0f, 0.08f, 0xFFFFFF);
    const float roof[][2] = {{-0.95f, 1.45f}, {0.1f, 1.45f}, {0.02f, 1.52f}, {-0.85f, 1.52f}};
    extrude(m, roof, 4, 0.76f, 0.04f, 0xFFFFFF);
    return m;
}
inline Mesh carGlass() {
    Mesh m;
    const float glass[][2] = {{-1.5f, 0.99f}, {0.9f, 0.96f}, {0.1f, 1.46f}, {-0.95f, 1.46f}};
    extrude(m, glass, 4, 0.92f, 0.17f, 0x0D1822);
    return m;
}
inline Mesh wheel() {  // x dhuri, aadha naap 0.38
    Mesh m;
    const int parts = 14;
    for (int i = 0; i < parts; i++) {
        const float a = i * 6.2831853f / parts, b = (i + 1) * 6.2831853f / parts;
        auto at = [](float x, float angle, float r, float* out) { out[0] = x; out[1] = std::sin(angle) * r; out[2] = std::cos(angle) * r; };
        float p[4][3];
        at(-0.14f, a, 0.38f, p[0]); at(0.14f, a, 0.38f, p[1]); at(0.14f, b, 0.38f, p[2]); at(-0.14f, b, 0.38f, p[3]);
        m.quad(p[0], p[1], p[2], p[3], 0x111113);
        for (float s : {-0.14f, 0.14f}) {
            const float mid[3] = {s, 0, 0}, rim[3] = {s * 1.08f, 0, 0};
            float q[2][3], r[2][3];
            at(s, a, 0.38f, q[0]); at(s, b, 0.38f, q[1]); at(s * 1.08f, a, 0.23f, r[0]); at(s * 1.08f, b, 0.23f, r[1]);
            if (s > 0) { m.triangle(mid, q[1], q[0], 0x17171A); m.triangle(rim, r[1], r[0], i % 2 ? 0xB8BEC6 : 0x8A9098); }
            else { m.triangle(mid, q[0], q[1], 0x17171A); m.triangle(rim, r[0], r[1], i % 2 ? 0xB8BEC6 : 0x8A9098); }
        }
    }
    return m;
}
// ---------- high-poly gaadi: gol kaat wale tukdon se chikni satah ----------
struct Station { float z, half, low, high; };
// tukdon ke beech Catmull-Rom; arch > 0 ho to pahiye ke upar gol kaat
inline void loft(Mesh& m, const std::vector<Station>& st, float square, float tumble, float arch, unsigned rgb, int along = 72, int around = 40) {
    const int last = static_cast<int>(st.size()) - 1;
    auto section = [&](float s) {
        const int i = std::min(last - 1, static_cast<int>(s)); const float t = s - i;
        auto mix = [&](float Station::*f) {
            const float a = st[std::max(0, i - 1)].*f, b = st[i].*f, c = st[i + 1].*f, d = st[std::min(last, i + 2)].*f;
            return 0.5f * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t * t + (3 * b - a - 3 * c + d) * t * t * t);
        };
        Station r{mix(&Station::z), mix(&Station::half), mix(&Station::low), mix(&Station::high)};
        for (float axle : {-1.45f, 1.45f}) {
            const float d = r.z - axle;
            if (arch > 0 && std::fabs(d) < arch) r.low = std::min(r.high - 0.08f, std::max(r.low, 0.38f + std::sqrt(arch * arch - d * d)));
        }
        return r;
    };
    auto point = [&](float s, float a, float* p) {
        const Station r = section(s);
        const float c = std::cos(a), n = std::sin(a), hh = (r.high - r.low) / 2;
        const float sx = std::copysign(std::pow(std::fabs(c), square), c), sy = std::copysign(std::pow(std::fabs(n), square), n);
        p[0] = r.half * sx * (1 - tumble * std::max(0.0f, sy)); p[1] = r.low + hh + hh * sy; p[2] = r.z;
    };
    auto put = [&](float s, float a) {
        float p[3], s0[3], s1[3], a0[3], a1[3];
        point(s, a, p);
        point(std::max(0.0f, s - 0.02f), a, s0); point(std::min(static_cast<float>(last), s + 0.02f), a, s1);
        point(s, a - 0.03f, a0); point(s, a + 0.03f, a1);
        const float u[3] = {a1[0] - a0[0], a1[1] - a0[1], a1[2] - a0[2]}, v[3] = {s1[0] - s0[0], s1[1] - s0[1], s1[2] - s0[2]};
        float n[3] = {u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
        const float l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        for (float& q : n) q /= l > 0 ? l : 1;
        m.vertex(p[0], p[1], p[2], rgb, n);
    };
    const float ds = static_cast<float>(last) / along, da = 6.2831853f / around;
    for (int i = 0; i < along; i++)
        for (int k = 0; k < around; k++) {
            const float s = i * ds, t = (i + 1) * ds, a = k * da, b = (k + 1) * da;
            put(s, a); put(s, b); put(t, b); put(s, a); put(t, b); put(t, a);
        }
    for (float end : {0.0f, static_cast<float>(last)}) {  // aage-peeche band karo
        const Station r = section(end);
        const float mid[3] = {0, (r.low + r.high) / 2, r.z};
        for (int k = 0; k < around; k++) {
            float a[3], b[3];
            point(end, k * da, a); point(end, (k + 1) * da, b);
            if (end == 0) m.triangle(mid, b, a, rgb); else m.triangle(mid, a, b, rgb);
        }
    }
}
inline Mesh hyperBody() {
    Mesh m;
    loft(m, {{-2.3f, 0.86f, 0.34f, 0.84f}, {-2.0f, 1.05f, 0.24f, 0.96f}, {-1.45f, 1.1f, 0.22f, 0.98f}, {-0.6f, 0.98f, 0.2f, 0.84f},
             {0.5f, 0.97f, 0.2f, 0.78f}, {1.45f, 1.07f, 0.22f, 0.76f}, {2.05f, 0.98f, 0.22f, 0.52f}, {2.38f, 0.7f, 0.24f, 0.36f}}, 0.55f, 0.16f, 0.47f, 0xFFFFFF);
    loft(m, {{-2.34f, 1.03f, 1.08f, 1.13f}, {-2.12f, 1.07f, 1.1f, 1.17f}, {-1.92f, 1.03f, 1.1f, 1.14f}}, 0.6f, 0, 0, 0x15161A, 8, 16);  // spoiler
    for (float x : {-0.7f, 0.7f}) {
        const float a[3] = {x, 0.9f, -2.12f}, b[3] = {x, 0.9f, -1.98f}, c[3] = {x, 1.12f, -2.06f}, d[3] = {x, 1.12f, -2.18f};
        m.quad(a, b, c, d, 0x15161A);
    }
    return m;
}
inline Mesh sedanBody() {
    Mesh m;
    loft(m, {{-2.28f, 0.84f, 0.38f, 0.96f}, {-2.05f, 0.97f, 0.28f, 1.05f}, {-1.45f, 1.01f, 0.25f, 1.05f}, {-0.4f, 0.98f, 0.24f, 1.01f},
             {0.8f, 0.99f, 0.24f, 0.98f}, {1.45f, 1.0f, 0.25f, 0.93f}, {2.05f, 0.94f, 0.27f, 0.82f}, {2.25f, 0.8f, 0.34f, 0.72f}}, 0.45f, 0.1f, 0.47f, 0xFFFFFF);
    return m;
}
inline Mesh suvBody() {
    Mesh m;
    loft(m, {{-2.25f, 0.95f, 0.45f, 1.3f}, {-2.0f, 1.04f, 0.38f, 1.38f}, {-0.5f, 1.04f, 0.36f, 1.3f}, {0.9f, 1.04f, 0.36f, 1.24f}, {1.9f, 1.02f, 0.38f, 1.12f}, {2.25f, 0.9f, 0.46f, 0.96f}}, 0.35f, 0.06f, 0.5f, 0xFFFFFF);
    return m;
}
inline Mesh muscleBody() {
    Mesh m;
    loft(m, {{-2.35f, 0.9f, 0.34f, 1.02f}, {-1.6f, 1.06f, 0.24f, 1.04f}, {-0.6f, 1.0f, 0.24f, 0.98f}, {0.6f, 1.02f, 0.24f, 0.98f}, {1.7f, 1.04f, 0.26f, 0.96f}, {2.35f, 0.92f, 0.32f, 0.82f}}, 0.4f, 0.08f, 0.48f, 0xFFFFFF);
    return m;
}
inline Mesh cabin(float back, float front, float half, float low, float high) {
    Mesh m;
    const float len = front - back;
    loft(m, {{back, half * 0.85f, low - 0.06f, low + 0.05f}, {back + len * 0.28f, half, low - 0.1f, high}, {back + len * 0.55f, half * 0.98f, low - 0.1f, high + 0.02f},
             {front, half * 0.8f, low - 0.1f, low}}, 0.65f, 0.24f, 0, 0x0A1218, 36, 32);
    return m;
}
// tyre (torus), rim, das spoke, brake disc; x dhuri
inline Mesh alloyWheel() {
    Mesh m;
    auto ring = [&](float radius, float tube, float wide, unsigned rgb, int around, int round) {
        auto put = [&](int i, int k) {
            const float a = i * 6.2831853f / around, b = k * 6.2831853f / round;
            const float r = radius + tube * std::cos(b), n[3] = {std::sin(b), std::sin(a) * std::cos(b), std::cos(a) * std::cos(b)};
            m.vertex(wide * std::sin(b), std::sin(a) * r, std::cos(a) * r, rgb, n);
        };
        for (int i = 0; i < around; i++)
            for (int k = 0; k < round; k++) { put(i, k); put(i + 1, k); put(i + 1, k + 1); put(i, k); put(i + 1, k + 1); put(i, k + 1); }
    };
    ring(0.31f, 0.08f, 0.16f, 0x0E0E10, 40, 16);
    ring(0.245f, 0.02f, 0.15f, 0xC9CED6, 40, 8);
    ring(0.06f, 0.035f, 0.15f, 0xC9CED6, 20, 8);
    ring(0.15f, 0.06f, 0.03f, 0x5A5E66, 28, 8);
    for (float x : {-0.125f, 0.125f})
        for (int i = 0; i < 10; i++) {
            const float a = i * 0.6283185f;
            auto at = [&](float r, float off, float* p) { p[0] = x; p[1] = std::sin(a + off) * r; p[2] = std::cos(a + off) * r; };
            float p[4][3];
            at(0.05f, -0.3f, p[0]); at(0.25f, -0.07f, p[1]); at(0.25f, 0.07f, p[2]); at(0.05f, 0.3f, p[3]);
            m.quad(p[0], p[1], p[2], p[3], 0xB4BAC4);
        }
    return m;
}
// shehar ke chaaron taraf pahaad, upar barf; naap 1 = andar ki seema
inline Mesh mountains() {
    Mesh m;
    const int around = 120, out = 7;
    auto rnd = [](int i, int k) { uint32_t h = static_cast<uint32_t>((i % 120) * 374761393 + k * 668265263); h = (h ^ (h >> 13)) * 1274126177u; return (h >> 24) / 255.0f; };
    auto point = [&](int i, int k, float* p) {
        const float a = i * 6.2831853f / around, t = static_cast<float>(k) / (out - 1);
        const float peak = 0.16f + 0.07f * std::sin(a * 7) + 0.05f * std::sin(a * 13 + 2) + 0.05f * rnd(i / 3, 9);
        const float r = 1 + t * 0.42f + (rnd(i, k) - 0.5f) * 0.03f;
        const float y = k == 0 || k == out - 1 ? -0.01f : std::sin(t * 3.14159f) * peak * (0.7f + 0.6f * rnd(i, k + 20));
        p[0] = std::cos(a) * r; p[1] = y; p[2] = std::sin(a) * r;
    };
    for (int i = 0; i < around; i++)
        for (int k = 0; k + 1 < out; k++) {
            float a[3], b[3], c[3], d[3];
            point(i, k, a); point(i + 1, k, b); point(i + 1, k + 1, c); point(i, k + 1, d);
            auto tint = [](const float* p, const float* q) { const float y = (p[1] + q[1]) / 2; return y > 0.17f ? 0xE6ECF2u : y > 0.1f ? 0x6F6A62u : y > 0.05f ? 0x55624Au : 0x46593Au; };
            m.triangle(a, c, b, tint(a, c)); m.triangle(a, d, c, tint(a, d));
        }
    return m;
}

// ---------- ped, jhaadi, ghaas: code se bane, kam triangle aur asli jaisa roop ----------
struct Rand { uint32_t s; float operator()() { s = s * 1664525u + 1013904223u; return (s >> 8) / 16777216.0f; } };
// atlas ke khane (col, row) ka uv wala vertex
inline void leafVertex(Mesh& m, const float* p, unsigned rgb, const float* n, int col, int row, float u, float v) {
    m.vertex(p[0], p[1], p[2], rgb, n);
    const uint16_t t[2] = {static_cast<uint16_t>((col + 0.004f + u * 0.992f) / 4 * 65535), static_cast<uint16_t>((row + 0.004f + v * 0.992f) / 4 * 65535)};
    memcpy(&m.bytes[m.bytes.size() - 4], t, 4);
}
inline unsigned shade(unsigned rgb, float k) {
    unsigned out = 0;
    for (int shift = 16; shift >= 0; shift -= 8) out |= static_cast<unsigned>(std::fmin(255.0f, ((rgb >> shift) & 255) * k)) << shift;
    return out;
}
// patton ka ek chaukor: beech, do disha (a, b), roshni ke liye normal
inline void card(Mesh& m, const float* c, const float* a, const float* b, const float* n, unsigned rgb, int col) {
    float p[4][3];
    for (int k = 0; k < 3; k++) { p[0][k] = c[k] - a[k] - b[k]; p[1][k] = c[k] + a[k] - b[k]; p[2][k] = c[k] + a[k] + b[k]; p[3][k] = c[k] - a[k] + b[k]; }
    const float uv[4][2] = {{0, 1}, {1, 1}, {1, 0}, {0, 0}};
    for (int i : {0, 1, 2, 0, 2, 3}) leafVertex(m, p[i], rgb, n, col, 0, uv[i][0], uv[i][1]);
}
// patli hoti tehni (a se b tak), chhaal ke saath
inline void limb(Mesh& m, const float* a, const float* b, float ra, float rb) {
    const int sides = 7;
    for (int i = 0; i < sides; i++) {
        float p[4][3], n[4][3];
        const float turn[2] = {i * 6.2831853f / sides, (i + 1) * 6.2831853f / sides};
        for (int k = 0; k < 4; k++) {
            const float t = turn[k == 1 || k == 2], r = k < 2 ? ra : rb;
            const float* at = k < 2 ? a : b;
            n[k][0] = std::cos(t); n[k][1] = 0; n[k][2] = std::sin(t);
            p[k][0] = at[0] + n[k][0] * r; p[k][1] = at[1]; p[k][2] = at[2] + n[k][2] * r;
        }
        const float uv[4][2] = {{i / 7.0f, 1}, {(i + 1) / 7.0f, 1}, {(i + 1) / 7.0f, 0}, {i / 7.0f, 0}};
        for (int k : {0, 1, 2, 0, 2, 3}) leafVertex(m, p[k], 0x8C928C, n[k], 0, 2, uv[k][0], uv[k][1]);
    }
}
// ghana chhatar: gole ke andar bikhre patte; neeche aur andar gehre
inline void crown(Mesh& m, Rand& r, const float* mid, float wide, float tall, int cards, float size, unsigned green) {
    for (int i = 0; i < cards; i++) {
        float d[3];
        float l;
        do { d[0] = r() * 2 - 1; d[1] = r() * 2 - 1; d[2] = r() * 2 - 1; l = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]); } while (l > 1 || l < 0.2f);
        const float c[3] = {mid[0] + d[0] * wide, mid[1] + d[1] * tall, mid[2] + d[2] * wide};
        const float yaw = r() * 6.283f, tilt = (r() - 0.5f) * 1.6f, s = size * (0.75f + r() * 0.5f);
        const float a[3] = {std::cos(yaw) * s, 0, std::sin(yaw) * s};
        const float b[3] = {-std::sin(yaw) * std::sin(tilt) * s, std::cos(tilt) * s, std::cos(yaw) * std::sin(tilt) * s};
        float n[3] = {d[0] / l, d[1] / l * 0.6f + 0.4f, d[2] / l};
        const float nl = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        for (float& k : n) k /= nl;
        card(m, c, a, b, n, shade(green, 0.55f + 0.4f * (d[1] + 1) / 2 + 0.25f * l + (r() - 0.5f) * 0.25f), 1);
    }
}
inline Mesh broadTree(uint32_t seed, float height, float wide, unsigned green) {
    Mesh m;
    Rand r{seed};
    const float base[3] = {0, 0, 0}, flare[3] = {0, height * 0.06f, 0}, fork[3] = {(r() - 0.5f) * 0.3f, height * 0.42f, (r() - 0.5f) * 0.3f};
    limb(m, base, flare, 0.42f, 0.27f);
    limb(m, flare, fork, 0.27f, 0.2f);
    for (int i = 0; i < 4; i++) {
        const float a = i * 1.571f + r(), out = wide * (0.45f + r() * 0.3f);
        const float end[3] = {std::cos(a) * out, height * (0.62f + r() * 0.14f), std::sin(a) * out};
        limb(m, fork, end, 0.14f, 0.05f);
        crown(m, r, end, wide * 0.55f, height * 0.13f, 26, 0.62f, green);
    }
    const float top[3] = {0, height * 0.8f, 0};
    limb(m, fork, top, 0.18f, 0.05f);
    crown(m, r, top, wide * 0.75f, height * 0.19f, 55, 0.68f, green);
    return m;
}
inline Mesh pineTree(uint32_t seed, float height) {
    Mesh m;
    Rand r{seed};
    const float base[3] = {0, 0, 0}, top[3] = {0, height * 0.94f, 0};
    limb(m, base, top, 0.28f, 0.03f);
    const int tiers = 11;
    for (int t = 0; t < tiers; t++) {
        const float f = static_cast<float>(t) / (tiers - 1), y = height * (0.24f + 0.7f * f), reach = 2.1f * (1 - f) + 0.35f;
        for (int i = 0; i < 7; i++) {
            const float a = i * 0.8976f + t * 0.5f + r() * 0.3f, ca = std::cos(a), sa = std::sin(a);
            const float c[3] = {ca * reach * 0.5f, y - reach * 0.12f, sa * reach * 0.5f};
            const float along[3] = {ca * reach * 0.55f, -reach * 0.22f, sa * reach * 0.55f}, side[3] = {-sa * reach * 0.34f, 0, ca * reach * 0.34f};
            const float n[3] = {ca * 0.5f, 0.86f, sa * 0.5f};
            // chaukor ka lamba kinara tehni ke saath
            card(m, c, side, along, n, shade(0xC8E0B0, 0.7f + 0.4f * f + r() * 0.2f), 2);
        }
    }
    const float tip[3] = {0, height * 0.95f, 0}, a[3] = {0.25f, 0, 0}, b[3] = {0, 0.4f, 0}, n[3] = {0, 1, 0};
    card(m, tip, a, b, n, 0xD8F0C0, 2);
    return m;
}
inline Mesh bush(uint32_t seed) {
    Mesh m;
    Rand r{seed};
    const float mid[3] = {0, 0.5f, 0};
    crown(m, r, mid, 0.75f, 0.42f, 42, 0.28f, 0xE8F0C0);
    return m;
}
inline Mesh grassClump(uint32_t seed) {
    Mesh m;
    Rand r{seed};
    const float n[3] = {0, 1, 0};
    for (int i = 0; i < 22; i++) {
        const float a = r() * 6.283f, d = std::sqrt(r()) * 0.55f, turn = r() * 6.283f, h = 0.22f + r() * 0.4f, lean = (r() - 0.5f) * 0.3f;
        const float x = std::cos(a) * d, z = std::sin(a) * d, wx = std::cos(turn) * 0.028f, wz = std::sin(turn) * 0.028f;
        const float left[3] = {x - wx, 0, z - wz}, right[3] = {x + wx, 0, z + wz}, tip[3] = {x - wz * lean * 30, h, z + wx * lean * 30};
        const unsigned tone = r() > 0.8f ? 0xA8A04C : 0x7C9C3C;
        m.vertex(left[0], left[1], left[2], shade(tone, 0.55f), n);
        m.vertex(right[0], right[1], right[2], shade(tone, 0.55f), n);
        m.vertex(tip[0], tip[1], tip[2], shade(tone, 1.3f), n);
    }
    return m;
}
}  // namespace gfx
