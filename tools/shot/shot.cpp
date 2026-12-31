// Game ka asli renderer bina phone ke chalao aur PPM screenshot likho. ./run.sh dekho.
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <cstdio>
#include <string>
#include "../../app/src/main/cpp/native.cpp"

const int W = 960, H = 440;
static std::vector<uint8_t> readFile(const std::string& p) {
    std::vector<uint8_t> v; FILE* f = fopen(p.c_str(), "rb"); if (!f) return v;
    int c; while ((c = fgetc(f)) != EOF) v.push_back(c); fclose(f); return v;
}
static void save(const char* name) {
    std::vector<uint8_t> px(W * H * 4);
    glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    FILE* f = fopen(name, "wb"); fprintf(f, "P6 %d %d 255\n", W, H);
    for (int y = H - 1; y >= 0; y--) for (int x = 0; x < W; x++) fwrite(&px[(y * W + x) * 4], 1, 3, f);
    fclose(f);
}
static GLuint texture(const std::string& path) {  // 12 byte: w, h, channel; phir pixel
    auto d = readFile(path); if (d.size() < 12) return 0;
    int w, h, n; memcpy(&w, &d[0], 4); memcpy(&h, &d[4], 4); memcpy(&n, &d[8], 4);
    const GLenum fmt = n == 4 ? GL_RGBA : GL_RGB;
    GLuint id; glGenTextures(1, &id); glBindTexture(GL_TEXTURE_2D, id);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, fmt, w, h, 0, fmt, GL_UNSIGNED_BYTE, &d[12]);
    glGenerateMipmap(GL_TEXTURE_2D); return id;
}
#include "scenes.h"

int main() {
    auto getDisplay = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT"));
    EGLDisplay dpy = getDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
    eglInitialize(dpy, nullptr, nullptr); eglBindAPI(EGL_OPENGL_ES_API);
    const EGLint attr[] = {EGL_RENDERABLE_TYPE, 0x40, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_NONE};
    EGLConfig cfg; EGLint n; eglChooseConfig(dpy, attr, &cfg, 1, &n);
    const EGLint ctxAttr[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    EGLContext ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctxAttr);
    eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx);
    GLuint fbo, color, depth;
    glGenFramebuffers(1, &fbo); glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glGenRenderbuffers(1, &color); glBindRenderbuffer(GL_RENDERBUFFER, color); glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, W, H);
    glGenRenderbuffers(1, &depth); glBindRenderbuffer(GL_RENDERBUFFER, depth); glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT16, W, H);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, color);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth);

    // models.bin ko bina JNI ke padho
    auto v = readFile("app/src/main/assets/models.bin");
    size_t o = 0; auto u32 = [&]() { uint32_t x; memcpy(&x, &v[o], 4); o += 4; return x; };
    for (uint32_t i = 0, count = u32(); i < count; i++) { size_t b = size_t(u32()) * STRIDE; meshData.emplace_back(v.begin() + o, v.begin() + o + b); o += b; }
    { auto g = readFile("app/src/main/assets/guns.bin"); gunsAt = static_cast<int>(meshData.size()); appendMeshes(g); }
    setupGl();
    loadTextures();
    screenW = W; screenH = H; aspect = float(W) / H;
    scenes();
    printf("GL error: %d\n", glGetError());
}
