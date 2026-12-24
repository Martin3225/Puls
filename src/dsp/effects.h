#pragma once

#include "audio/framering.h"
#include "equalizer.h"
#include "kweighting.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <vector>

namespace Puls
{

// How the listener wants the music changed. The way it is made by default changes nothing.
struct Sound
{
    Bands bands;
    double width = 1.0; // of the stereo: 0 none, 1 as recorded, 2 twice as wide
    double room = 0.0; // echo of a room, 0 to 1
    bool headphones = false; // each ear hears a little of the other side, as from loudspeakers
    bool night = false; // quiet passages louder, loud ones quieter

    bool operator==(const Sound &) const = default;
};

// A number that glides to where it should be, because a jump would click.
struct Glide
{
    float now = 0.0F;
    float target = 0.0F;

    explicit Glide(float value)
        : now(value)
        , target(value)
    {
    }
    float next()
    {
        now += (target - now) * 0.003F;
        if (std::abs(target - now) < 1.0e-3F) {
            now = target;
        }
        return now;
    }
    bool rests(float value) const { return now == value && target == value; }
};

// The echo of a room after Freeverb by Jezar at Dreampoint, which he gave to everybody.
class Reverb
{
public:
    Reverb();
    void process(float *stereo, int frames, Glide &amount);
    void clear();

private:
    struct Line
    {
        std::vector<float> samples;
        std::size_t at = 0;
        float damped = 0.0F;
    };

    std::array<std::array<Line, 8>, 2> m_combs;
    std::array<std::array<Line, 4>, 2> m_allpasses;
    float m_bass = 0.0F;
    Glide m_open{0.0F}; // lets the music in gently, or the echo would begin with a click
};

// Lets each ear hear the low tones of the other side, the way of Boris Mikhaylov's bs2b.
class Crossfeed
{
public:
    void process(float *stereo, int frames, Glide &amount);
    void clear() { m_channels = {}; }

private:
    struct Channel
    {
        float low = 0.0F;
        float high = 0.0F;
        float last = 0.0F;
    };

    std::array<Channel, 2> m_channels{};
};

// Equalizer and effects, all in one place because they share one duty: the music stays as loud as
// it was. The loudness is measured the way the ear hears it (BS.1770), before the changes and after
// them, and the difference is taken back. Nothing is done at all, not even a copy, unless wanted.
class Effects
{
public:
    // --- control thread ---
    void set(const Sound &sound);
    // The correction of the loudness, as a factor of the samples.
    float correction() const { return m_shown.load(std::memory_order_relaxed); }

    // --- audio thread ---
    void process(float *stereo, int frames);
    // Forgets what has sounded so far.
    void reset();
    bool isActive() const { return m_active; }
    // Whether there still is an echo although the music is over.
    bool isRinging() const { return m_active && m_room.now > 0.0F && m_peak > 1.0e-4F; }

private:
    struct Order
    {
        Equalizer equalizer;
        float width = 1.0F;
        float room = 0.0F;
        float headphones = 0.0F;
        bool night = false;
        bool neutral = true;
        unsigned kind = 0; // orders of the same kind change the loudness alike, 0 not at all
        double expected = 1.0; // by how much, as a guess
    };
    using Meter = std::array<KWeighting, kChannels>;

    static constexpr int kChunk = 256;

    void apply(const Order &order);
    void processChunk(float *stereo, int frames);
    void equalize(float *stereo, int frames);
    void level(float *stereo, int frames, double power);
    static double measure(Meter &meter, const float *stereo, int frames);

    Mailbox<Order> m_orders;
    std::atomic<float> m_shown{1.0F};
    // Control thread.
    Sound m_sound;
    Sound m_measured; // the last one whose loudness had to be measured
    unsigned m_kind = 0;

    // Audio thread.
    bool m_active = false;
    bool m_neutral = true;
    bool m_nightly = false;
    unsigned m_kindNow = 0;
    double m_expected = 1.0;
    Equalizer m_equalizer;
    Equalizer m_former; // the one that fades away
    Glide m_blend{1.0F}; // from the former equalizer to the new one
    Glide m_width{1.0F};
    Glide m_headphones{0.0F};
    Glide m_room{0.0F};
    Glide m_correction{1.0F};
    Glide m_night{1.0F};
    Crossfeed m_crossfeed;
    Reverb m_reverb;
    Meter m_meterBefore;
    Meter m_meterAfter;
    // Energy of the last seconds. It begins as if two seconds of music had already played at the
    // usual level, so that the guess counts and not the first few notes.
    double m_before = 2.0 * 0.047 * kSampleRate;
    double m_after = m_before;
    double m_momentary = 0.0; // power right now, for the night
    float m_peak = 0.0F;
};

} // namespace Puls
