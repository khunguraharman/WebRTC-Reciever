#include <roverreceiver/vision/FaceRecognizer.hpp>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/dnn.hpp>
#include <opencv2/core/cuda.hpp>
#include <algorithm>
#include <iostream>
#include <stdexcept>
namespace roverreceiver {
namespace {
void RequireCudaModel(const std::filesystem::path& model) {
    auto net = cv::dnn::readNet(model.string());
    for (const auto& name : net.getLayerNames()) {
        const auto layer = net.getLayer(net.getLayerId(name));
        if (!layer->supportBackend(cv::dnn::DNN_BACKEND_CUDA))
            throw std::runtime_error("Vision model requires CPU fallback: " + model.string() +
                                     ", layer " + name + " (" + layer->type + ")");
    }
}
}
FaceRecognizer::FaceRecognizer(const Config& c) : threshold_(c.recognitionThreshold) {
    if (!std::filesystem::is_regular_file(c.detectorModel) || !std::filesystem::is_regular_file(c.recognizerModel))
        throw std::runtime_error("Face models missing. Configure with CMake to download them, or set detector_model and recognizer_model.");
    if (cv::cuda::getCudaEnabledDeviceCount() <= 0)
        throw std::runtime_error("Vision requires a CUDA-capable NVIDIA GPU and working NVIDIA driver.");
    cv::cuda::setDevice(0);
    const cv::cuda::DeviceInfo device(0);
    if (!device.isCompatible())
        throw std::runtime_error("Vision GPU is incompatible with this OpenCV build. Rebuild with its CMAKE_CUDA_ARCHITECTURES.");
    const auto targets = cv::dnn::getAvailableTargets(cv::dnn::DNN_BACKEND_CUDA);
    if (std::find(targets.begin(), targets.end(), cv::dnn::DNN_TARGET_CUDA) == targets.end())
        throw std::runtime_error("OpenCV CUDA DNN backend is unavailable. Check CUDA/cuDNN installation and rebuild.");
    RequireCudaModel(c.detectorModel);
    RequireCudaModel(c.recognizerModel);
    detector_ = cv::FaceDetectorYN::create(c.detectorModel.string(), "", {320, 320}, 0.9f, 0.3f, 5000,
                                          cv::dnn::DNN_BACKEND_CUDA, cv::dnn::DNN_TARGET_CUDA);
    recognizer_ = cv::FaceRecognizerSF::create(c.recognizerModel.string(), "", cv::dnn::DNN_BACKEND_CUDA, cv::dnn::DNN_TARGET_CUDA);
    // Exercise both networks even with an empty gallery; loading an ONNX file alone
    // does not create CUDA/cuDNN execution resources.
    Detect(cv::Mat::zeros(320, 320, CV_8UC3));
    cv::Mat embedding;
    recognizer_->feature(cv::Mat::zeros(112, 112, CV_8UC3), embedding);
    if (embedding.empty()) throw std::runtime_error("CUDA SFace warm-up returned no embedding.");
    std::cout << "Vision CUDA GPU 0: " << device.name() << " (compute " << device.majorVersion()
              << '.' << device.minorVersion() << "); YuNet and SFace CUDA FP32 warm-up passed.\n";
    if (std::filesystem::exists(c.gallery)) {
        for (const auto& person : std::filesystem::directory_iterator(c.gallery)) {
            if (!person.is_directory()) continue;
            for (const auto& file : std::filesystem::directory_iterator(person.path())) {
                if (!file.is_regular_file()) continue;
                auto ext = file.path().extension().string();
                if (ext != ".jpg" && ext != ".jpeg" && ext != ".png" && ext != ".bmp") continue;
                auto image = cv::imread(file.path().string());
                if (image.empty()) { std::cerr << "Cannot read enrollment image: " << file.path() << '\n'; continue; }
                auto faces = Detect(image);
                if (faces.rows != 1) { std::cerr << "Enrollment requires exactly one face: " << file.path() << '\n'; continue; }
                gallery_.push_back({person.path().filename().string(), Embed(image, faces.row(0))});
            }
        }
    }
    std::cout << "Loaded " << gallery_.size() << " enrolled face embeddings. Unmatched faces are Unknown.\n";
}
cv::Mat FaceRecognizer::Detect(const cv::Mat& image) {
    detector_->setInputSize(image.size()); cv::Mat faces; detector_->detect(image, faces); return faces;
}
cv::Mat FaceRecognizer::Embed(const cv::Mat& image, const cv::Mat& face) {
    cv::Mat aligned, embedding;
    recognizer_->alignCrop(image, face, aligned);
    recognizer_->feature(aligned, embedding);
    return embedding.clone();
}
std::vector<RecognizedFace> FaceRecognizer::Recognize(const cv::Mat& image) {
    const auto faces = Detect(image);
    std::vector<RecognizedFace> results;
    for (int i = 0; i < faces.rows; ++i) {
        const auto* f = faces.ptr<float>(i);
        RecognizedFace face{{static_cast<int>(f[0]), static_cast<int>(f[1]), static_cast<int>(f[2]), static_cast<int>(f[3])}, "Unknown", -1};
        if (!gallery_.empty()) {
            auto embedding = Embed(image, faces.row(i));
            for (const auto& identity : gallery_) {
                const auto similarity = recognizer_->match(embedding, identity.embedding, cv::FaceRecognizerSF::FR_COSINE);
                if (similarity > face.similarity) { face.similarity = similarity; face.identity = identity.name; }
            }
            if (face.similarity < threshold_) face.identity = "Unknown";
        }
        results.push_back(std::move(face));
    }
    return results;
}
}
