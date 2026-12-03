// Nintendo Switch platform layer (libnx + mesa EGL): OpenGL 3.3 core on the default
// window (1280x720 handheld, 1920x1080 docked, like official software: switchbrew notes there is
// no way to read the TV mode, apps pick the size from the operation mode), controller input through the libnx pad API, audio through SDL2.
// A presenter thread owns the window surface and
// swaps; the renderer context shares objects with it and is made current (surfaceless)
// by whichever emulation thread does GX work.
#include "glad.h"
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <switch.h>
#include <SDL2/SDL.h>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <cmath>
#include <algorithm>
#include <atomic>
#include <mutex>
#include <condition_variable>
#include <unistd.h>
#include "gx_render.h"
#include "config.h"
#include "hostinput.h"
#include "overlay.h"
#include "audio_ring.h"
#include "host_thread.h"
#include "switch_sys.h"

namespace {
EGLDisplay g_dpy = EGL_NO_DISPLAY;
EGLSurface g_surf = EGL_NO_SURFACE;
EGLContext g_present_ctx = EGL_NO_CONTEXT, g_glc = EGL_NO_CONTEXT;
SDL_AudioDeviceID g_audio = 0;
PadState g_pad;
GLuint g_present_fbo = 0;
EGLConfig g_egl_cfg = nullptr;
#ifdef __SWITCH2__
std::atomic<int> g_win_w{1920}, g_win_h{1080};
#else
std::atomic<int> g_win_w{1280}, g_win_h{720};
#endif
std::atomic<bool> g_resize{false};        // dock/undock seen by the UI thread, handled by the presenter
std::atomic<uint64_t> g_swap_ticks{0}, g_present_ticks{0};   // time in eglSwapBuffers / whole present (perf log)
std::atomic<uint64_t> g_scale_ticks{0}, g_overlay_ticks{0};  // present parts: clear + scaler draw / overlay_draw
bool g_single = false;                    // no object sharing between contexts: present on the GX thread
struct Slot { GLuint tex = 0; int w = 0, h = 0; GLsync fence = nullptr; };
Slot g_slots[3];
int g_ready = -1, g_showing = -1;
std::mutex g_pm;
std::condition_variable g_pcv;
thread_local bool t_current = false;
std::atomic<int> g_ui_state{0};          // 0 starting, 1 ready, -1 failed
std::atomic<bool> g_vsync_dirty{false};
void present_thread();
}  // namespace
std::atomic<unsigned long> g_ui_polls{0};
static std::atomic<unsigned long> g_presents{0}, g_swaps{0};
// line buffering only hands data to the FS sysmodule; fsync makes it reach the SD card
static void log_sync() { fflush(stderr); fsync(fileno(stderr)); }

static bool mode_docked() { return appletGetOperationMode() == AppletOperationMode_Console; }
// NWindow dimensions can't change while buffers are registered, i.e. while an EGL surface exists
static void set_window_size(bool docked) {
#ifdef __SWITCH2__
    // Let libounce follow the operation mode. Both modes stay at 1080p: the
    // 4K docked default would only make the final scaling pass four times more
    // expensive on a 2D game whose internal resolution is at most 1920x1584.
    Result rc = nwindowSetModeDimensions(nwindowGetDefault(), 1920, 1080, 1920, 1080);
    const u32 w = 1920, h = 1080;
    if (R_FAILED(rc)) fprintf(stderr, "[nx] nwindowSetModeDimensions %ux%u failed: %x\n", w, h, rc);
#else
    const u32 w = docked ? 1920 : 1280, h = docked ? 1080 : 720;
    Result rc = nwindowSetDimensions(nwindowGetDefault(), w, h);
    if (R_FAILED(rc)) fprintf(stderr, "[nx] nwindowSetDimensions %ux%u failed: %x\n", w, h, rc);
#endif
    g_win_w = (int)w; g_win_h = (int)h;
    fprintf(stderr, "[nx] %s: window %ux%u\n", docked ? "docked" : "handheld", w, h);
}

