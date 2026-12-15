#include <roverreceiver/webrtc/VideoCodecFactories.hpp>
#include <api/video/i420_buffer.h>
#include <modules/video_coding/include/video_error_codes.h>
#include <libyuv/convert.h>
#include <opencv2/cudacodec.hpp>
#include <condition_variable>
#include <atomic>
#include <stdexcept>
#include <deque>
#include <iostream>
#include <mutex>
#include <thread>

namespace roverreceiver {
namespace {
// cudacodec pulls packets on its own thread. Never block WebRTC's Decode()
// waiting for output: the parser can require the following packet to emit it.
class PacketSource final : public cv::cudacodec::RawVideoSource {
public:
    explicit PacketSource(bool h264) {
        format_.codec = h264 ? cv::cudacodec::H264 : cv::cudacodec::VP8;
        format_.chromaFormat = cv::cudacodec::YUV420;
    }
    bool getNextPacket(unsigned char** data, size_t* size) override {
        std::unique_lock lock(mutex);
        ready.wait(lock, [&] { return stopped || !packets.empty(); });
        if (stopped) return false;
        current = std::move(packets.front()); packets.pop_front();
        *data = current.data(); *size = current.size();
        return true;
    }
    bool Push(const webrtc::EncodedImage& image) {
        std::lock_guard lock(mutex);
        if (stopped || packets.size() >= 32) return false;
        packets.emplace_back(image.data(), image.data() + image.size());
        ready.notify_one(); return true;
    }
    void Stop() { std::lock_guard lock(mutex); stopped = true; ready.notify_all(); }
    cv::cudacodec::FormatInfo format() const override { std::lock_guard lock(mutex); return format_; }
    void updateFormat(const cv::cudacodec::FormatInfo& f) override { std::lock_guard lock(mutex); format_ = f; }
    void getExtraData(cv::Mat& data) const override { data.release(); }
    bool get(int, double&) const override { return false; }
    int getFirstFrameIdx() const override { return 0; }
private:
    mutable std::mutex mutex;
    std::condition_variable ready;
    bool stopped = false;
    cv::cudacodec::FormatInfo format_;
    std::deque<std::vector<unsigned char>> packets;
    std::vector<unsigned char> current;
};
class CudaDecoder final : public webrtc::VideoDecoder {
public:
    explicit CudaDecoder(bool h264) : h264_(h264) {}
    ~CudaDecoder() override { Release(); }
    bool Configure(const Settings& settings) override {
        Release();
        if (settings.codec_type() != (h264_ ? webrtc::kVideoCodecH264 : webrtc::kVideoCodecVP8)) return false;
        source_ = cv::makePtr<PacketSource>(h264_);
        failed_ = false; needKey_ = true;
        return true;
    }
    int32_t RegisterDecodeCompleteCallback(webrtc::DecodedImageCallback* callback) override {
        std::lock_guard lock(mutex_); callback_ = callback; return WEBRTC_VIDEO_CODEC_OK;
    }
    int32_t Decode(const webrtc::EncodedImage& image, int64_t) override {
        if (!source_ || !image.size()) return WEBRTC_VIDEO_CODEC_UNINITIALIZED;
        if (failed_) return WEBRTC_VIDEO_CODEC_ERROR;
        if (needKey_ && image._frameType != webrtc::VideoFrameType::kVideoFrameKey)
            return WEBRTC_VIDEO_CODEC_ERROR;
        // VP8 invisible reference frames produce no output. H.264 is restricted
        // to constrained baseline (no B-frame reorder) by the factory's SDP.
        const bool visible = h264_ || (image.data()[0] & 0x10);
        {
            std::lock_guard lock(mutex_);
            if (!callback_) return WEBRTC_VIDEO_CODEC_UNINITIALIZED;
            if (pending_.size() >= 64) { failed_ = true; source_->Stop(); return WEBRTC_VIDEO_CODEC_ERROR; }
            if (visible) pending_.push_back({image.RtpTimestamp(), image.NtpTimeMs(), image.rotation()});
        }
        if (!source_->Push(image)) { failed_ = true; source_->Stop(); return WEBRTC_VIDEO_CODEC_ERROR; }
        needKey_ = false;
        if (!worker_.joinable()) worker_ = std::thread([this] { Run(); });
        return WEBRTC_VIDEO_CODEC_OK;
    }
    int32_t Release() override {
        stopping_ = true;
        if (source_) source_->Stop();
        if (worker_.joinable()) worker_.join();
        source_.release();
        { std::lock_guard lock(mutex_); pending_.clear(); }
        stopping_ = false;
        return WEBRTC_VIDEO_CODEC_OK;
    }
    DecoderInfo GetDecoderInfo() const override { return {"OpenCV cudacodec/NVDEC", true}; }
private:
    void Run() {
        try {
            cv::cuda::setDevice(0);
            auto reader = cv::cudacodec::createVideoReader(source_);
            reader->set(cv::cudacodec::ColorFormat::BGRA);
            cv::cuda::GpuMat gpu;
            // Drain on shutdown so the parser never gets stuck on a full
            // output queue while VideoReader's destructor joins its thread.
            while (reader->nextFrame(gpu)) {
                if (stopping_) continue;
                cv::Mat bgra; gpu.download(bgra);
                auto buffer = webrtc::I420Buffer::Create(bgra.cols, bgra.rows);
                if (libyuv::ARGBToI420(bgra.data, static_cast<int>(bgra.step),
                    buffer->MutableDataY(), buffer->StrideY(), buffer->MutableDataU(), buffer->StrideU(),
                    buffer->MutableDataV(), buffer->StrideV(), bgra.cols, bgra.rows))
                    throw std::runtime_error("NVDEC output conversion failed");
                Metadata meta;
                webrtc::DecodedImageCallback* callback;
                {
                    std::lock_guard lock(mutex_);
                    if (pending_.empty()) throw std::runtime_error("NVDEC output has no matching input frame");
                    meta = pending_.front(); pending_.pop_front(); callback = callback_;
                }
                auto frame = webrtc::VideoFrame::Builder().set_video_frame_buffer(buffer)
                    .set_rtp_timestamp(meta.rtp).set_ntp_time_ms(meta.ntp).set_rotation(meta.rotation).build();
                if (callback && !stopping_) callback->Decoded(frame);
            }
        } catch (const std::exception& error) {
            if (!stopping_) std::cerr << "cudacodec decoder failed: " << error.what() << '\n';
            failed_ = true;
            source_->Stop();
        }
    }
    struct Metadata { uint32_t rtp; int64_t ntp; webrtc::VideoRotation rotation; };
    bool h264_, needKey_ = true;
    std::atomic<bool> failed_ = false, stopping_ = false;
    cv::Ptr<PacketSource> source_;
    std::thread worker_;
    std::mutex mutex_;
    std::deque<Metadata> pending_;
    webrtc::DecodedImageCallback* callback_ = nullptr;
};
class CudaFactory final : public webrtc::VideoDecoderFactory {
public:
    std::vector<webrtc::SdpVideoFormat> GetSupportedFormats() const override {
        return {webrtc::SdpVideoFormat("VP8"),
            webrtc::SdpVideoFormat("H264", {{"profile-level-id", "42e02a"},
                {"packetization-mode", "1"}, {"level-asymmetry-allowed", "1"}})};
    }
    CodecSupport QueryCodecSupport(const webrtc::SdpVideoFormat& format, bool referenceScaling,
        std::optional<webrtc::Resolution>) const override {
        if (!referenceScaling) {
            for (const auto& supported : GetSupportedFormats())
                if (supported.IsSameCodec(format)) return {true, true};
        }
        return {false, false};
    }
    std::unique_ptr<webrtc::VideoDecoder> Create(const webrtc::Environment&, const webrtc::SdpVideoFormat& format) override {
        for (const auto& supported : GetSupportedFormats())
            if (supported.IsSameCodec(format)) return std::make_unique<CudaDecoder>(format.name == "H264");
        return nullptr;
    }
};
}
std::unique_ptr<webrtc::VideoDecoderFactory> CreateCudaDecoderFactory() { return std::make_unique<CudaFactory>(); }
}
