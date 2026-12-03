#include <switch.h>
#include <malloc.h>
#include <cstdio>
#include <unistd.h>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <atomic>
#include <mutex>
#include <algorithm>
#include "switch_sys.h"
#include "host_thread.h"
#include "config.h"
#include "overlay.h"

// ---------------------------------------------------------------- guest memory
// The runtime addresses guest memory as g_mem_base + guest address. Only MEM1 (0x80000000,
// 24 MiB), MEM2 (0x90000000, 64 MiB) and the locked L1 cache (folded by xl() from 0xE0000000
// to 0x94000000) exist, so the span 0x80000000..0x94010000 is reserved in the stack (alias)
// region and heap memory is mapped onto the three windows with svcMapMemory. The gaps stay
// unmapped, so stray guest accesses fault just like on PC.
uint8_t* g_mem_base = nullptr;
static const uint32_t kSpanLo = 0x80000000u, kSpanHi = 0x94010000u;

static bool map_window(uint32_t addr, uint32_t size) {
    void* src = memalign(0x1000, size);   // never freed: after mapping the heap pages are only reachable through the window
    if (!src) { fprintf(stderr, "[mem] out of memory for %08X (+%X)\n", addr, size); return false; }
    Result rc = svcMapMemory(g_mem_base + addr, src, size);
    if (R_FAILED(rc)) { fprintf(stderr, "[mem] svcMapMemory %08X (+%X) failed: %X\n", addr, size, rc); return false; }
    memset(g_mem_base + addr, 0, size);
    return true;
}

bool switch_reserve_guest() {
    const size_t span = kSpanHi - kSpanLo;
    virtmemLock();
    void* base = virtmemFindStack(span, 0x10000);
    if (base) virtmemAddReservation(base, span);
    virtmemUnlock();
    if (!base) { fprintf(stderr, "[mem] no free address space for guest memory\n"); return false; }
    g_mem_base = (uint8_t*)base - kSpanLo;
    fprintf(stderr, "[mem] guest 80000000 at %p\n", base);
    return map_window(0x80000000u, 0x01800000u)     // MEM1
        && map_window(0x90000000u, 0x04000000u)     // MEM2
        && map_window(0x94000000u, 0x00010000u);    // locked L1 cache (guest 0xE0000000)
}

// ---------------------------------------------------------------- boot screen
// Drawn in software into a libnx framebuffer on the default window until EGL takes the window over
// (switch_status_end): the logo (src/loading.png) in the middle, status text centred and word-wrapped
// below it, a progress bar for the first-start unpack, and the pre-launch settings menu.
#include <string>
#include <vector>
#include "font_atlas.h"
#include "loading_image.h"
#include "game_setup.h"

