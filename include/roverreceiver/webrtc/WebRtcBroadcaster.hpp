#pragma once
#include <roverreceiver/core/Config.hpp>
#include <api/video/video_frame.h>
#include <cstdint>
#include <memory>
#include <span>
#include <string>

namespace roverreceiver {
// HTTP offer/answer signaling with one outgoing WebRTC connection per client.
// Publish calls receive only processed media and never wait for HTTP clients.
class WebRtcBroadcaster {
public:
    explicit WebRtcBroadcaster(const Config&);
    ~WebRtcBroadcaster();
    WebRtcBroadcaster(const WebRtcBroadcaster&) = delete;
    WebRtcBroadcaster& operator=(const WebRtcBroadcaster&) = delete;
    void PublishVideo(const webrtc::VideoFrame&);
    void PublishAudio(std::span<const int16_t> mono48k);
    unsigned short Port() const;
    std::string Error() const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
