#pragma once
#include <roverreceiver/core/AudioBlock.hpp>
#include <roverreceiver/core/BoundedQueue.hpp>
#include <roverreceiver/core/Config.hpp>
#include <atomic>
#include <condition_variable>
#include <functional>
#include <span>
#include <mutex>
#include <thread>
namespace roverreceiver {
class AudioPipeline {
public:
    using Output = std::function<void(std::span<const int16_t>)>;
    explicit AudioPipeline(const Config&, Output output = {});
    ~AudioPipeline();
    void Submit(AudioBlock block);
    void WaitReady();
    std::string Error() const;
    size_t Processed() const { return processed_; }
    size_t Dropped() const { return queue_.Dropped(); }
    size_t PlaybackDrops() const { return playbackDrops_; }
    double ProcessingMs() const { return processingMs_; }
private:
    void Work();
    Config config_;
    Output output_;
    BoundedQueue<AudioBlock, 6> queue_;
    mutable std::mutex mutex_;
    std::condition_variable ready_;
    bool initialized_ = false;
    std::string error_;
    std::atomic<size_t> processed_ = 0, playbackDrops_ = 0;
    std::atomic<double> processingMs_ = 0;
    std::thread worker_;
};
}
