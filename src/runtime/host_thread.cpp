#include "host_thread.h"
#ifdef __SWITCH__
#include <switch.h>
#include <cstdio>

namespace {
struct Start { std::function<void()> fn; Thread t; };

void entry(void* p) {
    Start* s = (Start*)p;
    s->fn();
    // returning ends the libnx thread; the Start block is left behind (threads live for the whole run)
}

int pick_core(int want) {
    static u64 mask = [] {
        u64 m = 0;
        if (R_FAILED(svcGetInfo(&m, InfoType_CoreMask, CUR_PROCESS_HANDLE, 0)) || !m) m = 1;
        return m;
    }();
    int cores[4], n = 0;
    for (int i = 0; i < 4; i++) if (mask & (1ull << i)) cores[n++] = i;
    return n ? cores[want % n] : -2;
}
}  // namespace

void host_thread_spawn(std::function<void()> fn, size_t stack_size, int core, bool timer) {
    s32 prio = 0x2C;
    svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
    if (timer && prio > 0x20) prio--;
    stack_size = (stack_size + 0xFFF) & ~(size_t)0xFFF;
    Start* s = new Start{std::move(fn), {}};
    Result rc = threadCreate(&s->t, entry, s, nullptr, stack_size, prio, pick_core(core));
    if (R_FAILED(rc)) rc = threadCreate(&s->t, entry, s, nullptr, stack_size, prio, -2);
    if (R_FAILED(rc) || R_FAILED(threadStart(&s->t))) {
        fprintf(stderr, "[thread] threadCreate failed: %X (stack %zu KiB)\n", rc, stack_size >> 10);
        fflush(stderr);
        svcExitProcess();
    }
}
#else
#include <thread>
void host_thread_spawn(std::function<void()> fn, size_t, int, bool) {
    std::thread(std::move(fn)).detach();
}
#endif
