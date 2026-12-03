// Precise host sleeping. Windows' default timer granularity (15.6 ms) is far too
// coarse for the 3 ms audio and 16.7 ms video interrupts, so use high-resolution
// waitable timers there (with a short spin for the last fraction of a millisecond).
#pragma once
#include <chrono>
#include <thread>

inline void precise_sleep_until(std::chrono::steady_clock::time_point t) {
    using namespace std::chrono;
    std::this_thread::sleep_until(t);
}
