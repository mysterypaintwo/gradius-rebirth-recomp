#ifdef __APPLE__
// macOS process glue: Cocoa wants the window and event pump on the main thread,
// while the recompiled guest needs a large stack of its own. This file owns that
// split and keeps all writable data out of the .app bundle.
#include "macos_sys.h"
#include "gl_platform.h"
#include "host_thread.h"
#include "config.h"
#include "game.h"

#include <mach-o/dyld.h>
#include <SDL2/SDL.h>
#include <climits>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <atomic>
#include <filesystem>
#include <string>

std::string macos_exe_dir(const char* argv0) {
    char raw[PATH_MAX];
    uint32_t size = sizeof raw;
    if (_NSGetExecutablePath(raw, &size) == 0) {
        char resolved[PATH_MAX];
        if (realpath(raw, resolved)) return std::string(resolved, strrchr(resolved, '/') + 1 - resolved);
        return std::string(raw, strrchr(raw, '/') + 1 - raw);
    }
    std::string a = argv0 ? argv0 : "";
    size_t slash = a.find_last_of('/');
    return slash == std::string::npos ? std::string("./") : a.substr(0, slash + 1);
}

std::string macos_data_dir() {
    const char* home = getenv("HOME");
    std::string dir = std::string(home && *home ? home : ".") +
                      "/Library/Application Support/" GAME_NAME "/";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir;
}

int macos_run_main(int (*app)(int, char**), int argc, char** argv) {
    // The window size and filters come from the ini, so load it before the
    // window is created. app_main() loads it again once the game folder is known.
    std::string ini = macos_data_dir() + GAME_INI;
    config_load(ini.c_str());

    if (!gl_platform_main_init()) return 1;

    std::atomic<bool> done{false};
    int rc = 1;
    host_thread_spawn([&] {
        rc = app(argc, argv);
        done.store(true);
    }, 16u << 20, HOST_CORE_GUEST);

    while (!done.load()) {
        gl_platform_main_pump();
        SDL_Delay(2);
    }
    // The presenter thread is still running; do not run static destructors under it.
    config_save();
    std::_Exit(rc);
    return rc;
}
#endif
