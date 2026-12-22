// platform.cpp -- see platform.hpp. This file deliberately includes no raymotion header.
#include "platform.hpp"

#include <filesystem>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <csignal>
#endif

namespace fs = std::filesystem;

namespace srv {
namespace {

std::atomic<bool>* gStop = nullptr;

#ifdef _WIN32
BOOL WINAPI onConsoleEvent(DWORD type) {
    switch (type) {
        case CTRL_C_EVENT:
        case CTRL_BREAK_EVENT:
        case CTRL_CLOSE_EVENT:
        case CTRL_SHUTDOWN_EVENT:
            if (gStop) gStop->store(true);
            return TRUE;
        default:
            return FALSE;
    }
}
#else
void onSignal(int) {
    if (gStop) gStop->store(true);
}
#endif

} // namespace

std::string executablePath(const char* argv0) {
#ifdef _WIN32
    wchar_t buffer[MAX_PATH];
    const DWORD n = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
    if (n) return fs::path(buffer).u8string();
#else
    std::error_code ec;
    const fs::path link = fs::read_symlink("/proc/self/exe", ec);
    if (!ec) return link.u8string();
#endif
    const std::string fallback = argv0 ? argv0 : "raymotion_server";
    std::error_code failed;
    const fs::path absolute = fs::absolute(fs::u8path(fallback), failed);
    return failed ? fallback : absolute.u8string();
}

void installStopHandler(std::atomic<bool>& stop) {
    gStop = &stop;
#ifdef _WIN32
    SetConsoleCtrlHandler(onConsoleEvent, TRUE);
#else
    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);
#endif
}

} // namespace srv
