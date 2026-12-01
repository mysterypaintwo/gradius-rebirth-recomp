// Host thread creation for the runtime. On PC this is a detached std::thread; on the
// Switch it is a libnx thread with an explicit stack size (recompiled guest calls nest
// on the host stack) pinned to a core, because libnx would otherwise put every thread
// on the process's default core.
#pragma once
#include <cstddef>
#include <functional>

enum HostCore {
    HOST_CORE_GUEST = 0,   // guest threads (only one runs at a time) and the main emulation thread
    HOST_CORE_GX    = 1,   // GX command processing / rendering
    HOST_CORE_IO    = 2,   // retrace, audio and alarm timers, input, presentation
};

// stack_size is rounded up to 4 KiB; timer = run at a slightly higher priority (VI/AI/decrementer)
void host_thread_spawn(std::function<void()> fn, size_t stack_size = 1u << 20, int core = HOST_CORE_IO, bool timer = false);
