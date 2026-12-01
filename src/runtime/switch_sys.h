// libnx-specific helpers used by the portable runtime. Implemented in switch_sys.cpp so
// the libnx headers (and their type/macro names) stay out of the runtime sources.
#pragma once
#ifdef __SWITCH__
#include <cstdint>
bool switch_reserve_guest();                        // sets g_mem_base and maps MEM1/MEM2/locked cache
void switch_status(const char* text);              // text console (setup progress), until switch_status_end
void switch_status_end();
void switch_error(const char* text);
void switch_boot_menu();                           // settings in the text console if L/ZL is held at launch               // text console, waits for + (or the HOME menu closing the app)
void switch_cpu_clock_update();                    // apply g_cfg.cpu_boost (called about once a second; cheap)
void switch_cpu_clock_restore();                   // back to the clock the system had before the game
[[noreturn]] void switch_quit(int rc);             // terminate the process (other host threads can't be joined)
int switch_run_main(int (*app)(int, char**), int argc, char** argv);   // runs app on a big-stack thread
#endif
