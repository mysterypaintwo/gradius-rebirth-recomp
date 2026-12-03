#include "game.h"
#include "config.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <algorithm>
#ifdef __SWITCH__
#include <unistd.h>
#include <sys/stat.h>
#endif

extern FILE* g_log;   // runtime.cpp: log file (stderr until the platform layer opens it)

Config g_cfg;
std::atomic<bool> g_docked{false};
#ifdef __SWITCH__
static const int kMaxScale = 3;        // Tegra X1: 3x (1920x1584) is the most worth offering
#else
static const int kMaxScale = 8;
#endif
int config_render_scale() {
#ifdef __SWITCH__
    if (g_docked.load() && g_cfg.docked_resolution_scale > 0) return g_cfg.docked_resolution_scale;
#endif
    return g_cfg.resolution_scale;
}
void config_reset() { g_cfg = Config{}; config_save(); }
static std::string g_ini_path = GAME_INI;
#include <vector>
static std::vector<std::string> g_env_lines;   // kept when the file is rewritten

static void set(const std::string& k, const std::string& v) {
    auto b = [&] { return v == "1" || v == "true" || v == "yes" || v == "on"; };
    if (k == "resolution_scale") g_cfg.resolution_scale = std::max(1, std::min(kMaxScale, atoi(v.c_str())));
#ifdef __SWITCH__
    else if (k == "docked_resolution_scale") g_cfg.docked_resolution_scale = std::max(0, std::min(kMaxScale, atoi(v.c_str())));
#endif
    else if (k == "vsync") g_cfg.vsync = b();
    else if (k == "widescreen") g_cfg.widescreen = b();
    else if (k == "wide_view") g_cfg.wide_view = std::max(0, std::min(2, atoi(v.c_str())));
    else if (k == "texture_filter") g_cfg.tex_filter = std::max(0, std::min(2, atoi(v.c_str())));
    else if (k == "output_filter") g_cfg.output_filter = std::max(0, std::min(5, atoi(v.c_str())));
    else if (k == "scanline_strength") g_cfg.scanline_strength = std::max(0, std::min(100, atoi(v.c_str())));
    else if (k == "pixel_aspect") g_cfg.pixel_aspect = b();
    else if (k == "integer_scale") g_cfg.integer_scale = b();
    else if (k == "fullscreen") g_cfg.fullscreen = b();
    else if (k == "window_scale") g_cfg.window_scale = std::max(1, atoi(v.c_str()));
    else if (k == "controls") g_cfg.controls = v;
    else if (k == "show_perf") g_cfg.show_perf = b();
    else if (k == "anisotropy") { int a = atoi(v.c_str()); g_cfg.anisotropy = a >= 16 ? 16 : a >= 8 ? 8 : a >= 4 ? 4 : a >= 2 ? 2 : 1; }
    else if (k == "swap_ab_xy") g_cfg.swap_ab_xy = b();
    else if (k == "speed") { int a = atoi(v.c_str()); g_cfg.speed = a < 1 ? 1 : a > 8 ? 8 : a; }
    else if (k == "smooth_textures") g_cfg.smooth_textures = b();
    else if (k == "debug") g_cfg.debug_env = b();
    else if (k == "log_level") g_cfg.log_level = std::max(0, std::min(2, atoi(v.c_str())));
    else if (k == "language") g_cfg.language = std::max(-1, std::min(9, atoi(v.c_str())));
#ifdef __SWITCH__
    else if (k == "msaa") { int a = atoi(v.c_str()); g_cfg.msaa = a >= 4 ? 4 : a >= 2 ? 2 : 1; }
    else if (k == "cpu_boost") g_cfg.cpu_boost = b();
    else if (k == "gpu_boost") g_cfg.gpu_boost = std::max(0, std::min(2, atoi(v.c_str())));
#else
    else if (k == "msaa") { int a = atoi(v.c_str()); g_cfg.msaa = a >= 8 ? 8 : a >= 4 ? 4 : a >= 2 ? 2 : 1; }
#endif
}

static std::string trim(std::string s) {
    while (!s.empty() && strchr(" \t\r\n", s.back())) s.pop_back();
    while (!s.empty() && strchr(" \t", s[0])) s.erase(0, 1);
    return s;
}

