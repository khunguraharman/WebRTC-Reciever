#pragma once
#include <api/video/video_frame.h>
#include <api/video/video_sink_interface.h>
#include <functional>
namespace roverreceiver {
class VideoSink : public webrtc::VideoSinkInterface<webrtc::VideoFrame> {
public:
    explicit VideoSink(std::function<void(const webrtc::VideoFrame&)> callback);
    void OnFrame(const webrtc::VideoFrame& frame) override;
private:
    std::function<void(const webrtc::VideoFrame&)> callback_;
};
}
