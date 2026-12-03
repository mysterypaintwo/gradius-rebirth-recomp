// Entry points the macOS runner needs from the SDL2/glad platform layer.
#pragma once

#if defined(__APPLE__)
// Create the window, GL contexts, audio device and presenter thread on the
// Cocoa main thread. Call before starting the guest.
bool gl_platform_main_init();
// One event/input pump iteration on the Cocoa main thread.
void gl_platform_main_pump();
#endif
