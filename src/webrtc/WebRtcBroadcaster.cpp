#include <roverreceiver/webrtc/WebRtcBroadcaster.hpp>
#include <roverreceiver/webrtc/ClockedAudioDevice.hpp>
#include <roverreceiver/webrtc/VideoCodecFactories.hpp>
#include <api/audio_codecs/builtin_audio_decoder_factory.h>
#include <api/audio_codecs/builtin_audio_encoder_factory.h>
#include <api/create_peerconnection_factory.h>
#include <api/make_ref_counted.h>
#include <api/notifier.h>
#include <api/rtp_transceiver_interface.h>
#include <api/video/adapted_video_track_source.h>
#include <rtc_base/thread.h>
#include <rtc_base/time_utils.h>
#include <pc/session_description.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <condition_variable>
#include <future>
#include <iostream>
#include <mutex>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <vector>

namespace roverreceiver {
namespace {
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
class DescriptionObserver : public webrtc::CreateSessionDescriptionObserver {
public:
    std::promise<std::unique_ptr<webrtc::SessionDescriptionInterface>> result;
    void OnSuccess(webrtc::SessionDescriptionInterface* value) override { result.set_value(std::unique_ptr<webrtc::SessionDescriptionInterface>(value)); }
    void OnFailure(webrtc::RTCError error) override { result.set_exception(std::make_exception_ptr(std::runtime_error(error.message()))); }
};
class SetObserver : public webrtc::SetSessionDescriptionObserver {
public:
    std::promise<void> result;
    void OnSuccess() override { result.set_value(); }
    void OnFailure(webrtc::RTCError error) override { result.set_exception(std::make_exception_ptr(std::runtime_error(error.message()))); }
};
template<class T> T Await(std::future<T>& future, int seconds) {
    if (future.wait_for(std::chrono::seconds(seconds)) != std::future_status::ready)
        throw std::runtime_error("Broadcast negotiation timed out");
    return future.get();
}
class VideoSource : public webrtc::AdaptedVideoTrackSource {
public:
    SourceState state() const override { return kLive; }
    bool remote() const override { return false; }
    bool is_screencast() const override { return false; }
    std::optional<bool> needs_denoising() const override { return false; }
    void Publish(const webrtc::VideoFrame& frame) { OnFrame(frame); }
};
class AudioSource : public webrtc::Notifier<webrtc::AudioSourceInterface> {
public:
    SourceState state() const override { return kLive; }
    bool remote() const override { return false; }
    const webrtc::AudioOptions options() const override {
        webrtc::AudioOptions options;
        options.echo_cancellation = false; options.auto_gain_control = false;
        options.noise_suppression = false; options.highpass_filter = false;
        options.init_recording_on_send = false;
        return options;
    }
    void AddSink(webrtc::AudioTrackSinkInterface* sink) override {
        std::lock_guard lock(mutex_);
        if (std::find(sinks_.begin(), sinks_.end(), sink) == sinks_.end()) sinks_.push_back(sink);
    }
    void RemoveSink(webrtc::AudioTrackSinkInterface* sink) override {
        std::lock_guard lock(mutex_); std::erase(sinks_, sink);
    }
    void Publish(std::span<const int16_t> pcm) {
        if (pcm.size() != 480) throw std::runtime_error("Broadcast audio requires 10-ms mono 48-kHz PCM blocks");
        std::lock_guard lock(mutex_);
        for (auto* sink : sinks_) sink->OnData(pcm.data(), 16, 48000, 1, pcm.size(), webrtc::TimeMillis());
    }
private:
    std::mutex mutex_;
    std::vector<webrtc::AudioTrackSinkInterface*> sinks_;
};
struct Socket {
    SOCKET value = INVALID_SOCKET;
    ~Socket() { if (value != INVALID_SOCKET) closesocket(value); }
};
struct HttpError : std::runtime_error {
    int status;
    HttpError(int code, const char* message) : std::runtime_error(message), status(code) {}
};
std::string Lower(std::string text) {
    for (char& c : text) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
    return text;
}
std::string Trim(const std::string& value) {
    const auto first = value.find_first_not_of(" \t\r");
    return first == std::string::npos ? "" : value.substr(first, value.find_last_not_of(" \t\r") - first + 1);
}
struct Request { std::string method, path, body, contentType; };
Request ReadRequest(SOCKET socket, const std::atomic<bool>& stopping) {
    std::string data;
    std::array<char, 4096> buffer{};
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    auto receive = [&] {
        while (!stopping && std::chrono::steady_clock::now() < deadline) {
            const int count = recv(socket, buffer.data(), static_cast<int>(buffer.size()), 0);
            if (count > 0) { data.append(buffer.data(), count); return; }
            if (count == SOCKET_ERROR && WSAGetLastError() == WSAETIMEDOUT) continue;
            throw HttpError(400, "Incomplete HTTP request");
        }
        throw HttpError(408, "HTTP request timed out");
    };
    size_t end;
    while ((end = data.find("\r\n\r\n")) == std::string::npos) {
        if (data.size() > 8192) throw HttpError(413, "HTTP headers too large");
        receive();
    }
    if (end > 8192) throw HttpError(413, "HTTP headers too large");
    std::istringstream headers(data.substr(0, end));
    Request request;
    std::string version, line, extra;
    std::getline(headers, line);
    std::istringstream first(line);
    if (!(first >> request.method >> request.path >> version) || version != "HTTP/1.1" || first >> extra)
        throw HttpError(400, "Invalid HTTP request line");
    size_t length = 0;
    bool hasLength = false;
    while (std::getline(headers, line)) {
        const auto colon = line.find(':');
        if (colon == std::string::npos) throw HttpError(400, "Invalid HTTP header");
        auto name = Lower(Trim(line.substr(0, colon))), value = Trim(line.substr(colon + 1));
        if (name == "transfer-encoding") throw HttpError(400, "Use Content-Length; chunked requests are unsupported");
        if (name == "content-type") request.contentType = Lower(value);
        if (name == "content-length") {
            const auto [last, error] = std::from_chars(value.data(), value.data() + value.size(), length);
            if (hasLength || error != std::errc{} || last != value.data() + value.size())
                throw HttpError(400, "Invalid Content-Length");
            hasLength = true;
        }
    }
    if (length > 32768) throw HttpError(413, "SDP offer exceeds 32 KiB");
    if (request.method == "POST" && !hasLength) throw HttpError(411, "Content-Length required");
    while (data.size() < end + 4 + length) receive();
    request.body = data.substr(end + 4, length);
    return request;
}
void Respond(SOCKET socket, int code, const std::string& type, const std::string& body, const std::string& extra = {}) {
    const auto response = "HTTP/1.1 " + std::to_string(code) + " Response\r\nContent-Type: " + type +
        "\r\nContent-Length: " + std::to_string(body.size()) + "\r\nConnection: close\r\nCache-Control: no-store\r\n" +
        "X-Content-Type-Options: nosniff\r\n" + extra + "\r\n" + body;
    size_t offset = 0;
    while (offset < response.size()) {
        const int count = send(socket, response.data() + offset, static_cast<int>(response.size() - offset), 0);
        if (count <= 0) return;
        offset += count;
    }
}
}
struct WebRtcBroadcaster::Impl {
    struct Session : webrtc::PeerConnectionObserver {
        std::string id;
        webrtc::scoped_refptr<webrtc::PeerConnectionInterface> peer;
        std::mutex mutex;
        std::condition_variable gathering;
        bool gathered = false;
        std::atomic<int64_t> expires = webrtc::TimeMillis() + 30000;
        void OnSignalingChange(webrtc::PeerConnectionInterface::SignalingState) override {}
        void OnDataChannel(webrtc::scoped_refptr<webrtc::DataChannelInterface>) override {}
        void OnIceCandidate(const webrtc::IceCandidate*) override {}
        void OnIceGatheringChange(webrtc::PeerConnectionInterface::IceGatheringState state) override {
            if (state == webrtc::PeerConnectionInterface::kIceGatheringComplete) {
                std::lock_guard lock(mutex); gathered = true; gathering.notify_all();
            }
        }
        void OnConnectionChange(webrtc::PeerConnectionInterface::PeerConnectionState state) override {
            using State = webrtc::PeerConnectionInterface::PeerConnectionState;
            if (state == State::kConnected) expires = 0;
            else if (state == State::kDisconnected) expires = webrtc::TimeMillis() + 30000;
            else if (state == State::kFailed || state == State::kClosed) expires = 1;
        }
    };
    Config config;
    std::unique_ptr<webrtc::Thread> network, signaling;
    bool signalingStarted = false;
    webrtc::scoped_refptr<ClockedAudioDevice> device;
    webrtc::scoped_refptr<webrtc::PeerConnectionFactoryInterface> factory;
    webrtc::scoped_refptr<VideoSource> video;
    webrtc::scoped_refptr<AudioSource> audio;
    Socket listener;
    unsigned short port = 0;
    std::atomic<bool> stopping = false;
    std::thread server;
    std::vector<std::unique_ptr<Session>> sessions; // Owned by HTTP thread until it joins.
    uint64_t nextId = 0;
    mutable std::mutex errorMutex;
    std::string error;
    explicit Impl(const Config& c) : config(c) {}
    void Initialize() {
        network = webrtc::Thread::CreateWithSocketServer(); signaling = webrtc::Thread::Create();
        if (!network->Start()) throw std::runtime_error("Cannot start broadcast network thread");
        signalingStarted = signaling->Start();
        if (!signalingStarted) throw std::runtime_error("Cannot start broadcast signaling thread");
        Invoke(*signaling, [&] {
            device = webrtc::make_ref_counted<ClockedAudioDevice>();
            factory = webrtc::CreatePeerConnectionFactory(network.get(), signaling.get(), device,
                webrtc::CreateBuiltinAudioEncoderFactory(), webrtc::CreateBuiltinAudioDecoderFactory(),
                CreateVp8EncoderFactory(), CreateVp8DecoderFactory(), nullptr, nullptr);
            if (!factory) throw std::runtime_error("Cannot create broadcast WebRTC factory");
            video = webrtc::make_ref_counted<VideoSource>(); audio = webrtc::make_ref_counted<AudioSource>();
        });
        listener.value = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (listener.value == INVALID_SOCKET) throw std::runtime_error("Cannot create broadcast HTTP socket");
        BOOL exclusive = TRUE;
        setsockopt(listener.value, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&exclusive), sizeof(exclusive));
        sockaddr_in address{}; address.sin_family = AF_INET; address.sin_port = htons(config.broadcastPort);
        if (inet_pton(AF_INET, config.broadcastBind.c_str(), &address.sin_addr) != 1)
            throw std::runtime_error("Invalid broadcast_bind IPv4 address");
        if (bind(listener.value, reinterpret_cast<sockaddr*>(&address), sizeof(address)) || listen(listener.value, SOMAXCONN))
            throw std::runtime_error("Cannot listen on broadcast address/port: Windows error " + std::to_string(WSAGetLastError()));
        int size = sizeof(address);
        if (getsockname(listener.value, reinterpret_cast<sockaddr*>(&address), &size)) throw std::runtime_error("Cannot read broadcast port");
        port = ntohs(address.sin_port);
        server = std::thread([this] { Serve(); });
    }
    void Close(Session& session) {
        Invoke(*signaling, [&] { if (session.peer) session.peer->Close(); session.peer = nullptr; });
    }
    void Prune() {
        const auto now = webrtc::TimeMillis();
        for (auto it = sessions.begin(); it != sessions.end();) {
            const auto expires = (*it)->expires.load();
            if (expires && expires <= now) { Close(**it); it = sessions.erase(it); }
            else ++it;
        }
    }
    void AddTrack(Session& session, webrtc::scoped_refptr<webrtc::MediaStreamTrackInterface> track,
                  webrtc::MediaType type, const char* name) {
        auto result = session.peer->AddTrack(track, {"processed"});
        if (!result.ok()) throw std::runtime_error(result.error().message());
        for (const auto& transceiver : session.peer->GetTransceivers()) {
            if (transceiver->sender() != result.value()) continue;
            auto direction = transceiver->SetDirectionWithError(webrtc::RtpTransceiverDirection::kSendOnly);
            if (!direction.ok()) throw std::runtime_error(direction.message());
            std::vector<webrtc::RtpCodecCapability> codecs;
            for (const auto& codec : factory->GetRtpSenderCapabilities(type).codecs)
                if (codec.name == name) codecs.push_back(codec);
            const auto status = transceiver->SetCodecPreferences(codecs);
            if (!status.ok()) throw std::runtime_error(status.message());
        }
    }
    std::string Answer(Session& session, const std::string& offer) {
        webrtc::SdpParseError parseError;
        auto description = webrtc::CreateSessionDescription(webrtc::SdpType::kOffer, offer, &parseError);
        if (!description) throw HttpError(400, "Invalid SDP offer");
        int videoSections = 0, audioSections = 0;
        for (const auto& content : description->description()->contents()) {
            if (content.rejected) continue;
            const auto* media = content.media_description();
            if (media->direction() != webrtc::RtpTransceiverDirection::kRecvOnly &&
                media->direction() != webrtc::RtpTransceiverDirection::kSendRecv)
                throw HttpError(400, "Offer media must allow the client to receive");
            if (media->type() == webrtc::MediaType::VIDEO) ++videoSections;
            else if (media->type() == webrtc::MediaType::AUDIO) ++audioSections;
            else throw HttpError(400, "Only video and audio transceivers are supported");
        }
        if (videoSections != 1 || audioSections > 1)
            throw HttpError(400, "Offer one receiving video transceiver and at most one audio transceiver");
        auto remote = webrtc::make_ref_counted<SetObserver>(); auto remoteDone = remote->result.get_future();
        Invoke(*signaling, [&] {
            webrtc::PeerConnectionInterface::RTCConfiguration cfg;
            cfg.sdp_semantics = webrtc::SdpSemantics::kUnifiedPlan;
            cfg.bundle_policy = webrtc::PeerConnectionInterface::kBundlePolicyMaxBundle;
            cfg.set_min_port(51200); cfg.set_max_port(51300);
            auto result = factory->CreatePeerConnectionOrError(cfg, webrtc::PeerConnectionDependencies(&session));
            if (!result.ok()) throw std::runtime_error(result.error().message());
            session.peer = result.MoveValue();
            session.peer->SetRemoteDescription(remote.get(), description.release());
        });
        Await(remoteDone, config.timeoutSeconds);
        Invoke(*signaling, [&] {
            AddTrack(session, factory->CreateVideoTrack(video, "processed-video"), webrtc::MediaType::VIDEO, "VP8");
            if (config.audio && audioSections)
                AddTrack(session, factory->CreateAudioTrack("processed-audio", audio.get()), webrtc::MediaType::AUDIO, "opus");
            for (const auto& t : session.peer->GetTransceivers()) if (!t->sender()->track()) {
                auto status = t->SetDirectionWithError(webrtc::RtpTransceiverDirection::kInactive);
                if (!status.ok()) throw std::runtime_error(status.message());
            }
        });
        auto answer = webrtc::make_ref_counted<DescriptionObserver>(); auto answerDone = answer->result.get_future();
        Invoke(*signaling, [&] { session.peer->CreateAnswer(answer.get(), {}); });
        auto sdp = Await(answerDone, config.timeoutSeconds);
        auto local = webrtc::make_ref_counted<SetObserver>(); auto localDone = local->result.get_future();
        Invoke(*signaling, [&] { session.peer->SetLocalDescription(local.get(), sdp.release()); });
        Await(localDone, config.timeoutSeconds);
        {
            std::unique_lock lock(session.mutex);
            if (!session.gathering.wait_for(lock, std::chrono::seconds(config.timeoutSeconds), [&] { return session.gathered; }))
                throw std::runtime_error("Broadcast ICE gathering timed out");
        }
        return Invoke(*signaling, [&] {
            std::string result;
            if (!session.peer->local_description()->ToString(&result)) throw std::runtime_error("Cannot serialize broadcast answer");
            return result;
        });
    }
    void Handle(SOCKET client) {
        try {
            auto request = ReadRequest(client, stopping);
            if (request.method == "DELETE" && request.path.starts_with("/session/")) {
                const auto id = request.path.substr(9);
                const auto it = std::find_if(sessions.begin(), sessions.end(), [&](const auto& s) { return s->id == id; });
                if (it == sessions.end()) { Respond(client, 404, "text/plain", "Unknown session"); return; }
                Close(**it); sessions.erase(it); Respond(client, 204, "text/plain", ""); return;
            }
            if (request.method != "POST" || request.path != "/offer") {
                Respond(client, 404, "text/plain", "Use POST /offer or DELETE /session/<id>"); return;
            }
            if (request.contentType != "application/sdp") throw HttpError(415, "Content-Type must be application/sdp");
            if (sessions.size() >= static_cast<size_t>(config.broadcastMaxClients)) throw HttpError(503, "Client limit reached; disconnect an existing client or try again later");
            auto session = std::make_unique<Session>();
            session->id = std::to_string(++nextId);
            std::string answer;
            try { answer = Answer(*session, request.body); }
            catch (...) { Close(*session); throw; }
            const auto location = "Location: /session/" + session->id + "\r\n";
            sessions.push_back(std::move(session));
            Respond(client, 200, "application/sdp", answer, location);
        } catch (const HttpError& e) { Respond(client, e.status, "text/plain", e.what()); }
        catch (const std::exception& e) {
            std::cerr << "Broadcast client negotiation: " << e.what() << '\n';
            Respond(client, 400, "text/plain", "Cannot negotiate this WebRTC offer");
        }
    }
    void Serve() {
        try {
            while (!stopping) {
                Prune();
                fd_set readable; FD_ZERO(&readable); FD_SET(listener.value, &readable);
                timeval timeout{0, 200000};
                const int result = select(0, &readable, nullptr, nullptr, &timeout);
                if (result == SOCKET_ERROR) throw std::runtime_error("Broadcast listener select failed");
                if (!result) continue;
                Socket client{accept(listener.value, nullptr, nullptr)};
                if (client.value == INVALID_SOCKET) throw std::runtime_error("Broadcast listener accept failed");
                DWORD milliseconds = 500;
                setsockopt(client.value, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&milliseconds), sizeof(milliseconds));
                setsockopt(client.value, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&milliseconds), sizeof(milliseconds));
                Handle(client.value);
            }
        } catch (const std::exception& e) { std::lock_guard lock(errorMutex); error = e.what(); }
    }
    ~Impl() {
        stopping = true;
        if (server.joinable()) server.join();
        if (signalingStarted) {
            for (auto& session : sessions) Close(*session);
            sessions.clear();
            Invoke(*signaling, [&] { factory = nullptr; video = nullptr; audio = nullptr; });
        }
        if (device) device->StopPlayout();
        device = nullptr;
        if (signaling) signaling->Stop();
        if (network) network->Stop();
    }
};
WebRtcBroadcaster::WebRtcBroadcaster(const Config& c) : impl_(std::make_unique<Impl>(c)) { impl_->Initialize(); }
WebRtcBroadcaster::~WebRtcBroadcaster() = default;
void WebRtcBroadcaster::PublishVideo(const webrtc::VideoFrame& frame) { impl_->video->Publish(frame); }
void WebRtcBroadcaster::PublishAudio(std::span<const int16_t> pcm) { impl_->audio->Publish(pcm); }
unsigned short WebRtcBroadcaster::Port() const { return impl_->port; }
std::string WebRtcBroadcaster::Error() const { std::lock_guard lock(impl_->errorMutex); return impl_->error; }
}
