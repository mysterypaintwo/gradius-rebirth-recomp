// In-game settings menu and frame-rate overlay (windowed builds).
// Open/close: F1 or Esc on the keyboard, Start+Back together on a controller.
// UI state is changed on the emulation thread (input); drawing happens on the
// presentation thread after the game frame is blitted.
#if defined(_WIN32) || defined(USE_SDL) || defined(__SWITCH__) || defined(__APPLE__)
#if defined(_WIN32) || defined(__SWITCH__) || defined(__APPLE__)
#include "game.h"
#include "glad.h"
#else
#define GL_GLEXT_PROTOTYPES
#include <GL/gl.h>
#include <GL/glext.h>
#endif
#include "overlay.h"
#include "config.h"
#include "font_atlas.h"
#include "settings_image.h"
#include <mutex>
#include <string>
#include <vector>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <algorithm>

static std::mutex g_ui_mx;
static bool g_open = false;
static int g_sel = 0;
static bool g_quit_armed = false;

enum ItemId { ID_RES, ID_RES_DOCK, ID_ASPECT, ID_VSYNC, ID_FULL, ID_CONTROLS, ID_SWAP, ID_PERF, ID_MSAA,
              ID_SMOOTH, ID_TEXF, ID_OUTF, ID_SCAN, ID_SCALE, ID_SPEED, ID_ANISO, ID_CPU, ID_GPU, ID_DEBUG, ID_LOG, ID_RESET, ID_CLOSE, ID_QUIT };
