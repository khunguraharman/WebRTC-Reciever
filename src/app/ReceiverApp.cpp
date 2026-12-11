#include <roverreceiver/app/ReceiverApp.hpp>
#include <roverreceiver/audio/AudioPipeline.hpp>
#include <roverreceiver/video/VideoPipeline.hpp>
#include <roverreceiver/webrtc/WebRtcReceiver.hpp>
#include <roverreceiver/webrtc/WebRtcBroadcaster.hpp>
#include <roverreceiver/signaling/RoverOfferClient.hpp>
#include <opencv2/highgui.hpp>
#include <chrono>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <thread>
namespace roverreceiver {
void ReceiverApp::SelfTest() {
    Config c;
    VideoSink video({}); AudioSink audio({});
    WebRtcReceiver receiver(c, video, audio);
    const auto offer = receiver.CreateOffer();
    if (offer.find("VP8/90000") == std::string::npos || offer.find("opus/48000") == std::string::npos ||
        offer.find("a=recvonly") == std::string::npos || offer.find("a=candidate:") == std::string::npos)
        throw std::runtime_error("Self-test failed: offer must contain VP8, Opus, receive-only media, and complete ICE candidates");
    if (offer.find("m=application") != std::string::npos || offer.size() > 32768)
        throw std::runtime_error("Self-test failed: offer is incompatible with RoverVision");
    bool rejected = false;
    try { receiver.AcceptAnswer("this is not SDP"); } catch (const std::exception&) { rejected = true; }
    if (!rejected) throw std::runtime_error("Invalid SDP was accepted");
    std::cout << "WebRTC self-test passed: VP8/Opus recvonly offer, ICE candidates, invalid-answer rejection, clean shutdown.\n";
}
int ReceiverApp::Run(const Config& config, const std::atomic<bool>& stop, int durationSeconds) {
    config.Validate();
    const bool showPreview = config.preview && !cv::currentUIFramework().empty();
    if (config.preview && !showPreview) {
        std::cerr << "Preview disabled: OpenCV has no HighGUI window backend. "
                     "See the README for preview build dependencies.\n";
    }
    // Outlives both workers: their output callbacks can publish until they stop.
    std::unique_ptr<WebRtcBroadcaster> broadcast;
    if (config.broadcast) broadcast = std::make_unique<WebRtcBroadcaster>(config);
    VideoPipeline video(config, broadcast ? VideoPipeline::Output([&](const webrtc::VideoFrame& frame) {
        broadcast->PublishVideo(frame);
    }) : VideoPipeline::Output{});
    std::unique_ptr<AudioPipeline> audio;
    if (config.audio) {
        audio = std::make_unique<AudioPipeline>(config, broadcast ? AudioPipeline::Output([&](std::span<const int16_t> pcm) {
            broadcast->PublishAudio(pcm);
        }) : AudioPipeline::Output{});
        audio->WaitReady();
    }
    if (broadcast) std::cout << "Processed WebRTC signaling: http://"
        << (config.broadcastBind == "0.0.0.0" ? "<this-PC-LAN-IP>" : config.broadcastBind)
        << ':' << broadcast->Port() << "/offer (POST application/sdp)\n";
    VideoSink videoSink([&](const webrtc::VideoFrame& f) { video.Submit(f); });
    AudioSink audioSink([&](AudioBlock b) { if (audio) audio->Submit(std::move(b)); });
    // Declared last: stops callbacks before sinks and workers are destroyed.
    WebRtcReceiver receiver(config, videoSink, audioSink);
    std::cout << "Connecting to http://" << config.sender << ':' << config.signalingPort << "/offer\n";
    const auto offer = receiver.CreateOffer();
    receiver.AcceptAnswer(RoverOfferClient::Exchange(config, offer));
    std::cout << "SDP accepted. Receiver UDP ports: 51000-51100. "
              << (showPreview ? "Ctrl+C or Q to stop.\n" : "Ctrl+C to stop.\n");
    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();
    auto lastReport = start, lastVideo = start;
    size_t previousVideo = 0;
    bool reportedAudio = false;
    while (!stop) {
        const auto now = Clock::now();
        if (durationSeconds > 0 && now - start >= std::chrono::seconds(durationSeconds)) break;
        if (receiver.Failed()) throw std::runtime_error("WebRTC connection failed or closed; check the Rover and restart the receiver");
        if (broadcast && !broadcast->Error().empty()) throw std::runtime_error("Broadcast: " + broadcast->Error());
        if (!video.Error().empty()) throw std::runtime_error("Vision: " + video.Error());
        if (audio && !audio->Error().empty()) throw std::runtime_error("Audio: " + audio->Error());
        if (audioSink.Rejected()) throw std::runtime_error("Received unsupported audio format (expected 48-kHz PCM16)");
        if (video.Processed() != previousVideo) { previousVideo = video.Processed(); lastVideo = now; }
        if (now - lastVideo > std::chrono::seconds(config.timeoutSeconds))
            throw std::runtime_error("No decoded video received within the configured timeout");
        if (receiver.Connected() && !reportedAudio) {
            reportedAudio = true;
            std::cout << (receiver.HasAudio() ? "Receiving video and audio.\n" : "Receiving video only; the Rover did not provide an audio track.\n");
        }
        if (showPreview) {
            auto preview = video.Preview();
            if (!preview.empty()) cv::imshow("RoverReceiver", preview);
            const int key = cv::waitKey(10);
            if (key == 'q' || key == 'Q' || key == 27) break;
        } else std::this_thread::sleep_for(std::chrono::milliseconds(10));
        if (now - lastReport >= std::chrono::seconds(2)) {
            std::cout << "Vision frames=" << video.Processed() << " dropped=" << video.Dropped()
                      << " processing_ms=" << video.ProcessingMs();
            if (audio) std::cout << " | audio_blocks=" << audio->Processed() << " dropped=" << audio->Dropped()
                << " playback_drops=" << audio->PlaybackDrops() << " denoise_ms=" << audio->ProcessingMs();
            for (const auto& face : video.Faces()) std::cout << " | face=" << face.identity << " similarity=" << face.similarity;
            std::cout << '\n'; lastReport = now;
        }
    }
    if (showPreview) cv::destroyAllWindows();
    return 0;
}
}
