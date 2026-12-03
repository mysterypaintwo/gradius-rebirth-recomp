# ReBirthNX - Gradius ReBirth for Switch, Switch 2 and macOS (native recompilation)

ReBirthNX runs **Gradius ReBirth** (WiiWare) natively on a Nintendo Switch or Switch 2 as a homebrew `.nro`,
and on Apple-silicon Macs as a native `.app`. It is a fork of
[darkuni/gradius-rebirth-recomp](https://github.com/darkuni/gradius-rebirth-recomp), a **static
recompilation** of the game: the Wii's PowerPC executable is translated ahead of time into C++, and a small
runtime stands in for the Wii hardware, IOS and the audio DSP. There is no emulator in the loop; the
translated game code is compiled for the console's ARM CPU (or the Mac's) and drawn with OpenGL.

![Gradius ReBirth title screen running on a Switch](docs/screenshots/title.jpg)

**No game data is included.** You need your own Gradius ReBirth WAD (see [Which WAD](#which-wad)).

## How this fork differs from the original

The original project ([darkuni/gradius-rebirth-recomp](https://github.com/darkuni/gradius-rebirth-recomp))
recompiled the game and built it for **Windows** (and headless Linux). This fork keeps that recompilation and
runtime and adds a **Nintendo Switch port**, plus work aimed at the Switch's hardware:

| Area | Original (Windows) | This fork (Switch / Mac) |
| --- | --- | --- |
| Platform | Windows exe, SDL2 window | Switch `.nro` (libnx, mesa EGL/OpenGL 3.3, SDL2 audio), Switch 2 `.nro` (libounce, OunceVK/Zink) and a native macOS app (SDL2 + Apple's Metal-backed OpenGL 4.1) |
| Release | Windows zip | three zips (Switch, Switch 2, macOS) from `tools/package_release.sh` |
| First start | Unpacks the WAD (console text) | Boot screen with the ReBirthNX logo, word-wrapped status and a **progress bar** while the WAD is unpacked |
| Settings | In-game menu (F1) | In-game menu (**+ and - together**) and a **pre-launch menu** (hold L/ZL while starting), both on the Switch screen |
| Controls | Wii Remote / Nunchuk / Classic layouts | Pro Controller, Joy-Con pair and handheld mapped to the **Classic Controller**, button for button |
| Picture | Resolution, MSAA, anisotropic, trilinear | Adds screen filters (**sharp bilinear, nearest, scanlines with adjustable strength, CRT mask, Scale2x**), a **sprite filter** (sharp / smooth), **Wii pixel aspect** (10:11) and **integer scaling** |
| Performance | - | Recompiler emits faster code (see below), optional **CPU boost** (1785 MHz) and **GPU boost** (460 / 768 MHz), both off by default and restored on exit |

Recompiler and runtime changes made for the Switch's CPU (they apply to every platform):
- stack (`r1`) loads and stores skip the hardware-register check: 73,415 sites
- a compare followed by a branch on the same condition field tests the values directly: 31,822 sites
- function-entry call tracing is an inline write to a small ring buffer (kept for crash dumps)
- every other guest memory access has a one-compare fast path
- the GX command FIFO's read and write positions sit on separate cache lines

## Screenshots

Captured on a Switch (1280x720). The overlay at the top right is the **Frame rate display** setting:
frames per second, internal resolution and the game thread's CPU load.

| | |
| --- | --- |
| ![ReBirthNX on the Switch HOME menu](docs/screenshots/home-menu.jpg) | ![Boot screen on a normal start](docs/screenshots/loading.jpg) |
| On the HOME menu (through a forwarder; releases ship the `.nro` only) | Boot screen on a normal start |
| ![In-game settings menu](docs/screenshots/settings-menu.jpg) | ![Title screen](docs/screenshots/title.jpg) |
| In-game settings menu (+ and - together) | Title screen |
| ![Gameplay, boss fight](docs/screenshots/gameplay-boss.jpg) | ![Gameplay, later stage](docs/screenshots/gameplay-stage.jpg) |
| Gameplay at resolution 2x, 60 fps | Gameplay at resolution 2x, 60 fps |
| ![Game's Screen Adjust menu, HUD1](docs/screenshots/screen-adjust-hud1.jpg) | ![Game's Screen Adjust menu, HUD2](docs/screenshots/screen-adjust-hud2.jpg) |
| The game's own Screen Adjust: HUD1 moves the score bar | HUD2 moves the power-up bar |

The next two images are not captures: they are rendered from the same font, logo and layout code the
`.nro` uses. First start, while the WAD is unpacked:

![First start: the WAD is unpacked with a progress bar](docs/splash.png)

The pre-launch settings menu (hold L or ZL while starting; + or B starts the game):

![Settings menu shown when L or ZL is held at start](docs/boot-menu.png)

Screen filters, illustrated: the filters applied in software to a small upstream frame
(`docs/boot-sequence.png`), scaled up the way the Switch scales the game's 480 lines to the screen.

![Screen filters: smooth, sharp bilinear, nearest, scanlines, CRT, Scale2x](docs/screen-filters.png)

The original project's test run (health screen, Konami logo, save creation, menus, intro, stage 1),
all from the recompiled code:

![Boot sequence from the original project](docs/boot-sequence.png)

## What you need

- A Nintendo Switch that runs homebrew (custom firmware with the homebrew menu), a Switch 2 with a
  homebrew launcher that loads libounce programs, or an Apple-silicon Mac (macOS 11 or newer).
- Your own **Gradius ReBirth** WAD, as described below.
- About 70 MB free on the SD card (the WAD plus the unpacked `game` folder), or the same on the Mac.

### Which WAD

Only one version of the game works, because the translated code has this executable's addresses built in:

| | |
| --- | --- |
| Game | Gradius ReBirth (USA), WiiWare |
| Title ID | `WGDE` (`00010001-57474445`) |
| Title version | 257 |
| `main.dol` inside the WAD | 2,975,552 bytes, SHA-1 `ce8939570323401023f44f172e74fd8346d55e84` |

On start the runtime checks the SHA-1 of `main.dol` (not of the WAD file) and shows "different version" if it
doesn't match. The WAD file's own checksum is not checked, since WADs of the same title can be packed
differently. The European release (`WGDP`) has a different `main.dol` and is not supported.

## Installing and playing

1. Download the zip for your platform from [Releases](../../releases):
   `ReBirthNX-<version>-switch.zip`, `ReBirthNX-<version>-switch2.zip` or `ReBirthNX-<version>-macos.zip`.
2. Switch 1: copy the `switch/GradiusNX` folder from its zip to `sdmc:/switch/GradiusNX`, so you have
   `sdmc:/switch/GradiusNX/gradius.nro`.
   Switch 2: copy `switch/GradiusNX2` from its zip to `sdmc:/switch/GradiusNX2` the same way.
3. Put your WAD in the same folder as the `.nro`, with any file name (`<your WAD>.wad`).
4. Start **ReBirthNX** (or **ReBirthNX2** on Switch 2) from the homebrew menu. Starting the homebrew menu
   through a game (hold R while starting a game) is recommended: that gives the game the full memory and CPU.
   The Album (applet mode) has less memory and is untested.
5. The first start unpacks the WAD into a `game` subfolder (about a minute, with a progress bar). After that
   the WAD isn't needed any more.

Files in `sdmc:/switch/GradiusNX/` (the Switch 2 folder is the same):

| File | What it is |
| --- | --- |
| `gradius.ini` | Settings (made on the first start; the menus write it) |
| `gradius.log` | Log of the last run |
| `nand/` | Saves |
| `game/` | The game unpacked from your WAD |

### macOS

1. Unzip `ReBirthNX-<version>-macos.zip` and move **Gradius ReBirth.app** anywhere you like (for example
   `/Applications`).
2. On the first start, put your WAD in `~/Library/Application Support/Gradius ReBirth/` (the app creates the
   folder). You can also drop it next to the app. The app itself stays read-only.
3. The first start unpacks the WAD into `~/Library/Application Support/Gradius ReBirth/game`. The settings
   (`gradius.ini`), log, saves (`nand/`) and screenshots stay in the same folder.
4. If macOS blocks the unsigned build after downloading it, right-click the app and choose **Open** once, or
   run `xattr -dr com.apple.quarantine "/Applications/Gradius ReBirth.app"`.

Keyboard controls are the same as the original Windows build (arrows, X/Z/A/S, Enter and the F1/Esc
settings menu); SDL2 game controllers are picked up automatically.

### Controls

Pro Controller, Joy-Con pair or handheld act as a **Wii Classic Controller**, button for button:
A, B, X, Y, L, R, ZL, ZR, +, -, both sticks and the d-pad. If the game asks for a grip, pick Classic Controller.

| Button | Does |
| --- | --- |
| **+ and - together** | Settings menu (d-pad to move and change, A to apply, B to close) |
| **Hold L or ZL** while starting the `.nro` | Settings menu before the game starts (use it if a setting leaves the screen black) |
| Right stick click (hold) | Fast-forward |
| HOME | The Switch's HOME menu (there is no Wii HOME button) |
| **F1 or Esc** (Mac) / **Start+Back** (controller) | Settings menu |
| **Tab** (Mac) | Fast-forward |

### Settings

Everything is in both menus and in `gradius.ini`. The Switch-only items (docked resolution, CPU/GPU boost,
the screen filters and the boot menu) are left out of the Mac menu; the Mac menu has the original desktop
options instead (window scale, fullscreen, 8x MSAA).

| Setting | Options | Notes |
| --- | --- | --- |
| Resolution | 1x 640x528, 2x 1280x1056, 3x 1920x1584 | Internal render resolution (handheld, and docked when docked is "Same as handheld"). Default 1x |
| Resolution docked | Same as handheld, 1x, 2x, 3x | Used in the dock. Default 2x |
| Aspect ratio | 4:3, 4:3 Wii pixel aspect, 16:9 | Wii pixel aspect shows the 640 pixels at the NTSC 10:11 shape (slightly narrower, as on a CRT TV). 16:9 stretches |
| Scaling | Fit screen, Integer | Integer scales the game's 480 lines by a whole number: even scanlines, smaller picture |
| Screen filter | Smooth, Sharp bilinear, Nearest, Scanlines, CRT, Scale2x | Sharp, Nearest and Scale2x are made for resolution 1x |
| Scanline strength | 15% to 90% | For Scanlines and CRT |
| Sprite filter | Game default, Sharp, Smooth | Sharp keeps the pixel art crisp at 2x/3x |
| Frame rate display | Off, On | Shows fps, resolution and the game's CPU load at the top right |
| Anti-aliasing | Off, 2x MSAA, 4x MSAA | Edges of 3D models only; sprites are unchanged |
| Mipmaps | Off (original), On (trilinear) | Only textures drawn smaller than their size |
| Anisotropic filter | Off, 2x, 4x, 8x, 16x | Only surfaces seen at an angle, which this game has few of |
| Game speed | Normal to 8x | Fast-forward |
| CPU boost | Off (1020 MHz), On (1785 MHz) | The clock retail games use in boost mode; more battery |
| GPU boost | Off (system), 460 MHz, 768 MHz | Helps 2x/3x in busy scenes; 768 MHz is the docked clock (more heat and battery in handheld). Never lowers the clock |
| Debug log + shots | Off, On | Applies on the next start: turns on the `[env]` section of `gradius.ini` (frame log, periodic screenshots to `shots/`) |
| Log file | Off, Minimal, Full | `gradius.log` next to the .nro. Minimal: errors, exit code and crash dumps only. Bug reports need Full (the default). Applies on the next start |
| Reset to defaults | | |
| Close menu | | Also B, or + and - together |
| Quit game | | Ends the process (see [Status](#status)) |

The menu order matches the table. The pre-launch menu has the same items, with **Start game** in place of
Close menu; there Left/Right/A change a value and + or B starts the game.

**Suggested:** handheld at resolution 1x with Sharp bilinear or Scanlines; docked at 2x or 3x. With these the
game runs at 60 fps; at 2x/3x in handheld the busiest scenes can drop frames (both the CPU and the GPU are
near their limit there; GPU boost has not been tested in those scenes yet).

## Status

- Plays through the menus and stages on Switch hardware at 60 fps at resolution 1x in the tested stages. A
  few scenes slow down briefly.
- The macOS build runs the same code at a locked 60 fps at 2x (1280x1056) on an M4 Pro, with 4x MSAA and
  16x anisotropic filtering, through Apple's OpenGL 4.1 implementation.
- Quitting (Quit game in the menu, or closing the software from the HOME menu) ends the process, so you return to the HOME menu rather than the homebrew menu.
  One report of a system error message after quitting; the Switch recovered on its own.
- The game's online ranking needs network services that aren't emulated.
- `language` in `gradius.ini` sets the console language the game sees (-1 = auto from the title's region, 0-9 = Wii
  language codes); not in the menus. The USA release only has English.
- `wide_view` in `gradius.ini` (a widescreen hack: more playfield at the sides) is experimental and not in the menus.

## Building

GitHub Actions builds the Switch 1 `.nro` on every push (`.github/workflows/build-switch.yml`, download from
the run's Artifacts). The three release zips are assembled locally from the platform builds (see
`tools/package_release.sh`). The Switch 1 build, with Docker (Windows: in WSL):

```sh
docker run --rm -it -v "$PWD":/src -w /src/src devkitpro/devkita64:latest bash -c '
  dkp-pacman -Sy --needed --noconfirm switch-sdl2 switch-mesa switch-libdrm_nouveau &&
  cmake -S . -B build-nx -DCMAKE_TOOLCHAIN_FILE=$DEVKITPRO/cmake/Switch.cmake -DCMAKE_BUILD_TYPE=Release &&
  cmake --build build-nx -j2'
```

Output: `src/build-nx/gradius.nro`. The generated C++ in `src/gen` is committed, so building needs no game
files. To regenerate it from your own `main.dol` (only needed after changing `src/recomp.py`):

```sh
python3 tools/prepare_wad.py <your WAD> game          # needs: pip install libWiiPy
cd src && python3 recomp.py ../game/main.dol symbols.txt gen 300
```

### Nintendo Switch 2

The same tree also builds for Switch 2 with libounce/OunceVK (Mesa Zink over Vulkan). The same recompiled
game and runtime are used; the platform layer presents 1920x1080 through EGL and keeps the single-context
presentation path.

```sh
source /opt/devkitpro/switch2vars.sh
cmake -S src -B src/build-nx2 -G Ninja \
      -DCMAKE_TOOLCHAIN_FILE=$DEVKITPRO/libounce/cmake/Switch2.cmake \
      -DCMAKE_BUILD_TYPE=Release
cmake --build src/build-nx2 --parallel
```

Output: `src/build-nx2/gradius.nro` (the `OUN0` record makes it a libounce program). Copy it to
`sdmc:/switch/GradiusNX2/`, put your own `.wad` next to it, and launch it from the homebrew menu. See
[SWITCH2.md](SWITCH2.md) for the technical differences from the Switch 1 port.

Technical notes on the Switch ports are in [SWITCH.md](SWITCH.md) and [SWITCH2.md](SWITCH2.md).

### macOS (Apple silicon)

The macOS target builds a native arm64 app that uses a normal SDL2 window and Apple's Metal-backed OpenGL
4.1. SDL2 is available from Homebrew (`brew install sdl2`), and the generated C++ compiles with the Apple
command-line tools:

```sh
cmake -S src -B src/build-mac -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build src/build-mac --parallel
open "src/build-mac/Gradius ReBirth.app"
```

On the first start, put your own `.wad` in `~/Library/Application Support/Gradius ReBirth/` (or next to the
app). It is unpacked once into a `game` folder there; the `.app` itself stays read-only. The ini, log, NAND
and screenshots live in the same Application Support folder. Keyboard controls are the same as on Windows
(arrows, X/Z/A/S, Enter, F1 or Esc for the settings menu).

| Path | What it is |
| --- | --- |
| `src/recomp.py` | Recompiler: `main.dol` + symbols -> `src/gen/*.cpp` |
| `src/gen/` | The generated C++ |
| `src/runtime/` | Runtime: CPU context and memory, threads, IOS, GX -> OpenGL 3.3, AX audio, input |
| `src/runtime/gl_platform_switch.cpp`, `switch_sys.cpp` | Switch window, input, presentation filters, boot screen, clocks |
| `src/hle.txt` | Guest functions replaced by host code or stubbed |
| `config/` | Symbols and decomp-toolkit (dtk) project files |
| `tools/` | WAD unpacking, symbol matching, `png_to_header.py` for the menu images |

## Credits

- **[darkuni](https://github.com/darkuni)**: the recompilation itself - the recompiler, the runtime (IOS,
  GX -> OpenGL, AX audio, input), the symbol work and the first-start setup, in
  [darkuni/gradius-rebirth-recomp](https://github.com/darkuni/gradius-rebirth-recomp). This fork is built on all of it.
- **SodaSoba1**: the Nintendo Switch port and the ReBirthNX artwork (logo, icon, menu header).
- [devkitPro](https://devkitpro.org), [libnx and switchbrew](https://switchbrew.org), mesa and SDL2 for the
  Switch toolchain and libraries; [libounce and OunceVK](https://github.com/ouncebrew) for the Switch 2 build.
- The [Dolphin](https://dolphin-emu.org) project for the replacement Wii system fonts, and DejaVu for the menu font
  (see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)).

## Disclaimer

This is an unofficial fan project. It is **not affiliated with, endorsed by, or sponsored by** Konami Digital
Entertainment, M2 Co., Ltd. or Nintendo. *Gradius ReBirth* and all related names and marks belong to their
respective owners. This repository and its releases contain no game data (graphics, sound, levels): those come
from your own legally obtained WAD. `src/gen` and the `.nro` contain code machine-translated from the game's executable.

## License

The project's own code is released under the [MIT License](LICENSE). Bundled third-party components (fonts,
OpenGL headers) keep their own licenses; see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
