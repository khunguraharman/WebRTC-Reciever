#pragma once
#include <roverreceiver/core/Config.hpp>
#include <opencv2/core.hpp>
#include <opencv2/objdetect.hpp>
#include <string>
#include <vector>
namespace roverreceiver {
struct RecognizedFace { cv::Rect box; std::string identity; double similarity = 0; };
class FaceRecognizer {
public:
    explicit FaceRecognizer(const Config& config);
    std::vector<RecognizedFace> Recognize(const cv::Mat& image);
    size_t GallerySize() const { return gallery_.size(); }
private:
    struct Identity { std::string name; cv::Mat embedding; };
    cv::Mat Detect(const cv::Mat& image);
    cv::Mat Embed(const cv::Mat& image, const cv::Mat& face);
    cv::Ptr<cv::FaceDetectorYN> detector_;
    cv::Ptr<cv::FaceRecognizerSF> recognizer_;
    std::vector<Identity> gallery_;
    float threshold_;
};
}