struct Item {
    int id;
    const char* label;
    std::vector<const char*> opts;
    const char* note;
};
static const std::vector<Item>& items() {
#ifdef __SWITCH__
    // only what the Switch build can actually do (no window/fullscreen; 3x and 4x MSAA are the Tegra X1's budget)
    static std::vector<Item> v = {
        {ID_RES, "Resolution", {"1x  640x528 (Wii)", "2x  1280x1056", "3x  1920x1584"}, "Internal resolution (handheld, and docked if set to Same)."},
        {ID_RES_DOCK, "Resolution docked", {"Same as handheld", "1x  640x528", "2x  1280x1056", "3x  1920x1584"}, "Used while the Switch is in the dock. Higher = more GPU load."},
        {ID_ASPECT, "Aspect ratio", {"4:3", "4:3 Wii pixel aspect", "16:9"}, "Wii pixel aspect: 10:11 pixels, a bit narrower (CRT-like)."},
        {ID_SCALE, "Scaling", {"Fit screen", "Integer (even lines)"}, "Integer: whole-number line scale, smaller picture."},
        {ID_OUTF, "Screen filter", {"Smooth", "Sharp bilinear", "Nearest", "Scanlines", "CRT", "Scale2x"}, "Sharp/Nearest/Scale2x suit resolution 1x."},
        {ID_SCAN, "Scanline strength", {"15%", "30%", "45%", "60%", "75%", "90%"}, "Darkness between lines (Scanlines and CRT)."},
        {ID_TEXF, "Sprite filter", {"Game default", "Sharp (pixel art)", "Smooth (bilinear)"}, "Sharp keeps pixel art crisp at 2x/3x resolution."},
        {ID_PERF, "Frame rate display", {"Off", "On"}, nullptr},
        {ID_MSAA, "Anti-aliasing", {"Off", "2x MSAA", "4x MSAA"}, "Edges of 3D models only; sprites are unchanged."},
        {ID_SMOOTH, "Mipmaps", {"Off (original)", "On (trilinear)"}, "Only textures drawn smaller than their size."},
        {ID_ANISO, "Anisotropic filter", {"Off", "2x", "4x", "8x", "16x"}, "Only surfaces seen at an angle (rare in this game)."},
        {ID_SPEED, "Game speed", {"Normal", "2x", "3x", "4x", "5x", "6x", "7x", "8x"}, "Fast-forward. Hold the right stick click for a burst."},
        {ID_CPU, "CPU boost", {"Off (1020 MHz)", "On (1785 MHz)"}, "Fewer slowdowns in busy scenes. More battery use."},
        {ID_GPU, "GPU boost", {"Off (system)", "460 MHz", "768 MHz"}, "For 2x/3x in busy scenes. 768 = docked clock, more heat."},
        {ID_DEBUG, "Debug log + shots", {"Off", "On"}, "Applies on the next start: uses the [env] section of gradius.ini."},
        {ID_LOG, "Log file", {"Off", "Minimal", "Full"}, "gradius.log. Bug reports need Full. Applies on the next start."},
        {ID_RESET, "Reset to defaults", {}, nullptr},
        {ID_CLOSE, "Close menu", {}, nullptr},
        {ID_QUIT, "Quit game", {}, nullptr},
    };
#else
    static std::vector<Item> v = {
        {ID_RES, "Resolution", {"1x  640x528 (Wii)", "2x  1280x1056", "3x  1920x1584", "4x  2560x2112"}, nullptr},
        {ID_ASPECT, "Aspect ratio", {"4:3", "16:9 stretched", "16:9 wide view 3D", "16:9 wide view all"}, "Wide view: more playfield at the sides. All: experimental"},
        {ID_VSYNC, "VSync", {"Off", "On"}, nullptr},
        {ID_FULL, "Fullscreen", {"Off", "On"}, nullptr},
        {ID_CONTROLS, "Controls", {"Wii Remote sideways", "Wii Remote + Nunchuk", "Classic Controller"}, "Choose the same grip in the game's grip menu."},
        {ID_SWAP, "Swap A/B and X/Y", {"Off", "On"}, "Gamepad: use the face buttons by position (Nintendo style)."},
        {ID_PERF, "Frame rate display", {"Off", "On"}, nullptr},
        {ID_MSAA, "Anti-aliasing", {"Off", "2x MSAA", "4x MSAA", "8x MSAA"}, "Smooths jagged edges of 3D models."},
        {ID_SMOOTH, "Texture smoothing", {"Off (original)", "On (trilinear)"}, "Mipmaps: removes shimmer on distant textures."},
        {ID_TEXF, "Sprite filter", {"Game default", "Sharp (pixel art)", "Smooth (bilinear)"}, "Sharp keeps pixel art crisp at higher resolutions."},
        {ID_SPEED, "Game speed", {"Normal", "2x", "3x", "4x", "5x", "6x", "7x", "8x"}, "Fast-forward. Hold Tab or click the right stick for a burst."},
        {ID_ANISO, "Anisotropic filter", {"Off", "2x", "4x", "8x", "16x"}, "Sharper floors and walls seen at an angle."},
        {ID_LOG, "Log file", {"Off", "Minimal", "Full"}, "gradius.log. Bug reports need Full. Applies on the next start."},
        {ID_CLOSE, "Close menu", {}, nullptr},
        {ID_QUIT, "Quit game", {}, nullptr},
    };
#endif
    return v;
}
#ifdef __SWITCH__
static const char* kHint = "D-pad select/change, A apply, B or + and - together: close";
#else
static const char* kHint = "F1 / Esc / Start+Back: close";
#endif
static int clampi(int v, int n) { return v < 0 ? 0 : v >= n ? n - 1 : v; }
static int get_value(int i) {
    const Item& m = items()[i];
    int n = (int)m.opts.size(), r = 0;
    switch (m.id) {
        case ID_RES: r = g_cfg.resolution_scale - 1; break;
#ifdef __SWITCH__
        case ID_RES_DOCK: r = g_cfg.docked_resolution_scale; break;
#endif
#ifdef __SWITCH__
        case ID_ASPECT: r = g_cfg.widescreen ? 2 : g_cfg.pixel_aspect ? 1 : 0; break;
        case ID_SCALE: r = g_cfg.integer_scale ? 1 : 0; break;
        case ID_SCAN: r = (g_cfg.scanline_strength + 7) / 15 - 1; break;
        case ID_GPU: r = g_cfg.gpu_boost; break;
#else
        case ID_ASPECT: r = !g_cfg.widescreen ? 0 : 1 + g_cfg.wide_view; break;
#endif
        case ID_TEXF: r = g_cfg.tex_filter; break;
        case ID_OUTF: r = g_cfg.output_filter; break;
        case ID_VSYNC: r = g_cfg.vsync ? 1 : 0; break;
        case ID_FULL: r = g_cfg.fullscreen ? 1 : 0; break;
        case ID_CONTROLS: r = g_cfg.controls == "nunchuk" ? 1 : g_cfg.controls == "classic" ? 2 : 0; break;
        case ID_SWAP: r = g_cfg.swap_ab_xy ? 1 : 0; break;
        case ID_PERF: r = g_cfg.show_perf ? 1 : 0; break;
        case ID_MSAA: r = g_cfg.msaa >= 8 ? 3 : g_cfg.msaa >= 4 ? 2 : g_cfg.msaa >= 2 ? 1 : 0; break;
        case ID_SMOOTH: r = g_cfg.smooth_textures ? 1 : 0; break;
        case ID_SPEED: r = std::max(1, std::min(8, g_cfg.speed)) - 1; break;
        case ID_DEBUG: r = g_cfg.debug_env ? 1 : 0; break;
        case ID_LOG: r = g_cfg.log_level; break;
#ifdef __SWITCH__
        case ID_CPU: r = g_cfg.cpu_boost ? 1 : 0; break;
#endif
        case ID_ANISO: r = g_cfg.anisotropy >= 16 ? 4 : g_cfg.anisotropy >= 8 ? 3 : g_cfg.anisotropy >= 4 ? 2 : g_cfg.anisotropy >= 2 ? 1 : 0; break;
        default: return 0;
    }
    return clampi(r, n);
}
static void set_value(int i, int v) {
    switch (items()[i].id) {
        case ID_RES: g_cfg.resolution_scale = v + 1; break;
#ifdef __SWITCH__
        case ID_RES_DOCK: g_cfg.docked_resolution_scale = v; break;
#endif
#ifdef __SWITCH__
        // 16:9 keeps a wide_view set in the ini (experimental, not offered in the menu)
        case ID_ASPECT: g_cfg.widescreen = v == 2; g_cfg.pixel_aspect = v == 1; break;
        case ID_SCALE: g_cfg.integer_scale = v; break;
        case ID_SCAN: g_cfg.scanline_strength = (v + 1) * 15; break;
        case ID_GPU: g_cfg.gpu_boost = v; break;
#else
        case ID_ASPECT: g_cfg.widescreen = v > 0; g_cfg.wide_view = v > 0 ? v - 1 : 0; break;
#endif
        case ID_TEXF: g_cfg.tex_filter = v; break;
        case ID_OUTF: g_cfg.output_filter = v; break;
        case ID_VSYNC: g_cfg.vsync = v; break;
        case ID_FULL: g_cfg.fullscreen = v; break;
        case ID_CONTROLS: g_cfg.controls = v == 2 ? "classic" : v ? "nunchuk" : "sideways"; break;
        case ID_SWAP: g_cfg.swap_ab_xy = v; break;
        case ID_PERF: g_cfg.show_perf = v; break;
        case ID_MSAA: g_cfg.msaa = v ? 1 << v : 1; break;
        case ID_SMOOTH: g_cfg.smooth_textures = v; break;
        case ID_SPEED: g_cfg.speed = v + 1; break;
        case ID_ANISO: g_cfg.anisotropy = v ? 1 << v : 1; break;
        case ID_DEBUG: g_cfg.debug_env = v; break;
        case ID_LOG: g_cfg.log_level = v; break;
#ifdef __SWITCH__
        case ID_CPU: g_cfg.cpu_boost = v; break;
#endif
    }
    config_save();
}

