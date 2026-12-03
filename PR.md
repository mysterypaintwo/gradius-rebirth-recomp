# v1.0.0: merge upstream v0.5.0, keep the desktop targets, ship macOS + Switch 1 + Switch 2

This branch merges `sodasoba1/gradius-rebirth-recomp` `v0.5.0` (`bc3062b`) into the `ounce` fork and turns
the result into a single v1.0 release. The Switch 1 and Switch 2 ports keep all of the upstream work from
this cycle; the macOS target and the cross-platform layers from the fork are preserved rather than dropped.

## Upstream v0.5.0 accepted

- one-shot AX voices return to their loop address when they end (fixes music being evicted by finished SFX)
- crash-safe NAND `Rename` (`.nxold` staging + recovery on the next start)
- cached NAND file size
- log level setting (`Off` / `Minimal` / `Full`), including `[env]` handling for debug switches
- perf log split into scaler / overlay / swap / state, plus the game-tick histogram
- dense function index for indirect calls, `GEN_CONST_BASE` for generated code
- Switch crash handler and SC language/region from `gradius.ini` and the title ID
- the Switch menu / docs updates (handheld 1x, docked 2x, quit through AM)

## Kept from the fork

- **macOS arm64** target: SDL2 on the Cocoa main thread, Apple's Metal-backed OpenGL 4.1 through
  CGL/glad, the guest on a 16 MiB-stack pthread, writable data in
  `~/Library/Application Support/Gradius ReBirth/`, and a read-only `.app`.
- **Windows / Linux** platform layers (`GRADIUS_TARGET=windows|linux`), including the fixed 4 GiB guest
  memory base and the desktop settings menu.
- **Switch 2** (`GRADIUS_TARGET=switch2`): libounce/OunceVK, libnx-compatible guest memory and threads,
  1920x1080 EGL presentation, `OUN0` packaging.

## Merge cleanup

The merge brought in Switch-only defaults and assumptions. They are now behind the target/platform that
needs them instead of leaking into every build:

- `GEN_CONST_BASE` is only defined for the generated code in the Switch targets. Desktop builds use the
  fixed `GUEST_BASE` address, as before the merge.
- `config.cpp` / `config.h` again carry the desktop defaults (2x internal resolution, 4x MSAA, 16x
  anisotropy, trilinear textures), the desktop `gradius.ini` layout, and the environment-variable
  overrides. Switch-only keys and the `Tegra X1` limits stay under `__SWITCH__`.
- `gradius.ini` is preferably read from the executable / data folder, so a Finder launch cannot pick up a
  stray file from the working directory.
- the wrong-game-data error uses the platform's native reporting path (Switch dialog, Windows message box,
  macOS log + console).
- no game data is committed; `release/` and the build trees stay ignored.
- version strings for the release are unified at `1.0.0` (NRO version, macOS `Info.plist`), and the
  release zip is assembled by `tools/package_release.sh`.

## Builds and checks

Built and run locally on macOS 26/27 (Apple M4 Pro):

| Target | Command / output | Result |
| --- | --- | --- |
| macOS arm64 | `cmake -S src -B src/build-mac -G Ninja` -> `Gradius ReBirth.app` | runs at 60 fps, 2x, Metal OpenGL 4.1 |
| Switch 1 | `Switch.cmake` -> `src/build-nx/gradius.nro` | builds and links (20 MB) |
| Switch 2 | `libounce/cmake/Switch2.cmake` -> `src/build-nx2/gradius.nro` | builds and links with `OUN0` (31 MB) |
| Windows x64 | mingw-w64 cross build -> `src/build-win/gradius.exe` | builds and links |

The macOS run was checked against the real WAD: title screen and stage logic at `59.9-60 fps`, audio at
`333/s`, no underruns. Switch 1 and Switch 2 are build-verified; hardware runs of the merged build are the
remaining test.

## Release

`tools/package_release.sh 1.0.0` produces `release/ReBirthNX-1.0.0.zip`:

```text
ReBirthNX-1.0.0/
  README.txt
  switch/GradiusNX/gradius.nro       + README, licences
  switch/GradiusNX2/gradius.nro      + README, licences
  macOS/Gradius ReBirth.app          + README, licences
```

The macOS bundle is ad hoc signed after staging. The zip contains no WAD, `game/`, `nand/` or log.
