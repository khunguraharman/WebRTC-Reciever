#pragma once

#include <atomic>
#include <filesystem>

namespace roverreceiver::process {
std::filesystem::path ExecutablePath();
const std::atomic<bool>& InstallStopHandlers();
}
