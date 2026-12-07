#pragma once
#include <api/audio/audio_device_defines.h>
#include <modules/audio_device/include/audio_device_default.h>
#include <atomic>
#include <mutex>
#include <thread>

namespace roverreceiver {
// Drives NetEq/mixer at 10-ms intervals without playing the unprocessed audio.
// Actual playback happens only after Maxine on the audio worker.
class ClockedAudioDevice : public webrtc::webrtc_impl::AudioDeviceModuleDefault<webrtc::AudioDeviceModule> {
public:
    ~ClockedAudioDevice() override;
    int32_t RegisterAudioCallback(webrtc::AudioTransport* callback) override;
    int32_t StartPlayout() override;
    int32_t StopPlayout() override;
    bool Playing() const override { return running_; }
    int32_t Terminate() override { return StopPlayout(); }
    int16_t PlayoutDevices() override { return 1; }
    int32_t PlayoutIsAvailable(bool* available) override { *available = true; return 0; }
    int32_t RecordingIsAvailable(bool* available) override { *available = false; return 0; }
    int32_t StereoPlayout(bool* enabled) const override { *enabled = false; return 0; }
    int32_t StereoRecording(bool* enabled) const override { *enabled = false; return 0; }
private:
    std::mutex mutex_;
    webrtc::AudioTransport* callback_ = nullptr;
    std::atomic<bool> running_ = false;
    std::thread thread_;
};
}