static bool egl_create() {
    g_dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (!g_dpy || !eglInitialize(g_dpy, nullptr, nullptr)) { fprintf(stderr, "[egl] init failed %x\n", eglGetError()); return false; }
    if (!eglBindAPI(EGL_OPENGL_API)) { fprintf(stderr, "[egl] no desktop GL %x\n", eglGetError()); return false; }
    static const EGLint ca[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
                                EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
                                EGL_DEPTH_SIZE, 0, EGL_STENCIL_SIZE, 0, EGL_NONE};
    EGLConfig cfg; EGLint n = 0;
    if (!eglChooseConfig(g_dpy, ca, &cfg, 1, &n) || n < 1) { fprintf(stderr, "[egl] no config %x\n", eglGetError()); return false; }
    // the setup console (framebufferCreate/Close) leaves the default window with no size, and EGL
    // then reports a 0x0 surface: every frame was drawn into a 0x0 viewport (black screen)
    g_egl_cfg = cfg;
    g_docked = mode_docked();
    set_window_size(g_docked);
    g_surf = eglCreateWindowSurface(g_dpy, cfg, (EGLNativeWindowType)nwindowGetDefault(), nullptr);
    if (!g_surf) { fprintf(stderr, "[egl] window surface failed %x\n", eglGetError()); return false; }
    static const EGLint cx[] = {EGL_CONTEXT_MAJOR_VERSION_KHR, 3, EGL_CONTEXT_MINOR_VERSION_KHR, 3,
                                EGL_CONTEXT_OPENGL_PROFILE_MASK_KHR, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT_KHR, EGL_NONE};
    g_present_ctx = eglCreateContext(g_dpy, cfg, EGL_NO_CONTEXT, cx);                 // presenter
    if (!g_present_ctx) { fprintf(stderr, "[egl] context failed %x\n", eglGetError()); return false; }
    g_glc = eglCreateContext(g_dpy, cfg, g_present_ctx, cx);                         // renderer (shared objects)
    if (!g_glc) { fprintf(stderr, "[egl] shared context failed %x\n", eglGetError()); return false; }
    if (!eglMakeCurrent(g_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, g_glc)) {
        fprintf(stderr, "[egl] surfaceless MakeCurrent failed %x (EGL_KHR_surfaceless_context missing?)\n", eglGetError());
        return false;
    }
    if (!gl_load([](const char* name) { return (void*)eglGetProcAddress(name); })) return false;
    fprintf(stderr, "[gl] %s | %s\n", glGetString(GL_RENDERER), glGetString(GL_VERSION));
    {   // the threaded presenter needs textures and syncs shared between the two contexts. On the
        // Switch's mesa they were not (the presenter sampled its own font texture instead of the frame).
        GLuint t = 0;
        glGenTextures(1, &t); glBindTexture(GL_TEXTURE_2D, t); glBindTexture(GL_TEXTURE_2D, 0);
        glFinish();
        bool shared = false;
        if (eglMakeCurrent(g_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, g_present_ctx)) {
            shared = glIsTexture(t) == GL_TRUE;
            eglMakeCurrent(g_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, g_glc);
        }
        glDeleteTextures(1, &t);
        // Always single-context: mesa's nouveau (nvc0) driver is not safe with two contexts used from
        // two threads at once. The threaded presenter crashed in nvc0_bufctx_fence (overlay draw)
        // while the GX thread was in glFlush on the other context.
        g_single = true;
        fprintf(stderr, "[nx] context sharing %s; presenting on the GX thread (single context)\n",
                shared ? "works" : "missing");
    }
    log_sync();
    eglMakeCurrent(g_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);           // free for the emulation threads
    return true;
}

static bool ui_create() {
    switch_status_end();   // the setup console (if any) owns the window until now
    if (!egl_create()) return false;
    if (SDL_Init(SDL_INIT_AUDIO) == 0) {
        SDL_AudioSpec want = {}, have = {};
        want.freq = 32000; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 512;
        want.callback = [](void*, Uint8* stream, int len) { audio_ring_pull((int16_t*)stream, len / 4); };
        g_audio = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);   // SDL converts to the device rate
        if (g_audio) SDL_PauseAudioDevice(g_audio, 0);
    }
    if (!g_audio) fprintf(stderr, "[audio] no output: %s\n", SDL_GetError());
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&g_pad);
    return true;
}

static void apply_action(int a) {
    if (a == OV_VSYNC) g_vsync_dirty = true;
    else if (a == OV_QUIT) { config_save(); switch_quit(0); }
    // OV_FULLSCREEN: always full screen here
}

