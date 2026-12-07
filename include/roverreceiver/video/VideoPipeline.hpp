#pragma once
#include <roverreceiver/core/BoundedQueue.hpp>
#include <roverreceiver/vision/FaceRecognizer.hpp>
#include <api/video/video_frame.h>
#include <atomic>
#include <mutex>
#include <string>
#include <thread>
namespace roverreceiver {
class VideoPipeline {
public:
    explicit VideoPipeline(const Config&);
    ~VideoPipeline();
    void Submit(const webrtc::VideoFrame& frame);
    cv::Mat Preview();
    std::vector<RecognizedFace> Faces() const;
    std::string Error() const;
    size_t Processed() const { return processed_; }
    size_t Dropped() const { return frames_.Dropped(); }
    double ProcessingMs() const { return processingMs_; }
private:
    void Work();
    FaceRecognizer recognizer_;
    BoundedQueue<webrtc::VideoFrame, 1> frames_;
    mutable std::mutex mutex_;
    cv::Mat preview_;
    std::vector<RecognizedFace> faces_;
    std::string error_;
    bool previewEnabled_;
    std::atomic<size_t> processed_ = 0;
    std::atomic<double> processingMs_ = 0;
    std::thread worker_;
};
}
