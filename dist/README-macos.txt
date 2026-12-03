ReBirthNX - Gradius ReBirth for macOS (static recompilation)  @VERSION@
https://github.com/sodasoba1/gradius-rebirth-recomp

No game data is included. You need your own Gradius ReBirth WAD:
  Gradius ReBirth (USA), WiiWare, title ID WGDE (00010001-57474445), title version 257
  main.dol inside it: 2,975,552 bytes, sha1 ce8939570323401023f44f172e74fd8346d55e84
The European (WGDP) and other versions have a different main.dol and will not start.

Requirements
  Apple-silicon Mac (arm64), macOS 11 or newer. The app uses Apple's Metal-backed OpenGL 4.1.

Setup
  1. Move "Gradius ReBirth.app" where you like (for example /Applications).
  2. Put your WAD in ~/Library/Application Support/Gradius ReBirth/ (the folder is created on the
     first start). You can also put it next to the app. The app itself stays read-only.
  3. Open the app. The first start unpacks the WAD into
     ~/Library/Application Support/Gradius ReBirth/game and shows a progress window. After that the
     WAD is not needed any more.

  If macOS blocks the unsigned build after downloading the zip, right-click the app and choose
  Open once, or run:
     xattr -dr com.apple.quarantine "/Applications/Gradius ReBirth.app"

Controls
  Keyboard    arrows = Wii Remote d-pad, X = A, Z = B, A = 1, S = 2, Enter = +, Esc = -
              F1 or Esc      settings menu
              Tab            fast-forward
  Gamepad     SDL2 controllers are detected automatically; Start+Back opens the settings menu.

Files (in ~/Library/Application Support/Gradius ReBirth/)
  gradius.ini   settings (created on the first start; also editable in the settings menu)
  gradius.log   log of the last run
  nand/         saves
  game/         the unpacked game (made from your WAD)

Unofficial fan project, not affiliated with Konami, M2 or Nintendo. The app contains code
machine-translated from the game's executable; all game data comes from your own WAD.
Recompilation, runtime and tools: darkuni (https://github.com/darkuni/gradius-rebirth-recomp).
Switch port: SodaSoba1. macOS port: mysterypaint. System font: Droid Sans replacements from
Dolphin (Apache 2.0, see ipl-font-licenses.txt). Menu font: DejaVu Sans Mono (see
THIRD_PARTY_NOTICES.md).