bool overlay_open() { return g_open; }
void overlay_toggle() {
    std::lock_guard<std::mutex> g(g_ui_mx);
    g_open = !g_open;
    g_quit_armed = false;
}

// shared by the in-game overlay and the Switch pre-launch menu (no locking: caller's thread only)
static int item_activate(int sel, int key, bool& close, bool& armed) {
    const Item& m = items()[sel];
    if (m.opts.empty()) {
        if (key != OV_KEY_OK) return OV_NONE;
        if (m.id == ID_CLOSE) { close = true; return OV_NONE; }
        if (m.id == ID_RESET) { bool vs = g_cfg.vsync; config_reset(); return vs != g_cfg.vsync ? OV_VSYNC : OV_NONE; }
        if (m.id == ID_QUIT) {
            if (armed) return OV_QUIT;
            armed = true;
        }
        return OV_NONE;
    }
    int cnt = (int)m.opts.size(), v = get_value(sel);
    v = key == OV_KEY_LEFT ? (v + cnt - 1) % cnt : (v + 1) % cnt;
    set_value(sel, v);
    if (m.id == ID_FULL) return OV_FULLSCREEN;
    if (m.id == ID_VSYNC) return OV_VSYNC;
    return OV_NONE;
}

// returns an action the platform layer must carry out
int overlay_input(int key) {
    std::lock_guard<std::mutex> g(g_ui_mx);
    if (!g_open) return OV_NONE;
    int n = (int)items().size();
    if (key == OV_KEY_UP) { g_sel = (g_sel + n - 1) % n; g_quit_armed = false; }
    else if (key == OV_KEY_DOWN) { g_sel = (g_sel + 1) % n; g_quit_armed = false; }
    else if (key == OV_KEY_BACK) { g_open = false; }
    else if (key == OV_KEY_LEFT || key == OV_KEY_RIGHT || key == OV_KEY_OK) {
        bool close = false;
        int a = item_activate(g_sel, key, close, g_quit_armed);
        if (close) g_open = false;
        return a;
    }
    return OV_NONE;
}

