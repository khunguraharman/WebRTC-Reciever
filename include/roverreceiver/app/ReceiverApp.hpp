#pragma once
#include <roverreceiver/core/Config.hpp>
#include <atomic>
namespace roverreceiver {
class ReceiverApp {
public:
    static int Run(const Config& config, const std::atomic<bool>& stop, int durationSeconds);
    static void SelfTest();
};
}
