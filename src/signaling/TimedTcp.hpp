#pragma once

#include <asio/io_context.hpp>
#include <asio/ip/tcp.hpp>
#include <chrono>
#include <cstddef>

namespace roverreceiver::net {
using asio::ip::tcp;

struct Result {
    asio::error_code error;
    std::size_t bytes = 0;
};

// Each context runs one operation at a time, on the caller's thread.
template<class Socket, class Start>
Result RunFor(asio::io_context& io, Socket& socket,
              std::chrono::steady_clock::duration timeout, Start start) {
    Result result;
    bool finished = false;
    io.restart();
    start([&](asio::error_code error, std::size_t bytes = 0) {
        result = {error, bytes};
        finished = true;
    });
    io.run_for(timeout);
    if (finished) return result;

    asio::error_code ignored;
    socket.cancel(ignored);
    if (ignored) socket.close(ignored);
    io.restart();
    io.run(); // Drain the completion handler before its captures go out of scope.
    if (result.error == asio::error::operation_aborted) result.error = asio::error::timed_out;
    return result;
}
}
