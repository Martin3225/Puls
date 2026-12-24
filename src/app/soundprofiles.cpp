#include "soundprofiles.h"

#include <QCoreApplication>

#include <array>

namespace Puls
{
namespace
{

using Gains = std::array<double, 10>;

QString tr(const char *text)
{
    return QCoreApplication::translate("Puls::SoundProfiles", text);
}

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
// and nobody would hear it. PreAmp is left out: the loudness is looked after by Effects.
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
        {"flat", tr("Rovný"), octaves({})},
        {"peace-vocal-boost", tr("Vocal Boost (Peace)"), peace({0, 0, 0, 0, 2, 4, 0, 0, 4.5, 4.5, 2})},
        {"peace-150-vocals", tr("150 Hz Vocals (Peace)"), peace({0, 1, 5, 9, 0, 0, 0, 0, 4, 5, 1.5})},
        {"peace-bass", tr("BASS+ (Peace)"),
         {{60, 8.96, 0.51}, {151, 5.63, 1.46}, {326, 1.54, 2.38}, {453, -0.51, 0.62}, {2101, 0, 3.18}, {3272, 0, 2.98},
          {4153, 0.51, 0.95}, {5242, 3.33, 0.83}, {5639, 1.54, 3.8}}},
        {"soft-bass", tr("Jemné basy"), octaves({3, 4, 2.5, 0.5, 0, 0, 0, 0, 0, 0})},
        {"deep-bass", tr("Hluboké basy"), octaves({7, 6, 1.5, -1.5, -1, 0, 0, 0, 0.5, 1})},
        {"lively", tr("Živý zvuk"), octaves({3.5, 4, 2, 0, -1.5, -1.5, 0, 2, 3.5, 4})},
        {"voice", tr("Zřetelný hlas"), octaves({-6, -4, -2, -1, 0, 1.5, 3.5, 3, 1, 0})},
        {"bright", tr("Jasné výšky"), octaves({0, 0, 0, 0, 0, 0, 1, 2.5, 4, 5})},
        {"warm", tr("Teplý zvuk"), octaves({0.5, 1.5, 2.5, 2, 0.5, 0, -1, -1.5, -2, -2.5})},
        {"electronic", tr("Elektronika"), octaves({5, 4.5, 1.5, -1, -1.5, 0, 1, 1.5, 3, 3.5})},
        {"rock", tr("Rock"), octaves({2.5, 3, 2, 0, -1, -0.5, 1.5, 3, 3, 2.5})},
        {"acoustic", tr("Akustika"), octaves({0, 1, 2, 1, 0, 1, 1.5, 2, 2, 1.5})},
        // Quiet music seems to lack bass and treble, because the ear hears them worse then.
        {"quiet", tr("Tichý poslech"), octaves({7, 5, 2.5, 0.5, 0, 0, 0, 1, 3, 4})},
        // What a small membrane cannot play only strains it; the tones above it suggest the bass instead.
        {"small-speakers", tr("Malé reproduktory"), octaves({-9, -4, 4, 3, 0, 0, 1, 2, 2, 1})},
    };
    return profiles;
}

} // namespace Puls
