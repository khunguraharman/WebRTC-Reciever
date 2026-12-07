#pragma once
#include <roverreceiver/core/Config.hpp>
#include <string>
namespace roverreceiver {
class RoverOfferClient {
public:
    static std::string Exchange(const Config& config, const std::string& offer);
};
}
