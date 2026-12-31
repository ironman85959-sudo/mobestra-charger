// GLES 3 ke shader, frame buffer aur jod-tod wale mesh (gaadi, pahiya, pahaad).
#pragma once
#include <GLES3/gl3.h>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace gfx {

const float SUN[3] = {0.377f, 0.743f, -0.553f};  // HDRI me sooraj ki disha
enum Material { PLAIN = 0, FACADE = 1, ASPHALT = 2, GRASSLAND = 3, WATER = 4, PAINT = 5, CONCRETE = 6, GLASS = 7, CLOTH = 8 };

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
uniform mat4 m, w; uniform vec4 c; uniform float usePal; uniform vec3 pal[14];
in vec3 p; in vec4 col; in vec3 nrm; in vec2 tc;
out vec3 v, P, N; out vec2 at; out float depthW; flat out int reg;
void main(){
  vec3 base = col.rgb;
  reg = 0;
  if (usePal > 0.5) { reg = int(col.a * 255.0 + 0.5); if (reg > 0) base = pal[reg]; }
  v = base * c.rgb; at = tc;
  P = (w * vec4(p, 1.0)).xyz;
  // naap badalne par normal sahi rahe
  mat3 r = mat3(w);
  N = r * (nrm / max(vec3(dot(r[0], r[0]), dot(r[1], r[1]), dot(r[2], r[2])), vec3(1e-6)));
  gl_Position = m * vec4(p, 1.0); depthW = gl_Position.w;
})";

const char* const WORLD_FS = R"(#version 300 es
precision highp float; precision highp sampler2DShadow;
uniform vec4 c; uniform sampler2D noiseT, photoT, atlasT, envT, reflT, charT, fabricT; uniform float usePal, camo; uniform sampler2DShadow shadowT;
uniform float k, h, u, time, wet, clipY, shadowOn, reflOn, rain; uniform int mat;
uniform vec3 eye, sunDir; uniform mat4 lightVP; uniform vec2 screen;
in vec3 v, P, N; in vec2 at; in float depthW; flat in int reg;
out vec4 frag;