// text-mode access for the Switch pre-launch menu
int ov_item_count() { return (int)items().size(); }
const char* ov_item_label(int i) { return items()[i].label; }
const char* ov_item_value(int i) { return items()[i].opts.empty() ? "" : items()[i].opts[get_value(i)]; }
const char* ov_item_note(int i) { return items()[i].note ? items()[i].note : ""; }
int ov_item_input(int i, int key, bool* close, bool* armed) { return item_activate(i, key, *close, *armed); }

// ---------------------------------------------------------------- drawing (presentation thread)
static GLuint g_prog = 0, g_vao = 0, g_vbo = 0, g_font = 0, g_head = 0;
static GLint g_u_screen = -1, g_u_tex = -1, g_u_mode = -1;
struct V { float x, y, u, v, r, g, b, a; };
static std::vector<V> g_verts;

static GLuint sh(GLenum t, const char* src) {
    GLuint s = glCreateShader(t);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    return s;
}
static void init_gl() {
    const char* vs = "#version 330 core\nlayout(location=0) in vec2 p; layout(location=1) in vec2 t; layout(location=2) in vec4 c;\n"
                     "uniform vec2 u_screen; out vec2 vt; out vec4 vc;\n"
                     "void main(){ gl_Position = vec4(p.x / u_screen.x * 2.0 - 1.0, 1.0 - p.y / u_screen.y * 2.0, 0.0, 1.0); vt = t; vc = c; }\n";
    const char* fs = "#version 330 core\nin vec2 vt; in vec4 vc; uniform sampler2D u_tex; out vec4 o;\n"
                     "uniform int u_mode;\n"
                     "void main(){ if (u_mode == 1) { o = texture(u_tex, vt) * vc; return; }\n"
                     " float a = vt.x < 0.0 ? 1.0 : texture(u_tex, vt).r; o = vec4(vc.rgb, vc.a * a); }\n";
    g_prog = glCreateProgram();
    glAttachShader(g_prog, sh(GL_VERTEX_SHADER, vs));
    glAttachShader(g_prog, sh(GL_FRAGMENT_SHADER, fs));
    glLinkProgram(g_prog);
    g_u_screen = glGetUniformLocation(g_prog, "u_screen");
    g_u_tex = glGetUniformLocation(g_prog, "u_tex");
    g_u_mode = glGetUniformLocation(g_prog, "u_mode");
    glGenVertexArrays(1, &g_vao);
    glBindVertexArray(g_vao);
    glGenBuffers(1, &g_vbo);
    glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(V), (void*)0);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(V), (void*)8);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(V), (void*)16);
    glEnableVertexAttribArray(0); glEnableVertexAttribArray(1); glEnableVertexAttribArray(2);
    glGenTextures(1, &g_font);
    glBindTexture(GL_TEXTURE_2D, g_font);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, FONT_W, FONT_H, 0, GL_RED, GL_UNSIGNED_BYTE, FONT_PIXELS);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    // menu header image (src/settings.png, converted by tools/png_to_header.py)
    glGenTextures(1, &g_head);
    glBindTexture(GL_TEXTURE_2D, g_head);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, SETTINGS_IMG_W, SETTINGS_IMG_H, 0, GL_RGBA, GL_UNSIGNED_BYTE, SETTINGS_IMG_RGBA);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

static void quad(float x, float y, float w, float h, float u0, float v0, float u1, float v1, const float* c) {
    V a{x, y, u0, v0, c[0], c[1], c[2], c[3]}, b{x + w, y, u1, v0, c[0], c[1], c[2], c[3]};
    V d{x, y + h, u0, v1, c[0], c[1], c[2], c[3]}, e{x + w, y + h, u1, v1, c[0], c[1], c[2], c[3]};
    g_verts.insert(g_verts.end(), {a, b, d, b, e, d});
}
static void rect(float x, float y, float w, float h, const float* c) { quad(x, y, w, h, -1, 0, -1, 0, c); }
static float text(float x, float y, float s, const char* str, const float* c) {
    for (const char* p = str; *p; p++) {
        int ch = (unsigned char)*p;
        if (ch < 32 || ch > 127) ch = '?';
        int i = ch - 32;
        float u0 = (i % 16) * FONT_CW / (float)FONT_W, v0 = (i / 16) * FONT_CH / (float)FONT_H;
        float u1 = u0 + FONT_CW / (float)FONT_W, v1 = v0 + FONT_CH / (float)FONT_H;
        quad(x, y, FONT_CW * s, FONT_CH * s, u0, v0, u1, v1, c);
        x += FONT_CW * s;
    }
    return x;
}