namespace {
const int kW = 1280, kH = 720, kLine = 34, kMaxChars = 76;
Framebuffer g_fb;
bool g_fb_open = false, g_fb_failed = false;
u32* g_px = nullptr;
u32 g_stride = 0;                 // in pixels
std::string g_text;               // current status text
u32 g_text_col = 0;
float g_prog = -1.f;              // < 0: no progress bar
std::string g_prog_step, g_footer;

inline u32 rgb(int r, int g, int b) { return RGBA8_MAXALPHA(r, g, b); }
const u32 kWhite = RGBA8_MAXALPHA(235, 238, 245), kGrey = RGBA8_MAXALPHA(140, 148, 170),
          kRed = RGBA8_MAXALPHA(255, 120, 110), kGold = RGBA8_MAXALPHA(255, 216, 77),
          kAccent = RGBA8_MAXALPHA(90, 190, 255);

bool fb_begin() {
    if (g_fb_failed) return false;
    if (!g_fb_open) {
        Result rc = framebufferCreate(&g_fb, nwindowGetDefault(), kW, kH, PIXEL_FORMAT_RGBA_8888, 2);
        if (R_FAILED(rc)) { fprintf(stderr, "[splash] framebufferCreate failed: %x\n", rc); g_fb_failed = true; return false; }
        framebufferMakeLinear(&g_fb);
        g_fb_open = true;
    }
    u32 stride_bytes = 0;
    g_px = (u32*)framebufferBegin(&g_fb, &stride_bytes);
    g_stride = stride_bytes / 4;
    return g_px != nullptr;
}
void fb_end() { framebufferEnd(&g_fb); g_px = nullptr; }

inline void blend(u32& dst, u32 src, int a) {   // src colour over dst with alpha a (0..255)
    if (a <= 0) return;
    if (a >= 255) { dst = src; return; }
    int dr = dst & 255, dg = (dst >> 8) & 255, db = (dst >> 16) & 255;
    int sr = src & 255, sg = (src >> 8) & 255, sb = (src >> 16) & 255;
    dst = rgb(dr + (sr - dr) * a / 255, dg + (sg - dg) * a / 255, db + (sb - db) * a / 255);
}
void background() {   // dark blue vertical gradient
    for (int y = 0; y < kH; y++) {
        u32 c = rgb(4 + y * 10 / kH, 6 + y * 14 / kH, 18 + y * 30 / kH);
        u32* row = g_px + (size_t)y * g_stride;
        for (int x = 0; x < kW; x++) row[x] = c;
    }
}
void fill(int x, int y, int w, int h, u32 c, int a = 255) {
    for (int j = std::max(0, y); j < std::min(kH, y + h); j++)
        for (int i = std::max(0, x); i < std::min(kW, x + w); i++) blend(g_px[(size_t)j * g_stride + i], c, a);
}
void logo(int cx, int y, int scale) {   // nearest-neighbour scaled, alpha blended
    const int w = LOADING_IMG_W * scale, x0 = cx - w / 2;
    for (int j = 0; j < LOADING_IMG_H * scale; j++) {
        int py = y + j;
        if (py < 0 || py >= kH) continue;
        const unsigned char* src = LOADING_IMG_RGBA + (size_t)(j / scale) * LOADING_IMG_W * 4;
        for (int i = 0; i < w; i++) {
            int px = x0 + i;
            if (px < 0 || px >= kW) continue;
            const unsigned char* p = src + (i / scale) * 4;
            blend(g_px[(size_t)py * g_stride + px], rgb(p[0], p[1], p[2]), p[3]);
        }
    }
}
int text_w(const std::string& t) { return (int)t.size() * FONT_CW; }
void text(int x, int y, const std::string& t, u32 col) {
    for (unsigned char ch : t) {
        int c = ch < 32 || ch > 127 ? '?' : ch;
        int gx = ((c - 32) % 16) * FONT_CW, gy = ((c - 32) / 16) * FONT_CH;
        for (int j = 0; j < FONT_CH; j++) {
            int py = y + j;
            if (py < 0 || py >= kH) continue;
            for (int i = 0; i < FONT_CW; i++) {
                int px = x + i;
                if (px < 0 || px >= kW) continue;
                blend(g_px[(size_t)py * g_stride + px], col, FONT_PIXELS[(gy + j) * FONT_W + gx + i]);
            }
        }
        x += FONT_CW;
    }
}
void text_c(int y, const std::string& t, u32 col) { text((kW - text_w(t)) / 2, y, t, col); }
// split on '\n', then word-wrap each paragraph to kMaxChars
std::vector<std::string> wrap(const std::string& s) {
    std::vector<std::string> out;
    size_t p = 0;
    while (p <= s.size()) {
        size_t e = s.find('\n', p);
        std::string para = s.substr(p, e == std::string::npos ? std::string::npos : e - p);
        if (para.empty()) out.push_back("");
        while (!para.empty()) {
            if ((int)para.size() <= kMaxChars) { out.push_back(para); break; }
            size_t cut = para.rfind(' ', kMaxChars);
            if (cut == std::string::npos || cut == 0) cut = kMaxChars;
            out.push_back(para.substr(0, cut));
            para.erase(0, cut);
            while (!para.empty() && para[0] == ' ') para.erase(0, 1);
        }
        if (e == std::string::npos) break;
        p = e + 1;
    }
    return out;
}

void draw_status() {
    if (!fb_begin()) return;
    background();
    auto lines = wrap(g_text);
    const int logo_h = LOADING_IMG_H * 2;
    int block = logo_h + 36 + (int)lines.size() * kLine + (g_prog >= 0 ? 70 : 0);
    int y = std::max(20, (kH - block) / 2);
    logo(kW / 2, y, 2);
    y += logo_h + 36;
    for (auto& l : lines) { text_c(y, l, g_text_col); y += kLine; }
    if (g_prog >= 0) {
        const int bw = 640, bh = 16, bx = (kW - bw) / 2, by = y + 18;
        fill(bx - 2, by - 2, bw + 4, bh + 4, kGrey);
        fill(bx, by, bw, bh, rgb(10, 14, 30));
        fill(bx, by, (int)(bw * std::min(1.f, g_prog)), bh, kAccent);
        char pct[96];
        snprintf(pct, sizeof pct, "%s  %d%%", g_prog_step.c_str(), (int)(g_prog * 100.f + 0.5f));
        text_c(by + bh + 10, pct, kGrey);
    }
    if (!g_footer.empty()) text_c(kH - 60, g_footer, kGrey);
    fb_end();
}

void setup_progress(float f, const char* step) {
    static u64 last = 0;
    static int last_pct = -1;
    int pct = (int)(f * 100.f);
    u64 now = armGetSystemTick();
    if (pct == last_pct && armTicksToNs(now - last) < 250000000ULL) return;   // redraw at most on a % step or 4x/s
    last = now; last_pct = pct;
    g_prog = f; g_prog_step = step ? step : "";
    draw_status();
}
}  // namespace

