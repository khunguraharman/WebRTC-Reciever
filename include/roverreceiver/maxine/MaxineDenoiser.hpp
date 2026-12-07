#pragma once
#include <filesystem>
#include <memory>
#include <span>
#include <vector>
namespace roverreceiver {
class MaxineDenoiser {
public:
    MaxineDenoiser(const std::filesystem::path& dll, const std::filesystem::path& model,
                  const std::filesystem::path& sdkRoot = {});
    ~MaxineDenoiser();
    MaxineDenoiser(const MaxineDenoiser&) = delete;
    MaxineDenoiser& operator=(const MaxineDenoiser&) = delete;
    size_t FrameSamples() const;
    void Run(std::span<const float> input, std::span<float> output);
    void Reset();
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