void config_load(const char* exe_path) {
    g_env_lines.clear();
    std::string dir = exe_path ? exe_path : "";
    size_t slash = dir.find_last_of("/\\");
    dir = slash == std::string::npos ? "" : dir.substr(0, slash + 1);
    // Prefer the ini next to the executable (or in the app's data folder): a
    // Finder / desktop launch must not pick up a stray file from the working directory.
    std::string paths[2] = {dir + GAME_INI, GAME_INI};
    FILE* f = nullptr;
    for (auto& p : paths) if ((f = fopen(p.c_str(), "r"))) { g_ini_path = p; break; }
    bool write_defaults = !f;
    if (!f) g_ini_path = dir + GAME_INI;
    if (f) {
        char line[512];
        bool env = false;   // lines under [env] become environment variables (debug switches: FRAMELOG, SHOT_EVERY, ...)
        while (fgets(line, sizeof line, f)) {
            std::string l = trim(line);
            if (l.empty() || l[0] == ';' || l[0] == '#') continue;
            if (l[0] == '[') { env = l == "[env]"; continue; }
            size_t eq = l.find('=');
            if (eq == std::string::npos) continue;
            if (env) g_env_lines.push_back(l);
            else set(trim(l.substr(0, eq)), trim(l.substr(eq + 1)));
        }
        fclose(f);
    }
    // [env] lines become environment variables only with debug = 1 (they're kept in the file either way)
    if (g_cfg.debug_env) {
        if (g_env_lines.empty()) g_env_lines = {"SHOT_EVERY = 120", "SHOT_DIR = sdmc:/switch/GradiusNX/shots", "FRAMELOG = 1"};
        for (auto& l : g_env_lines) {
            size_t eq = l.find('=');
            std::string k = trim(l.substr(0, eq)), v = trim(l.substr(eq + 1));
#ifdef _WIN32
            _putenv_s(k.c_str(), v.c_str());
#else
            setenv(k.c_str(), v.c_str(), 1);
#endif
            fprintf(stderr, "[config] env %s=%s\n", k.c_str(), v.c_str());
        }
#ifdef __SWITCH__
        if (const char* d = getenv("SHOT_DIR")) mkdir(d, 0777);   // screenshots fail silently without it
#endif
    }
#ifndef __SWITCH__   // no environment on the Switch
    const char* keys[] = {"resolution_scale", "vsync", "widescreen", "wide_view", "texture_filter", "output_filter", "fullscreen", "window_scale", "controls", "show_perf",
                          "anisotropy", "smooth_textures", "msaa", "speed", "swap_ab_xy", "log_level", "language"};
    for (const char* k : keys) {
        std::string env = k;
        std::transform(env.begin(), env.end(), env.begin(), ::toupper);
        if (const char* v = getenv(env.c_str())) set(k, v);
    }
#endif
    if (write_defaults) config_save();
}

// config_load runs before gradius.log is opened (log_level decides whether it is); this
// writes what it loaded once the log exists.
void config_log() {
    FILE* out = g_log ? g_log : stderr;
    fprintf(out, "[config] %s, log level %d\n", g_ini_path.c_str(), g_cfg.log_level);
    if (g_cfg.debug_env)
        for (auto& l : g_env_lines) fprintf(out, "[config] env %s\n", l.c_str());
    fprintf(out, "[config] resolution x%d, %s, wide view %d, tex filter %d, output filter %d, vsync %d, controls %s\n",
            g_cfg.resolution_scale, g_cfg.widescreen ? "16:9" : "4:3", g_cfg.wide_view, g_cfg.tex_filter, g_cfg.output_filter,
            g_cfg.vsync, g_cfg.controls.c_str());
}

