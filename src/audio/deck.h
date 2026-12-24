#pragma once

#include "framering.h"

#include <cstdint>

namespace Puls
{

// Longest supported crossfade. A deck buffers more than this, so the decoder always
// reaches the end of a file before the fade has to start and the mixer knows the exact
// number of remaining frames instead of trusting the duration in the file header.
inline constexpr int kMaxCrossfadeSeconds = 12;
inline constexpr std::size_t kDeckFrames = 20 * kSampleRate;
inline constexpr std::size_t kDeckRefillBelow = 15 * kSampleRate;
inline constexpr std::size_t kDeckReadyFrames = 4096;

// Decoded audio of one playback of one track. The decode thread fills it, the audio thread
// empties it. A seek is simply a new deck belonging to the same playback.
struct Deck
{
    Deck(std::uint64_t serialNumber, std::uint64_t playbackId)
        : serial(serialNumber)
        , playback(playbackId)
        , ring(kDeckFrames)
    {
    }

    // Whether it is known how the track begins, or that it cannot.
    bool isReady() const
    {
        return finished.load(std::memory_order_acquire) || ring.readable() >= kDeckReadyFrames;
    }

    const std::uint64_t serial;
    const std::uint64_t playback;
    FrameRing ring;
    std::atomic<std::int64_t> startFrame{0}; // position in the track of the first buffered frame
    std::atomic<std::int64_t> consumed{0}; // frames already played
    std::atomic<float> gain{1.0F}; // loudness correction
    std::atomic<bool> finished{false}; // everything has been written into the ring
    std::atomic<bool> failed{false}; // there is nothing to play; set before `finished`
};

} // namespace Puls
