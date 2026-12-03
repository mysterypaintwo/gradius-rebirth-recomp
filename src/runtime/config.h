#pragma once
#include <string>
#include <atomic>

// Settings from the .ini file (next to the executable, or in the app's data folder).
// Every key can also be overridden with an environment variable of the same name in
// upper case (e.g. RESOLUTION_SCALE=3).
struct Config {
#ifdef __SWITCH__
    int resolution_scale = 1;          // internal render resolution = 640x528 * scale (handheld: 1x holds 60 fps)
    int docked_resolution_scale = 2;   // used while docked; 0 = same as resolution_scale (handheld). 2x = 1056 lines ~ 1080p
#else
    int resolution_scale = 2;          // internal render resolution = 640x528 * scale
    int docked_resolution_scale = 0;   // unused on desktop; kept for a shared settings file
#endif
    bool vsync = true;
    bool widescreen = false;           // present at 16:9 (stretched unless wide_view is set)
    int wide_view = 0;                 // with widescreen: 0 = stretch (game told 16:9), 1 = widen 3D (perspective) draws,
                                       // 2 = widen every full-screen draw (hack: more playfield shown left/right)
    int tex_filter = 0;                // game textures: 0 = as the game sets, 1 = sharp (nearest), 2 = smooth (bilinear)
    int output_filter = 0;             // final scale to the screen: 0 = smooth, 1 = sharp bilinear, 2 = nearest, 3 = scanlines,
                                       // 4 = CRT (scanlines + aperture mask), 5 = Scale2x (EPX edge smoothing)
    int scanline_strength = 45;        // percent: how dark the gaps between video lines get (filters 3 and 4)
    bool pixel_aspect = false;         // 4:3 only: show the Wii's 640 pixels at the NTSC pixel aspect (10:11), like a CRT did
    bool integer_scale = false;        // scale the 480 video lines by a whole number (even scanlines; smaller picture)
    bool fullscreen = false;
    int window_scale = 2;              // initial window size = 640x480 * window_scale (or 854x480 widescreen)
#ifdef __SWITCH__
    std::string controls = "classic";  // Pro Controller / Joy-Con pair = Classic Controller (same layout)
#else
    std::string controls = "sideways"; // "sideways", "nunchuk" or "classic" (Classic Controller)
#endif
    bool show_perf = true;
#ifdef __SWITCH__
    int anisotropy = 1;                // 2D sprite game: no visible gain, off by default
    bool smooth_textures = false;      // mip generation costs upload time; sprites are rarely minified
#else
    int anisotropy = 16;               // anisotropic filtering: 1 (off), 2, 4, 8, 16
    bool smooth_textures = true;       // trilinear mipmaps (generated when the game has none)
#endif
    bool swap_ab_xy = false;           // gamepad: swap A<->B and X<->Y (Nintendo-style positions)
    int speed = 1;                     // game speed multiplier 1..8 (fast-forward)
    bool debug_env = false;            // apply the ini's [env] section (debug switches); temporary
    int log_level = 2;                 // log: 0 = off, 1 = minimal (errors, exit, crash), 2 = full (perf, audio, NAND, stubs, OSReport)
    int language = -1;                 // SC language: -1 = auto (Japanese for JP titles, else English), 0-9 = SC_LANG_*
#ifdef __SWITCH__
    bool cpu_boost = false;            // opt-in: CPU at 1785 MHz (the retail boost clock) while the game runs
    int gpu_boost = 0;                 // opt-in GPU clock floor: 0 = system, 1 = 460.8 MHz (top handheld clock), 2 = 768 MHz (docked clock)
    int msaa = 1;                      // Tegra X1: keep the GPU budget for the 2x internal resolution
#else
    bool cpu_boost = false;            // unused on desktop; kept for a shared settings file
    int gpu_boost = 0;
    int msaa = 4;                      // anti-aliasing samples: 1 (off), 2, 4, 8
#endif
};
extern Config g_cfg;
void config_load(const char* exe_path);
void config_log();                     // write the loaded settings to the log (after it is opened)
void config_save();
void config_reset();                   // back to the defaults (and saved)
extern std::atomic<bool> g_docked;     // Switch: TV mode (set by the platform layer); always false elsewhere
int config_render_scale();             // the internal resolution scale in effect now
