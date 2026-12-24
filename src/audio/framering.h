#pragma once

#include <algorithm>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstring>
#include <memory>

namespace Puls
{

inline constexpr int kSampleRate = 48000;
inline constexpr int kChannels = 2;

// Lock-free ring of stereo frames: one writer (decode thread), one reader (audio thread).
class FrameRing
{
public:
    explicit FrameRing(std::size_t minimumFrames)
        : m_capacity(std::bit_ceil(minimumFrames))
        , m_data(std::make_unique_for_overwrite<float[]>(m_capacity * kChannels))
    {
    }

    std::size_t capacity() const { return m_capacity; }

    // The read index is loaded first, so the result never underflows, whoever asks.
    std::size_t readable() const
    {
        const std::size_t read = m_read.load(std::memory_order_acquire);
        return m_written.load(std::memory_order_acquire) - read;
    }

    std::size_t writable() const { return m_capacity - std::min(m_capacity, readable()); }

    std::size_t write(const float *frames, std::size_t count)
    {
        count = std::min(count, writable());
        const std::size_t written = m_written.load(std::memory_order_relaxed);
        const std::size_t offset = written & (m_capacity - 1);
        const std::size_t first = std::min(count, m_capacity - offset);
        std::memcpy(&m_data[offset * kChannels], frames, first * kChannels * sizeof(float));
        std::memcpy(&m_data[0], frames + first * kChannels, (count - first) * kChannels * sizeof(float));
        m_written.store(written + count, std::memory_order_release);
        return count;
    }

    // Contiguous run of frames at the read position, at most `wanted` long.
    const float *peek(std::size_t wanted, std::size_t &available) const
    {
        const std::size_t offset = m_read.load(std::memory_order_relaxed) & (m_capacity - 1);
        available = std::min({wanted, readable(), m_capacity - offset});
        return &m_data[offset * kChannels];
    }

    void consume(std::size_t count)
    {
        m_read.store(m_read.load(std::memory_order_relaxed) + count, std::memory_order_release);
    }

private:
    const std::size_t m_capacity;
    std::unique_ptr<float[]> m_data;
    alignas(64) std::atomic<std::size_t> m_written{0};
    alignas(64) std::atomic<std::size_t> m_read{0};
};

// Lock-free queue of small messages, one writer and one reader.
template<typename T, std::size_t Capacity>
class MessageQueue
{
    static_assert(std::has_single_bit(Capacity));

public:
    bool push(const T &message)
    {
        const std::size_t written = m_written.load(std::memory_order_relaxed);
        if (written - m_read.load(std::memory_order_acquire) == Capacity) {
            return false;
        }
        m_items[written & (Capacity - 1)] = message;
        m_written.store(written + 1, std::memory_order_release);
        return true;
    }

    bool pop(T &message)
    {
        const std::size_t read = m_read.load(std::memory_order_relaxed);
        if (read == m_written.load(std::memory_order_acquire)) {
            return false;
        }
        message = m_items[read & (Capacity - 1)];
        m_read.store(read + 1, std::memory_order_release);
        return true;
    }

private:
    T m_items[Capacity]{};
    alignas(64) std::atomic<std::size_t> m_written{0};
    alignas(64) std::atomic<std::size_t> m_read{0};
};

// Hands the newest value from one thread to another. Neither ever waits, and what nobody has
// collected in time is simply replaced.
template<typename T>
class Mailbox
{
public:
    void put(const T &value)
    {
        m_slots[m_back] = value;
        m_back = m_middle.exchange(m_back | kFresh, std::memory_order_acq_rel) & ~kFresh;
    }

    // The newest value, valid until the next call, or nothing when it has been collected before.
    const T *take()
    {
        if ((m_middle.load(std::memory_order_relaxed) & kFresh) == 0) {
            return nullptr;
        }
        m_front = m_middle.exchange(m_front, std::memory_order_acq_rel) & ~kFresh;
        return &m_slots[m_front];
    }

private:
    static constexpr unsigned kFresh = 4;

    T m_slots[3]{};
    unsigned m_back = 0;
    std::atomic<unsigned> m_middle{1};
    unsigned m_front = 2;
};

} // namespace Puls