void switch_status(const char* t) {
    if (!g_setup_progress) g_setup_progress = setup_progress;
    g_text = t; g_text_col = kWhite; g_footer.clear();
    g_prog = -1.f;   // the bar appears with the first report from the setup (setup_progress)
    draw_status();
}
void switch_status_end() {
    if (g_fb_open) { framebufferClose(&g_fb); g_fb_open = false; }   // the window is needed for EGL afterwards
    g_setup_progress = nullptr;
}
void switch_error(const char* t) {
    fprintf(stderr, "%s\n", t);
    fflush(stderr);
    g_text = t; g_text_col = kRed; g_prog = -1.f; g_footer = "Press + to exit";
    draw_status();
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);
    while (appletMainLoop()) {
        padUpdate(&pad);
        if (padGetButtonsDown(&pad) & HidNpadButton_Plus) break;
        svcSleepThread(16000000LL);
    }
    switch_status_end();
}

// ---------------------------------------------------------------- settings before the game starts
// Hold L or ZL while launching: the same settings as the in-game menu on the boot screen, so a
// setting that stops the game from showing anything can always be changed back.
static void draw_boot_menu(int sel, bool armed) {
    if (!fb_begin()) return;
    background();
    logo(kW / 2, 10, 1);
    char head[96];
    snprintf(head, sizeof head, "Settings - saved to gradius.ini   [%s]", g_docked ? "docked" : "handheld");
    text_c(82, head, kGrey);
    const int n = ov_item_count(), top = 118, bottom = kH - 76;
    const int lh = std::max(24, std::min(30, (bottom - top) / std::max(1, n)));   // rows shrink to fit the list
    const int colw = 24 * FONT_CW, x0 = (kW - (colw + 24 * FONT_CW)) / 2;
    int y = top;
    for (int i = 0; i < n; i++) {
        const char* label = ov_item_label(i);
        if (!strcmp(label, "Close menu")) label = "Start game";
        if (i == sel) fill(x0 - 16, y - 1, colw + 24 * FONT_CW + 32, lh, rgb(50, 70, 140), 230);
        text(x0, y, label, i == sel ? kWhite : kGrey);
        const char* v = ov_item_value(i);
        if (*v) text(x0 + colw, y, std::string("< ") + v + " >", i == sel ? kGold : kWhite);
        y += lh;
    }
    std::string note = armed ? "Press A again to quit." : ov_item_note(sel);
    text_c(kH - 70, note, armed ? kGold : kWhite);
    text_c(kH - 38, "Up/Down select   Left/Right/A change   + or B start", kGrey);
    fb_end();
}

