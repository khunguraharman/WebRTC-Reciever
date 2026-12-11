#include <roverreceiver/signaling/RoverOfferClient.hpp>
#include <curl/curl.h>
#include <exception>
#include <memory>
#include <stdexcept>
#include <utility>

namespace roverreceiver {
namespace {
void Check(CURLcode code) {
    if (code != CURLE_OK)
        throw std::runtime_error(std::string("RoverVision HTTP request failed: ") + curl_easy_strerror(code));
}

struct CurlRuntime {
    CurlRuntime() { Check(curl_global_init(CURL_GLOBAL_DEFAULT)); }
    ~CurlRuntime() { curl_global_cleanup(); }
};

struct Response {
    std::string body;
    bool tooLarge = false;
    std::exception_ptr error;
};

size_t WriteResponse(char* data, size_t size, size_t count, void* context) noexcept {
    auto& response = *static_cast<Response*>(context);
    const auto bytes = size * count;
    if (bytes > 65536 - response.body.size()) {
        response.tooLarge = true;
        return 0;
    }
    try {
        response.body.append(data, bytes);
        return bytes;
    } catch (...) {
        response.error = std::current_exception();
        return 0;
    }
}
}

std::string RoverOfferClient::Exchange(const Config& c, const std::string& offer) {
    if (offer.empty() || offer.size() > 32768)
        throw std::runtime_error("SDP offer is empty or exceeds RoverVision's 32-KiB limit");

    static const CurlRuntime runtime;
    std::unique_ptr<CURLU, decltype(&curl_url_cleanup)> url(curl_url(), curl_url_cleanup);
    const auto port = std::to_string(c.signalingPort);
    if (!url || curl_url_set(url.get(), CURLUPART_SCHEME, "http", 0) ||
        curl_url_set(url.get(), CURLUPART_HOST, c.sender.c_str(), 0) ||
        curl_url_set(url.get(), CURLUPART_PORT, port.c_str(), 0) ||
        curl_url_set(url.get(), CURLUPART_PATH, "/offer", 0))
        throw std::runtime_error("Cannot construct RoverVision offer URL");

    std::unique_ptr<curl_slist, decltype(&curl_slist_free_all)> headers(
        curl_slist_append(nullptr, "Content-Type: application/sdp"), curl_slist_free_all);
    Response response;
    std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> request(curl_easy_init(), curl_easy_cleanup);
    if (!request || !headers) throw std::runtime_error("Cannot initialize RoverVision HTTP request");
    Check(curl_easy_setopt(request.get(), CURLOPT_CURLU, url.get()));
    Check(curl_easy_setopt(request.get(), CURLOPT_HTTP_VERSION, CURL_HTTP_VERSION_1_1));
    Check(curl_easy_setopt(request.get(), CURLOPT_PROXY, ""));
    Check(curl_easy_setopt(request.get(), CURLOPT_FOLLOWLOCATION, 0L));
    Check(curl_easy_setopt(request.get(), CURLOPT_NOSIGNAL, 1L));
    Check(curl_easy_setopt(request.get(), CURLOPT_TIMEOUT, static_cast<long>(c.timeoutSeconds)));
    Check(curl_easy_setopt(request.get(), CURLOPT_USERAGENT, "RoverReceiver/0.1"));
    Check(curl_easy_setopt(request.get(), CURLOPT_HTTPHEADER, headers.get()));
    Check(curl_easy_setopt(request.get(), CURLOPT_POSTFIELDS, offer.c_str()));
    Check(curl_easy_setopt(request.get(), CURLOPT_POSTFIELDSIZE, static_cast<long>(offer.size())));
    Check(curl_easy_setopt(request.get(), CURLOPT_WRITEFUNCTION, WriteResponse));
    Check(curl_easy_setopt(request.get(), CURLOPT_WRITEDATA, &response));
    const auto result = curl_easy_perform(request.get());
    if (response.tooLarge) throw std::runtime_error("SDP response exceeds 64 KiB");
    if (response.error) std::rethrow_exception(response.error);
    Check(result);

    long status = 0;
    Check(curl_easy_getinfo(request.get(), CURLINFO_RESPONSE_CODE, &status));
    if (status != 200)
        throw std::runtime_error("RoverVision HTTP " + std::to_string(status) + ": " + response.body);
    if (!response.body.starts_with("v=0"))
        throw std::runtime_error("RoverVision returned an invalid SDP answer");
    return std::move(response.body);
}
}
