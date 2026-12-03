ReBirthNX2 - Gradius ReBirth for Nintendo Switch 2 (static recompilation)  @VERSION@
https://github.com/sodasoba1/gradius-rebirth-recomp

No game data is included. You need your own Gradius ReBirth WAD:
  Gradius ReBirth (USA), WiiWare, title ID WGDE (00010001-57474445), title version 257
  main.dol inside it: 2,975,552 bytes, sha1 ce8939570323401023f44f172e74fd8346d55e84
The European (WGDP) and other versions have a different main.dol and will not start.

Setup
  1. Copy the "switch/GradiusNX2" folder to the root of your SD card:
       sdmc:/switch/GradiusNX2/gradius.nro
  2. Put your WAD in the same folder:
       sdmc:/switch/GradiusNX2/<your Gradius ReBirth WAD>.wad
  3. Start ReBirthNX2 from the Switch 2 homebrew menu. Title takeover (hold R while starting a
     game) is recommended: it gives the full memory and CPU.
  4. The first start unpacks the WAD into sdmc:/switch/GradiusNX2/game (progress bar, about a
     minute). After that the WAD is not needed any more.

This .nro contains an OUN0 record and needs the libounce homebrew environment. It presents through
EGL / OunceVK (Mesa Zink over Vulkan) at 1920x1080 in both handheld and docked mode.

Controls (Pro Controller, Joy-Con pair or handheld = Wii Classic Controller)
  A B X Y, L R ZL ZR, + -, both sticks, d-pad   same buttons on the Classic Controller
                                                (if the game asks for a grip, pick Classic Controller)
  + and - together                              settings menu
  Hold L or ZL while starting the .nro          settings menu before the game starts
  Right stick click (hold)                      fast-forward
  There is no Wii HOME button; the Switch HOME button works as usual.

Files (in sdmc:/switch/GradiusNX2/)
  gradius.ini   settings (created on the first start; also editable in the settings menu)
  gradius.log   log of the last run
  nand/         saves
  game/         the unpacked game (made from your WAD)

Unofficial fan project, not affiliated with Konami, M2 or Nintendo. The .nro contains code
machine-translated from the game's executable; all game data comes from your own WAD.
Recompilation, runtime and tools: darkuni (https://github.com/darkuni/gradius-rebirth-recomp).
Switch port: SodaSoba1. Switch 2 port: mysterypaint. System font: Droid Sans replacements from
Dolphin (Apache 2.0, see ipl-font-licenses.txt). Menu font: DejaVu Sans Mono (see
THIRD_PARTY_NOTICES.md).
