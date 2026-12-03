#pragma once
#ifdef __APPLE__
#include <string>

// Directory of the executable, with a trailing slash. Resolves the .app bundle's
// Contents/MacOS directory when launched from Finder.
std::string macos_exe_dir(const char* argv0);

// Writable data directory: ~/Library/Application Support/Gradius ReBirth/.
// Created on first use; the .app bundle itself stays read-only.
std::string macos_data_dir();

// Run the guest on a large-stack thread while SDL/Cocoa events are pumped on
// the main thread. Must be called from the process's main thread.
int macos_run_main(int (*app)(int, char**), int argc, char** argv);
#endif
