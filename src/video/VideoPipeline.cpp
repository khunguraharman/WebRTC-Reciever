#include <roverreceiver/video/VideoPipeline.hpp>
#include <libyuv/convert_argb.h>
#include <libyuv/convert.h>
#include <api/video/i420_buffer.h>
#include <rtc_base/time_utils.h>
#include <opencv2/imgproc.hpp>
#include <opencv2/core/cuda.hpp>
#include <chrono>
#include <stdexcept>
namespace roverreceiver {
VideoPipeline::VideoPipeline(const Config& c, Output output)
    : recognizer_(c), previewEnabled_(c.preview), output_(std::move(output)), worker_([this] { Work(); }) {}
VideoPipeline::~VideoPipeline() { frames_.Close(); if (worker_.joinable()) worker_.join(); }
void VideoPipeline::Submit(const webrtc::VideoFrame& f) { frames_.Push(f); }
cv::Mat VideoPipeline::Preview() { std::lock_guard lock(mutex_); return preview_; }
std::vector<RecognizedFace> VideoPipeline::Faces() const { std::lock_guard lock(mutex_); return faces_; }
std::string VideoPipeline::Error() const { std::lock_guard lock(mutex_); return error_; }
void VideoPipeline::Work() {
    try {
        cv::cuda::setDevice(0); // CUDA device selection is per host thread.
        while (auto frame = frames_.Pop()) {
            const auto start = std::chrono::steady_clock::now();
            auto i420 = frame->video_frame_buffer()->ToI420();
            if (!i420) throw std::runtime_error("Cannot convert decoded video frame to I420");
            cv::Mat image(i420->height(), i420->width(), CV_8UC3);
            if (libyuv::I420ToRGB24(i420->DataY(), i420->StrideY(), i420->DataU(), i420->StrideU(),
                i420->DataV(), i420->StrideV(), image.data, static_cast<int>(image.step), image.cols, image.rows))
                throw std::runtime_error("I420 to BGR conversion failed");
            switch (frame->rotation()) {
            case webrtc::kVideoRotation_90: cv::rotate(image, image, cv::ROTATE_90_CLOCKWISE); break;
            case webrtc::kVideoRotation_180: cv::rotate(image, image, cv::ROTATE_180); break;
            case webrtc::kVideoRotation_270: cv::rotate(image, image, cv::ROTATE_90_COUNTERCLOCKWISE); break;
            default: break;
            }
            auto faces = recognizer_.Recognize(image);
            { std::lock_guard lock(mutex_); faces_ = faces; }
            processingMs_ = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            ++processed_;
            if (previewEnabled_ || output_) {
                for (const auto& face : faces) {
                    const cv::Scalar color = face.identity == "Unknown" ? cv::Scalar(0, 180, 255) : cv::Scalar(0, 220, 0);
                    cv::rectangle(image, face.box, color, 2);
                    cv::putText(image, face.identity, {face.box.x, std::max(20, face.box.y - 8)}, cv::FONT_HERSHEY_SIMPLEX, .6, color, 2);
                }
                cv::putText(image, cv::format("Vision %.1f ms | skipped %zu", ProcessingMs(), Dropped()), {10, 25},
                             cv::FONT_HERSHEY_SIMPLEX, .55, {0, 255, 0}, 1);
                if (output_) {
                    auto encoded = webrtc::I420Buffer::Create(image.cols, image.rows);
                    if (libyuv::RGB24ToI420(image.data, static_cast<int>(image.step),
                        encoded->MutableDataY(), encoded->StrideY(), encoded->MutableDataU(), encoded->StrideU(),
                        encoded->MutableDataV(), encoded->StrideV(), image.cols, image.rows))
                        throw std::runtime_error("Processed BGR to I420 conversion failed");
                    output_(webrtc::VideoFrame::Builder().set_video_frame_buffer(encoded)
                        .set_timestamp_us(webrtc::TimeMicros()).build());
                }
                if (previewEnabled_) { std::lock_guard lock(mutex_); preview_ = std::move(image); }
            }
        }
    } catch (const std::exception& e) { std::lock_guard lock(mutex_); error_ = e.what(); }
}
}
