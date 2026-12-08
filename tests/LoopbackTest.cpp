// Real local ICE/DTLS/SRTP + VP8/Opus integration; CUDA vision and real Maxine, no Rover.
#include <roverreceiver/webrtc/WebRtcReceiver.hpp>
#include <roverreceiver/webrtc/WebRtcBroadcaster.hpp>
#include <roverreceiver/webrtc/ClockedAudioDevice.hpp>
#include <roverreceiver/signaling/RoverOfferClient.hpp>
#include <roverreceiver/audio/AudioPipeline.hpp>
#include <roverreceiver/video/VideoPipeline.hpp>
#include <api/create_peerconnection_factory.h>
#include <api/audio_codecs/builtin_audio_decoder_factory.h>
#include <api/audio_codecs/builtin_audio_encoder_factory.h>
#include <roverreceiver/webrtc/VideoCodecFactories.hpp>
#include <api/make_ref_counted.h>
#include <api/video/adapted_video_track_source.h>
#include <api/video/i420_buffer.h>
#include <rtc_base/ssl_adapter.h>
#include <rtc_base/logging.h>
#include <rtc_base/thread.h>
#include <rtc_base/time_utils.h>
#include <winsock2.h>
#include <array>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <future>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>

namespace {
void Require(bool ok, const char* why) { if (!ok) throw std::runtime_error(why); }
class TestSource : public webrtc::AdaptedVideoTrackSource {
public:
    SourceState state() const override { return kLive; }
    bool remote() const override { return false; }
    bool is_screencast() const override { return false; }
    std::optional<bool> needs_denoising() const override { return false; }
    void Send() {
        auto image = webrtc::I420Buffer::Create(320, 240);
        std::memset(image->MutableDataY(), 80, static_cast<size_t>(image->StrideY()) * image->height());
        std::memset(image->MutableDataU(), 128, static_cast<size_t>(image->StrideU()) * 120);
        std::memset(image->MutableDataV(), 128, static_cast<size_t>(image->StrideV()) * 120);
        OnFrame(webrtc::VideoFrame::Builder().set_video_frame_buffer(image).set_timestamp_us(webrtc::TimeMicros()).build());
    }
};
class ToneDevice : public roverreceiver::ClockedAudioDevice {
public:
    ~ToneDevice() override { StopRecording(); }
    int32_t RegisterAudioCallback(webrtc::AudioTransport* callback) override {
        { std::lock_guard lock(mutex_); callback_ = callback; }
        return ClockedAudioDevice::RegisterAudioCallback(callback);
    }
    int16_t RecordingDevices() override { return 1; }
    int32_t RecordingIsAvailable(bool* available) override { *available = true; return 0; }
    bool Recording() const override { return recording_; }
    int32_t StartRecording() override {
        if (recording_.exchange(true)) return 0;
        thread_ = std::thread([this] {
            size_t sample = 0; std::array<int16_t, 480> pcm{};
            auto deadline = std::chrono::steady_clock::now();
            while (recording_) {
                for (auto& value : pcm) value = static_cast<int16_t>(6000 * std::sin(2 * 3.141592653589793 * 440 * static_cast<double>(sample++) / 48000));
                { std::lock_guard lock(mutex_); if (callback_) { uint32_t level = 0;
                    callback_->RecordedDataIsAvailable(pcm.data(), 480, 2, 1, 48000, 0, 0, 0, false, level, std::nullopt);
                } }
                deadline += std::chrono::milliseconds(10); std::this_thread::sleep_until(deadline);
            }
        }); return 0;
    }
    int32_t StopRecording() override { recording_ = false; if (thread_.joinable()) thread_.join(); return 0; }
    int32_t Terminate() override { StopRecording(); return ClockedAudioDevice::Terminate(); }
private:
    std::atomic<bool> recording_ = false;
    std::mutex mutex_;
    webrtc::AudioTransport* callback_ = nullptr;
    std::thread thread_;
};
class SetObserver : public webrtc::SetSessionDescriptionObserver {
public:
    std::promise<void> done;
    void OnSuccess() override { done.set_value(); }
    void OnFailure(webrtc::RTCError e) override { done.set_exception(std::make_exception_ptr(std::runtime_error(e.message()))); }
};
class AnswerObserver : public webrtc::CreateSessionDescriptionObserver {
public:
    std::promise<std::unique_ptr<webrtc::SessionDescriptionInterface>> done;
    void OnSuccess(webrtc::SessionDescriptionInterface* d) override { done.set_value(std::unique_ptr<webrtc::SessionDescriptionInterface>(d)); }
    void OnFailure(webrtc::RTCError e) override { done.set_exception(std::make_exception_ptr(std::runtime_error(e.message()))); }
};
template<class T> T Wait(std::future<T>& future) {
    Require(future.wait_for(std::chrono::seconds(15)) == std::future_status::ready, "Loopback negotiation timed out");
    return future.get();
}
class Sender : public webrtc::PeerConnectionObserver {
public:
    Sender() {
        network_ = webrtc::Thread::CreateWithSocketServer(); signaling_ = webrtc::Thread::Create();
        Require(network_->Start() && signaling_->Start(), "Cannot start sender threads");
        std::string error;
        signaling_->BlockingCall([&] {
            device_ = webrtc::make_ref_counted<ToneDevice>();
            factory_ = webrtc::CreatePeerConnectionFactory(network_.get(), signaling_.get(), device_,
                webrtc::CreateBuiltinAudioEncoderFactory(), webrtc::CreateBuiltinAudioDecoderFactory(),
                roverreceiver::CreateVp8EncoderFactory(), roverreceiver::CreateVp8DecoderFactory(), nullptr, nullptr);
            if (!factory_) { error = "Cannot create sender factory"; return; }
            webrtc::PeerConnectionInterface::RTCConfiguration c;
            c.sdp_semantics = webrtc::SdpSemantics::kUnifiedPlan;
            auto result = factory_->CreatePeerConnectionOrError(c, webrtc::PeerConnectionDependencies(this));
            if (!result.ok()) { error = result.error().message(); return; }
            peer_ = result.MoveValue();
        });
        Require(error.empty(), error.c_str());
    }
    ~Sender() override {
        signaling_->BlockingCall([&] { if (peer_) peer_->Close(); peer_ = nullptr; factory_ = nullptr; source_ = nullptr; });
        if (device_) { device_->StopRecording(); device_->StopPlayout(); } device_ = nullptr;
        signaling_->Stop(); network_->Stop();
    }
    std::string Answer(const std::string& sdp) {
        auto set = webrtc::make_ref_counted<SetObserver>(); auto done = set->done.get_future();
        std::string error;
        signaling_->BlockingCall([&] {
            auto offer = webrtc::CreateSessionDescription(webrtc::SdpType::kOffer, sdp);
            if (!offer) { error = "Invalid receiver offer"; return; }
            peer_->SetRemoteDescription(set.get(), offer.release());
        });
        Require(error.empty(), error.c_str()); Wait(done);
        signaling_->BlockingCall([&] {
            source_ = webrtc::make_ref_counted<TestSource>();
            auto video = factory_->CreateVideoTrack(source_, "camera");
            auto v = peer_->AddTrack(video, {"rovervision"});
            auto audioSource = factory_->CreateAudioSource({});
            auto audio = factory_->CreateAudioTrack("microphone", audioSource.get());
            auto a = peer_->AddTrack(audio, {"rovervision"});
            if (!v.ok() || !a.ok()) error = "Cannot add sender tracks";
        });
        Require(error.empty(), error.c_str());
        auto answer = webrtc::make_ref_counted<AnswerObserver>(); auto answerFuture = answer->done.get_future();
        signaling_->BlockingCall([&] { peer_->CreateAnswer(answer.get(), {}); });
        auto description = Wait(answerFuture);
        auto local = webrtc::make_ref_counted<SetObserver>(); auto localFuture = local->done.get_future();
        signaling_->BlockingCall([&] { peer_->SetLocalDescription(local.get(), description.release()); });
        Wait(localFuture);
        { std::unique_lock lock(mutex_); Require(ready_.wait_for(lock, std::chrono::seconds(15), [&] { return gathered_; }), "Sender ICE timeout"); }
        return signaling_->BlockingCall([&] { std::string result; peer_->local_description()->ToString(&result); return result; });
    }
    void Send() { source_->Send(); }
    void OnSignalingChange(webrtc::PeerConnectionInterface::SignalingState) override {}
    void OnDataChannel(webrtc::scoped_refptr<webrtc::DataChannelInterface>) override {}
    void OnIceCandidate(const webrtc::IceCandidate*) override {}
    void OnIceGatheringChange(webrtc::PeerConnectionInterface::IceGatheringState s) override {
        if (s == webrtc::PeerConnectionInterface::kIceGatheringComplete) { std::lock_guard lock(mutex_); gathered_ = true; ready_.notify_all(); }
    }
private:
    std::unique_ptr<webrtc::Thread> network_, signaling_;
    webrtc::scoped_refptr<ToneDevice> device_;
    webrtc::scoped_refptr<webrtc::PeerConnectionFactoryInterface> factory_;
    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> peer_;
    webrtc::scoped_refptr<TestSource> source_;
    std::mutex mutex_; std::condition_variable ready_; bool gathered_ = false;
};
struct Socket {
    SOCKET value = INVALID_SOCKET;
    ~Socket() { if (value != INVALID_SOCKET) closesocket(value); }
};

std::string Http(unsigned short port, const std::string& method, const std::string& path,
                 const std::string& body = "", const std::string& type = "application/sdp") {
    Socket socket{::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP)};
    Require(socket.value != INVALID_SOCKET, "Cannot create client signaling socket");
    DWORD timeout = 20000;
    setsockopt(socket.value, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
    setsockopt(socket.value, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
    sockaddr_in address{}; address.sin_family = AF_INET; address.sin_addr.s_addr = htonl(INADDR_LOOPBACK); address.sin_port = htons(port);
    Require(connect(socket.value, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0, "Cannot connect to broadcast server");
    const auto request = method + " " + path + " HTTP/1.1\r\nHost: localhost\r\nContent-Type: " + type +
        "\r\nContent-Length: " + std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
    size_t sent = 0;
    while (sent < request.size()) {
        const auto count = send(socket.value, request.data() + sent, static_cast<int>(request.size() - sent), 0);
        Require(count > 0, "Cannot send client signaling request"); sent += count;
    }
    std::string response; std::array<char, 4096> buffer{};
    for (;;) {
        const auto count = recv(socket.value, buffer.data(), static_cast<int>(buffer.size()), 0);
        Require(count >= 0, "Cannot read client signaling response");
        if (!count) break;
        response.append(buffer.data(), count); Require(response.size() <= 65536, "Client signaling response too large");
    }
    return response;
}
std::string ConnectClient(roverreceiver::WebRtcReceiver& client, unsigned short port) {
    const auto response = Http(port, "POST", "/offer", client.CreateOffer());
    Require(response.starts_with("HTTP/1.1 200 "), response.c_str());
    const auto headerEnd = response.find("\r\n\r\n"), location = response.find("Location: ");
    Require(headerEnd != std::string::npos && location != std::string::npos, "Client answer missing headers");
    auto answer = response.substr(headerEnd + 4);
    Require(answer.find("a=sendonly") != std::string::npos && answer.find("a=candidate:") != std::string::npos,
            "Broadcast must send media with complete ICE candidates");
    client.AcceptAnswer(answer);
    return response.substr(location + 10, response.find("\r\n", location) - location - 10);
}

}
int main(int argc, char** argv) {
    try {
        Require(argc == 2, "Pass the generated receiver configuration file");
        webrtc::LoggingConfig logging;
        logging.set_min_severity(webrtc::LS_ERROR);
        logging.set_debug_severity(webrtc::LS_ERROR);
        webrtc::InitializeLogging(std::move(logging));
        WSADATA winsock{};
        Require(WSAStartup(MAKEWORD(2, 2), &winsock) == 0, "Winsock initialization failed");
        Require(webrtc::InitializeSSL(), "SSL initialization failed");
        {
            auto pipelineConfig = roverreceiver::Config::Load(argv[1]);
            pipelineConfig.preview = false; pipelineConfig.playback = false;
            pipelineConfig.broadcastBind = "127.0.0.1"; pipelineConfig.broadcastPort = 0;
            pipelineConfig.broadcastMaxClients = 2;
            roverreceiver::WebRtcBroadcaster broadcast(pipelineConfig);
            for (const auto* path : {"/", "/index.html", "/player.html", "/app.js", "/style.css", "/favicon.ico"})
                Require(Http(broadcast.Port(), "GET", path).starts_with("HTTP/1.1 404 "), "Broadcast server must not serve web UI or assets");
            Require(Http(broadcast.Port(), "POST", "/offer", "invalid SDP").starts_with("HTTP/1.1 400 "), "Malformed client SDP accepted");
            Require(Http(broadcast.Port(), "POST", "/offer", "invalid", "text/plain").starts_with("HTTP/1.1 415 "), "Invalid offer content type accepted");
            std::atomic<size_t> outputVideo = 0, outputAudio = 0, headlessVideo = 0, annotatedFrames = 0;
            roverreceiver::VideoPipeline vision(pipelineConfig, [&](const webrtc::VideoFrame& frame) { broadcast.PublishVideo(frame); });
            roverreceiver::AudioPipeline denoising(pipelineConfig, [&](std::span<const int16_t> pcm) { broadcast.PublishAudio(pcm); });
            denoising.WaitReady();
            roverreceiver::VideoSink outputVideoSink([&](const webrtc::VideoFrame& frame) {
                ++outputVideo;
                auto image = frame.video_frame_buffer()->ToI420();
                bool annotated = false;
                for (int y = 0; y < image->ChromaHeight(); ++y) for (int x = 0; x < image->ChromaWidth(); ++x)
                    if (std::abs(static_cast<int>(image->DataU()[y * image->StrideU() + x]) - 128) > 12) annotated = true;
                if (annotated) ++annotatedFrames;
            });
            roverreceiver::AudioSink outputAudioSink([&](roverreceiver::AudioBlock block) {
                if (block.sampleRate == 48000 && block.frames > 0) ++outputAudio;
            });
            roverreceiver::Config clientConfig;
            roverreceiver::WebRtcReceiver client(clientConfig, outputVideoSink, outputAudioSink);
            auto sendingOffer = client.CreateOffer();
            for (size_t pos = 0; (pos = sendingOffer.find("a=recvonly", pos)) != std::string::npos; pos += 10)
                sendingOffer.replace(pos, 10, "a=sendonly");
            Require(Http(broadcast.Port(), "POST", "/offer", sendingOffer).starts_with("HTTP/1.1 400 "), "Send-only client offer accepted");
            const auto clientSession = ConnectClient(client, broadcast.Port());
            clientConfig.audio = false;
            roverreceiver::VideoSink headlessSink([&](const webrtc::VideoFrame&) { ++headlessVideo; });
            roverreceiver::AudioSink unusedAudio({});
            roverreceiver::WebRtcReceiver videoOnlyClient(clientConfig, headlessSink, unusedAudio);
            const auto videoOnlySession = ConnectClient(videoOnlyClient, broadcast.Port());
            Require(Http(broadcast.Port(), "POST", "/offer", "v=0").starts_with("HTTP/1.1 503 "), "Broadcast client limit not enforced");
            Sender sender;
            Socket listener{socket(AF_INET, SOCK_STREAM, IPPROTO_TCP)};
            Require(listener.value != INVALID_SOCKET, "Cannot open signaling fixture socket");
            sockaddr_in address{}; address.sin_family = AF_INET; address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            Require(bind(listener.value, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0 && listen(listener.value, 1) == 0, "Cannot listen on loopback");
            int size = sizeof(address); getsockname(listener.value, reinterpret_cast<sockaddr*>(&address), &size);
            auto server = std::async(std::launch::async, [&] {
                fd_set read; FD_ZERO(&read); FD_SET(listener.value, &read); timeval timeout{20, 0};
                Require(select(0, &read, nullptr, nullptr, &timeout) > 0, "No HTTP fixture connection");
                Socket client{accept(listener.value, nullptr, nullptr)};
                DWORD receiveTimeout = 15000; setsockopt(client.value, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&receiveTimeout), sizeof(receiveTimeout));
                std::string request; std::array<char, 4096> buffer{};
                size_t headers = std::string::npos, length = 0;
                while (headers == std::string::npos || request.size() < headers + 4 + length) {
                    const int n = recv(client.value, buffer.data(), static_cast<int>(buffer.size()), 0);
                    Require(n > 0, "Incomplete HTTP offer"); request.append(buffer.data(), n);
                    Require(request.size() <= 65536, "HTTP fixture request too large");
                    headers = request.find("\r\n\r\n");
                    if (headers != std::string::npos) {
                        const auto pos = request.find("Content-Length:"); Require(pos != std::string::npos, "Missing Content-Length");
                        length = std::stoul(request.substr(pos + 15));
                    }
                }
                Require(request.starts_with("POST /offer HTTP/1.1") && request.find("Content-Type: application/sdp\r\n") != std::string::npos, "Wrong Rover signaling contract");
                auto answer = sender.Answer(request.substr(headers + 4, length));
                const auto response = "HTTP/1.1 200 OK\r\nContent-Type: application/sdp\r\nConnection: close\r\nContent-Length: " + std::to_string(answer.size()) + "\r\n\r\n" + answer;
                size_t sent = 0; while (sent < response.size()) {
                    const int n = send(client.value, response.data() + sent, static_cast<int>(response.size() - sent), 0);
                    Require(n > 0, "Cannot send HTTP answer"); sent += n;
                }
            });
            std::atomic<size_t> videoFrames = 0, audioBlocks = 0, audibleBlocks = 0;
            roverreceiver::VideoSink video([&](const webrtc::VideoFrame& f) {
                if (f.width() == 320 && f.height() == 240) ++videoFrames;
                vision.Submit(f);
            });
            roverreceiver::AudioSink audio([&](roverreceiver::AudioBlock block) {
                ++audioBlocks;
                for (size_t i = 0; i < block.frames * block.channels; ++i) if (std::abs(static_cast<int>(block.samples[i])) > 100) { ++audibleBlocks; break; }
                denoising.Submit(std::move(block));
            });
            roverreceiver::Config config; config.sender = "127.0.0.1"; config.signalingPort = ntohs(address.sin_port);
            roverreceiver::WebRtcReceiver receiver(config, video, audio);
            auto offer = receiver.CreateOffer();
            receiver.AcceptAnswer(roverreceiver::RoverOfferClient::Exchange(config, offer));
            server.get();
            for (int frame = 0; frame < 300 && (videoFrames < 5 || audibleBlocks < 5 || outputVideo < 5 || headlessVideo < 5 || outputAudio < 5 || annotatedFrames < 1); ++frame) {
                sender.Send(); std::this_thread::sleep_for(std::chrono::milliseconds(33));
            }
            Require(videoFrames >= 5, "VP8 video was not decoded");
            Require(audioBlocks >= 5 && audibleBlocks >= 5 && audio.Rejected() == 0, "Opus audio was not decoded into audible PCM");
            Require(vision.Processed() > 0 && vision.Error().empty(), "Decoded video did not pass through OpenCV");
            Require(denoising.Processed() > 0 && denoising.Error().empty(), "Decoded audio did not pass through the NVIDIA Maxine runtime");
            Require(outputVideo >= 5 && headlessVideo >= 5 && annotatedFrames > 0, "Processed annotated video did not reach both clients with preview disabled");
            Require(outputAudio >= 5 && outputAudioSink.Rejected() == 0, "Processed Opus audio did not reach client with local playback disabled");
            Require(!videoOnlyClient.HasAudio(), "Video-only client unexpectedly received audio");
            Require(Http(broadcast.Port(), "DELETE", videoOnlySession).starts_with("HTTP/1.1 204 "), "Cannot release client session");
            Require(Http(broadcast.Port(), "DELETE", videoOnlySession).starts_with("HTTP/1.1 404 "), "Released client session still exists");
            Require(Http(broadcast.Port(), "DELETE", clientSession).starts_with("HTTP/1.1 204 "), "Cannot release AV client session");
            {
                roverreceiver::WebRtcReceiver reconnect(clientConfig, headlessSink, unusedAudio);
                const auto reconnectSession = ConnectClient(reconnect, broadcast.Port());
                Require(Http(broadcast.Port(), "DELETE", reconnectSession).starts_with("HTTP/1.1 204 "), "Released slot could not be reused");
            }
            {
                auto silentConfig = pipelineConfig; silentConfig.audio = false;
                roverreceiver::WebRtcBroadcaster silentBroadcast(silentConfig);
                auto avConfig = clientConfig; avConfig.audio = true;
                roverreceiver::WebRtcReceiver avClient(avConfig, headlessSink, unusedAudio);
                const auto session = ConnectClient(avClient, silentBroadcast.Port());
                Require(!avClient.HasAudio(), "Audio-disabled broadcaster accepted an audio track");
                Require(Http(silentBroadcast.Port(), "DELETE", session).starts_with("HTTP/1.1 204 "), "Cannot close video-only broadcast");
            }
            Require(broadcast.Error().empty(), "Broadcast signaling server failed");
            std::cout << "Broadcast passed: two clients, annotated VP8 and processed Opus, headless output, client limit, session cleanup.\n";
            std::cout << "Loopback passed: HTTP offer/answer, ICE/DTLS/SRTP, " << videoFrames << " decoded VP8 frames and " << audibleBlocks << " audible Opus blocks.\n";
        }
        webrtc::CleanupSSL(); WSACleanup(); return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
