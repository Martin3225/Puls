#pragma once

#include "audio/engine.h"

#include <cmath>
#include <map>
#include <random>

// Tracks made of recognisable samples: left = track number / 100, right = frame index / 2^22.
// Whatever comes out of the engine can be traced back to a track and a position.
inline constexpr float kTrackScale = 0.01F;
inline constexpr float kFrameScale = 1.0F / 4194304.0F;

class FakeSource final : public Puls::AudioSource
{
public:
    FakeSource(int track, std::int64_t frames, std::int64_t start)
        : m_track(track)
        , m_frames(frames)
        , m_position(start)
    {
    }

    int read(float *out, int frames) override
    {
        const int count = static_cast<int>(std::clamp<std::int64_t>(m_frames - m_position, 0, frames));
        for (int i = 0; i < count; ++i) {
            out[2 * i] = static_cast<float>(m_track) * kTrackScale;
            out[2 * i + 1] = static_cast<float>(m_position + i) * kFrameScale;
        }
        m_position += count;
        return count;
    }

private:
    int m_track;
    std::int64_t m_frames;
    std::int64_t m_position;
};

// The "path" is the track number; its length comes from the table.
struct FakeLibrary
{
    std::map<int, std::int64_t> frames;
    Puls::SourceFactory factory()
    {
        return [this](const std::string &path, double start, std::string &error) -> std::unique_ptr<Puls::AudioSource> {
            const auto found = frames.find(std::stoi(path));
            if (found == frames.end()) {
                error = "missing";
                return nullptr;
            }
            return std::make_unique<FakeSource>(found->first, found->second, std::llround(start * Puls::kSampleRate));
        };
    }
};

// Nothing calls render() except the test itself.
class ManualOutput final : public Puls::Output
{
public:
    explicit ManualOutput(bool &active)
        : m_active(active)
    {
    }
    bool setActive(bool active) override
    {
        m_active = active;
        return true;
    }

private:
    bool &m_active;
};

inline int trackOf(float left)
{
    return static_cast<int>(std::lround(left / kTrackScale));
}