static float stick(s32 v) {
    float f = v / 32767.f;
    const float dz = 0.2f;   // dead zone
    if (std::fabs(f) < dz) return 0.f;
    return std::max(-1.f, std::min(1.f, (f > 0 ? f - dz : f + dz) / (1 - dz)));
}

// Input pump (UI thread). Face buttons are mapped by label (A = the Wii's 2 / confirm);
// swap_ab_xy maps them by position instead.
static void ui_poll() {
    if (!appletMainLoop()) { config_save(); switch_quit(0); }
    {   // appletMainLoop keeps the operation mode up to date (OperationModeChanged message)
        bool d = mode_docked();
        if (d != g_docked.load()) { g_docked = d; g_resize = true; }   // the renderer follows config_render_scale()
    }
    padUpdate(&g_pad);
    const u64 held = padGetButtons(&g_pad), down = padGetButtonsDown(&g_pad);
    // Classic Controller has the Switch's layout (A right, B bottom, X top, Y left): never swapped
    const bool sw = g_cfg.swap_ab_xy && g_cfg.controls != "classic";
    const u64 bA = sw ? HidNpadButton_B : HidNpadButton_A, bB = sw ? HidNpadButton_A : HidNpadButton_B;
    const u64 bX = sw ? HidNpadButton_Y : HidNpadButton_X, bY = sw ? HidNpadButton_X : HidNpadButton_Y;

    // overlay: + and - together toggles it; while open the d-pad / A / B drive it
    if ((down & (HidNpadButton_Plus | HidNpadButton_Minus)) &&
        (held & HidNpadButton_Plus) && (held & HidNpadButton_Minus)) overlay_toggle();
    else if (overlay_open()) {
        int key = -1;
        if (down & HidNpadButton_Up) key = OV_KEY_UP;
        else if (down & HidNpadButton_Down) key = OV_KEY_DOWN;
        else if (down & HidNpadButton_Left) key = OV_KEY_LEFT;
        else if (down & HidNpadButton_Right) key = OV_KEY_RIGHT;
        else if (down & bA) key = OV_KEY_OK;
        else if (down & bB) key = OV_KEY_BACK;
        if (key >= 0) apply_action(overlay_input(key));
    }

    uint32_t b = 0;
    if (held & HidNpadButton_Up) b |= IN_UP;
    if (held & HidNpadButton_Down) b |= IN_DOWN;
    if (held & HidNpadButton_Left) b |= IN_LEFT;
    if (held & HidNpadButton_Right) b |= IN_RIGHT;
    if (held & bA) b |= IN_SOUTH;
    if (held & bB) b |= IN_EAST;
    if (held & bX) b |= IN_WEST;
    if (held & bY) b |= IN_NORTH;
    if (held & HidNpadButton_L) b |= IN_L1;
    if (held & HidNpadButton_R) b |= IN_R1;
    if (held & HidNpadButton_ZL) b |= IN_L2;
    if (held & HidNpadButton_ZR) b |= IN_R2;
    if (held & HidNpadButton_Plus) b |= IN_START;
    if (held & HidNpadButton_Minus) b |= IN_BACK;
    // no Wii HOME button: the left stick click opened the game's HOME Menu by accident, and its
    // "Wii Menu" choice can't work here (the Switch's own HOME button covers that)
    if (held & HidNpadButton_StickR) b |= IN_TURBO;
    HidAnalogStickState l = padGetStickPos(&g_pad, 0), r = padGetStickPos(&g_pad, 1);
    float lx = stick(l.x), ly = stick(l.y), rx = stick(r.x), ry = stick(r.y);
    float lt = (b & IN_L2) ? 1.f : 0.f, rt = (b & IN_R2) ? 1.f : 0.f;
    if (overlay_open()) { b = 0; lx = ly = rx = ry = lt = rt = 0; }   // the menu owns the controls while open
    g_host_input.lx = lx; g_host_input.ly = ly;
    g_host_input.rx = rx; g_host_input.ry = ry;
    g_host_input.lt = lt; g_host_input.rt = rt;
    g_host_input.buttons = b;
}

