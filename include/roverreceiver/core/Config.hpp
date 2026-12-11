#pragma once
#include <filesystem>
#include <string>

namespace roverreceiver {
struct Config {
    std::string sender = "192.168.68.61";
    unsigned short signalingPort = 8080;
    int timeoutSeconds = 15;
    bool preview = true, audio = true, playback = true;
    bool broadcast = true;
#if defined(__linux__)
    std::string broadcastBind = "127.0.0.1";
#else
    std::string broadcastBind = "192.168.68.68";
#endif
    unsigned short broadcastPort = 8081;
    int broadcastMaxClients = 4;
    float recognitionThreshold = 0.45f;
    std::filesystem::path detectorModel, recognizerModel, gallery, maxineRoot, maxineDll, maxineModel;
    static Config Load(const std::filesystem::path& file);
    void Validate() const;
};
}
