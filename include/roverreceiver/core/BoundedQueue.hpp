#pragma once
#include <array>
#include <condition_variable>
#include <cstddef>
#include <mutex>
#include <optional>
#include <utility>

namespace roverreceiver {
// Fixed storage. Producers discard the oldest queued item on overflow.
template<class T, std::size_t Capacity> class BoundedQueue {
    static_assert(Capacity > 0);
public:
    bool Push(T item) {
        std::lock_guard lock(mutex_);
        if (closed_) return false;
        if (size_ == Capacity) { slots_[head_].reset(); head_ = (head_ + 1) % Capacity; --size_; ++dropped_; }
        slots_[(head_ + size_) % Capacity].emplace(std::move(item));
        ++size_;
        ready_.notify_one();
        return true;
    }
    std::optional<T> Pop() {
        std::unique_lock lock(mutex_);
        ready_.wait(lock, [&] { return closed_ || size_; });
        if (closed_) return std::nullopt;
        auto result = std::move(slots_[head_]);
        slots_[head_].reset(); head_ = (head_ + 1) % Capacity; --size_;
        return result;
    }
    void Close() { std::lock_guard lock(mutex_); closed_ = true; ready_.notify_all(); }
    std::size_t Dropped() const { std::lock_guard lock(mutex_); return dropped_; }
private:
    mutable std::mutex mutex_;
    std::condition_variable ready_;
    std::array<std::optional<T>, Capacity> slots_;
    std::size_t head_ = 0, size_ = 0, dropped_ = 0;
    bool closed_ = false;
};
}
