# Nintendo Switch 2 port - technical notes

The Switch 2 target builds the same recompiled game and runtime as the Switch 1 port, with libounce and
OunceVK in place of devkitA64/libnx and mesa. User-facing setup is in [README.md](README.md).

## Building

Switch 2 support needs the libounce devkit (the default `/opt/devkitpro` install used here has it).

```sh
source /opt/devkitpro/switch2vars.sh
cmake -S src -B src/build-nx2 -G Ninja \
      -DCMAKE_TOOLCHAIN_FILE=$DEVKITPRO/libounce/cmake/Switch2.cmake \
      -DCMAKE_BUILD_TYPE=Release
cmake --build src/build-nx2 --parallel
```

`src/build-nx2/gradius.nro` contains an `OUN0` record and is launched by the Switch 2 homebrew menu.
`NRO_NAME`, `NRO_AUTHOR`, `NRO_VERSION` and `NRO_ICON` are the same CMake cache variables as on Switch 1.

## What differs from the Switch 1 port

| Area | Switch 1 | Switch 2 (`__SWITCH2__`) |
| --- | --- | --- |
| Toolchain | `$DEVKITPRO/cmake/Switch.cmake` | `$DEVKITPRO/libounce/cmake/Switch2.cmake` |
| Platform library | libnx + mesa EGL/OpenGL | libounce + OunceVK (Mesa Zink over Vulkan), linked as `EGL` |
| Window size | 1280x720 handheld, 1920x1080 docked | `nwindowSetModeDimensions(1920x1080, 1920x1080)`; 4K docked is deliberately not requested |
| Guest memory | `svcMapMemory` into a span found with `virtmemFindStack` | Same libnx-compatible API, unchanged |
| Threads / clocks | libnx `threadCreate`, core mask, clkrst/pcv | Same libnx-compatible API |
| Audio | SDL2 from the Switch portlibs | SDL2 from the Switch portlibs, still resolved first from the Switch 2 portlibs |
| Packaging | `elf2nro` + `nacptool` | Same tools; the Switch 2 toolchain adds the `OUN0` record |
| Rendering | EGL/OpenGL 3.3 core; one context, present on the GX thread | Same path. The threaded presenter is never used because the single-context path is the safe one for both mesa/nouveau and Zink |

`src/runtime/gl_platform_switch.cpp` and `src/runtime/switch_sys.cpp` are shared by both targets; the
Switch 2 differences are behind `#ifdef __SWITCH2__`. The CMake target is selected automatically from the
toolchain (`NINTENDO_SWITCH2`) or explicitly with `-DGRADIUS_TARGET=switch2`.

## Status

The `.nro` builds and links against libounce/OunceVK. Runtime testing on Switch 2 hardware is expected to
exercise EGL/Zink initialisation, input, SDL2 audio and HOME/sleep handling. The default focus mode is
`AppletFocusHandlingMode_SuspendHomeSleep`, so the system suspends the app while the HOME menu is open or
the console sleeps; the CPU/GPU boost settings are re-applied about once a second after resume.

## Game data

As on every platform, no game data is committed. The first start looks for a `.wad`/`.iso` next to
`gradius.nro` (or in the folder above it), unpacks the user's own copy into a `game` folder there, and
writes `gradius.ini`, the log and the emulated NAND beside it.
