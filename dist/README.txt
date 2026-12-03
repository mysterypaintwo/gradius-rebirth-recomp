ReBirthNX - Gradius ReBirth for Switch, Switch 2 and macOS (static recompilation)  @VERSION@
https://github.com/sodasoba1/gradius-rebirth-recomp

No game data is included. You need your own Gradius ReBirth WAD:
  Gradius ReBirth (USA), WiiWare, title ID WGDE (00010001-57474445), title version 257
  main.dol inside it: 2,975,552 bytes, sha1 ce8939570323401023f44f172e74fd8346d55e84
The European (WGDP) and other versions have a different main.dol and will not start.

This zip contains three builds of the same recompiled game:

  switch/GradiusNX/    Nintendo Switch 1 .nro (libnx + mesa OpenGL)
  switch/GradiusNX2/   Nintendo Switch 2 .nro (libounce + OunceVK)
  macOS/               native Apple-silicon app (SDL2 + Apple OpenGL 4.1)

Each folder also has a README.txt with the setup for that platform. You need the WAD only once
per platform: the first start unpacks it into a "game" folder and it is not needed after that.

Short version
  Switch:   copy switch/GradiusNX to sdmc:/switch/GradiusNX, put your WAD in that folder, and
            start ReBirthNX from the homebrew menu (title takeover recommended: hold R).
  Switch 2: copy switch/GradiusNX2 to sdmc:/switch/GradiusNX2, put your WAD there, and start
            ReBirthNX2 from the homebrew menu.
  macOS:    move Gradius ReBirth.app where you like, put your WAD in
            ~/Library/Application Support/Gradius ReBirth/ (or next to the app), and open it.

Unofficial fan project, not affiliated with Konami, M2 or Nintendo. The builds contain code
machine-translated from the game's executable; all game data comes from your own WAD.
Recompilation, runtime and tools: darkuni (https://github.com/darkuni/gradius-rebirth-recomp).
Switch port: SodaSoba1. macOS port and the v1.0 integration: mysterypaint.
System font: Droid Sans replacements from Dolphin (Apache 2.0, see ipl-font-licenses.txt).
Menu font: DejaVu Sans Mono (see THIRD_PARTY_NOTICES.md).
