#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace trami
{

/// Compact MIDI message for lock-free transfer from MIDI/UI threads to the audio thread.
struct LiveMidiMessage
{
    std::uint8_t status = 0;  ///< e.g. 0x90 NoteOn, 0x80 NoteOff, 0xB0 CC
    std::uint8_t data1 = 0;
    std::uint8_t data2 = 0;
    int targetTrack = -1;     ///< -1 = route to all armed MIDI tracks; >= 0 = audition specific track
    int sampleOffset = 0;     ///< Intra-block sample offset for jitter-free hardware MIDI delivery
};

/// Lock-free ring buffer (single-consumer audio thread; producers guarded by lightweight atomic spin or single producer).
/// Zero heap allocations after construction.
class MidiInputQueue
{
public:
    static constexpr std::size_t kCapacity = 1024;
    static constexpr std::size_t kMask = kCapacity - 1;

    /// Pushes a live MIDI message. Returns false if the queue is full (never blocks or allocates).
    bool push(const LiveMidiMessage& msg) noexcept
    {
        // Lightweight lock-free spin for rare concurrent UI-audition + hardware-MIDI writes
        while (writeFlag_.test_and_set(std::memory_order_acquire))
        {
        }
        const std::size_t head = head_.load(std::memory_order_relaxed);
        const std::size_t next = (head + 1) & kMask;
        const std::size_t tail = tail_.load(std::memory_order_acquire);
        bool ok = false;
        if (next != tail)
        {
            buffer_[head] = msg;
            head_.store(next, std::memory_order_release);
            ok = true;
        }
        writeFlag_.clear(std::memory_order_release);
        return ok;
    }

    /// Pops the next queued live MIDI message on the audio thread (wait-free).
    bool pop(LiveMidiMessage& out) noexcept
    {
        const std::size_t tail = tail_.load(std::memory_order_relaxed);
        const std::size_t head = head_.load(std::memory_order_acquire);
        if (tail == head)
            return false;
        out = buffer_[tail];
        tail_.store((tail + 1) & kMask, std::memory_order_release);
        return true;
    }

    void clear() noexcept
    {
        tail_.store(head_.load(std::memory_order_acquire), std::memory_order_release);
    }

    bool empty() const noexcept
    {
        return head_.load(std::memory_order_acquire) == tail_.load(std::memory_order_acquire);
    }

private:
    std::array<LiveMidiMessage, kCapacity> buffer_{};
    std::atomic<std::size_t> head_{0};
    std::atomic<std::size_t> tail_{0};
    std::atomic_flag writeFlag_ = ATOMIC_FLAG_INIT;
};

} // namespace trami