float noise(vec2 q) { return texture(noiseT, q).r; }
vec3 sky(vec3 d, float blur) {
  vec2 uv = vec2(atan(d.x, -d.z) * 0.15915 + 0.5, clamp(1.0 - asin(clamp(d.y, 0.0, 1.0)) * 0.63662, 0.01, 0.975));
  vec3 s = textureLod(envT, uv, blur).rgb;
  if (d.y < 0.0) s = mix(s, vec3(0.22, 0.21, 0.19), clamp(-d.y * 5.0, 0.0, 1.0));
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
  vec4 x = texture(atlasT, at);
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
    albedo = t * clamp(dot(v, vec3(0.45)), 0.35, 1.2) * 1.05;
    height = dot(t, vec3(0.33)); strength = 0.05;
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
  } else if (mat == 5) {
    mirror = 0.04 + 0.35 * pow(1.0 - max(dot(n, V), 0.0), 3.0); gloss = 1.0; rough = 1.5;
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
  vec3 col = albedo * (ambient + vec3(1.02, 0.90, 0.70) * sun);
  vec3 H = normalize(sunDir + V);
  col += vec3(1.0, 0.9, 0.75) * pow(max(dot(n, H), 0.0), mix(12.0, 160.0, gloss)) * gloss * sun;
  if (mirror > 0.001) col = mix(col, sky(reflect(-V, n), rough), mirror);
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
uniform highp vec4 c; uniform highp float usePal; uniform sampler2D noiseT, photoT, atlasT, charT, fabricT, envT; uniform float camo, k, h, u;
uniform highp float time; uniform int mat; uniform highp vec3 eye; uniform vec3 sunDir;
in vec3 v; in highp vec3 P; in vec3 N; in highp vec2 at; in highp float depthW; flat in int reg;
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
  vec4 x = person ? vec4(1.0) : texture(atlasT, at);
  if (x.a < 0.45) discard;
  vec3 n = normalize(N);
  float mirror = 0.0;
  highp vec2 uv = mix((P.xz + P.yy) * 0.22, vec2(P.x + P.z, -P.y) * 0.4, u);
  vec3 albedo = v * x.rgb;
  if (h > 0.5) albedo = texture(photoT, uv).rgb * clamp(dot(v, vec3(0.45)), 0.35, 1.2) * 1.05;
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
  vec3 col = albedo * (ambient + vec3(0.92, 0.82, 0.64) * sun);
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
precision highp float; uniform sampler2D t; uniform vec3 fw, rt, up; uniform float rain, time; in vec2 uv; out vec4 frag;
void main(){
  vec3 d = normalize(fw + rt * (uv.x * 2.0 - 1.0) + up * (uv.y * 2.0 - 1.0));
  vec2 q = vec2(atan(d.x, -d.z) * 0.15915 + 0.5, clamp(1.0 - asin(clamp(d.y, 0.0, 1.0)) * 0.63662, 0.01, 0.975));
  // textureLod: atan ke jod par lakeer na aaye
  vec3 s = textureLod(t, q, 0.0).rgb;
  s = mix(s, textureLod(t, vec2(q.x, 0.97), 5.0).rgb, clamp(1.0 - d.y * 9.0, 0.0, 1.0));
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
      for (int i = 0; i < 4; i++) {
        float a = turn + float(i) * 1.571, r = reach * (0.3 + 0.7 * fract(float(i) * 0.618));
        vec2 o = vec2(cos(a), sin(a)) * r * texel;
        float a1 = d - depth(uv + o), a2 = d - depth(uv - o);
        // dono taraf ka ausat: dhalaan par jhootha andhera nahi
        float mid = (a1 + a2) * 0.5;
        occ += smoothstep(0.02, 0.35, mid) * (1.0 - smoothstep(0.8, 2.0, mid));
      }
      col *= 1.0 - occ / 4.0 * 0.62 * (1.0 - smoothstep(40.0, 70.0, d));
    }
    if (sunSeen > 0.0) {  // volumetric: sooraj se kirnein
      vec2 step_ = (sunAt - uv) / 12.0, q = uv + step_ * rand(uv * 311.0 + time);
      float light = 0.0, fade = 1.0;
      for (int i = 0; i < 12; i++) {
        if (q.x > 0.0 && q.x < 1.0 && q.y > 0.0 && q.y < 1.0) light += step(0.99999, texture(depthT, q).r) * fade;
        q += step_; fade *= 0.9;
      }
      col += vec3(1.0, 0.82, 0.55) * light / 12.0 * 0.55 * sunSeen * (1.0 - smoothstep(0.1, 1.1, distance(uv, sunAt))) * smoothstep(8.0, 45.0, d);  // paas ki cheezon (character) par dhundh nahi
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
// imarat ka saamaan: dukaan, chhajja, board, darwaza, balcony, AC, paani ki tanki
// har deewar par (u = deewar ke saath, y = oonchai, o = bahar) me dibbe
inline void wallBox(Mesh& m, int face, float hx, float hz, float u, float y, float o, float w, float h, float t, unsigned rgb) {
    auto at = [&](int i, float* p) {
        const float a = u + (i & 1 ? w : -w) / 2, b = y + (i & 2 ? h : -h) / 2, c = o + (i & 4 ? t : -t) / 2;
        const float x = face == 0 ? a : face == 1 ? -a : face == 2 ? hx + c : -(hx + c);
        const float z = face == 0 ? hz + c : face == 1 ? -(hz + c) : face == 2 ? -a : a;
        p[0] = x; p[1] = b; p[2] = z;
    };
    float p[8][3];
    for (int i = 0; i < 8; i++) at(i, p[i]);
    const int sides[5][4] = {{4, 5, 7, 6}, {5, 1, 3, 7}, {0, 4, 6, 2}, {6, 7, 3, 2}, {0, 1, 5, 4}};
    for (const auto& q : sides) m.quad(p[q[0]], p[q[1]], p[q[2]], p[q[3]], rgb);
}
inline Mesh facade(float width, float depth, float height, int seed) {
    Mesh m;
    const float hx = width / 2, hz = depth / 2;
    const unsigned awning[5] = {0xC0392B, 0x1F7A5C, 0x2456A6, 0xD98E04, 0x7D3C98};
    const unsigned board[5] = {0x1B1F27, 0x8E1B1B, 0x0F4C5C, 0x2F2F6B, 0x3D5A1E};
    for (int face = 0; face < 4; face++) {
        const float len = face < 2 ? width : depth;
        const int bays = std::max(2, static_cast<int>(len / 4.6f));
        const float s = len / bays;
        auto add = [&](float u, float y, float o, float w, float h, float t, unsigned rgb) { wallBox(m, face, hx, hz, u, y, o, w, h, t, rgb); };
        for (int i = 0; i <= bays; i++) add(-len / 2 + i * s, 1.6f, 0.06f, 0.34f, 3.2f, 0.16f, 0xD6D0C4);  // khambe
        for (int i = 0; i < bays; i++) {
            const float c = -len / 2 + (i + 0.5f) * s;
            const int k = (seed + face * 3 + i) % 5;
            add(c - s * 0.26f, 1.15f, 0.04f, 1.1f, 2.3f, 0.08f, 0x4A2F1C);   // darwaza
            add(c - s * 0.26f + 0.36f, 1.1f, 0.11f, 0.09f, 0.09f, 0.06f, 0xD4AF37);
            add(c + s * 0.14f, 0.3f, 0.12f, s * 0.42f, 0.6f, 0.24f, 0x6B665E);  // counter
            for (int j = 0; j < 3; j++) add(c + s * 0.14f + (j - 1) * s * 0.12f, 0.74f, 0.14f, 0.3f, 0.26f, 0.2f, awning[(k + j + 1) % 5]);  // saamaan
            for (int j = 0; j < 6; j++) {  // dhaari wala dhalta chhajja
                const float u0 = c + (j - 3) * s * 0.14f, u1 = u0 + s * 0.14f;
                auto at = [&](float u, float y, float o, float* p) {
                    p[0] = face == 0 ? u : face == 1 ? -u : face == 2 ? hx + o : -(hx + o);
                    p[1] = y;
                    p[2] = face == 0 ? hz + o : face == 1 ? -(hz + o) : face == 2 ? -u : u;
                };
                const unsigned color = j % 2 ? 0xEDE8DC : awning[k];
                float q[6][3];
                at(u0, 3.05f, 0.0f, q[0]); at(u1, 3.05f, 0.0f, q[1]); at(u1, 2.6f, 0.95f, q[2]);
                at(u0, 2.6f, 0.95f, q[3]); at(u0, 2.42f, 0.95f, q[4]); at(u1, 2.42f, 0.95f, q[5]);
                m.quad(q[3], q[2], q[1], q[0], color);
                m.quad(q[4], q[5], q[2], q[3], color);
            }
            add(c, 3.92f, 0.12f, s * 0.82f, 0.72f, 0.12f, board[(k + 2) % 5]);  // naam ka board
            add(c, 4.3f, 0.14f, s * 0.86f, 0.06f, 0.14f, 0xD4AF37);
            const int letters = 4 + (k + i) % 3;
            for (int j = 0; j < letters; j++) {
                const float lx = c + (j - (letters - 1) / 2.0f) * s * 0.11f;
                add(lx, 3.92f, 0.19f, s * 0.07f, 0.38f, 0.04f, 0xF5F1E6);
            }
            for (int floor = 2; floor * 3.2f < std::fmin(height - 2.5f, 23.0f); floor++) {
                const float y = floor * 3.2f;
                if ((i + floor + seed) % 2 == 0) {  // balcony
                    add(c, y + 0.1f, 0.45f, 2.3f, 0.14f, 0.9f, 0xC4BEB2);
                    add(c, y + 1.05f, 0.87f, 2.3f, 0.08f, 0.08f, 0x2C3036);
                    for (int j = 0; j < 4; j++) add(c - 1.11f + j * 0.74f, y + 0.6f, 0.87f, 0.05f, 0.86f, 0.05f, 0x2C3036);
                    for (float side : {-1.11f, 1.11f}) add(c + side, y + 1.05f, 0.45f, 0.06f, 0.08f, 0.84f, 0x2C3036);
                    if ((i + floor) % 3 == 0) { add(c + 0.7f, y + 0.36f, 0.6f, 0.34f, 0.36f, 0.34f, 0x9A4F2E); add(c + 0.7f, y + 0.68f, 0.6f, 0.48f, 0.34f, 0.46f, 0x3F7A32); }  // gamla
                } else if ((i + floor * 3 + face) % 3 == 0) {  // AC
                    add(c + 0.5f, y + 0.55f, 0.22f, 0.95f, 0.55f, 0.42f, 0xD9DBDD);
                    add(c + 0.5f, y + 0.55f, 0.45f, 0.72f, 0.36f, 0.04f, 0x6E747A);
                }
            }
        }
        add(-len / 2 + 0.55f, height / 2, 0.09f, 0.16f, height, 0.16f, 0x55606A);  // paani ka pipe
        if (face > 1) add(0, height + 0.3f, -0.2f, len, 0.6f, 0.4f, 0xD8D4CC);    // chhat ki mundher
    }
    // chhat par paani ki tanki (oonchi imarat par upar wala hissa hota hai)
    if (height <= 28) {
        for (float sx : {-0.7f, 0.7f}) for (float sz : {-0.7f, 0.7f}) wallBox(m, 0, 0, 0, hx * 0.5f + sx, height + 0.7f, -hz * 0.45f + sz, 0.14f, 1.4f, 0.14f, 0x55585C);
        wallBox(m, 0, 0, 0, hx * 0.5f, height + 2.2f, -hz * 0.45f, 1.9f, 1.6f, 1.9f, seed % 2 ? 0x22262B : 0x2D6DA8);
        wallBox(m, 0, 0, 0, hx * 0.5f, height + 3.08f, -hz * 0.45f, 0.7f, 0.18f, 0.7f, 0x15171A);
    }
    return m;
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
