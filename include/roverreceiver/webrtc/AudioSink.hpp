#pragma once
#include <api/media_stream_interface.h>
#include <roverreceiver/core/AudioBlock.hpp>
#include <atomic>
#include <functional>
namespace roverreceiver {
class AudioSink : public webrtc::AudioTrackSinkInterface {
public:
    explicit AudioSink(std::function<void(AudioBlock)> callback);
    void OnData(const void*, int, int, size_t, size_t, std::optional<int64_t>, const webrtc::RtpPacketInfos&) override;
    int NumPreferredChannels() const override { return 1; }
    size_t Rejected() const { return rejected_; }
private:
    std::function<void(AudioBlock)> callback_;
    std::atomic<size_t> rejected_ = 0;
    std::uint64_t sequence_ = 0;
};
}