static void ui_thread() {
    if (!ui_create()) { g_ui_state = -1; return; }
    if (!g_single) host_thread_spawn(present_thread, 512u << 10, HOST_CORE_IO);
    g_ui_state = 1;
    for (;;) {
        ui_poll();
        g_ui_polls++;
        if (g_ui_polls % 250 == 1) switch_cpu_clock_update();   // about once a second
        extern int g_log_level;
        if (g_log_level >= 2 && g_ui_polls % 500 == 0) {   // present stats + log fsync every 2 s (log level Full)
            static unsigned long p0 = 0; static uint64_t sw0 = 0, pr0 = 0, sc0 = 0, ov0 = 0;
            unsigned long p = g_presents.load(); uint64_t sw = g_swap_ticks.load(), pr = g_present_ticks.load();
            uint64_t sc = g_scale_ticks.load(), ov = g_overlay_ticks.load();
            unsigned long n = p > p0 ? p - p0 : 1;
            // CPU time per part; GL is asynchronous, so a wait for a free swapchain buffer shows up in
            // whichever call blocks (usually the clear/scaler draw or the swap). state = GL state save/restore.
            double tp = armTicksToNs(pr - pr0) / 1e6 / n, tsw = armTicksToNs(sw - sw0) / 1e6 / n;
            double tsc = armTicksToNs(sc - sc0) / 1e6 / n, tov = armTicksToNs(ov - ov0) / 1e6 / n;
            fprintf(stderr, "[nx] %lus: frames from GX %lu, swaps %lu | per frame: present %.2f ms (scaler %.2f, overlay %.2f, swap %.2f, state %.2f)\n",
                    g_ui_polls / 250, p, g_swaps.load(), tp, tsc, tov, tsw, std::max(0.0, tp - tsc - tov - tsw));
            p0 = p; sw0 = sw; pr0 = pr; sc0 = sc; ov0 = ov;
            log_sync();
        }
        svcSleepThread(4000000LL);   // 250 Hz
    }
}

bool gl_platform_init(int, int) {
    host_thread_spawn(ui_thread, 256u << 10, HOST_CORE_IO);
    while (g_ui_state.load() == 0) svcSleepThread(1000000LL);
    if (g_ui_state.load() < 0) {
        switch_error("Could not start OpenGL (EGL). See gradius.log next to gradius.nro.");
        switch_quit(1);
    }
    gl_platform_make_current();
    return true;
}

void gl_platform_release() {
    if (!t_current) return;
    eglMakeCurrent(g_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    t_current = false;
}

void gl_platform_make_current() {
    if (t_current) return;
    // single context: keep the window surface bound, so presenting doesn't switch surfaces twice a
    // frame (each eglMakeCurrent with a different surface flushes and can wait for the GPU)
    EGLSurface s = g_single ? g_surf : EGL_NO_SURFACE;
    if (!eglMakeCurrent(g_dpy, s, s, g_glc)) {
        static int n = 0;
        if (n++ < 5) fprintf(stderr, "[gl] MakeCurrent failed: %x\n", eglGetError());
        return;
    }
    t_current = true;
}

void platform_audio_push(const int16_t* lr, int frames) {
    if (g_audio) audio_ring_push(lr, frames);
}

bool gl_platform_poll() { return true; }

static void present_direct(GLuint tex, int w, int h);
// Called on the thread doing GX work with the finished frame (top-down texture rows).
void gl_platform_present(unsigned tex, int w, int h) {
    if (g_presents++ == 0) { fprintf(stderr, "[nx] first frame from GX: tex %u %dx%d\n", tex, w, h); log_sync(); }
    if (g_single) { present_direct(tex, w, h); return; }
    if (!g_present_fbo) glGenFramebuffers(1, &g_present_fbo);
    static GLuint dst_fbo = 0;
    if (!dst_fbo) glGenFramebuffers(1, &dst_fbo);
    int s;
    {
        std::lock_guard<std::mutex> g(g_pm);
        for (s = 0; s < 3; s++) if (s != g_ready && s != g_showing) break;
    }
    Slot& sl = g_slots[s];
    if (!sl.tex || sl.w != w || sl.h != h) {
        if (!sl.tex) glGenTextures(1, &sl.tex);
        glBindTexture(GL_TEXTURE_2D, sl.tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        sl.w = w; sl.h = h;
    }
    glBindFramebuffer(GL_READ_FRAMEBUFFER, g_present_fbo);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, dst_fbo);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, sl.tex, 0);
    glDisable(GL_SCISSOR_TEST);
    glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    if (g_presents.load() <= 3) {
        GLenum rs = glCheckFramebufferStatus(GL_READ_FRAMEBUFFER), ds = glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER);
        fprintf(stderr, "[nx] present blit: read fbo %x draw fbo %x glerr %x\n", rs, ds, glGetError());
    }
    GLsync f = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    glFlush();
    {
        std::lock_guard<std::mutex> g(g_pm);
        if (g_ready >= 0 && g_slots[g_ready].fence) { glDeleteSync(g_slots[g_ready].fence); g_slots[g_ready].fence = nullptr; }
        sl.fence = f;
        g_ready = s;
    }
    g_pcv.notify_one();
}

