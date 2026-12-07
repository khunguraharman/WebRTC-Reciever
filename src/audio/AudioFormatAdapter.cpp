#include <roverreceiver/audio/AudioFormatAdapter.hpp>
#include <algorithm>
#include <cmath>
#include <stdexcept>
namespace roverreceiver {
std::vector<float> AudioFormatAdapter::Mono48k(const AudioBlock& b) {
    if (b.sampleRate != 48000 || b.channels < 1 || b.channels > 2 || b.frames > b.samples.size() / b.channels)
        throw std::runtime_error("Audio pipeline requires 48-kHz PCM16 mono or stereo");
    std::vector<float> result(b.frames);
    for (size_t i = 0; i < b.frames; ++i) {
        float sum = 0;
        for (size_t ch = 0; ch < b.channels; ++ch) sum += b.samples[i * b.channels + ch];
        result[i] = sum / (32768.f * static_cast<float>(b.channels));
    }
    return result;
}
std::vector<std::int16_t> AudioFormatAdapter::Pcm16(std::span<const float> samples) {
    std::vector<std::int16_t> result(samples.size());
    for (size_t i = 0; i < samples.size(); ++i) {
        const float s = std::isfinite(samples[i]) ? samples[i] : 0.f;
        result[i] = static_cast<std::int16_t>(std::lround(std::clamp(s * 32768.f, -32768.f, 32767.f)));
    }
    return result;
}
}
