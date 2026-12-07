#pragma once
#include <roverreceiver/core/AudioBlock.hpp>
#include <span>
#include <vector>
namespace roverreceiver {
class AudioFormatAdapter {
public:
    static std::vector<float> Mono48k(const AudioBlock& block);
    static std::vector<std::int16_t> Pcm16(std::span<const float> samples);
};
}
