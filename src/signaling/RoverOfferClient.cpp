#include <roverreceiver/signaling/RoverOfferClient.hpp>
#include <windows.h>
#include <winhttp.h>
#include <memory>
#include <stdexcept>

namespace roverreceiver {
namespace {
struct Close { void operator()(void* h) const { if (h) WinHttpCloseHandle(h); } };
using Handle = std::unique_ptr<void, Close>;
void Check(BOOL ok, const char* action) {
    if (!ok) throw std::runtime_error(std::string(action) + ": Windows error " + std::to_string(GetLastError()));
}
}
std::string RoverOfferClient::Exchange(const Config& c, const std::string& offer) {
    if (offer.empty() || offer.size() > 32768) throw std::runtime_error("SDP offer is empty or exceeds RoverVision's 32-KiB limit");
    Handle session(WinHttpOpen(L"RoverReceiver/0.1", WINHTTP_ACCESS_TYPE_NO_PROXY, nullptr, nullptr, 0));
    Check(session != nullptr, "WinHttpOpen");
    Check(WinHttpSetTimeouts(session.get(), c.timeoutSeconds * 1000, c.timeoutSeconds * 1000,
                            c.timeoutSeconds * 1000, c.timeoutSeconds * 1000), "Set HTTP timeouts");
    const std::wstring host(c.sender.begin(), c.sender.end());
    Handle connection(WinHttpConnect(session.get(), host.c_str(), c.signalingPort, 0));
    Check(connection != nullptr, "WinHttpConnect");
    Handle request(WinHttpOpenRequest(connection.get(), L"POST", L"/offer", nullptr, nullptr, nullptr, 0));
    Check(request != nullptr, "WinHttpOpenRequest");
    DWORD redirect = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    Check(WinHttpSetOption(request.get(), WINHTTP_OPTION_REDIRECT_POLICY, &redirect, sizeof(redirect)), "Disable redirects");
    Check(WinHttpSendRequest(request.get(), L"Content-Type: application/sdp\r\n", static_cast<DWORD>(-1),
          const_cast<char*>(offer.data()), static_cast<DWORD>(offer.size()), static_cast<DWORD>(offer.size()), 0), "POST /offer");
    Check(WinHttpReceiveResponse(request.get(), nullptr), "Receive SDP answer");
    DWORD status = 0, bytes = sizeof(status);
    Check(WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            nullptr, &status, &bytes, nullptr), "Read HTTP status");
    std::string answer;
    char buffer[4096];
    do {
        Check(WinHttpReadData(request.get(), buffer, sizeof(buffer), &bytes), "Read SDP answer");
        if (answer.size() + bytes > 65536) throw std::runtime_error("SDP response exceeds 64 KiB");
        answer.append(buffer, bytes);
    } while (bytes);
    if (status != 200) throw std::runtime_error("RoverVision HTTP " + std::to_string(status) + ": " + answer);
    if (!answer.starts_with("v=0")) throw std::runtime_error("RoverVision returned an invalid SDP answer");
    return answer;
}
}
