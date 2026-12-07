#pragma once
#include <api/video_codecs/video_decoder_factory_template.h>
#include <api/video_codecs/video_decoder_factory_template_libvpx_vp8_adapter.h>
#include <api/video_codecs/video_encoder_factory_template.h>
#include <api/video_codecs/video_encoder_factory_template_libvpx_vp8_adapter.h>
#include <memory>

namespace roverreceiver {
// Upstream's bundled library exports the template adapters. Its legacy builtin
// video factory wrappers are separate GN targets. The Rover protocol uses VP8.
inline std::unique_ptr<webrtc::VideoEncoderFactory> CreateVp8EncoderFactory() {
    return std::make_unique<webrtc::VideoEncoderFactoryTemplate<webrtc::LibvpxVp8EncoderTemplateAdapter>>();
}
inline std::unique_ptr<webrtc::VideoDecoderFactory> CreateVp8DecoderFactory() {
    return std::make_unique<webrtc::VideoDecoderFactoryTemplate<webrtc::LibvpxVp8DecoderTemplateAdapter>>();
}
}
