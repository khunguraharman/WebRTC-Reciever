#include <roverreceiver/webrtc/WebRtcReceiver.hpp>
#include <roverreceiver/webrtc/ClockedAudioDevice.hpp>
#include <api/create_peerconnection_factory.h>
#include <api/audio_codecs/builtin_audio_decoder_factory.h>
#include <api/audio_codecs/builtin_audio_encoder_factory.h>
#include <roverreceiver/webrtc/VideoCodecFactories.hpp>
#include <api/make_ref_counted.h>
#include <api/rtp_transceiver_interface.h>
#include <rtc_base/thread.h>
#include <atomic>
#include <condition_variable>
#include <future>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <type_traits>

namespace roverreceiver {
namespace {
// WebRTC BlockingCall does not transport C++ exceptions across threads.
template<class F> auto Invoke(webrtc::Thread& thread, F&& function) {
    using Result = std::invoke_result_t<F>;
    std::exception_ptr error;
    if constexpr (std::is_void_v<Result>) {
        thread.BlockingCall([&] { try { function(); } catch (...) { error = std::current_exception(); } });
        if (error) std::rethrow_exception(error);
    } else {
        std::optional<Result> result;
        thread.BlockingCall([&] { try { result.emplace(function()); } catch (...) { error = std::current_exception(); } });
        if (error) std::rethrow_exception(error);
        return std::move(*result);
    }
}
class OfferObserver : public webrtc::CreateSessionDescriptionObserver {
public:
    std::promise<std::unique_ptr<webrtc::SessionDescriptionInterface>> result;
    void OnSuccess(webrtc::SessionDescriptionInterface* sdp) override { result.set_value(std::unique_ptr<webrtc::SessionDescriptionInterface>(sdp)); }
    void OnFailure(webrtc::RTCError error) override { result.set_exception(std::make_exception_ptr(std::runtime_error(error.message()))); }
};
class SetObserver : public webrtc::SetSessionDescriptionObserver {
public:
    std::promise<void> result;
    void OnSuccess() override { result.set_value(); }
    void OnFailure(webrtc::RTCError error) override { result.set_exception(std::make_exception_ptr(std::runtime_error(error.message()))); }
};
template<class T> T Await(std::future<T>& result, int seconds) {
    if (result.wait_for(std::chrono::seconds(seconds)) != std::future_status::ready)
        throw std::runtime_error("Timed out negotiating WebRTC session");
    return result.get();
}
}
struct WebRtcReceiver::Impl : webrtc::PeerConnectionObserver {
    Config config;
    VideoSink& videoSink;
    AudioSink& audioSink;
    std::unique_ptr<webrtc::Thread> network, signaling;
    webrtc::scoped_refptr<ClockedAudioDevice> audioDevice;
    webrtc::scoped_refptr<webrtc::PeerConnectionFactoryInterface> factory;
    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> peer;
    webrtc::scoped_refptr<webrtc::VideoTrackInterface> videoTrack;
    webrtc::scoped_refptr<webrtc::AudioTrackInterface> audioTrack;
    std::atomic<bool> connected = false, failed = false, hasAudio = false;
    std::mutex mutex;
    std::condition_variable gathering;
    bool gathered = false;
    bool signalingStarted = false;
    Impl(const Config& c, VideoSink& v, AudioSink& a) : config(c), videoSink(v), audioSink(a) {}
    void Initialize() {
        network = webrtc::Thread::CreateWithSocketServer();
        signaling = webrtc::Thread::Create();
        if (!network->Start()) throw std::runtime_error("Cannot start WebRTC network thread");
        signalingStarted = signaling->Start();
        if (!signalingStarted) throw std::runtime_error("Cannot start WebRTC signaling thread");
        Invoke(*signaling, [&] {
            audioDevice = webrtc::make_ref_counted<ClockedAudioDevice>();
            factory = webrtc::CreatePeerConnectionFactory(network.get(), signaling.get(), audioDevice,
                webrtc::CreateBuiltinAudioEncoderFactory(), webrtc::CreateBuiltinAudioDecoderFactory(),
                CreateVp8EncoderFactory(), CreateVp8DecoderFactory(), nullptr, nullptr);
            if (!factory) throw std::runtime_error("Cannot create WebRTC factory");
            webrtc::PeerConnectionInterface::RTCConfiguration cfg;
            cfg.sdp_semantics = webrtc::SdpSemantics::kUnifiedPlan;
            cfg.bundle_policy = webrtc::PeerConnectionInterface::kBundlePolicyMaxBundle;
            cfg.rtcp_mux_policy = webrtc::PeerConnectionInterface::kRtcpMuxPolicyRequire;
            cfg.set_min_port(51000); cfg.set_max_port(51100);
            auto result = factory->CreatePeerConnectionOrError(cfg, webrtc::PeerConnectionDependencies(this));
            if (!result.ok()) throw std::runtime_error(result.error().message());
            peer = result.MoveValue();
            AddTrack(webrtc::MediaType::VIDEO, "VP8");
            if (config.audio) AddTrack(webrtc::MediaType::AUDIO, "opus");
        });
    }
    void AddTrack(webrtc::MediaType type, const char* codecName) {
        webrtc::RtpTransceiverInit init;
        init.direction = webrtc::RtpTransceiverDirection::kRecvOnly;
        auto track = peer->AddTransceiver(type, init);
        if (!track.ok()) throw std::runtime_error(track.error().message());
        auto caps = factory->GetRtpReceiverCapabilities(type);
        std::vector<webrtc::RtpCodecCapability> codecs;
        for (const auto& codec : caps.codecs) {
            bool accepted = codec.name == codecName;
#ifdef RECEIVER_USE_CUDACODEC
            accepted |= type == webrtc::MediaType::VIDEO && codec.name == "H264";
#endif
            if (accepted) codecs.push_back(codec);
        }
        if (codecs.empty()) throw std::runtime_error(std::string("WebRTC package lacks ") + codecName);
        auto status = track.value()->SetCodecPreferences(codecs);
        if (!status.ok()) throw std::runtime_error(status.message());
    }
    ~Impl() override {
        if (signalingStarted) {
            signaling->BlockingCall([&] {
                if (videoTrack) videoTrack->RemoveSink(&videoSink);
                if (audioTrack) audioTrack->RemoveSink(&audioSink);
                videoTrack = nullptr; audioTrack = nullptr;
                if (peer) peer->Close();
                peer = nullptr; factory = nullptr;
            });
        }
        if (audioDevice) audioDevice->StopPlayout();
        audioDevice = nullptr;
        if (signaling) signaling->Stop();
        if (network) network->Stop();
    }
    void OnSignalingChange(webrtc::PeerConnectionInterface::SignalingState) override {}
    void OnDataChannel(webrtc::scoped_refptr<webrtc::DataChannelInterface>) override {}
    void OnIceCandidate(const webrtc::IceCandidate*) override {}
    void OnIceGatheringChange(webrtc::PeerConnectionInterface::IceGatheringState s) override {
        if (s == webrtc::PeerConnectionInterface::kIceGatheringComplete) {
            std::lock_guard lock(mutex); gathered = true; gathering.notify_all();
        }
    }
    void OnConnectionChange(webrtc::PeerConnectionInterface::PeerConnectionState s) override {
        connected = s == webrtc::PeerConnectionInterface::PeerConnectionState::kConnected;
        failed = s == webrtc::PeerConnectionInterface::PeerConnectionState::kFailed ||
                 s == webrtc::PeerConnectionInterface::PeerConnectionState::kClosed;
        std::cout << "WebRTC state: " << static_cast<int>(s) << '\n';
    }
    void OnTrack(webrtc::scoped_refptr<webrtc::RtpTransceiverInterface> t) override {
        auto track = t->receiver()->track();
        if (track->kind() == webrtc::MediaStreamTrackInterface::kVideoKind) {
            if (videoTrack) videoTrack->RemoveSink(&videoSink);
            videoTrack = static_cast<webrtc::VideoTrackInterface*>(track.get());
            webrtc::VideoSinkWants wants; wants.rotation_applied = false;
            videoTrack->AddOrUpdateSink(&videoSink, wants);
        } else if (track->kind() == webrtc::MediaStreamTrackInterface::kAudioKind) {
            if (audioTrack) audioTrack->RemoveSink(&audioSink);
            audioTrack = static_cast<webrtc::AudioTrackInterface*>(track.get());
            audioTrack->AddSink(&audioSink); hasAudio = true;
            std::cout << "Opus audio track accepted\n";
        }
    }
};
WebRtcReceiver::WebRtcReceiver(const Config& c, VideoSink& v, AudioSink& a) : impl_(std::make_unique<Impl>(c, v, a)) { impl_->Initialize(); }
WebRtcReceiver::~WebRtcReceiver() = default;
std::string WebRtcReceiver::CreateOffer() {
    auto observer = webrtc::make_ref_counted<OfferObserver>();
    auto result = observer->result.get_future();
    Invoke(*impl_->signaling, [&] { impl_->peer->CreateOffer(observer.get(), {}); });
    auto description = Await(result, impl_->config.timeoutSeconds);
    auto set = webrtc::make_ref_counted<SetObserver>(); auto done = set->result.get_future();
    Invoke(*impl_->signaling, [&] { impl_->peer->SetLocalDescription(set.get(), description.release()); });
    Await(done, impl_->config.timeoutSeconds);
    {
        std::unique_lock lock(impl_->mutex);
        if (!impl_->gathering.wait_for(lock, std::chrono::seconds(impl_->config.timeoutSeconds), [&] { return impl_->gathered; }))
            throw std::runtime_error("Timed out gathering local ICE candidates");
    }
    return Invoke(*impl_->signaling, [&] {
        std::string sdp;
        if (!impl_->peer->local_description()->ToString(&sdp)) throw std::runtime_error("Cannot serialize offer");
        return sdp;
    });
}
void WebRtcReceiver::AcceptAnswer(const std::string& sdp) {
    webrtc::SdpParseError error;
    auto description = webrtc::CreateSessionDescription(webrtc::SdpType::kAnswer, sdp, &error);
    if (!description) throw std::runtime_error("Invalid SDP answer: " + error.description);
    auto set = webrtc::make_ref_counted<SetObserver>(); auto done = set->result.get_future();
    Invoke(*impl_->signaling, [&] { impl_->peer->SetRemoteDescription(set.get(), description.release()); });
    Await(done, impl_->config.timeoutSeconds);
}
bool WebRtcReceiver::Connected() const { return impl_->connected; }
bool WebRtcReceiver::Failed() const { return impl_->failed; }
bool WebRtcReceiver::HasAudio() const { return impl_->hasAudio; }
}
