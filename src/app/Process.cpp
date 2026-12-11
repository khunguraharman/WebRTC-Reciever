#include "Process.hpp"
#include <stdexcept>

#ifdef _WIN32
#include <windows.h>
#include <string>
#include <vector>
#else
#include <csignal>
#endif

namespace roverreceiver::process {
namespace {
std::atomic<bool> stopped{false};

#ifdef _WIN32
BOOL WINAPI ConsoleHandler(DWORD event) {
    if (event != CTRL_C_EVENT && event != CTRL_BREAK_EVENT && event != CTRL_CLOSE_EVENT)
        return FALSE;
    stopped.store(true, std::memory_order_relaxed);
    return TRUE;
}
#else
static_assert(std::atomic<bool>::is_always_lock_free);

void SignalHandler(int) {
    stopped.store(true, std::memory_order_relaxed);
}
#endif
}

std::filesystem::path ExecutablePath() {
#ifdef _WIN32
    std::vector<wchar_t> buffer(32768);
    const auto count = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (!count || count >= buffer.size()) throw std::runtime_error("Cannot locate executable");
    return std::filesystem::path(std::wstring(buffer.data(), count));
#else
    return std::filesystem::read_symlink("/proc/self/exe");
#endif
}

const std::atomic<bool>& InstallStopHandlers() {
#ifdef _WIN32
    if (!SetConsoleCtrlHandler(ConsoleHandler, TRUE))
        throw std::runtime_error("Cannot install console stop handler");
#else
    if (std::signal(SIGINT, SignalHandler) == SIG_ERR ||
        std::signal(SIGTERM, SignalHandler) == SIG_ERR)
        throw std::runtime_error("Cannot install signal stop handlers");
#endif
    return stopped;
}
}
