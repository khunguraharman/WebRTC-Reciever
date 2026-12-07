#pragma once
#include <array>
#include <cstdint>
#include <cstddef>

namespace roverreceiver {
struct AudioBlock {
    // Up to 20 ms, 48 kHz stereo. Callbacks normally deliver 10 ms.
    std::array<std::int16_t, 1920> samples{};
    std::size_t frames = 0, channels = 0;
    int sampleRate = 0;
    std::uint64_t sequence = 0;
};
}
