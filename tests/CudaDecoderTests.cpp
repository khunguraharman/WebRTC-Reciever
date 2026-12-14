#include <roverreceiver/webrtc/VideoCodecFactories.hpp>
#include <api/environment/environment_factory.h>
#include <modules/video_coding/include/video_error_codes.h>
#include <stdexcept>
#include <iostream>
int main() {
    try {
        auto factory = roverreceiver::CreateCudaDecoderFactory();
        auto env = webrtc::CreateEnvironment();
        const auto formats = factory->GetSupportedFormats();
        if (formats.size() != 2) throw std::runtime_error("Expected VP8 and H264");
        for (const auto& format : formats) {
            auto support = factory->QueryCodecSupport(format, false, std::nullopt);
            if (!support.is_supported || !support.is_power_efficient) throw std::runtime_error("Missing hardware capability");
            auto decoder = factory->Create(env, format);
            if (!decoder || !decoder->GetDecoderInfo().is_hardware_accelerated) throw std::runtime_error("Expected NVDEC decoder");
            webrtc::VideoDecoder::Settings settings;
            settings.set_codec_type(format.name == "VP8" ? webrtc::kVideoCodecVP8 : webrtc::kVideoCodecH264);
            // No CUDA work until the first keyframe, so lifecycle tests also
            // cover shutdown of an idle stream on machines without a GPU.
            for (int i = 0; i < 3; ++i) {
                if (!decoder->Configure(settings)) throw std::runtime_error("Configure failed");
                if (decoder->Release() != WEBRTC_VIDEO_CODEC_OK) throw std::runtime_error("Release failed");
            }
        }
        if (factory->Create(env, webrtc::SdpVideoFormat("AV1"))) throw std::runtime_error("Unsupported codec accepted");
        std::cout << "cudacodec factory and lifecycle passed\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
