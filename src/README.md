# Chocobo's Dungeon (R7FEGD) static recompilation

Translates `sys/main.dol` (PowerPC/Gekko) into C++ and runs it natively. The Wii
hardware, IOS and the DSP are replaced by host code; the game, NW4R, CRI and most of
the SDK run as recompiled code.

## Layout
- `recomp.py` - generator: main.dol + symbols.txt -> gen/*.cpp (one C++ function per guest function)
- `ppcdec.py`, `dol.py` - Gekko decoder, DOL/symbol loaders; `ppcdis.py`, `xref.py` - analysis helpers
- `hle.txt` - guest functions replaced by host code (`Name`) or stubbed (`Name = value`)
- `symbols.txt` - dtk symbols with library names applied
- `runtime/`
  - `ppc.h`, `runtime.cpp` - CPU context, 4 GiB guest memory, MMIO, locked-cache DMA, dispatch, startup
  - `hle_thread.cpp` - guest OSThreads on host threads, interrupts
  - `hle_ios.cpp`, `hle_dvd.cpp`, `hle_fs.cpp` - IOS: disc from extracted files, NAND in ../nand, ES/STM
  - `hle_dev.cpp` - 60 Hz retrace, decrementer (OSAlarm)
  - `hle_audio.cpp`, `ax_dsp.cpp` - AI DMA timing + AX DSP microcode replacement (voice mixer)
  - `hle_input.cpp` - Wii Remote (KPAD/WPAD) from keyboard/gamepad or AUTOPRESS script
  - `gx_fifo.cpp` - GX command processor; `gx_render.cpp` - OpenGL 3.3 backend (CPU vertex
    transform/lighting/texgen, EFB as FBO, EFB copies); `gx_shader.cpp` - TEV -> GLSL; `gx_tex.cpp` - texture decoding
  - `gl_platform_switch.cpp` - Switch window/audio/input (libnx, mesa EGL, SDL2 audio); `switch_sys.cpp` - clocks, exit, crash handler
  - `hle_sc.cpp` - system config (language/region) answered from gradius.ini and the title ID

## Build
    python3 recomp.py ../game/main.dol symbols.txt gen 300
    # Switch .nro (devkitA64 + libnx; see the top-level README for the Docker command):
    cmake -S . -B build-nx -DCMAKE_TOOLCHAIN_FILE=$DEVKITPRO/cmake/Switch.cmake
    cmake --build build-nx            # -> build-nx/gradius.nro
    # runtime/*.cpp is globbed: re-run the first cmake line after adding a source file.
