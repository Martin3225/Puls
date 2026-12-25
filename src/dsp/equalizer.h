#pragma once

#include <array>
#include <vector>

namespace Puls
{

// One slider of the equalizer: a bell around a frequency.
struct Band
{
    double frequency = 1000.0;
    double gain = 0.0; // decibels
    double q = 1.41; // about one octave wide

    bool operator==(const Band &) const = default;
};
using Bands = std::vector<Band>;

inline constexpr std::size_t kMaxBands = 16;
inline constexpr double kMaxBandGain = 12.0;

// Coefficients of one bell.
struct Bell
{
    double b0 = 1.0;
    double b1 = 0.0;
    double b2 = 0.0;
    double a1 = 0.0;
    double a2 = 0.0;

    explicit Bell(const Band &band);
    Bell() = default;
    double powerAt(double frequency) const;
};

// How many decibels the bands together add at a frequency.
double gainAt(const Bands &bands, double frequency);

// By how many decibels the music has to be turned down so that the bands raise nothing above what it
// was: the highest point of their curve, but with a minus. Never more than zero.
double preampFor(const Bands &bands);

// How many times the bands change the loudness (as K-weighted power) of ordinary music. Only a
// guess: every song is different.
double loudnessChange(const Bands &bands);

// The bands at work on stereo sound.
class Equalizer
{
public:
    Equalizer() = default;
    explicit Equalizer(const Bands &bands);

    bool isFlat() const { return m_count == 0; }
    // Goes on where another one with the same frequencies is, so that moving a slider makes no noise.
    void continueFrom(const Equalizer &other);
    void process(float *stereo, int frames);
    void reset();

private:
    struct State
    {
        double z1 = 0.0;
        double z2 = 0.0;
    };

    std::size_t m_count = 0;
    std::array<double, kMaxBands> m_frequencies{};
    std::array<Bell, kMaxBands> m_bells{};
    std::array<std::array<State, 2>, kMaxBands> m_states{};
};

} // namespace Puls
