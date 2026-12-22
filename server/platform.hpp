// platform.hpp -- the two operating system services main() needs.
//
// They live in their own translation unit because <windows.h> cannot share one with raylib.h,
// which rmtn/json.hpp includes: winuser.h declares CloseWindow and ShowCursor, which raylib
// also declares, and they cannot be overloaded.
#pragma once
#include <atomic>
#include <string>

namespace srv {

// The path of this executable, so that a job can be rendered by a copy of it.
std::string executablePath(const char* argv0);

// Sets 'stop' when the process is asked to quit: Ctrl+C or a closing console on Windows,
// SIGINT and SIGTERM elsewhere.
void installStopHandler(std::atomic<bool>& stop);

} // namespace srv
