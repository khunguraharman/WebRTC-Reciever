#include <roverreceiver/audio/AudioPipeline.hpp>
#include <roverreceiver/audio/AudioFormatAdapter.hpp>
#include <roverreceiver/maxine/MaxineDenoiser.hpp>
#include <roverreceiver/output/AudioPlayback.hpp>
#include <chrono>
#include <iostream>
#include <optional>
#include <stdexcept>
namespace roverreceiver {
AudioPipeline::AudioPipeline(const Config& c) : config_(c), worker_([this] { Work(); }) {}
AudioPipeline::~AudioPipeline() { queue_.Close(); if (worker_.joinable()) worker_.join(); }
void AudioPipeline::Submit(AudioBlock b) { queue_.Push(std::move(b)); }
std::string AudioPipeline::Error() const { std::lock_guard lock(mutex_); return error_; }
void AudioPipeline::WaitReady() {
    std::unique_lock lock(mutex_);
    ready_.wait(lock, [&] { return initialized_ || !error_.empty(); });
    if (!error_.empty()) throw std::runtime_error(error_);
}
void AudioPipeline::Work() {
    try {
        // Create, run, and destroy the effect on the same worker/CUDA thread.
        std::unique_ptr<MaxineDenoiser> denoiser;
        std::unique_ptr<AudioPlayback> playback;
        if (config_.denoise) denoiser = std::make_unique<MaxineDenoiser>(config_.maxineDll, config_.maxineModel, config_.maxineRoot);
        else std::cout << "Denoising explicitly disabled: processing raw decoded audio.\n";
        if (config_.playback) playback = std::make_unique<AudioPlayback>();
        const size_t frameSize = denoiser ? denoiser->FrameSamples() : 480;
        std::vector<float> pending, output(frameSize);
        std::vector<int16_t> speaker;
        pending.reserve(frameSize + 960); speaker.reserve(frameSize + 480);
        { std::lock_guard lock(mutex_); initialized_ = true; ready_.notify_all(); }
        std::optional<uint64_t> nextSequence;
        while (auto block = queue_.Pop()) {
            if (nextSequence && block->sequence != *nextSequence) {
                pending.clear(); speaker.clear(); if (denoiser) denoiser->Reset();
            }
            nextSequence = block->sequence + 1;
            auto mono = AudioFormatAdapter::Mono48k(*block);
            pending.insert(pending.end(), mono.begin(), mono.end());
            while (pending.size() >= frameSize) {
                const auto begin = std::chrono::steady_clock::now();
                const std::span<const float> in(pending.data(), frameSize);
                if (denoiser) denoiser->Run(in, output); else std::copy(in.begin(), in.end(), output.begin());
                processingMs_ = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
                ++processed_;
                if (playback) {
                    auto pcm = AudioFormatAdapter::Pcm16(output);
                    speaker.insert(speaker.end(), pcm.begin(), pcm.end());
                    while (speaker.size() >= 480) {
                        if (!playback->Write({speaker.data(), 480})) ++playbackDrops_;
                        speaker.erase(speaker.begin(), speaker.begin() + 480);
                    }
                }
                pending.erase(pending.begin(), pending.begin() + static_cast<std::ptrdiff_t>(frameSize));
            }
        }
    } catch (const std::exception& e) { std::lock_guard lock(mutex_); error_ = e.what(); ready_.notify_all(); }
}
}
