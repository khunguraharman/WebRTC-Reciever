#pragma once
#include <api/video_codecs/video_decoder_factory_template.h>
#include <api/video_codecs/video_decoder_factory_template_libvpx_vp8_adapter.h>
#include <api/video_codecs/video_encoder_factory_template.h>
#include <api/video_codecs/video_encoder_factory_template_libvpx_vp8_adapter.h>
#include <memory>

namespace roverreceiver {
#ifdef RECEIVER_USE_CUDACODEC_ENCODER
std::unique_ptr<webrtc::VideoEncoderFactory> CreateCudaEncoderFactory();
#endif
#ifdef RECEIVER_USE_CUDACODEC
std::unique_ptr<webrtc::VideoDecoderFactory> CreateCudaDecoderFactory();
#endif
// Upstream's bundled library exports the template adapters. Its legacy builtin
// video factory wrappers are separate GN targets. The Rover protocol uses VP8.
inline std::unique_ptr<webrtc::VideoEncoderFactory> CreateVp8EncoderFactory() {
    return std::make_unique<webrtc::VideoEncoderFactoryTemplate<webrtc::LibvpxVp8EncoderTemplateAdapter>>();
}
inline std::unique_ptr<webrtc::VideoEncoderFactory> CreateBroadcastEncoderFactory() {
#ifdef RECEIVER_USE_CUDACODEC_ENCODER
    return CreateCudaEncoderFactory();
#else
    return CreateVp8EncoderFactory();
#endif
}
inline std::unique_ptr<webrtc::VideoDecoderFactory> CreateVp8DecoderFactory() {
#ifdef RECEIVER_USE_CUDACODEC
    return CreateCudaDecoderFactory();
#else
    return std::make_unique<webrtc::VideoDecoderFactoryTemplate<webrtc::LibvpxVp8DecoderTemplateAdapter>>();
#endif
}
}
