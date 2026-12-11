#include "app/Process.hpp"
#include <roverreceiver/app/ReceiverApp.hpp>
#include <roverreceiver/vision/FaceRecognizer.hpp>
#include <rtc_base/ssl_adapter.h>
#include <rtc_base/logging.h>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
std::filesystem::path DefaultConfig() {
    const auto exe = roverreceiver::process::ExecutablePath().parent_path();
    for (auto parent = exe; !parent.empty(); parent = parent.parent_path()) {
        if (std::filesystem::is_regular_file(parent / "config/receiver.ini")) return parent / "config/receiver.ini";
        if (parent == parent.parent_path()) break;
    }
    return std::filesystem::current_path() / "config/receiver.ini";
}
void Help() {
    std::cout << "RoverReceiver\n"
        "  receiver [--config FILE] [--sender HOST] [--signaling-port PORT]\n"
        "               [--no-audio] [--no-playback] [--no-preview]\n"
        "               [--no-broadcast] [--broadcast-port PORT] [--duration SECONDS]\n"
        "  receiver --self-test       Test WebRTC negotiation without contacting the Rover\n"
        "  receiver --check-models    Exercise YuNet and SFace on CUDA\n"
        "Default Rover: 192.168.68.61:8080. Q/Escape or Ctrl+C stops reception.\n"
        "Processed WebRTC signaling: http://192.168.68.68:8081/offer (up to 4 clients).\n"
        "Maxine processing is required whenever audio is enabled.\n";
}
struct Ssl {
    Ssl() {
        if (!webrtc::InitializeSSL()) throw std::runtime_error("Cannot initialize WebRTC SSL");
    }
    ~Ssl() { webrtc::CleanupSSL(); }
};
}
int main(int argc, char** argv) {
    try {
        for (int i = 1; i < argc; ++i) if (std::string(argv[i]) == "--help" || std::string(argv[i]) == "-h") { Help(); return 0; }
        bool selfTest = false, checkModels = false;
        auto configFile = DefaultConfig();
        for (int i = 1; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "--self-test") selfTest = true;
            if (arg == "--check-models") checkModels = true;
            if (arg == "--config") {
                if (++i >= argc) throw std::runtime_error("--config requires a file path");
                configFile = argv[i];
            }
        }
        webrtc::LoggingConfig logging;
        logging.set_min_severity(webrtc::LS_WARNING);
        logging.set_debug_severity(webrtc::LS_WARNING);
        webrtc::InitializeLogging(std::move(logging));
        Ssl ssl;
        if (selfTest) { roverreceiver::ReceiverApp::SelfTest(); return 0; }
        auto config = roverreceiver::Config::Load(configFile);
        int duration = 0;
        for (int i = 1; i < argc; ++i) {
            const std::string arg = argv[i];
            auto value = [&]() -> std::string { if (++i >= argc) throw std::runtime_error(arg + " requires a value"); return argv[i]; };
            if (arg == "--config") { value(); }
            else if (arg == "--sender") config.sender = value();
            else if (arg == "--signaling-port") {
                const auto text = value(); size_t used = 0; const int port = std::stoi(text, &used);
                if (used != text.size() || port < 1 || port > 65535) throw std::runtime_error("Invalid signaling port");
                config.signalingPort = static_cast<unsigned short>(port);
            } else if (arg == "--broadcast-port") {
                const auto text = value(); size_t used = 0; const int port = std::stoi(text, &used);
                if (used != text.size() || port < 0 || port > 65535) throw std::runtime_error("Invalid broadcast port");
                config.broadcastPort = static_cast<unsigned short>(port);
            } else if (arg == "--duration") {
                const auto text = value(); size_t used = 0; duration = std::stoi(text, &used);
                if (used != text.size() || duration < 1) throw std::runtime_error("Duration must be positive seconds");
            } else if (arg == "--no-audio") config.audio = false;
            else if (arg == "--no-broadcast") config.broadcast = false;
            else if (arg == "--no-playback") config.playback = false;
            else if (arg == "--no-preview") config.preview = false;
            else if (arg != "--check-models") throw std::runtime_error("Unknown option: " + arg);
        }
        config.Validate();
        if (checkModels) {
            roverreceiver::FaceRecognizer recognizer(config);
            cv::Mat black = cv::Mat::zeros(480, 640, CV_8UC3);
            if (!recognizer.Recognize(black).empty()) throw std::runtime_error("Unexpected face detected in blank image");
            std::cout << "CUDA face model warm-up and blank-frame inference passed.\n"; return 0;
        }
        const auto& stopped = roverreceiver::process::InstallStopHandlers();
        return roverreceiver::ReceiverApp::Run(config, stopped, duration);
    } catch (const std::exception& e) { std::cerr << "Error: " << e.what() << '\n'; return 1; }
}
