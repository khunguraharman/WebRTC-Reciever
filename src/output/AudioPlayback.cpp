#include <roverreceiver/output/AudioPlayback.hpp>
#include <portaudio.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <stdexcept>
#include <string>

namespace roverreceiver {
namespace {
constexpr size_t frameSamples = 480;
constexpr size_t slotCount = 7; // One empty slot distinguishes a full queue from an empty queue.

void Check(PaError error, const char* operation) {
    if (error != paNoError)
        throw std::runtime_error(std::string(operation) + ": " + Pa_GetErrorText(error) +
                                 "; use --no-playback if no speaker is available");
}
}

struct AudioPlayback::Impl {
    PaStream* stream = nullptr;
    bool initialized = false;
    std::array<std::array<int16_t, frameSamples>, slotCount> slots{};
    // Write publishes slots to the PortAudio callback, which releases each consumed slot.
    std::atomic<size_t> read{0}, write{0};
    size_t consumed = 0;

    ~Impl() {
        if (stream) {
            Pa_AbortStream(stream);
            Pa_CloseStream(stream);
        }
        if (initialized) Pa_Terminate();
    }

    static int Render(const void*, void* output, unsigned long frames,
                      const PaStreamCallbackTimeInfo*, PaStreamCallbackFlags, void* context) {
        auto& self = *static_cast<Impl*>(context);
        auto* samples = static_cast<int16_t*>(output);
        size_t remaining = frames;
        while (remaining) {
            const auto slot = self.read.load(std::memory_order_relaxed);
            if (slot == self.write.load(std::memory_order_acquire)) {
                std::fill_n(samples, remaining, 0);
                break;
            }
            const auto count = std::min(remaining, frameSamples - self.consumed);
            std::copy_n(self.slots[slot].data() + self.consumed, count, samples);
            remaining -= count;
            samples += count;
            self.consumed += count;
            if (self.consumed == frameSamples) {
                self.consumed = 0;
                self.read.store((slot + 1) % slotCount, std::memory_order_release);
            }
        }
        return paContinue;
    }
};

AudioPlayback::AudioPlayback() : impl_(std::make_unique<Impl>()) {
    Check(Pa_Initialize(), "Cannot initialize PortAudio");
    impl_->initialized = true;
    Check(Pa_OpenDefaultStream(&impl_->stream, 0, 1, paInt16, 48000, frameSamples,
                               Impl::Render, impl_.get()), "Cannot open 48-kHz audio playback device");
    Check(Pa_StartStream(impl_->stream), "Cannot start audio playback");
}

AudioPlayback::~AudioPlayback() = default;

bool AudioPlayback::Write(std::span<const int16_t> samples) {
    if (samples.size() != frameSamples) throw std::runtime_error("Playback requires 10-ms mono frames");
    const auto slot = impl_->write.load(std::memory_order_relaxed);
    const auto next = (slot + 1) % slotCount;
    if (next == impl_->read.load(std::memory_order_acquire)) return false;
    std::copy(samples.begin(), samples.end(), impl_->slots[slot].begin());
    impl_->write.store(next, std::memory_order_release);
    return true;
}
}
