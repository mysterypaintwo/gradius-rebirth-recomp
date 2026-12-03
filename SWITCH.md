# Nintendo Switch port - technical notes

Same recompiled code (`src/gen`) and runtime as the original PC project; the platform layer and a few runtime
paths differ. The desktop (Windows / Linux / macOS) layers live beside the Switch layer and are selected with
`GRADIUS_TARGET`. User-facing setup is in [README.md](README.md).

## Files
| File | What it does on the Switch |
| --- | --- |
| `src/runtime/switch_sys.cpp/.h` | Guest memory (MEM1, MEM2, locked cache mapped with `svcMapMemory` into a reserved span), boot screen (software-drawn libnx framebuffer: logo, word-wrapped status, unpack progress bar, pre-launch settings menu), CPU/GPU clocks, process exit |
| `src/runtime/gl_platform_switch.cpp` | EGL (mesa) OpenGL 3.3 core on the default window (1280x720 handheld, 1920x1080 docked), libnx pad input, SDL2 audio, final scaler (screen filters, aspect, integer scaling) |
| `src/runtime/host_thread.cpp/.h` | Host threads with explicit stack sizes and core pinning (libnx threads) |
| `src/runtime/ppc.h`, `runtime.cpp` | `MEM` is a runtime base (`g_mem_base`); one-compare fast path for guest loads/stores (`addr >= 0xC0000000` goes to an out-of-line slow path for mirrors, locked cache and hardware registers); stack accesses (`R32S` etc.) skip the check |
| `src/runtime/game_setup.cpp` | First-start WAD unpack, reports progress (`g_setup_progress`) |
| `src/runtime/overlay.cpp` | Settings menu (in-game overlay and the pre-launch menu share the item list) |
| `src/recomp.py` | Inline call-trace ring at function entry, stack-relative load/store forms, compare+branch fusion |
| `src/CMakeLists.txt` | `NintendoSwitch` branch: links SDL2/EGL/glapi/drm_nouveau/nx, makes `gradius.nro` with nacptool + elf2nro (`NRO_NAME`, `NRO_AUTHOR`, `NRO_VERSION`, `NRO_ICON`) |
| `src/loading.png`, `src/settings.png` | Boot-screen logo and menu header, converted with `tools/png_to_header.py` into `loading_image.h` / `settings_image.h` |

## Presentation
- One GL context; the frame is presented on the GX thread with swap interval 0 (the game is paced by the
  emulated 59.94 Hz retrace). mesa's nouveau driver crashed with two contexts used from two threads.
- Final scaler (`output_filter`): 0 smooth, 1 sharp bilinear, 2 nearest, 3 scanlines, 4 CRT (scanlines +
  aperture mask), 5 Scale2x (EPX). Downscales (2x/3x into a smaller window) always use a box filter.
  `scanline_strength` 0-100, `pixel_aspect` (10:11 NTSC pixels, picture 1.212:1), `integer_scale`
  (whole multiple of the 480 video lines).
- `texture_filter`: overrides the game's sampler filters (1 nearest, 2 bilinear).
- `wide_view` (ini only, with `widescreen = 1`): full-width draws are squeezed to 3/4 width so the 16:9
  presentation shows more playfield. 1 = perspective draws only, 2 = all. Experimental: the game culls what it
  thinks is off-screen.

## Clocks
- `cpu_boost = 1`: CPU at 1785 MHz while the game is in focus (clkrst on 8.0.0+, pcv before), re-applied about
  once a second (Horizon resets clocks on dock changes and sleep), restored on exit.
- `gpu_boost = 1/2`: GPU floor of 460.8 / 768 MHz. Only raises the clock (docked 768 MHz is left alone),
  follows the menu when lowered, restored on exit.

## Performance notes (handheld, from `gradius.log`)
- Resolution 1x: 60 fps in the stages tested, game CPU up to ~70% at the default clock.
- 2x/3x: the busiest scenes can drop to 30-45 fps with the CPU mostly idle and the GX thread waiting on the
  GPU (the handheld GPU runs at 307 MHz by default): fill-rate bound. GPU boost is meant for this.
- `debug = 1` (screenshots every 120 frames, frame log) costs a lot of speed: keep it at 0 for play.

## Exit
Quitting ends the process (emulation threads block on condition variables and can't be joined; returning to
hbloader with them alive crashed), so the console returns to the HOME menu. `switch_quit` first asks AM to end
the process (`ISelfController::Exit`, or `ExitProcessAndReturn` when started as an applet) and sleeps until it
does, like libnx's own exit path; `svcExitProcess` is only the fallback. Ending the process without telling AM
showed "The software was closed because an error occurred".