void switch_boot_menu() {
    g_docked = appletGetOperationMode() == AppletOperationMode_Console;
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);
    u64 held = 0;
    for (int i = 0; i < 6; i++) { padUpdate(&pad); held |= padGetButtons(&pad); svcSleepThread(16000000LL); }
    if (!(held & (HidNpadButton_L | HidNpadButton_ZL))) return;
    fprintf(stderr, "[boot] settings menu\n");
    const int n = ov_item_count();
    int sel = 0;
    bool armed = false, redraw = true, start = false;
    while (!start) {
        if (!appletMainLoop()) switch_quit(0);
        padUpdate(&pad);
        const u64 down = padGetButtonsDown(&pad);
        int key = -1;
        if (down & HidNpadButton_Up) { sel = (sel + n - 1) % n; armed = false; redraw = true; }
        else if (down & HidNpadButton_Down) { sel = (sel + 1) % n; armed = false; redraw = true; }
        else if (down & HidNpadButton_Left) key = OV_KEY_LEFT;
        else if (down & HidNpadButton_Right) key = OV_KEY_RIGHT;
        else if (down & HidNpadButton_A) key = OV_KEY_OK;
        else if (down & (HidNpadButton_Plus | HidNpadButton_B)) start = true;
        if (key >= 0) {
            bool close = false;
            if (ov_item_input(sel, key, &close, &armed) == OV_QUIT) switch_quit(0);
            if (close) start = true;
            redraw = true;
        }
        if (redraw && !start) { redraw = false; draw_boot_menu(sel, armed); }   // every frame is drawn whole
        svcSleepThread(16000000LL);
    }
    switch_status("Loading...");
}

// ---------------------------------------------------------------- CPU clock
// The recompiled game code runs on one A57 core; at the default 1020 MHz busy scenes need more
// than a 16.7 ms frame and the game drops frames. 1785 MHz is the clock retail games get in their
// CPU boost mode. clkrst (8.0.0+) or pcv (older firmware) set it; the system's own clock is put back
// on exit. Horizon can reset clocks on its own (dock change, sleep), so this is re-applied about once
// a second while the game is in focus.
static const uint32_t kBoostHz = 1785000000u;
static std::mutex g_clk_mx;
static int g_clk_state = 0;          // 0 = not tried, 1 = service open, -1 = unavailable
static uint32_t g_clk_orig = 0;      // the system's CPU clock before the first change
static bool g_clk_set = false;       // we changed the clock
static ClkrstSession g_clk_sess;
static bool g_clk_use_clkrst = false;

static bool clk_open() {
    if (g_clk_state) return g_clk_state > 0;
    Result rc;
    g_clk_use_clkrst = hosversionAtLeast(8, 0, 0);
    if (g_clk_use_clkrst) {
        rc = clkrstInitialize();
        if (R_SUCCEEDED(rc)) { rc = clkrstOpenSession(&g_clk_sess, PcvModuleId_CpuBus, 3); if (R_FAILED(rc)) clkrstExit(); }
    } else {
        rc = pcvInitialize();
    }
    g_clk_state = R_SUCCEEDED(rc) ? 1 : -1;
    if (g_clk_state < 0) fprintf(stderr, "[clock] CPU clock service unavailable (rc %x): staying at the system clock\n", rc);
    return g_clk_state > 0;
}
static uint32_t clk_get() {
    uint32_t hz = 0;
    if (g_clk_use_clkrst) clkrstGetClockRate(&g_clk_sess, &hz); else pcvGetClockRate(PcvModule_CpuBus, &hz);
    return hz;
}
static Result clk_set(uint32_t hz) {
    return g_clk_use_clkrst ? clkrstSetClockRate(&g_clk_sess, hz) : pcvSetClockRate(PcvModule_CpuBus, hz);
}

static void gpu_clock_update_locked();
void switch_cpu_clock_update() {
    std::lock_guard<std::mutex> g(g_clk_mx);
    gpu_clock_update_locked();
    if (g_cfg.cpu_boost) {
        if (appletGetFocusState() != AppletFocusState_InFocus) return;   // HOME menu / sleep: leave it to the system
        if (!clk_open()) return;
        uint32_t now = clk_get();
        if (now == kBoostHz) return;
        if (!g_clk_set) g_clk_orig = now;
        Result rc = clk_set(kBoostHz);
        static int logged = 0;
        if (logged++ < 3) fprintf(stderr, "[clock] CPU %u -> %u MHz (rc %x)\n", now / 1000000u, kBoostHz / 1000000u, rc);
        if (R_SUCCEEDED(rc)) g_clk_set = true;
    } else if (g_clk_set) {
        if (g_clk_orig) clk_set(g_clk_orig);
        fprintf(stderr, "[clock] CPU back to %u MHz\n", g_clk_orig / 1000000u);
        g_clk_set = false;
    }
}

