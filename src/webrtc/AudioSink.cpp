#include <roverreceiver/webrtc/AudioSink.hpp>
#include <cstring>
#include <utility>
namespace roverreceiver {
AudioSink::AudioSink(std::function<void(AudioBlock)> callback) : callback_(std::move(callback)) {}
void AudioSink::OnData(const void* data, int bits, int rate, size_t channels, size_t frames,
                       std::optional<int64_t>, const webrtc::RtpPacketInfos&) {
    AudioBlock block;
    block.sequence = sequence_++;
    if (!data || bits != 16 || rate != 48000 || channels < 1 || channels > 2 || frames > block.samples.size() / channels) {
        ++rejected_; return;
    }
    block.frames = frames; block.channels = channels; block.sampleRate = rate;
    std::memcpy(block.samples.data(), data, frames * channels * sizeof(int16_t));
    if (callback_) callback_(std::move(block));
}
}
