#include <roverreceiver/webrtc/ClockedAudioDevice.hpp>
#include <array>
#include <chrono>
#include <windows.h>
#include <mmsystem.h>
namespace roverreceiver {
ClockedAudioDevice::~ClockedAudioDevice() { StopPlayout(); }
int32_t ClockedAudioDevice::RegisterAudioCallback(webrtc::AudioTransport* cb) {
    std::lock_guard lock(mutex_); callback_ = cb; return 0;
}
int32_t ClockedAudioDevice::StartPlayout() {
    if (running_.exchange(true)) return 0;
    thread_ = std::thread([this] {
        const bool timer = timeBeginPeriod(1) == TIMERR_NOERROR;
        std::array<int16_t, 480> discard{};
        auto deadline = std::chrono::steady_clock::now();
        while (running_) {
            {
                std::lock_guard lock(mutex_);
                if (callback_) {
                    size_t count = 0; int64_t elapsed = 0, ntp = 0;
                    callback_->NeedMorePlayData(480, sizeof(int16_t), 1, 48000,
                                               discard.data(), count, &elapsed, &ntp);
                }
            }
            deadline += std::chrono::milliseconds(10);
            const auto now = std::chrono::steady_clock::now();
            if (deadline < now) deadline = now;
            std::this_thread::sleep_until(deadline);
        }
        if (timer) timeEndPeriod(1);
    });
    return 0;
}
int32_t ClockedAudioDevice::StopPlayout() {
    running_ = false;
    if (thread_.joinable()) thread_.join();
    return 0;
}
}
