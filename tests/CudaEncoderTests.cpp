#include <roverreceiver/webrtc/VideoCodecFactories.hpp>
#include <api/environment/environment_factory.h>
#include <api/video/i420_buffer.h>
#include <api/video_codecs/video_encoder.h>
#include <common_video/h264/h264_common.h>
#include <modules/video_coding/include/video_error_codes.h>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <map>

namespace {
void Require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
class Capture : public webrtc::EncodedImageCallback {
public:
    Result OnEncodedImage(const webrtc::EncodedImage& image, const webrtc::CodecSpecificInfo*) override {
        Require(image.size() != 0, "Empty encoded frame");
        Require(!keys.contains(image.RtpTimestamp()), "Duplicate timestamp");
        bool sps = false, pps = false, idr = false;
        for (const auto& nalu : webrtc::H264::FindNaluIndices(image)) {
            const int type = image.data()[nalu.payload_start_offset] & 31;
            sps |= type == 7; pps |= type == 8; idr |= type == 5;
        }
        if (idr) Require(sps && pps, "IDR missing SPS/PPS");
        Require(image.IsKey() == idr, "Incorrect keyframe metadata");
        keys[image.RtpTimestamp()] = idr;
        return Result(Result::OK);
    }
    void OnFrameDropped(uint32_t, int, bool) override {}
    std::map<uint32_t, bool> keys;
};
}
int main() {
    try {
        auto factory = roverreceiver::CreateCudaEncoderFactory();
        auto env = webrtc::CreateEnvironment();
        Capture capture;
        auto encoder = factory->Create(env, factory->GetSupportedFormats().front());
        Require(encoder->GetEncoderInfo().is_hardware_accelerated, "Encoder is not hardware accelerated");
        encoder->RegisterEncodeCompleteCallback(&capture);
        webrtc::VideoCodec codec;
        codec.codecType = webrtc::kVideoCodecH264;
        codec.width = 320; codec.height = 240; codec.maxFramerate = 30;
        codec.startBitrate = 500; codec.maxBitrate = 1000; codec.numberOfSimulcastStreams = 0;
        Require(encoder->InitEncode(&codec, webrtc::VideoEncoder::Settings(webrtc::VideoEncoder::Capabilities(false), 4, 1200)) == 0, "InitEncode failed");
        auto buffer = webrtc::I420Buffer::Create(320, 240);
        std::memset(buffer->MutableDataY(), 100, buffer->StrideY() * 240);
        std::memset(buffer->MutableDataU(), 128, buffer->StrideU() * 120);
        std::memset(buffer->MutableDataV(), 128, buffer->StrideV() * 120);
        for (uint32_t i = 0; i < 30; ++i) {
            if (i == 20) {
                webrtc::VideoBitrateAllocation allocation; allocation.SetBitrate(0, 0, 300000);
                encoder->SetRates(webrtc::VideoEncoder::RateControlParameters(allocation, 25));
            }
            auto frame = webrtc::VideoFrame::Builder().set_video_frame_buffer(buffer).set_rtp_timestamp(9000 + i * 3000).build();
            const std::vector<webrtc::VideoFrameType> types{ i == 0 || i == 10 ? webrtc::VideoFrameType::kVideoFrameKey : webrtc::VideoFrameType::kVideoFrameDelta };
            Require(encoder->Encode(frame, &types) == 0, "Encode failed");
        }
        encoder->Release();
        Require(capture.keys.size() == 30, "Missing encoded frames after draining");
        Require(capture.keys.at(9000) && capture.keys.at(39000) && capture.keys.at(69000), "Initial, requested, or rate-change keyframe missing");
        // Pause must produce no packet, then resume must start with an IDR.
        Require(encoder->InitEncode(&codec, webrtc::VideoEncoder::Settings(webrtc::VideoEncoder::Capabilities(false), 4, 1200)) == 0, "Reinitialization failed");
        webrtc::VideoBitrateAllocation zero;
        encoder->SetRates(webrtc::VideoEncoder::RateControlParameters(zero, 30));
        auto paused = webrtc::VideoFrame::Builder().set_video_frame_buffer(buffer).set_rtp_timestamp(999999).build();
        Require(encoder->Encode(paused, nullptr) == 0, "Paused encode failed");
        webrtc::VideoBitrateAllocation resumed;
        resumed.SetBitrate(0, 0, 400000);
        encoder->SetRates(webrtc::VideoEncoder::RateControlParameters(resumed, 30));
        for (uint32_t i = 0; i < 8; ++i) {
            auto frame = webrtc::VideoFrame::Builder().set_video_frame_buffer(buffer)
                .set_rtp_timestamp(1000000 + i * 3000).build();
            Require(encoder->Encode(frame, nullptr) == 0, "Resume encode failed");
        }
        encoder->Release();
        Require(!capture.keys.contains(999999), "Paused encoder produced a packet");
        Require(capture.keys.size() == 38 && capture.keys.at(1000000), "Resume did not restart with an IDR");
        std::cout << "NVENC H264 packets, timestamps, SPS/PPS, forced keyframe, rate change and pause passed\n";
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
