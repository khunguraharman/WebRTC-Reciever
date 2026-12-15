#include <roverreceiver/webrtc/VideoCodecFactories.hpp>
#include <api/video_codecs/video_encoder.h>
#include <modules/video_coding/include/video_codec_interface.h>
#include <modules/video_coding/include/video_error_codes.h>
#include <common_video/h264/h264_common.h>
#include <libyuv/convert_argb.h>
#include <opencv2/cudacodec.hpp>
#include <algorithm>
#include <deque>
#include <cmath>
#include <limits>
#include <iostream>

namespace roverreceiver {
namespace {
// cudacodec owns compression. This adapter supplies raw frames and hands its
// Annex-B access units directly to WebRTC; there is no second encoding pass.
class CudaEncoder final : public webrtc::VideoEncoder {
    class Output final : public cv::cudacodec::EncoderCallback {
    public:
        explicit Output(CudaEncoder& owner) : owner_(owner) {}
        void onEncoded(const std::vector<std::vector<uint8_t>>& packets,
                       const std::vector<uint64_t>& pts) override { owner_.Deliver(packets, pts); }
        bool setFrameIntervalP(int interval) override { return interval == 1; }
        void onEncodingFinished() override {}
    private:
        CudaEncoder& owner_;
    };
public:
    ~CudaEncoder() override { Release(); }
    int InitEncode(const webrtc::VideoCodec* codec, const Settings&) override {
        Release();
        if (!codec || codec->codecType != webrtc::kVideoCodecH264 || codec->numberOfSimulcastStreams > 1)
            return WEBRTC_VIDEO_CODEC_ERR_PARAMETER;
        width_ = codec->width; height_ = codec->height;
        if (width_ <= 0 || height_ <= 0 || width_ % 2 || height_ % 2) return WEBRTC_VIDEO_CODEC_ERR_PARAMETER;
        fps_ = std::max(1u, codec->maxFramerate);
        bitrate_ = codec->startBitrate * 1000;
        paused_ = bitrate_ == 0;
        restart_ = true; initialized_ = true;
        return WEBRTC_VIDEO_CODEC_OK;
    }
    int32_t RegisterEncodeCompleteCallback(webrtc::EncodedImageCallback* callback) override {
        callback_ = callback; return WEBRTC_VIDEO_CODEC_OK;
    }
    int32_t Release() override {
        try { CloseWriter(); } catch (const std::exception& e) { std::cerr << "NVENC release: " << e.what() << '\n'; }
        initialized_ = false;
        return WEBRTC_VIDEO_CODEC_OK;
    }
    int32_t Encode(const webrtc::VideoFrame& frame, const std::vector<webrtc::VideoFrameType>* types) override {
        if (!initialized_ || !callback_) return WEBRTC_VIDEO_CODEC_UNINITIALIZED;
        if (paused_) return WEBRTC_VIDEO_CODEC_OK;
        try {
            cv::cuda::setDevice(0);
            const bool key = types && std::find(types->begin(), types->end(), webrtc::VideoFrameType::kVideoFrameKey) != types->end();
            const bool resized = frame.width() != width_ || frame.height() != height_;
            if (key || resized || restart_ || !writer_) {
                CloseWriter();
                width_ = frame.width(); height_ = frame.height();
                cv::cudacodec::EncoderParams params;
                params.nvPreset = cv::cudacodec::ENC_PRESET_P3;
                params.tuningInfo = cv::cudacodec::ENC_TUNING_INFO_ULTRA_LOW_LATENCY;
                params.encodingProfile = cv::cudacodec::ENC_H264_PROFILE_BASELINE;
                params.rateControlMode = cv::cudacodec::ENC_PARAMS_RC_CBR;
                params.averageBitRate = bitrate_; params.maxBitRate = bitrate_;
                params.gopLength = std::max(1, static_cast<int>(fps_ * 2));
                params.idrPeriod = params.gopLength;
                output_ = cv::Ptr<Output>(new Output(*this));
                writer_ = cv::cudacodec::createVideoWriter("", {width_, height_}, cv::cudacodec::H264,
                    fps_, cv::cudacodec::BGRA, params, output_);
                if (!logged_) {
                    std::cout << "Broadcast video: OpenCV cudacodec/NVENC H264 on GPU 0\n";
                    logged_ = true;
                }
                restart_ = false; nextPts_ = 0;
            }
            auto i420 = frame.video_frame_buffer()->ToI420();
            if (!i420) return WEBRTC_VIDEO_CODEC_ERROR;
            cv::Mat bgra(height_, width_, CV_8UC4);
            if (libyuv::I420ToARGB(i420->DataY(), i420->StrideY(), i420->DataU(), i420->StrideU(),
                i420->DataV(), i420->StrideV(), bgra.data, static_cast<int>(bgra.step), width_, height_))
                return WEBRTC_VIDEO_CODEC_ERROR;
            pending_.push_back({nextPts_++, frame.rtp_timestamp(), frame.ntp_time_ms(), frame.rotation(), width_, height_});
            if (pending_.size() > 32) throw std::runtime_error("NVENC output backlog exceeded");
            // VideoWriter uploads this Mat and uses NVENC. Its callback returns
            // synchronously from write()/release() on WebRTC's encoder queue.
            writer_->write(bgra);
            return WEBRTC_VIDEO_CODEC_OK;
        } catch (const std::exception& e) {
            std::cerr << "cudacodec H.264 encoder failed: " << e.what() << '\n';
            restart_ = true;
            return WEBRTC_VIDEO_CODEC_ERROR;
        }
    }
    void SetRates(const RateControlParameters& rates) override {
        const auto bitrate = rates.bitrate.get_sum_bps();
        const auto fps = std::isfinite(rates.framerate_fps) && rates.framerate_fps > 0 ? rates.framerate_fps : fps_;
        if (bitrate == 0) { paused_ = true; return; }
        // OpenCV exposes no reconfigure/force-IDR method. Reopen lazily on the
        // next frame; the new stream starts with SPS/PPS and an IDR.
        if (paused_ || bitrate != bitrate_ || fps != fps_) restart_ = true;
        paused_ = false;
        bitrate_ = std::min(bitrate, static_cast<uint32_t>(std::numeric_limits<int>::max()));
        fps_ = fps;
    }
    EncoderInfo GetEncoderInfo() const override {
        EncoderInfo info;
        info.implementation_name = "OpenCV cudacodec/NVENC H264";
        info.is_hardware_accelerated = true;
        info.supports_native_handle = false;
        info.requested_resolution_alignment = 2;
        info.has_trusted_rate_controller = false;
        return info;
    }
private:
    void CloseWriter() {
        if (writer_) { writer_->release(); writer_.release(); }
        output_.release(); pending_.clear();
    }
    void Deliver(const std::vector<std::vector<uint8_t>>& packets, const std::vector<uint64_t>& pts) {
        if (packets.size() != pts.size()) throw std::runtime_error("NVENC packet timestamp count mismatch");
        for (size_t i = 0; i < packets.size(); ++i) {
            if (pending_.empty() || pending_.front().pts != pts[i]) throw std::runtime_error("NVENC frame timestamp mismatch");
            auto meta = pending_.front(); pending_.pop_front();
            bool idr = false;
            for (const auto& nalu : webrtc::H264::FindNaluIndices(packets[i]))
                if ((packets[i][nalu.payload_start_offset] & 0x1f) == 5) idr = true;
            webrtc::EncodedImage image;
            image.SetEncodedData(webrtc::EncodedImageBuffer::Create(packets[i].data(), packets[i].size()));
            image.SetRtpTimestamp(meta.rtp);
            image.ntp_time_ms_ = meta.ntp;
            image.rotation_ = meta.rotation;
            image._encodedWidth = meta.width; image._encodedHeight = meta.height;
            image.set_frame_type(idr ? webrtc::VideoFrameType::kVideoFrameKey : webrtc::VideoFrameType::kVideoFrameDelta);
            image.SetSimulcastIndex(0); image.set_end_of_temporal_unit(true);
            webrtc::CodecSpecificInfo info;
            info.codecType = webrtc::kVideoCodecH264;
            info.codecSpecific.H264.packetization_mode = webrtc::H264PacketizationMode::NonInterleaved;
            info.codecSpecific.H264.temporal_idx = webrtc::kNoTemporalIdx;
            info.codecSpecific.H264.idr_frame = idr;
            info.codecSpecific.H264.base_layer_sync = false;
            if (callback_) callback_->OnEncodedImage(image, &info);
        }
    }
    struct Metadata { uint64_t pts; uint32_t rtp; int64_t ntp; webrtc::VideoRotation rotation; int width, height; };
    std::deque<Metadata> pending_;
    cv::Ptr<Output> output_;
    cv::Ptr<cv::cudacodec::VideoWriter> writer_;
    webrtc::EncodedImageCallback* callback_ = nullptr;
    uint64_t nextPts_ = 0;
    int width_ = 0, height_ = 0;
    uint32_t bitrate_ = 0;
    double fps_ = 30;
    bool initialized_ = false, restart_ = true, paused_ = false, logged_ = false;
};
class Factory final : public webrtc::VideoEncoderFactory {
public:
    std::vector<webrtc::SdpVideoFormat> GetSupportedFormats() const override {
        return {webrtc::SdpVideoFormat("H264", {{"profile-level-id", "42e02a"},
            {"packetization-mode", "1"}, {"level-asymmetry-allowed", "1"}})};
    }
    CodecSupport QueryCodecSupport(const webrtc::SdpVideoFormat& format,
        std::optional<std::string> scalability, std::optional<webrtc::Resolution>) const override {
        if (scalability && *scalability != "L1T1") return {false, false};
        for (const auto& supported : GetSupportedFormats())
            if (supported.IsSameCodec(format)) return {true, true};
        return {false, false};
    }
    std::unique_ptr<webrtc::VideoEncoder> Create(const webrtc::Environment&, const webrtc::SdpVideoFormat& format) override {
        for (const auto& supported : GetSupportedFormats())
            if (supported.IsSameCodec(format)) return std::make_unique<CudaEncoder>();
        return nullptr;
    }
};
}
std::unique_ptr<webrtc::VideoEncoderFactory> CreateCudaEncoderFactory() { return std::make_unique<Factory>(); }
}