// Final scaling to the window. u_mode = output_filter:
//   0 smooth: bilinear (box-filtered when shrinking)
//   1 sharp bilinear: nearest-looking pixels with one blended row of output pixels at each edge, so
//     non-integer scales (480 -> 720 lines) don't make some pixels wider than others
//   2 nearest
//   3 scanlines: sharp bilinear, each of the game's video lines darkened towards its top and bottom
//   4 CRT: scanlines plus an aperture-grille mask (R, G, B columns of screen pixels)
//   5 Scale2x (EPX): each pixel split in four, a quarter takes a neighbour's colour where two
//     neighbours agree, which rounds off stair steps in pixel art
// Shrinking (2x/3x render into a smaller window) uses the box filter in every mode: there are no
// visible source pixels to keep sharp. u_strength = scanline darkness 0..1, u_lines = video lines.
static GLuint g_scale_prog = 0, g_scale_vao = 0;
static GLint g_u_src = -1, g_u_scale = -1, g_u_rect = -1, g_u_mode = -1, g_u_lines = -1, g_u_strength = -1;
static void init_scaler() {
    const char* vs = "#version 330 core\nuniform vec4 u_rect; out vec2 uv;\n"
        "void main(){ vec2 p = vec2(gl_VertexID & 1, gl_VertexID >> 1); uv = vec2(p.x, p.y);\n"
        " vec2 q = u_rect.xy + p * u_rect.zw; gl_Position = vec4(q.x * 2.0 - 1.0, 1.0 - q.y * 2.0, 0.0, 1.0); }\n";
    const char* fs = "#version 330 core\n"
        "in vec2 uv; uniform sampler2D u_src; uniform vec2 u_scale; uniform int u_mode;\n"
        "uniform float u_lines; uniform float u_strength; out vec4 o;\n"
        "vec3 box(vec2 ts) {\n"
        " vec2 n = clamp(ceil(u_scale), vec2(1.0), vec2(4.0));\n"
        " vec2 fp = u_scale / ts;\n"
        " vec4 acc = vec4(0.0);\n"
        " for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++) {\n"
        "  if (float(i) >= n.x || float(j) >= n.y) continue;\n"
        "  vec2 off = (vec2(i, j) + 0.5) / n - 0.5;\n"
        "  acc += texture(u_src, uv + off * fp);\n"
        " }\n"
        " return acc.rgb / (n.x * n.y); }\n"
        "vec3 sharp(vec2 ts) {\n"                       // integer prescale, then bilinear
        " vec2 pre = max(ceil(1.0 / u_scale), vec2(1.0));\n"
        " vec2 t = uv * ts; vec2 fl = floor(t); vec2 d = fract(t) - 0.5;\n"
        " vec2 r = 0.5 - 0.5 / pre;\n"
        " vec2 f = (d - clamp(d, -r, r)) * pre + 0.5;\n"
        " return texture(u_src, (fl + f) / ts).rgb; }\n"
        "vec3 px(ivec2 p, ivec2 hi) { return texelFetch(u_src, clamp(p, ivec2(0), hi), 0).rgb; }\n"
        "bool same(vec3 a, vec3 b) { return all(lessThan(abs(a - b), vec3(0.004))); }\n"
        "vec3 epx(vec2 ts) {\n"                         // rows are top-down: y - 1 is the pixel above
        " vec2 t = uv * ts; ivec2 p = ivec2(floor(t)); vec2 f = fract(t); ivec2 hi = ivec2(ts) - 1;\n"
        " vec3 P = px(p, hi), A = px(p + ivec2(0, -1), hi), B = px(p + ivec2(1, 0), hi);\n"
        " vec3 C = px(p + ivec2(-1, 0), hi), D = px(p + ivec2(0, 1), hi);\n"
        " bool l = f.x < 0.5, u = f.y < 0.5;\n"
        " if (u && l && same(C, A) && !same(C, D) && !same(A, B)) return A;\n"
        " if (u && !l && same(A, B) && !same(A, C) && !same(B, D)) return B;\n"
        " if (!u && l && same(D, C) && !same(D, B) && !same(C, A)) return C;\n"
        " if (!u && !l && same(B, D) && !same(B, A) && !same(D, C)) return D;\n"
        " return P; }\n"
        "void main(){\n"
        " vec2 ts = vec2(textureSize(u_src, 0));\n"
        " bool down = u_scale.x > 1.001 || u_scale.y > 1.001;\n"
        " vec3 c;\n"
        " if (down) c = box(ts);\n"
        " else if (u_mode == 0) c = texture(u_src, uv).rgb;\n"
        " else if (u_mode == 2) c = px(ivec2(uv * ts), ivec2(ts) - 1);\n"
        " else if (u_mode == 5) c = epx(ts);\n"
        " else c = sharp(ts);\n"
        " if (u_mode == 3 || u_mode == 4) {\n"
        "  float ph = abs(fract(uv.y * u_lines) - 0.5);\n"        // 0 = line centre, 0.5 = gap
        "  c *= 1.0 - u_strength * smoothstep(0.15, 0.5, ph);\n"
        "  c *= 1.0 + 0.27 * u_strength;\n"                     // keep the average brightness
        "  if (u_mode == 4) {\n"
        "   int m = int(mod(gl_FragCoord.x, 3.0));\n"
        "   vec3 mask = vec3(m == 0 ? 1.0 : 0.72, m == 1 ? 1.0 : 0.72, m == 2 ? 1.0 : 0.72);\n"
        "   c *= mask * 1.18;\n"
        "  }\n"
        " }\n"
        " o = vec4(min(c, vec3(1.0)), 1.0); }\n";
    auto sh = [](GLenum t, const char* src) {
        GLuint s = glCreateShader(t); glShaderSource(s, 1, &src, nullptr); glCompileShader(s);
        GLint ok = 0; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (!ok) { char b[1024] = {}; glGetShaderInfoLog(s, sizeof b, nullptr, b); fprintf(stderr, "[nx] scaler %s shader: %s\n", t == GL_VERTEX_SHADER ? "vertex" : "fragment", b); }
        return s; };
    g_scale_prog = glCreateProgram();
    glAttachShader(g_scale_prog, sh(GL_VERTEX_SHADER, vs));
    glAttachShader(g_scale_prog, sh(GL_FRAGMENT_SHADER, fs));
    glLinkProgram(g_scale_prog);
    { GLint ok = 0; glGetProgramiv(g_scale_prog, GL_LINK_STATUS, &ok);
      if (!ok) { char b[1024] = {}; glGetProgramInfoLog(g_scale_prog, sizeof b, nullptr, b); fprintf(stderr, "[nx] scaler link: %s\n", b); }
      fprintf(stderr, "[nx] scaler program %u link %d\n", g_scale_prog, ok); log_sync(); }
    g_u_src = glGetUniformLocation(g_scale_prog, "u_src");
    g_u_scale = glGetUniformLocation(g_scale_prog, "u_scale");
    g_u_rect = glGetUniformLocation(g_scale_prog, "u_rect");
    g_u_mode = glGetUniformLocation(g_scale_prog, "u_mode");
    g_u_lines = glGetUniformLocation(g_scale_prog, "u_lines");
    g_u_strength = glGetUniformLocation(g_scale_prog, "u_strength");
    glGenVertexArrays(1, &g_scale_vao);
}

