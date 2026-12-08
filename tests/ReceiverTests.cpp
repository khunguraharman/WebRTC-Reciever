#include <roverreceiver/core/BoundedQueue.hpp>
#include <roverreceiver/core/Config.hpp>
#include <roverreceiver/audio/AudioFormatAdapter.hpp>
#include <roverreceiver/audio/AudioPipeline.hpp>
#include <roverreceiver/maxine/MaxineDenoiser.hpp>
#include <roverreceiver/vision/FaceRecognizer.hpp>
#include <opencv2/imgcodecs.hpp>
#include <algorithm>
#include <limits>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
namespace {
void Require(bool condition, const char* reason) { if (!condition) throw std::runtime_error(reason); }
template<class F> void MustThrow(F f) { bool thrown = false; try { f(); } catch (const std::exception&) { thrown = true; } Require(thrown, "Expected exception"); }
struct TempFile {
    std::filesystem::path path = std::filesystem::temp_directory_path() / ("rover-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".tmp");
    ~TempFile() { std::error_code error; std::filesystem::remove(path, error); }
};
struct GalleryFixture {
    TempFile token;
    std::filesystem::path directory = token.path.string() + "-gallery";
    ~GalleryFixture() {
        std::error_code error;
        std::filesystem::remove(directory / "TestPerson/front.png", error);
        std::filesystem::remove(directory / "TestPerson", error);
        std::filesystem::remove(directory, error);
    }
};
}
int main(int argc, char** argv) {
    try {
        if (argc == 2 && std::string(argv[1]) == "--vision") {
            const std::filesystem::path root(RECEIVER_SOURCE_DIR);
            auto image = cv::imread((root / "third_party/opencv/samples/data/lena.jpg").string());
            Require(!image.empty(), "OpenCV sample image missing");
            GalleryFixture fixture;
            std::filesystem::create_directories(fixture.directory / "TestPerson");
            Require(cv::imwrite((fixture.directory / "TestPerson/front.png").string(), image), "Cannot write enrollment fixture");
            roverreceiver::Config config;
            config.detectorModel = root / "models/vision/yunet.onnx";
            config.recognizerModel = root / "models/vision/sface.onnx";
            config.gallery = fixture.directory;
            roverreceiver::FaceRecognizer recognizer(config);
            Require(recognizer.GallerySize() == 1, "Face enrollment did not produce an embedding");
            auto faces = recognizer.Recognize(image);
            Require(faces.size() == 1 && faces[0].identity == "TestPerson" && faces[0].similarity > .9,
                    "Face detection/alignment/embedding/matching failed");
            config.gallery = fixture.directory / "empty";
            roverreceiver::FaceRecognizer empty(config);
            auto unknown = empty.Recognize(image);
            Require(unknown.size() == 1 && unknown[0].identity == "Unknown", "Unenrolled face should remain Unknown");
        } else if (argc == 5 && std::string(argv[1]) == "--maxine") {
            roverreceiver::MaxineDenoiser denoiser(argv[2], argv[3], argv[4]);
            const auto frameSize = denoiser.FrameSamples();
            std::vector<float> input(frameSize), output(frameSize);
            // Exercise one second of real GPU inference. This is a runtime smoke
            // test; synthetic audio does not establish perceptual denoising quality.
            for (size_t frame = 0; frame * frameSize < 48000; ++frame) {
                for (size_t i = 0; i < frameSize; ++i)
                    input[i] = .1f * std::sin(2 * 3.141592653589793 * 440 *
                                           static_cast<double>(frame * frameSize + i) / 48000);
                std::fill(output.begin(), output.end(), std::numeric_limits<float>::quiet_NaN());
                denoiser.Run(input, output);
                Require(std::all_of(output.begin(), output.end(), [](float x) { return std::isfinite(x); }),
                        "Maxine returned non-finite audio");
            }
            denoiser.Reset();
            MustThrow([&] { denoiser.Run(std::span(input).first(frameSize - 1), output); });
            std::cout << "Real Maxine model load, 48-kHz inference, and reset passed ("
                      << frameSize << " samples/frame).\n";
        } else {
            Require(argc == 1, "Unknown test arguments; real Maxine requires --maxine DLL MODEL ROOT");
            roverreceiver::BoundedQueue<int, 1> latest;
            latest.Push(1); latest.Push(2); Require(latest.Pop() == 2 && latest.Dropped() == 1, "Newest video frame must replace stale frame");
            auto waiter = std::async(std::launch::async, [&] { return latest.Pop(); });
            latest.Close(); Require(!waiter.get(), "Close must release blocked consumer");
            Require(!latest.Push(3), "Closed queue accepted a frame");
            roverreceiver::BoundedQueue<int, 3> audio;
            for (int i = 0; i < 5; ++i) audio.Push(i);
            Require(audio.Dropped() == 2 && audio.Pop() == 2 && audio.Pop() == 3 && audio.Pop() == 4, "Audio queue overflow ordering");
            roverreceiver::AudioBlock block; block.frames = 2; block.channels = 2; block.sampleRate = 48000;
            block.samples[0] = 32767; block.samples[1] = -32768; block.samples[2] = 16384; block.samples[3] = 16384;
            auto mono = roverreceiver::AudioFormatAdapter::Mono48k(block);
            Require(std::abs(mono[0]) < 1e-4 && mono[1] == .5f, "Stereo downmix incorrect");
            block.sampleRate = 16000; MustThrow([&] { roverreceiver::AudioFormatAdapter::Mono48k(block); });
            const std::vector<float> floats{-2, -.5f, .5f, 2};
            auto pcm = roverreceiver::AudioFormatAdapter::Pcm16(floats);
            Require(pcm[0] == -32768 && pcm[1] == -16384 && pcm[2] == 16384 && pcm[3] == 32767, "PCM clipping incorrect");
            TempFile config;
            { std::ofstream out(config.path); out << "denoise=false\n"; }
            MustThrow([&] { roverreceiver::Config::Load(config.path); });
            { std::ofstream out(config.path); out << "denoise=true\n"; }
            roverreceiver::Config::Load(config.path); // Existing processed-only configurations remain valid.
            size_t published = 0;
            {
                roverreceiver::Config missingModel;
                missingModel.playback = false;
                roverreceiver::AudioPipeline pipeline(missingModel, [&](std::span<const int16_t>) { ++published; });
                roverreceiver::AudioBlock input;
                input.frames = 480; input.channels = 1; input.sampleRate = 48000;
                pipeline.Submit(input);
                MustThrow([&] { pipeline.WaitReady(); });
                Require(!pipeline.Error().empty(), "Missing Maxine model must fail audio initialization");
            }
            Require(published == 0, "Unprocessed audio was published after model initialization failed");
            { std::ofstream out(config.path); out << "sender=192.168.68.61\nsignaling_port=8080\ndetector_model=models/test.onnx\n"; }
            auto loaded = roverreceiver::Config::Load(config.path);
            Require(loaded.sender == "192.168.68.61" && loaded.detectorModel == config.path.parent_path() / "models/test.onnx", "Configuration/path resolution failed");
            { std::ofstream out(config.path); out << "maxine_root=sdk\nmaxine_dll=sdk/bin/NVAudioEffects.dll\nmaxine_model=sdk/models/denoiser.trtpkg\n"; }
            loaded = roverreceiver::Config::Load(config.path);
            Require(loaded.maxineRoot == config.path.parent_path() / "sdk" &&
                    loaded.maxineDll == config.path.parent_path() / "sdk/bin/NVAudioEffects.dll" &&
                    loaded.maxineModel == config.path.parent_path() / "sdk/models/denoiser.trtpkg",
                    "Runtime Maxine path resolution failed");
            { std::ofstream out(config.path); out << "signaling_port=70000\n"; }
            MustThrow([&] { roverreceiver::Config::Load(config.path); });
            { std::ofstream out(config.path); out << "broadcast=false\nbroadcast_bind=127.0.0.1\nbroadcast_port=0\nbroadcast_max_clients=2\n"; }
            loaded = roverreceiver::Config::Load(config.path);
            Require(!loaded.broadcast && loaded.broadcastPort == 0 && loaded.broadcastMaxClients == 2 && loaded.broadcastBind == "127.0.0.1", "Broadcast configuration failed");
            for (const auto* text : {"broadcast_port=65536\n", "broadcast_max_clients=0\n", "broadcast_max_clients=17\n", "broadcast_bind=127.0.0.256\n", "broadcast_bind=127.0.0.1.\n", "broadcast_bind=\n"}) {
                { std::ofstream out(config.path); out << text; }
                MustThrow([&] { roverreceiver::Config::Load(config.path); });
            }
            { std::ofstream out(config.path); out << "preview=maybe\n"; }
            MustThrow([&] { roverreceiver::Config::Load(config.path); });
            { std::ofstream out(config.path); out << "unknown_setting=true\n"; }
            MustThrow([&] { roverreceiver::Config::Load(config.path); });
        }
        std::cout << "Tests passed\n"; return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
