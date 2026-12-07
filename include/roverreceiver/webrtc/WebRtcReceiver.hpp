#pragma once
#include <roverreceiver/core/Config.hpp>
#include <roverreceiver/webrtc/AudioSink.hpp>
#include <roverreceiver/webrtc/VideoSink.hpp>
#include <memory>
#include <string>
namespace roverreceiver {
class WebRtcReceiver {
public:
    WebRtcReceiver(const Config&, VideoSink&, AudioSink&);
    ~WebRtcReceiver();
    WebRtcReceiver(const WebRtcReceiver&) = delete;
    WebRtcReceiver& operator=(const WebRtcReceiver&) = delete;
    std::string CreateOffer();
    void AcceptAnswer(const std::string&);
    bool Connected() const;
    bool Failed() const;
    bool HasAudio() const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
