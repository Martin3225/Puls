#pragma once

#include <atomic>
#include <optional>
#include <string>

namespace Puls
{

inline constexpr int kAnalysisVersion = 1;

// What one pass over the sound tells about a track.
struct SoundAnalysis
{
    double loudness = -70.0; // integrated loudness in LUFS (ITU-R BS.1770)
    double peak = 0.0; // highest sample, linear
    double energy = 0.0; // 0 calm to 1 wild, from loudness, density of hits and treble
    double brightness = 0.0; // 0 dark to 1 bright, from the centre of the spectrum
    double tempo = 0.0; // beats per minute, 0 when there is no clear beat
};

std::optional<SoundAnalysis> analyseSound(const std::string &path, const std::atomic<bool> &cancelled);

} // namespace Puls