void overlay_draw(int ww, int wh) {
    bool open;
    int sel;
    bool armed;
    {
        std::lock_guard<std::mutex> g(g_ui_mx);
        open = g_open; sel = g_sel; armed = g_quit_armed;
    }
    if (!open && !(g_cfg.show_perf && g_perf_text[0])) return;
    if (!g_prog) init_gl();
    g_verts.clear();
    float s = wh / 900.0f;
    if (s < 0.6f) s = 0.6f;
    if (open) {   // shrink the menu until it fits (18 items at 720p): rows, header, two note lines, margins
        const float n = (float)items().size();
        const float need1 = (n + 3.5f) * FONT_CH * 1.35f + 46 * FONT_CW * 0.62f * SETTINGS_IMG_H / SETTINGS_IMG_W + 20;
        if (need1 * s > wh - 8) s = (wh - 8) / need1;
    }
    static const float white[4] = {1, 1, 1, 1}, grey[4] = {0.7f, 0.7f, 0.75f, 1}, gold[4] = {1.0f, 0.85f, 0.3f, 1},
                       panel[4] = {0.05f, 0.07f, 0.15f, 0.88f}, hl[4] = {0.25f, 0.35f, 0.7f, 0.9f}, shade[4] = {0, 0, 0, 0.45f};
    if (g_cfg.show_perf && g_perf_text[0]) {
        float tw = strlen(g_perf_text) * FONT_CW * s * 0.8f;
        rect(ww - tw - 16 * s, 8 * s, tw + 12 * s, FONT_CH * s * 0.8f + 6 * s, shade);
        text(ww - tw - 10 * s, 11 * s, s * 0.8f, g_perf_text, white);
    }
    float hx = 0, hy = 0, hw = 0, hh = 0;   // header image rectangle (drawn after the text pass)
    if (open) {
        const auto& it = items();
        float lh = FONT_CH * s * 1.35f;
        float pw = 46 * FONT_CW * s;
        hw = pw * 0.62f; hh = hw * SETTINGS_IMG_H / SETTINGS_IMG_W;
        float ph = (it.size() + 3.5f) * lh + hh + 20 * s;
        float px = (ww - pw) / 2, py = (wh - ph) / 2;
        if (py < 0) py = 0;
        rect(0, 0, (float)ww, (float)wh, shade);
        rect(px, py, pw, ph, panel);
        hx = px + (pw - hw) / 2; hy = py + 10 * s;
        (void)gold;
        float y = hy + hh + 12 * s;
        for (size_t i = 0; i < it.size(); i++) {
            if ((int)i == sel) rect(px + 8 * s, y - 4 * s, pw - 16 * s, lh, hl);
            text(px + 20 * s, y, s, it[i].label, (int)i == sel ? white : grey);
            if (!it[i].opts.empty()) {
                char buf[96];
                snprintf(buf, sizeof buf, "< %s >", it[i].opts[get_value((int)i)]);
                text(px + 20 * s + 20 * FONT_CW * s, y, s, buf, white);
            } else if ((int)i == sel && armed) {
                text(px + 20 * s + 20 * FONT_CW * s, y, s, "press again to quit", gold);
            }
            y += lh;
        }
        const char* note = it[sel].note ? it[sel].note : "Up/Down select, Left/Right change. Saved to the .ini file.";
        text(px + 20 * s, y + lh * 0.4f, s * 0.75f, note, grey);
        text(px + 20 * s, y + lh * 1.3f, s * 0.75f, kHint, grey);
    }
    glViewport(0, 0, ww, wh);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(g_prog);
    glUniform2f(g_u_screen, (float)ww, (float)wh);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, g_font);
    const GLint unit0 = 0;
    glUniform1iv(g_u_tex, 1, &unit0);
    glBindVertexArray(g_vao);
    glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
    glBufferData(GL_ARRAY_BUFFER, g_verts.size() * sizeof(V), g_verts.data(), GL_STREAM_DRAW);
    glUniform1i(g_u_mode, 0);
    glDrawArrays(GL_TRIANGLES, 0, (GLsizei)g_verts.size());
    if (hw > 0) {   // header image
        static const float white1[4] = {1, 1, 1, 1};
        g_verts.clear();
        quad(hx, hy, hw, hh, 0, 0, 1, 1, white1);
        glBindTexture(GL_TEXTURE_2D, g_head);
        glBufferData(GL_ARRAY_BUFFER, g_verts.size() * sizeof(V), g_verts.data(), GL_STREAM_DRAW);
        glUniform1i(g_u_mode, 1);
        glDrawArrays(GL_TRIANGLES, 0, (GLsizei)g_verts.size());
        glUniform1i(g_u_mode, 0);
    }
    glDisable(GL_BLEND);
}
#endif