void config_save() {
    FILE* w = fopen(g_ini_path.c_str(), "w");
    if (!w) return;
#ifdef __SWITCH__
    fprintf(w,
        "; " GAME_NAME " (ReBirthNX) settings. Also editable in-game (+ and - together) or before the\n"
        "; game starts: hold L or ZL while launching it from the homebrew menu.\n\n"
        "; Internal rendering resolution: 1 = original 640x528, 2 = 1280x1056, 3 = 1920x1584\n"
        "resolution_scale = %d\n"
        "; Resolution while docked (TV): 0 = same as above, 1-3 as above\n"
        "docked_resolution_scale = %d\n"
        "; Aspect: 0 = original 4:3 (black bars), 1 = 16:9\n"
        "widescreen = %d\n"
        "; With widescreen = 1: 0 = stretch the 4:3 picture, 1 = wide view for 3D (perspective) draws,\n"
        "; 2 = wide view for everything (experimental: shows more playfield left/right; enemies may pop in at the edges)\n"
        "wide_view = %d\n"
        "; Game textures/sprites: 0 = as the game sets, 1 = sharp (nearest, crisp pixel art), 2 = smooth (bilinear)\n"
        "texture_filter = %d\n"
        "; Final scaling to the screen: 0 = smooth, 1 = sharp bilinear (crisp, best at resolution 1x),\n"
        "; 2 = nearest (uneven pixels at 720p), 3 = scanlines, 4 = CRT (scanlines + aperture mask),\n"
        "; 5 = Scale2x (smooths diagonal pixel steps; resolution 1x only)\n"
        "output_filter = %d\n"
        "; Scanline darkness in percent (output_filter 3 and 4)\n"
        "scanline_strength = %d\n"
        "; 4:3 only: 1 = Wii analog pixel aspect (10:11, slightly narrower picture, as on a CRT TV)\n"
        "pixel_aspect = %d\n"
        "; 1 = scale the 480 video lines by a whole number: even scanlines, but a smaller picture\n"
        "; (handheld 1x = 480 lines, docked 2x = 960 lines)\n"
        "integer_scale = %d\n"
        "; vsync: not used on the Switch (frames are paced by the emulated 60 Hz video interface)\n"
        "vsync = %d\n"
        "; Controls: sideways (Wii Remote held sideways), nunchuk (Wii Remote + Nunchuk) or classic (Classic Controller).\n"
        "; Pick the same grip in the game's menu.\n"
        "controls = %s\n"
        "; Classic: Pro Controller / Joy-Con pair / handheld as a Classic Controller, button for button\n"
        "; (A, B, X, Y, L, R, ZL, ZR, +, -, both sticks, d-pad; no Wii HOME button)\n"
        "; Swap A<->B and X<->Y (Wii Remote modes only)\n"
        "swap_ab_xy = %d\n"
        "; Show the frame rate in the corner\n"
        "show_perf = %d\n"
        "; Anisotropic filtering: 1 = off, 2, 4, 8, 16. Only affects mipmapped textures seen at an angle (rare here)\n"
        "anisotropy = %d\n"
        "; Trilinear mipmapping for textures drawn smaller than their size (rare in this game; costs upload time)\n"
        "smooth_textures = %d\n"
        "; Anti-aliasing (MSAA samples): 1 = off, 2, 4. Only polygon edges of 3D models, not sprites\n"
        "msaa = %d\n"
        "; Game speed 1-8 (fast-forward). Hold the right stick click for a burst.\n"
        "speed = %d\n"
        "; CPU clock: 1 = 1785 MHz while the game runs (the Switch's boost clock; the game's logic runs on the CPU),\n"
        "; 0 = system default (1020 MHz). Restored when the game quits.\n"
        "cpu_boost = %d\n"
        "; GPU clock floor: 0 = system, 1 = 460.8 MHz (highest official handheld clock), 2 = 768 MHz (the docked\n"
        "; clock; more heat and battery in handheld). Helps 2x/3x resolution in busy scenes. Never lowers the clock.\n"
        "gpu_boost = %d\n"
        "; Debug (temporary): 1 = apply the [env] section below on the next start (frame log, screenshots)\n"
        "debug = %d\n"
        "; gradius.log next to the .nro: 0 = off, 1 = minimal (errors, exit code, crash dump),\n"
        "; 2 = full (also perf/audio stats every 5 s, NAND, stubs, OSReport). Bug reports need 2. Applies on the next start.\n"
        "log_level = %d\n"
        "; Console language the game sees: -1 = auto (Japanese for Japanese releases, else English),\n"
        "; 0 = Japanese, 1 = English, 2 = German, 3 = French, 4 = Spanish, 5 = Italian, 6 = Dutch,\n"
        "; 7 = Simplified Chinese, 8 = Traditional Chinese, 9 = Korean. Only languages the game has take effect.\n"
        "language = %d\n",
        g_cfg.resolution_scale, g_cfg.docked_resolution_scale, g_cfg.widescreen, g_cfg.wide_view, g_cfg.tex_filter,
        g_cfg.output_filter, g_cfg.scanline_strength, g_cfg.pixel_aspect, g_cfg.integer_scale, g_cfg.vsync, g_cfg.controls.c_str(),
        g_cfg.swap_ab_xy, g_cfg.show_perf, g_cfg.anisotropy, g_cfg.smooth_textures, g_cfg.msaa, g_cfg.speed, g_cfg.cpu_boost, g_cfg.gpu_boost, g_cfg.debug_env,
        g_cfg.log_level, g_cfg.language);
    if (g_cfg.debug_env && g_env_lines.empty()) g_env_lines = {"SHOT_EVERY = 120", "SHOT_DIR = sdmc:/switch/GradiusNX/shots", "FRAMELOG = 1"};
    if (!g_env_lines.empty()) { fprintf(w, "\n[env]\n"); for (auto& e : g_env_lines) fprintf(w, "%s\n", e.c_str()); }
    fflush(w);
    fsync(fileno(w));   // reach the SD card even if the process is ended right after
    fclose(w);
    return;
#endif
    fprintf(w,
        "; " GAME_NAME " native port settings (also editable in-game: F1 or Esc, or Start+Back on a controller)\n\n"
        "; Internal rendering resolution: 1 = original 640x528, 2 = 1280x1056, 3 = 1920x1584, 4 = 2560x2112\n"
        "resolution_scale = %d\n"
        "; Aspect: 0 = original 4:3, 1 = 16:9\n"
        "widescreen = %d\n"
        "; With widescreen = 1: 0 = stretch, 1 = wide view for 3D draws, 2 = wide view for everything (experimental)\n"
        "wide_view = %d\n"
        "; Game textures: 0 = as the game sets, 1 = sharp (nearest), 2 = smooth (bilinear)\n"
        "texture_filter = %d\n"
        "; Wait for the monitor refresh when presenting (smoother cut-scenes)\n"
        "vsync = %d\n"
        "fullscreen = %d\n"
        "window_scale = %d\n"
        "; Controls: sideways (Wii Remote held sideways), nunchuk (Wii Remote + Nunchuk) or classic (Classic Controller).\n"
        "; Pick the same grip in the game's menu.\n"
        "controls = %s\n"
        "; Gamepad: swap A<->B and X<->Y (use the buttons by position, Nintendo style)\n"
        "swap_ab_xy = %d\n"
        "; Show frame rate in the corner of the screen and the console\n"
        "show_perf = %d\n"
        "; Anisotropic texture filtering (sharper floors and walls at an angle): 1 = off, 2, 4, 8, 16\n"
        "anisotropy = %d\n"
        "; Smooth textures: trilinear mipmapping, generated for textures the game ships without mipmaps\n"
        "smooth_textures = %d\n"
        "; Anti-aliasing (MSAA samples): 1 = off, 2, 4, 8\n"
        "msaa = %d\n"
        "; Game speed: 1 = normal ... 8 = eight times (as far as the PC keeps up).\n"
        "; The game logic is tied to its frame rate, so this is fast-forward. Hold Tab (or click the right stick) for 4x (or double the set speed, up to 8x).\n"
        "speed = %d\n"
        "; gradius.log: 0 = off, 1 = minimal (errors, exit code, crash dump), 2 = full. Applies on the next start.\n"
        "log_level = %d\n"
        "; Console language the game sees: -1 = auto, 0-9 = SC_LANG_* values.\n"
        "language = %d\n",
        g_cfg.resolution_scale, g_cfg.widescreen, g_cfg.wide_view, g_cfg.tex_filter, g_cfg.vsync, g_cfg.fullscreen, g_cfg.window_scale,
        g_cfg.controls.c_str(), g_cfg.swap_ab_xy, g_cfg.show_perf, g_cfg.anisotropy, g_cfg.smooth_textures, g_cfg.msaa, g_cfg.speed,
        g_cfg.log_level, g_cfg.language);
    if (!g_env_lines.empty()) { fprintf(w, "\n[env]\n"); for (auto& e : g_env_lines) fprintf(w, "%s\n", e.c_str()); }
    fclose(w);
}
