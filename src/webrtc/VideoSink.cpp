#include <roverreceiver/webrtc/VideoSink.hpp>
#include <utility>
namespace roverreceiver {
VideoSink::VideoSink(std::function<void(const webrtc::VideoFrame&)> callback) : callback_(std::move(callback)) {}
void VideoSink::OnFrame(const webrtc::VideoFrame& frame) { if (callback_) callback_(frame); }
}
