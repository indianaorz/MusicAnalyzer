#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace musicgraph::engine {

enum class RealtimeEventType {
    MidiShortMessage,
    MonitorNote,
    TransportTick
};

struct RealtimeEvent {
    RealtimeEventType type = RealtimeEventType::MidiShortMessage;
    std::uint32_t packedMidiMessage = 0;
    std::uint32_t routeId = 0;
    int pitch = 60;
    int velocity = 0;
    double timestampBeats = 0.0;
    double durationBeats = 0.0;
};

template <std::size_t Capacity>
class BoundedRealtimeQueue {
public:
    static_assert(Capacity > 0, "bounded realtime queue capacity must be positive");

    [[nodiscard]] constexpr std::size_t capacity() const noexcept {
        return Capacity;
    }

    [[nodiscard]] std::size_t size() const noexcept {
        return size_.load(std::memory_order_acquire);
    }

    [[nodiscard]] bool empty() const noexcept {
        return size() == 0;
    }

    [[nodiscard]] bool full() const noexcept {
        return size() == Capacity;
    }

    [[nodiscard]] std::size_t droppedCount() const noexcept {
        return droppedCount_.load(std::memory_order_acquire);
    }

    bool tryPush(const RealtimeEvent& event) noexcept {
        if (full()) {
            droppedCount_.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
        const auto writeIndex = writeIndex_.load(std::memory_order_relaxed);
        buffer_[writeIndex] = event;
        writeIndex_.store((writeIndex + 1) % Capacity, std::memory_order_release);
        size_.fetch_add(1, std::memory_order_release);
        return true;
    }

    bool tryPop(RealtimeEvent& event) noexcept {
        if (empty()) {
            return false;
        }
        const auto readIndex = readIndex_.load(std::memory_order_relaxed);
        event = buffer_[readIndex];
        readIndex_.store((readIndex + 1) % Capacity, std::memory_order_release);
        size_.fetch_sub(1, std::memory_order_release);
        return true;
    }

    void clear() noexcept {
        readIndex_.store(0, std::memory_order_relaxed);
        writeIndex_.store(0, std::memory_order_relaxed);
        size_.store(0, std::memory_order_release);
    }

private:
    std::array<RealtimeEvent, Capacity> buffer_{};
    std::atomic<std::size_t> readIndex_{0};
    std::atomic<std::size_t> writeIndex_{0};
    std::atomic<std::size_t> size_{0};
    std::atomic<std::size_t> droppedCount_{0};
};

} // namespace musicgraph::engine
