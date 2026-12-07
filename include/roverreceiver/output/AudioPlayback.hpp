#pragma once
#include <cstdint>
#include <memory>
#include <span>
namespace roverreceiver {
class AudioPlayback {
public:
    AudioPlayback();
    ~AudioPlayback();
    bool Write(std::span<const std::int16_t> samples);
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
