#include "effects.h"

#include <numbers>

namespace Puls
{
namespace
{

// The loudness is compared over this many seconds: long enough not to follow single beats.
constexpr double kMemory = 12.0;
constexpr double kSilence = 1.0e-7; // power that says nothing about the music
constexpr double kMostOff = 4.0; // how far from the guess a song may be, as a factor of the power

constexpr double kNightLevel = -14.0; // LUFS; what is louder gets quieter and the other way round
constexpr double kNightStrength = 0.5;
constexpr double kNightSilence = -50.0; // noise is not worth being raised

// The size of a room, for 44.1 kHz.
constexpr std::array kCombs{1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617};
constexpr std::array kAllpasses{556, 441, 341, 225};
constexpr int kSpread = 23;
constexpr float kFeedback = 0.80F;
constexpr float kDamping = 0.35F;
constexpr float kRoomGain = 0.045F;
constexpr double kRoomPower = 0.5; // of the echo at its strongest, compared with the music

std::size_t scaled(int samples)
{
    return static_cast<std::size_t>(samples) * kSampleRate / 44100;
}

float decay(double seconds, int frames)
{
    return static_cast<float>(std::exp(-frames / (seconds * kSampleRate)));
}

} // namespace

// --- room -----------------------------------------------------------------------------------

Reverb::Reverb()
{
    for (std::size_t side = 0; side < 2; ++side) {
        const int spread = side == 0 ? 0 : kSpread;
        for (std::size_t i = 0; i < kCombs.size(); ++i) {
            m_combs[side][i].samples.resize(scaled(kCombs[i] + spread));
        }
        for (std::size_t i = 0; i < kAllpasses.size(); ++i) {
            m_allpasses[side][i].samples.resize(scaled(kAllpasses[i] + spread));
        }
    }
    clear();
}

void Reverb::clear()
{
    m_bass = 0.0F;
    m_open = Glide(0.0F);
    m_open.target = 1.0F;
    for (std::size_t side = 0; side < 2; ++side) {
        for (Line &line : m_combs[side]) {
            std::fill(line.samples.begin(), line.samples.end(), 0.0F);
            line.damped = 0.0F;
        }
        for (Line &line : m_allpasses[side]) {
            std::fill(line.samples.begin(), line.samples.end(), 0.0F);
        }
    }
}

void Reverb::process(float *stereo, int frames, Glide &amount)
{
    const auto step = [](Line &line) {
        if (++line.at == line.samples.size()) {
            line.at = 0;
        }
    };
    for (int i = 0; i < frames; ++i) {
        float *frame = stereo + 2 * i;
        const float middle = 0.5F * (frame[0] + frame[1]);
        m_bass += (middle - m_bass) * 0.02F; // an echo of what is below 150 Hz would only be mud
        // The tiny number keeps the echo from dying in values that processors are slow with.
        const float in = (middle - m_bass) * m_open.next() * kRoomGain + 1.0e-18F;
        const float strength = amount.next();
        for (std::size_t side = 0; side < 2; ++side) {
            float echo = 0.0F;
            for (Line &line : m_combs[side]) {
                float &cell = line.samples[line.at];
                echo += cell;
                line.damped = cell * (1.0F - kDamping) + line.damped * kDamping;
                cell = in + line.damped * kFeedback;
                step(line);
            }
            for (Line &line : m_allpasses[side]) {
                float &cell = line.samples[line.at];
                const float delayed = cell;
                cell = echo + delayed * 0.5F;
                echo = delayed - echo;
                step(line);
            }
            frame[side] += echo * strength;
        }
    }
}

// --- headphones -----------------------------------------------------------------------------

void Crossfeed::process(float *stereo, int frames, Glide &amount)
{
    // Up to 700 Hz the other side is 4.5 dB quieter; above that a head is in the way.
    struct Shape
    {
        float lowGain, lowPole, highGain, highPole, total;
    };
    static const Shape shape = [] {
        constexpr double kCut = 700.0;
        constexpr double kFeed = 4.5;
        const double low = std::pow(10.0, (-kFeed * 5.0 / 6.0 - 3.0) / 20.0);
        const double high = 1.0 - std::pow(10.0, (kFeed / 6.0 - 3.0) / 20.0);
        const double highCut = kCut * std::exp2((20.0 * std::log10(low) - 20.0 * std::log10(high)) / 12.0);
        const auto pole = [](double cut) { return std::exp(-2.0 * std::numbers::pi * cut / kSampleRate); };
        return Shape{static_cast<float>(low), static_cast<float>(pole(kCut)), static_cast<float>(high),
                     static_cast<float>(pole(highCut)), static_cast<float>(1.0 / (1.0 - high + low))};
    }();

    for (int i = 0; i < frames; ++i) {
        float *frame = stereo + 2 * i;
        for (std::size_t side = 0; side < 2; ++side) {
            Channel &channel = m_channels[side];
            const float in = frame[side];
            channel.low = shape.lowGain * (1.0F - shape.lowPole) * in + shape.lowPole * channel.low;
            channel.high = (1.0F - shape.highGain * (1.0F - shape.highPole)) * in - shape.highPole * channel.last
                + shape.highPole * channel.high;
            channel.last = in;
        }
        const float strength = amount.next();
        for (std::size_t side = 0; side < 2; ++side) {
            const float mixed = (m_channels[side].high + m_channels[1 - side].low) * shape.total;
            frame[side] += (mixed - frame[side]) * strength;
        }
    }
}

// --- control thread -------------------------------------------------------------------------

void Effects::set(const Sound &sound)
{
    if (sound == m_sound) {
        return;
    }
    m_sound = sound;
    Order order;
    order.equalizer = Equalizer(sound.bands);
    order.width = static_cast<float>(std::clamp(sound.width, 0.0, 2.0));
    order.room = static_cast<float>(std::clamp(sound.room, 0.0, 1.0));
    order.headphones = sound.headphones ? 1.0F : 0.0F;
    order.night = sound.night;
    const bool plain = order.equalizer.isFlat() && order.width == 1.0F && order.room == 0.0F && !sound.headphones;
    order.neutral = plain && !sound.night;
    if (!plain) {
        // Whoever only switches everything off and on again gets the loudness that has been measured.
        Sound measured = sound;
        measured.night = false;
        if (measured != m_measured) {
            m_measured = measured;
            ++m_kind;
        }
        order.kind = m_kind;
        // Mostly there is ten times as much in the middle as at the sides.
        const double sides = (1.0 + 0.1 * order.width * order.width) / 1.1;
        order.expected = loudnessChange(sound.bands) * sides * (1.0 + kRoomPower * order.room * order.room);
    }
    m_shown.store(static_cast<float>(1.0 / std::sqrt(order.expected)), std::memory_order_relaxed);
    m_orders.put(order);
}

// --- audio thread ---------------------------------------------------------------------------

void Effects::apply(const Order &order)
{
    if (!m_active) {
        m_active = true;
        reset();
    }
    m_neutral = order.neutral;
    if (order.kind != m_kindNow && !order.neutral) {
        m_kindNow = order.kind;
        m_after = m_before * order.expected;
    }
    m_expected = order.expected;
    m_former = m_equalizer;
    m_equalizer = order.equalizer;
    m_equalizer.continueFrom(m_former);
    m_blend.now = 0.0F;
    m_width.target = order.width;
    m_headphones.target = order.headphones;
    m_room.target = order.room;
    if (order.night && !m_nightly) {
        m_momentary = std::pow(10.0, (kNightLevel + 0.691) / 10.0);
    }
    m_nightly = order.night;
}

void Effects::reset()
{
    m_equalizer.reset();
    m_former.reset();
    m_crossfeed.clear();
    m_reverb.clear();
    m_meterBefore = {};
    m_meterAfter = {};
    m_peak = 0.0F;
}

void Effects::process(float *stereo, int frames)
{
    while (frames > 0) {
        if (m_blend.rests(1.0F)) {
            if (const Order *order = m_orders.take()) {
                apply(*order);
            }
        }
        if (!m_active) {
            return;
        }
        const int count = std::min(frames, kChunk);
        processChunk(stereo, count);
        stereo += count * kChannels;
        frames -= count;
    }
}

double Effects::measure(Meter &meter, const float *stereo, int frames)
{
    double energy = 0.0;
    for (int channel = 0; channel < kChannels; ++channel) {
        KWeighting filter = meter[channel];
        for (int i = 0; i < frames; ++i) {
            const double weighted = filter.process(stereo[kChannels * i + channel]);
            energy += weighted * weighted;
        }
        meter[channel] = filter;
    }
    return energy;
}

void Effects::equalize(float *stereo, int frames)
{
    if (m_blend.rests(1.0F)) {
        m_equalizer.process(stereo, frames);
        return;
    }
    std::array<float, kChunk * kChannels> former;
    std::copy_n(stereo, frames * kChannels, former.data());
    m_former.process(former.data(), frames);
    m_equalizer.process(stereo, frames);
    for (int i = 0; i < frames; ++i) {
        const float blend = m_blend.next();
        for (int j = kChannels * i; j < kChannels * (i + 1); ++j) {
            stereo[j] = former[j] + (stereo[j] - former[j]) * blend;
        }
    }
}

void Effects::processChunk(float *stereo, int frames)
{
    const double before = measure(m_meterBefore, stereo, frames);
    equalize(stereo, frames);
    if (!m_width.rests(1.0F)) {
        for (int i = 0; i < frames; ++i) {
            float *frame = stereo + 2 * i;
            const float middle = 0.5F * (frame[0] + frame[1]);
            const float side = 0.5F * (frame[0] - frame[1]) * m_width.next();
            frame[0] = middle + side;
            frame[1] = middle - side;
        }
    }
    if (!m_headphones.rests(0.0F)) {
        m_crossfeed.process(stereo, frames, m_headphones);
    }
    if (!m_room.rests(0.0F)) {
        m_reverb.process(stereo, frames, m_room);
        if (m_room.rests(0.0F)) {
            m_reverb.clear();
        }
    }
    const double after = measure(m_meterAfter, stereo, frames);
    if (!m_neutral && before > kSilence * frames) {
        const double kept = decay(kMemory, frames);
        m_before = m_before * kept + before;
        m_after = m_after * kept + after;
    }
    level(stereo, frames, after / frames);

    m_active = !(m_neutral && m_blend.rests(1.0F) && m_width.rests(1.0F) && m_headphones.rests(0.0F) && m_room.rests(0.0F)
                 && m_correction.rests(1.0F) && m_night.rests(1.0F));
}

// Takes back what has been added to the loudness.
void Effects::level(float *stereo, int frames, double power)
{
    const double change = m_neutral ? 1.0 : std::clamp(m_after / m_before, m_expected / kMostOff, m_expected * kMostOff);
    m_correction.target = static_cast<float>(1.0 / std::sqrt(change));
    m_shown.store(m_correction.target, std::memory_order_relaxed);

    if (m_nightly) {
        power /= change;
        m_momentary = power + (m_momentary - power) * decay(power > m_momentary ? 0.03 : 0.8, frames);
        if (const double loudness = toLufs(m_momentary); loudness > kNightSilence) {
            const double gain = std::clamp(kNightStrength * (kNightLevel - loudness), -10.0, 10.0);
            m_night.target = static_cast<float>(std::pow(10.0, gain / 20.0));
        }
    } else {
        m_night.target = 1.0F;
    }

    m_peak = 0.0F;
    for (int i = 0; i < frames; ++i) {
        const float gain = m_correction.next() * m_night.next();
        for (int j = kChannels * i; j < kChannels * (i + 1); ++j) {
            stereo[j] *= gain;
            m_peak = std::max(m_peak, std::abs(stereo[j]));
        }
    }
}

} // namespace Puls
