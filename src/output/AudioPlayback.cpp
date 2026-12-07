#include <roverreceiver/output/AudioPlayback.hpp>
#include <windows.h>
#include <mmsystem.h>
#include <array>
#include <algorithm>
#include <stdexcept>
namespace roverreceiver {
struct AudioPlayback::Impl {
    struct Slot { WAVEHDR header{}; std::array<int16_t, 480> samples{}; bool prepared = false; };
    HWAVEOUT device = nullptr;
    std::array<Slot, 6> slots;
    size_t next = 0;
    ~Impl() {
        if (!device) return;
        waveOutReset(device);
        for (auto& s : slots) if (s.prepared) waveOutUnprepareHeader(device, &s.header, sizeof(s.header));
        waveOutClose(device);
    }
};
AudioPlayback::AudioPlayback() : impl_(std::make_unique<Impl>()) {
    WAVEFORMATEX format{};
    format.wFormatTag = WAVE_FORMAT_PCM; format.nChannels = 1; format.nSamplesPerSec = 48000;
    format.wBitsPerSample = 16; format.nBlockAlign = 2; format.nAvgBytesPerSec = 96000;
    if (waveOutOpen(&impl_->device, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR)
        throw std::runtime_error("Cannot open 48-kHz audio playback device; use --no-playback if no speaker is available");
}
AudioPlayback::~AudioPlayback() = default;
bool AudioPlayback::Write(std::span<const int16_t> samples) {
    if (samples.size() != 480) throw std::runtime_error("Playback requires 10-ms mono frames");
    auto& slot = impl_->slots[impl_->next];
    if (slot.prepared && !(slot.header.dwFlags & WHDR_DONE)) return false;
    if (slot.prepared) {
        if (waveOutUnprepareHeader(impl_->device, &slot.header, sizeof(slot.header)) != MMSYSERR_NOERROR)
            throw std::runtime_error("Cannot release audio playback buffer");
        slot.prepared = false;
    }
    std::copy(samples.begin(), samples.end(), slot.samples.begin());
    slot.header = {}; slot.header.lpData = reinterpret_cast<char*>(slot.samples.data());
    slot.header.dwBufferLength = static_cast<DWORD>(samples.size_bytes());
    if (waveOutPrepareHeader(impl_->device, &slot.header, sizeof(slot.header)) != MMSYSERR_NOERROR)
        throw std::runtime_error("Cannot prepare audio playback buffer");
    slot.prepared = true;
    if (waveOutWrite(impl_->device, &slot.header, sizeof(slot.header)) != MMSYSERR_NOERROR)
        throw std::runtime_error("Cannot submit audio playback buffer");
    impl_->next = (impl_->next + 1) % impl_->slots.size(); return true;
}
}