// GPU clock floor (gpu_boost): the GPU renders every pass at the internal resolution, and at 2x/3x the
// busiest scenes outgrow the handheld clock (the game drops to 30 fps with the CPU mostly idle). Only
// ever raises the clock: docked (768 MHz) is left alone. Same services and re-apply loop as the CPU.
static int g_gpu_state = 0;          // 0 = not tried, 1 = open, -1 = unavailable
static uint32_t g_gpu_orig = 0;
static bool g_gpu_set = false;
static uint32_t g_gpu_last = 0;      // the rate we set last
static ClkrstSession g_gpu_sess;
static bool gpu_open() {
    if (g_gpu_state) return g_gpu_state > 0;
    Result rc;
    if (hosversionAtLeast(8, 0, 0)) {
        rc = clkrstInitialize();
        if (R_SUCCEEDED(rc)) { rc = clkrstOpenSession(&g_gpu_sess, PcvModuleId_GPU, 3); if (R_FAILED(rc)) clkrstExit(); }
    } else {
        rc = pcvInitialize();
    }
    g_gpu_state = R_SUCCEEDED(rc) ? 1 : -1;
    if (g_gpu_state < 0) fprintf(stderr, "[clock] GPU clock service unavailable (rc %x)\n", rc);
    return g_gpu_state > 0;
}
static uint32_t gpu_get() {
    uint32_t hz = 0;
    if (hosversionAtLeast(8, 0, 0)) clkrstGetClockRate(&g_gpu_sess, &hz); else pcvGetClockRate(PcvModule_GPU, &hz);
    return hz;
}
static Result gpu_set(uint32_t hz) {
    return hosversionAtLeast(8, 0, 0) ? clkrstSetClockRate(&g_gpu_sess, hz) : pcvSetClockRate(PcvModule_GPU, hz);
}
static void gpu_clock_update_locked() {
    static const uint32_t kGpuHz[3] = {0, 460800000u, 768000000u};
    const int want = std::max(0, std::min(2, g_cfg.gpu_boost));
    if (want) {
        if (appletGetFocusState() != AppletFocusState_InFocus) return;
        if (!gpu_open()) return;
        uint32_t now = gpu_get(), target = kGpuHz[want];
        if (g_gpu_set && now == g_gpu_last && now > target) target = std::max(target, g_gpu_orig);   // lowered in the menu
        else if (now >= target) return;    // already at or above the floor (docked, or set before)
        if (now == target) return;
        if (!g_gpu_set) g_gpu_orig = now;
        Result rc = gpu_set(target);
        static int logged = 0;
        if (logged++ < 4) fprintf(stderr, "[clock] GPU %u -> %u MHz (rc %x)\n", now / 1000000u, target / 1000000u, rc);
        if (R_SUCCEEDED(rc)) { g_gpu_set = true; g_gpu_last = target; }
    } else if (g_gpu_set) {
        if (g_gpu_orig) gpu_set(g_gpu_orig);
        fprintf(stderr, "[clock] GPU back to %u MHz\n", g_gpu_orig / 1000000u);
        g_gpu_set = false;
    }
}
static void gpu_clock_restore_locked() {
    if (g_gpu_set && g_gpu_orig) gpu_set(g_gpu_orig);
    g_gpu_set = false;
    if (g_gpu_state > 0) {
        if (hosversionAtLeast(8, 0, 0)) { clkrstCloseSession(&g_gpu_sess); clkrstExit(); } else pcvExit();
        g_gpu_state = 0;
    }
}

void switch_cpu_clock_restore() {
    std::lock_guard<std::mutex> g(g_clk_mx);
    if (g_clk_set && g_clk_orig) clk_set(g_clk_orig);
    g_clk_set = false;
    if (g_clk_state > 0) {
        if (g_clk_use_clkrst) { clkrstCloseSession(&g_clk_sess); clkrstExit(); } else pcvExit();
        g_clk_state = 0;
    }
    gpu_clock_restore_locked();
}