// scale the frame into the window, draw the overlay, swap (window surface current on this thread)
static void draw_and_swap(GLuint tex, int tw, int th) {
    const uint64_t tq0 = armGetSystemTick();
    EGLint ww = g_win_w, wh = g_win_h;
    eglQuerySurface(g_dpy, g_surf, EGL_WIDTH, &ww);
    eglQuerySurface(g_dpy, g_surf, EGL_HEIGHT, &wh);
    if (ww <= 0 || wh <= 0) { ww = g_win_w; wh = g_win_h; }   // never draw into a 0x0 viewport
    // picture aspect: 16:9, 4:3, or the Wii's own 10:11 pixels (640 pixels = 581.8 square ones)
    const int rs = std::max(1, config_render_scale());
    const float lines = th / (float)rs;   // the game's video lines (480; the XFB texture is scaled by rs)
    float aspect = g_cfg.widescreen ? 16.f / 9.f : 4.f / 3.f;
    if (!g_cfg.widescreen && g_cfg.pixel_aspect && th > 0) aspect = (float)tw * 10.f / ((float)th * 11.f);
    int dh = wh, dw = (int)(wh * aspect + 0.5f);
    if (dw > ww) { dw = ww; dh = (int)(ww / aspect + 0.5f); }
    if (g_cfg.integer_scale && lines >= 1.f) {   // whole number of screen lines per video line
        int k = (int)(dh / lines);
        if (k >= 1) { dh = (int)(lines * k + 0.5f); dw = std::min(ww, (int)(dh * aspect + 0.5f)); }
    }
    int dx = (ww - dw) / 2, dy = (wh - dh) / 2;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, ww, wh);
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    if (!g_scale_prog) init_scaler();
    glDisable(GL_BLEND); glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE);
    glUseProgram(g_scale_prog);
    glActiveTexture(GL_TEXTURE0);
    glBindSampler(0, 0);
    glBindTexture(GL_TEXTURE_2D, tex);
    glUniform1i(g_u_src, 0);
    glUniform2f(g_u_scale, (float)tw / dw, (float)th / dh);
    glUniform4f(g_u_rect, (float)dx / ww, (float)dy / wh, (float)dw / ww, (float)dh / wh);
    glUniform1i(g_u_mode, g_cfg.output_filter);
    glUniform1f(g_u_lines, lines);
    glUniform1f(g_u_strength, std::max(0, std::min(100, g_cfg.scanline_strength)) / 100.f);
    glBindVertexArray(g_scale_vao);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    const uint64_t tq1 = armGetSystemTick();
    g_scale_ticks += tq1 - tq0;
    overlay_draw(ww, wh);
    g_overlay_ticks += armGetSystemTick() - tq1;
    if (g_vsync_dirty.exchange(false) && !g_single) eglSwapInterval(g_dpy, g_cfg.vsync ? 1 : 0);
    const uint64_t ts0 = armGetSystemTick();
    if (g_swaps.load() < 3) {
        fprintf(stderr, "[nx] swap %lu: surface %dx%d, src %dx%d, dst %d,%d %dx%d, glerr %x\n",
                g_swaps.load(), ww, wh, tw, th, dx, dy, dw, dh, glGetError());
    }
    if (!eglSwapBuffers(g_dpy, g_surf)) {
        static int n = 0;
        if (n++ < 5) { fprintf(stderr, "[nx] eglSwapBuffers failed %x\n", eglGetError()); log_sync(); }
    }
    g_swap_ticks += armGetSystemTick() - ts0;
    if (g_swaps++ < 3) log_sync();
}

