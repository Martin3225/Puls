#include "soundprofiles.h"

#include <QCoreApplication>

#include <array>

namespace Puls
{
namespace
{

using Gains = std::array<double, 10>;

struct Text
{
    Q_DECLARE_TR_FUNCTIONS(SoundProfiles)
};

// Ten sliders an octave apart.
Bands octaves(const Gains &gains)
{
    constexpr std::array kFrequencies{31.0, 62.0, 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0, 16000.0};
    Bands bands;
    for (std::size_t i = 0; i < gains.size(); ++i) {
        bands.push_back({kFrequencies[i], gains[i], 1.41});
    }
    return bands;
}

// The sliders of the user's profiles in Peace. What stood there outside of 21 Hz to 16 kHz was zero
// and nobody would hear it. PreAmp is left out: it follows from the sliders, see preampFor.
Bands peace(const std::array<double, 11> &gains)
{
    constexpr std::array kFrequencies{21.0, 42.0, 83.0, 166.0, 333.0, 577.0, 1000.0, 2000.0, 4000.0, 8000.0, 16000.0};
    Bands bands;
    for (std::size_t i = 0; i < gains.size(); ++i) {
        bands.push_back({kFrequencies[i], gains[i], kFrequencies[i] == 577.0 ? 1.64 : 1.41});
    }
    return bands;
}

} // namespace

const QList<SoundProfile> &builtInProfiles()
{
    static const QList<SoundProfile> profiles{
        {"flat", Text::tr("Flat"), octaves({})},
        {"peace-vocal-boost", Text::tr("Vocal Boost (Peace)"), peace({0, 0, 0, 0, 2, 4, 0, 0, 4.5, 4.5, 2})},
        {"peace-150-vocals", Text::tr("150 Hz Vocals (Peace)"), peace({0, 1, 5, 9, 0, 0, 0, 0, 4, 5, 1.5})},
        {"peace-bass", Text::tr("BASS+ (Peace)"),
         {{60, 8.96, 0.51}, {151, 5.63, 1.46}, {326, 1.54, 2.38}, {453, -0.51, 0.62}, {2101, 0, 3.18}, {3272, 0, 2.98},
          {4153, 0.51, 0.95}, {5242, 3.33, 0.83}, {5639, 1.54, 3.8}}},
        {"soft-bass", Text::tr("Soft bass"), octaves({3, 4, 2.5, 0.5, 0, 0, 0, 0, 0, 0})},
        {"deep-bass", Text::tr("Deep bass"), octaves({7, 6, 1.5, -1.5, -1, 0, 0, 0, 0.5, 1})},
        {"lively", Text::tr("Lively"), octaves({3.5, 4, 2, 0, -1.5, -1.5, 0, 2, 3.5, 4})},
        {"voice", Text::tr("Clear voice"), octaves({-6, -4, -2, -1, 0, 1.5, 3.5, 3, 1, 0})},
        {"bright", Text::tr("Bright treble"), octaves({0, 0, 0, 0, 0, 0, 1, 2.5, 4, 5})},
        {"warm", Text::tr("Warm"), octaves({0.5, 1.5, 2.5, 2, 0.5, 0, -1, -1.5, -2, -2.5})},
        {"electronic", Text::tr("Electronic"), octaves({5, 4.5, 1.5, -1, -1.5, 0, 1, 1.5, 3, 3.5})},
        {"rock", Text::tr("Rock"), octaves({2.5, 3, 2, 0, -1, -0.5, 1.5, 3, 3, 2.5})},
        {"acoustic", Text::tr("Acoustic"), octaves({0, 1, 2, 1, 0, 1, 1.5, 2, 2, 1.5})},
        // Quiet music seems to lack bass and treble, because the ear hears them worse then.
        {"quiet", Text::tr("Quiet listening"), octaves({7, 5, 2.5, 0.5, 0, 0, 0, 1, 3, 4})},
        // What a small membrane cannot play only strains it; the tones above it suggest the bass instead.
        {"small-speakers", Text::tr("Small speakers"), octaves({-9, -4, 4, 3, 0, 0, 1, 2, 2, 1})},
    };
    return profiles;
}

} // namespace Puls