// ---------------------------------------------------------------- process
// ---------------------------------------------------------------- crash handler
// libnx calls this (on its own stack) for a CPU exception in any thread, e.g. a stray guest access
// in the unmapped part of the guest reservation. Without it only an Atmosphere crash report was left.
// Writes even at log level Minimal; at Off it returns, and libnx then breaks to the system (crash report).
// Note: if the faulting thread held the stderr lock, the fprintf here would block (rare: faults come
// from recompiled code, not from stdio).
void log_guest_ring();   // runtime.cpp (C++ linkage: declared outside the extern "C" block)
extern "C" {
alignas(16) u8 __nx_exception_stack[0x10000];          // the default 1 KiB is too small for fprintf
u64 __nx_exception_stack_size = sizeof(__nx_exception_stack);
extern char __start__ __attribute__((visibility("hidden")));   // start of our module (switch.ld)
void __libnx_exception_handler(ThreadExceptionDump* ctx) {
    extern int g_log_level;
    static std::atomic<int> entered{0};
    if (g_log_level <= 0 || entered.fetch_add(1) != 0) return;   // off, or a fault inside this handler
    const uint64_t mod = (uint64_t)(uintptr_t)&__start__;
    const uint64_t pc = ctx->pc.x, lr = ctx->lr.x, far = ctx->far.x;
    const uint64_t mb = (uint64_t)(uintptr_t)g_mem_base;
    fprintf(stderr, "\n*** CPU exception %X (0x100 instruction abort, 0x101 other/data abort, 0x102/0x103 misaligned PC/SP, 0x104 trap)\n", ctx->error_desc);
    fprintf(stderr, "*** pc %016llx (module +%llx)  lr %016llx (module +%llx)  sp %016llx  esr %08x\n",
            (unsigned long long)pc, (unsigned long long)(pc - mod), (unsigned long long)lr, (unsigned long long)(lr - mod),
            (unsigned long long)ctx->sp.x, ctx->esr);
    if (mb && far >= mb && far - mb < 0x100000000ull)
        fprintf(stderr, "*** fault address %016llx = guest %08X\n", (unsigned long long)far, (unsigned)(far - mb));
    else
        fprintf(stderr, "*** fault address %016llx\n", (unsigned long long)far);
    for (int i = 0; i < 29; i += 4) {
        fprintf(stderr, "    ");
        for (int j = i; j < i + 4 && j < 29; j++) fprintf(stderr, "x%-2d %016llx  ", j, (unsigned long long)ctx->cpu_gprs[j].x);
        fprintf(stderr, "\n");
    }
    log_guest_ring();
    switch_quit(3);   // flushes + fsyncs the log, then exits through AM
}
}

void switch_quit(int rc) {
    switch_cpu_clock_restore();
    fprintf(stderr, "[exit] %d\n", rc);
    fflush(nullptr);
    fsync(fileno(stderr));   // push the log to the SD card before the process is torn down
    // Emulation threads block on condition variables forever and can't be joined, and an
    // NRO that returns to hbloader with live threads crashes; end the whole process instead.
    // Ending it with svcExitProcess alone (without telling AM) shows "The software was closed
    // because an error occurred", so ask AM to end us first, like libnx's _appletExitProcess:
    // ISelfController::Exit (cmd 0) for applications, ILibraryAppletSelfAccessor::
    // ExitProcessAndReturn (cmd 10) for applets (album launch), then sleep until AM kills us.
    AppletType t = appletGetAppletType();
    Result r = (Result)-1;
    if (t == AppletType_Application || t == AppletType_SystemApplication)
        r = serviceDispatch(appletGetServiceSession_SelfController(), 0);
    else if (t == AppletType_LibraryApplet)
        r = serviceDispatch(appletGetServiceSession_LibraryAppletSelfAccessor(), 10);
    if (R_SUCCEEDED(r)) for (;;) svcSleepThread(INT64_MAX);
    svcExitProcess();   // AM refused / other applet type: old behaviour
    __builtin_unreachable();
}

int switch_run_main(int (*app)(int, char**), int argc, char** argv) {
    static int (*s_app)(int, char**);
    static int s_argc, s_rc;
    static char** s_argv;
    static std::atomic<bool> s_done{false};
    s_app = app; s_argc = argc; s_argv = argv;
    host_thread_spawn([] { s_rc = s_app(s_argc, s_argv); s_done = true; }, 4u << 20, HOST_CORE_GUEST);
    while (!s_done.load()) svcSleepThread(50000000LL);
    return s_rc;   // only for early returns (no game files etc.), before any other thread exists
}
