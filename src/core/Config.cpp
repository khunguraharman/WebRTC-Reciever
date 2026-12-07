#include <roverreceiver/core/Config.hpp>
#include <fstream>
#include <stdexcept>
#include <unordered_set>

namespace roverreceiver {
namespace {
std::string Trim(std::string s) {
    const auto first = s.find_first_not_of(" \t\r\n");
    return first == std::string::npos ? "" : s.substr(first, s.find_last_not_of(" \t\r\n") - first + 1);
}
bool Boolean(const std::string& s) {
    if (s == "true") return true;
    if (s == "false") return false;
    throw std::runtime_error("Expected true or false, got: " + s);
}
int Integer(const std::string& s) {
    size_t used = 0;
    const int value = std::stoi(s, &used);
    if (used != s.size()) throw std::runtime_error("Invalid integer: " + s);
    return value;
}
}
Config Config::Load(const std::filesystem::path& file) {
    std::ifstream in(file);
    if (!in) throw std::runtime_error("Cannot open configuration: " + file.string());
    Config c;
    const auto base = std::filesystem::absolute(file).parent_path();
    auto path = [&](const std::string& s) { return (base / std::filesystem::path(s)).lexically_normal(); };
    std::unordered_set<std::string> seen;
    for (std::string line; std::getline(in, line);) {
        line = Trim(line);
        if (line.empty() || line[0] == '#') continue;
        const auto eq = line.find('=');
        if (eq == std::string::npos) throw std::runtime_error("Expected key=value: " + line);
        const auto key = Trim(line.substr(0, eq)), value = Trim(line.substr(eq + 1));
        if (!seen.insert(key).second) throw std::runtime_error("Duplicate configuration key: " + key);
        if (key == "sender") c.sender = value;
        else if (key == "signaling_port") {
            const int port = Integer(value);
            if (port < 1 || port > 65535) throw std::runtime_error("Invalid signaling_port");
            c.signalingPort = static_cast<unsigned short>(port);
        } else if (key == "timeout_seconds") c.timeoutSeconds = Integer(value);
        else if (key == "preview") c.preview = Boolean(value);
        else if (key == "audio") c.audio = Boolean(value);
        else if (key == "denoise") c.denoise = Boolean(value);
        else if (key == "playback") c.playback = Boolean(value);
        else if (key == "recognition_threshold") {
            size_t used = 0;
            c.recognitionThreshold = std::stof(value, &used);
            if (used != value.size()) throw std::runtime_error("Invalid recognition_threshold");
        } else if (key == "detector_model") c.detectorModel = path(value);
        else if (key == "recognizer_model") c.recognizerModel = path(value);
        else if (key == "gallery") c.gallery = path(value);
        else if (key == "maxine_root") c.maxineRoot = path(value);
        else if (key == "maxine_dll") c.maxineDll = path(value);
        else if (key == "maxine_model") c.maxineModel = path(value);
        else throw std::runtime_error("Unknown configuration key: " + key);
    }
    c.Validate();
    return c;
}
void Config::Validate() const {
    if (sender.empty() || sender.find_first_of("/\\ \t\r\n:") != std::string::npos)
        throw std::runtime_error("sender must be a hostname or IPv4 address, without scheme or port");
    if (!signalingPort || timeoutSeconds < 1 || timeoutSeconds > 120)
        throw std::runtime_error("Invalid signaling port or timeout (1..120 seconds)");
    if (!(recognitionThreshold > 0 && recognitionThreshold <= 1))
        throw std::runtime_error("recognition_threshold must be in (0,1]");
}
}