// re-create the window surface at the size for the current mode (no surface may be current)
static void recreate_surface(EGLContext ctx) {
    eglMakeCurrent(g_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx);
    eglDestroySurface(g_dpy, g_surf);
    set_window_size(g_docked);
    g_surf = eglCreateWindowSurface(g_dpy, g_egl_cfg, (EGLNativeWindowType)nwindowGetDefault(), nullptr);
    if (!g_surf) { fprintf(stderr, "[egl] surface re-create failed %x\n", eglGetError()); log_sync(); switch_quit(1); }
    log_sync();
}

// Single-context present on the GX thread: bind the window surface to the renderer's context for
// the draw + swap and put back every piece of GL state the renderer could rely on.
static void present_direct_impl(GLuint tex, int w, int h);
static void present_direct(GLuint tex, int w, int h) {
    const uint64_t t0 = armGetSystemTick();
    present_direct_impl(tex, w, h);
    g_present_ticks += armGetSystemTick() - t0;
}
static void present_direct_impl(GLuint tex, int w, int h) {
    static bool interval_set = false;
    if (g_resize.exchange(false)) {
        recreate_surface(g_glc);
        interval_set = false;
        if (!eglMakeCurrent(g_dpy, g_surf, g_surf, g_glc)) {   // the surface stays bound to this context
            fprintf(stderr, "[egl] present MakeCurrent failed %x\n", eglGetError()); log_sync();
            switch_quit(1);
        }
    }
    // Never wait for the display here: this is the GX thread, and the game is already paced by the
    // emulated VI (60 Hz). Waiting for vblank on top of that turned every frame over 16.7 ms into a
    // 33 ms one (the 30 fps cap) and back-pressured the game through the GX FIFO.
    if (!interval_set) { eglSwapInterval(g_dpy, 0); interval_set = true; }
    GLint dfb, rfb, vp[4], prog, vao, atex, tex0, smp0, abuf, ubuf, align, bsrc, bdst, bsrca, bdsta, beq, beqa;
    GLboolean blend, depth, cull, scissor, cmask[4];
    GLfloat cc[4];
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &dfb); glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &rfb);
    glGetIntegerv(GL_VIEWPORT, vp); glGetIntegerv(GL_CURRENT_PROGRAM, &prog); glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &atex); glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex0); glGetIntegerv(GL_SAMPLER_BINDING, &smp0);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &abuf); glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &ubuf);
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &align);
    glGetIntegerv(GL_BLEND_SRC_RGB, &bsrc); glGetIntegerv(GL_BLEND_DST_RGB, &bdst);
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &bsrca); glGetIntegerv(GL_BLEND_DST_ALPHA, &bdsta);
    glGetIntegerv(GL_BLEND_EQUATION_RGB, &beq); glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &beqa);
    blend = glIsEnabled(GL_BLEND); depth = glIsEnabled(GL_DEPTH_TEST); cull = glIsEnabled(GL_CULL_FACE); scissor = glIsEnabled(GL_SCISSOR_TEST);
    glGetBooleanv(GL_COLOR_WRITEMASK, cmask); glGetFloatv(GL_COLOR_CLEAR_VALUE, cc);

    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glBlendEquation(GL_FUNC_ADD);
    draw_and_swap(tex, w, h);

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, dfb); glBindFramebuffer(GL_READ_FRAMEBUFFER, rfb);
    glViewport(vp[0], vp[1], vp[2], vp[3]); glUseProgram(prog); glBindVertexArray(vao);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, tex0); glBindSampler(0, smp0); glActiveTexture(atex);
    glBindBuffer(GL_ARRAY_BUFFER, abuf); glBindBuffer(GL_PIXEL_UNPACK_BUFFER, ubuf); glPixelStorei(GL_UNPACK_ALIGNMENT, align);
    glBlendFuncSeparate(bsrc, bdst, bsrca, bdsta); glBlendEquationSeparate(beq, beqa);
    if (blend) glEnable(GL_BLEND); else glDisable(GL_BLEND);
    if (depth) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
    if (cull) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
    if (scissor) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
    glColorMask(cmask[0], cmask[1], cmask[2], cmask[3]); glClearColor(cc[0], cc[1], cc[2], cc[3]);
}

