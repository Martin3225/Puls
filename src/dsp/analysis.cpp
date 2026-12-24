#include "analysis.h"

#include "audio/ffmpegsource.h"
#include "audio/framering.h"
#include "fft.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>
#include <vector>

namespace Puls
{
namespace
{

// K-weighting filter of BS.1770 for 48 kHz.
class KWeighting
{
public:
    double process(double input)
    {
        const double shelf = 1.53512485958697 * input + m_a1;
        m_a1 = -2.69169618940638 * input + 1.69065929318241 * shelf + m_a2;
        m_a2 = 1.19839281085285 * input - 0.73248077421585 * shelf;
        const double out = shelf + m_b1;
        m_b1 = -2.0 * shelf + 1.99004745483398 * out + m_b2;
        m_b2 = shelf - 0.99007225036621 * out;
        return out;
    }

private:
    double m_a1 = 0.0;
    double m_a2 = 0.0;
    double m_b1 = 0.0;
    double m_b2 = 0.0;
};

double toLufs(double power)
{
    return power > 0.0 ? -0.691 + 10.0 * std::log10(power) : -200.0;
}

// 400 ms blocks every 100 ms, quiet ones left out twice as the standard says.
double integratedLoudness(const std::vector<double> &tenths)
{
    std::vector<double> blocks;
    for (std::size_t i = 3; i < tenths.size(); ++i) {
        const double power = (tenths[i - 3] + tenths[i - 2] + tenths[i - 1] + tenths[i]) / 4.0;
        if (toLufs(power) > -70.0) {
            blocks.push_back(power);
        }
    }
    if (blocks.empty()) {
        return -70.0;
    }
    const auto mean = [](const std::vector<double> &values) {
        return std::accumulate(values.begin(), values.end(), 0.0) / static_cast<double>(values.size());
    };
    const double threshold = toLufs(mean(blocks)) - 10.0;
    std::erase_if(blocks, [threshold](double power) { return toLufs(power) <= threshold; });
    return blocks.empty() ? -70.0 : toLufs(mean(blocks));
}

constexpr int kHop = 512; // at 24 kHz, about 47 frames a second
constexpr int kWindow = 1024;
constexpr double kHopsPerSecond = kSampleRate / 2.0 / kHop;

// Strongest periodicity of the onset curve, with a mild preference for everyday tempos.
double estimateTempo(std::vector<float> onsets)
{
    const std::size_t count = onsets.size();
    if (count < static_cast<std::size_t>(12 * kHopsPerSecond)) {
        return 0.0;
    }
    // Only what sticks out of its surroundings is a beat.
    std::vector<float> sharp(count);
    const int radius = static_cast<int>(kHopsPerSecond / 2);
    double running = 0.0;
    for (std::size_t i = 0; i < count; ++i) {
        running += onsets[i];
        if (i >= static_cast<std::size_t>(2 * radius)) {
            running -= onsets[i - 2 * radius];
        }
        const std::size_t centre = i >= static_cast<std::size_t>(radius) ? i - radius : 0;
        sharp[centre] = std::max(0.0F, onsets[centre] - static_cast<float>(running / (2 * radius)));
    }
    const auto correlation = [&sharp, count](double lag) {
        const auto whole = static_cast<std::size_t>(lag);
        const double fraction = lag - static_cast<double>(whole);
        double sum = 0.0;
        for (std::size_t i = 0; i + whole + 1 < count; ++i) {
            sum += sharp[i] * ((1.0 - fraction) * sharp[i + whole] + fraction * sharp[i + whole + 1]);
        }
        return sum / static_cast<double>(count - whole);
    };
    const double zero = correlation(0.0);
    if (zero <= 0.0) {
        return 0.0;
    }
    double best = 0.0;
    double tempo = 0.0;
    for (double candidate = 60.0; candidate <= 200.0; candidate += 0.5) {
        const double lag = 60.0 * kHopsPerSecond / candidate;
        const double distance = std::log2(candidate / 120.0);
        const double score = (correlation(lag) + 0.5 * correlation(2.0 * lag)) * std::exp(-0.5 * distance * distance / 0.49);
        if (score > best) {
            best = score;
            tempo = candidate;
        }
    }
    return best / zero > 0.12 ? tempo : 0.0;
}

double ramp(double value, double low, double high)
{
    return std::clamp((value - low) / (high - low), 0.0, 1.0);
}

} // namespace

std::optional<SoundAnalysis> analyseSound(const std::string &path, const std::atomic<bool> &cancelled)
{
    std::string error;
    const auto source = FfmpegSource::open(path, 0.0, error, FfmpegSource::Resampling::Fast);
    if (!source) {
        return std::nullopt;
    }

    SoundAnalysis result;
    std::array<KWeighting, kChannels> filters;
    std::vector<double> tenths;
    double power = 0.0;
    int powerFrames = 0;

    Fft fft(kWindow);
    std::vector<float> mono;
    std::vector<float> previous(fft.bins(), 0.0F);
    std::vector<float> onsets;
    std::vector<double> centroids;
    double fluxSum = 0.0;
    double fluxWeight = 0.0;

    std::vector<float> chunk(4800 * kChannels);
    while (const int frames = source->read(chunk.data(), 4800)) {
        if (cancelled.load(std::memory_order_relaxed)) {
            return std::nullopt;
        }
        for (int i = 0; i < frames; ++i) {
            for (int channel = 0; channel < kChannels; ++channel) {
                const float sample = chunk[i * kChannels + channel];
                result.peak = std::max(result.peak, static_cast<double>(std::abs(sample)));
                const double weighted = filters[channel].process(sample);
                power += weighted * weighted;
            }
            if (++powerFrames == kSampleRate / 10) {
                tenths.push_back(power / powerFrames);
                power = 0.0;
                powerFrames = 0;
            }
        }
        for (int i = 0; i + 1 < frames; i += 2) {
            mono.push_back(0.25F * (chunk[2 * i] + chunk[2 * i + 1] + chunk[2 * i + 2] + chunk[2 * i + 3]));
        }
        std::size_t at = 0;
        for (; at + kWindow <= mono.size(); at += kHop) {
            const float *magnitudes = fft.magnitudes(&mono[at]);
            double rise = 0.0;
            double total = 0.0;
            double weightedSum = 0.0;
            for (int bin = 1; bin < fft.bins(); ++bin) {
                // Compressed magnitudes let quiet hits count, too.
                const float level = std::log1p(1000.0F * magnitudes[bin]);
                rise += std::max(0.0F, level - previous[bin]);
                previous[bin] = level;
                const double energy = static_cast<double>(magnitudes[bin]) * magnitudes[bin];
                total += energy;
                weightedSum += energy * bin;
            }
            onsets.push_back(static_cast<float>(rise / fft.bins()));
            if (total > 1.0e-7) {
                centroids.push_back(weightedSum / total * kSampleRate / 2.0 / kWindow);
                fluxSum += rise / fft.bins();
                fluxWeight += 1.0;
            }
        }
        mono.erase(mono.begin(), mono.begin() + static_cast<std::ptrdiff_t>(at));
    }

    result.loudness = integratedLoudness(tenths);
    double centroid = 0.0;
    if (!centroids.empty()) {
        const auto middle = centroids.begin() + static_cast<std::ptrdiff_t>(centroids.size() / 2);
        std::nth_element(centroids.begin(), middle, centroids.end());
        centroid = *middle;
    }
    const double flux = fluxWeight > 0.0 ? fluxSum / fluxWeight : 0.0;
    result.tempo = estimateTempo(std::move(onsets));
    result.brightness = ramp(std::log2(std::max(centroid, 50.0)), std::log2(200.0), std::log2(3000.0));
    result.energy = 0.45 * ramp(flux, 0.05, 0.45) + 0.40 * ramp(result.loudness, -26.0, -7.0) + 0.15 * result.brightness;
    return result;
}

} // namespace Puls