namespace {
void present_thread() {
    if (!eglMakeCurrent(g_dpy, g_surf, g_surf, g_present_ctx)) {
        fprintf(stderr, "[egl] presenter MakeCurrent failed %x\n", eglGetError());
        return;
    }
    eglSwapInterval(g_dpy, g_cfg.vsync ? 1 : 0);
    fprintf(stderr, "[nx] presenter running\n"); log_sync();
    for (;;) {
        int s;
        GLsync f;
        {
            std::unique_lock<std::mutex> lk(g_pm);
            g_pcv.wait(lk, [] { return g_ready >= 0; });
            s = g_ready; g_ready = -1; g_showing = s;
            f = g_slots[s].fence; g_slots[s].fence = nullptr;
        }
        if (f) { glWaitSync(f, 0, GL_TIMEOUT_IGNORED); glDeleteSync(f); }
        if (g_resize.exchange(false)) {   // dock/undock: new surface at the new window size
            recreate_surface(g_present_ctx);
            if (!eglMakeCurrent(g_dpy, g_surf, g_surf, g_present_ctx)) {
                fprintf(stderr, "[egl] presenter MakeCurrent failed %x\n", eglGetError()); log_sync(); switch_quit(1);
            }
            eglSwapInterval(g_dpy, g_cfg.vsync ? 1 : 0);
        }
        Slot& sl = g_slots[s];
        draw_and_swap(sl.tex, sl.w, sl.h);
        { std::lock_guard<std::mutex> g(g_pm); g_showing = -1; }
    }
}
}  // namespace
