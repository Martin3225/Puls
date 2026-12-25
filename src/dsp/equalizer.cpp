#include "equalizer.h"

#include "audio/framering.h"
#include "kweighting.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>

namespace Puls
{
namespace
{

// The power of ordinary music in steps of half an octave from 31 Hz, in decibels. Measured on
// songs of all kinds from a real library.
constexpr double kMusicFrom = 31.25;
constexpr std::array kMusic{-12.0, -5.0, 0.0, 0.0, 0.5, 0.0, 0.0, 0.5, 0.5, 0.5, 0.0, -2.0, -4.0, -6.5, -9.0, -11.0, -13.0, -16.0, -22.0};

} // namespace

// The peaking filter of the Audio EQ Cookbook by Robert Bristow-Johnson, the same that Equalizer APO uses.
Bell::Bell(const Band &band)
{
    const double omega = 2.0 * std::numbers::pi * std::clamp(band.frequency, 5.0, kSampleRate * 0.49) / kSampleRate;
    const double amplitude = std::pow(10.0, std::clamp(band.gain, -kMaxBandGain, kMaxBandGain) / 40.0);
    const double alpha = std::sin(omega) / (2.0 * std::clamp(band.q, 0.1, 20.0));
    const double a0 = 1.0 + alpha / amplitude;
    b0 = (1.0 + alpha * amplitude) / a0;
    b1 = a1 = -2.0 * std::cos(omega) / a0;
    b2 = (1.0 - alpha * amplitude) / a0;
    a2 = (1.0 - alpha / amplitude) / a0;
}

double Bell::powerAt(double frequency) const
{
    const std::complex<double> z = std::polar(1.0, -2.0 * std::numbers::pi * frequency / kSampleRate);
    return std::norm((b0 + z * (b1 + z * b2)) / (1.0 + z * (a1 + z * a2)));
}

double gainAt(const Bands &bands, double frequency)
{
    double power = 1.0;
    for (const Band &band : bands) {
        power *= Bell(band).powerAt(frequency);
    }
    return 10.0 * std::log10(power);
}

double preampFor(const Bands &bands)
{
    double top = 0.0;
    for (const Band &band : bands) {
        top = std::max(top, gainAt(bands, band.frequency));
    }
    // Neighbours add up, so the top may well be between two sliders.
    constexpr int kSteps = 12; // in an octave
    for (int i = 0; i <= 10 * kSteps; ++i) {
        top = std::max(top, gainAt(bands, 20.0 * std::exp2(static_cast<double>(i) / kSteps)));
    }
    return -top;
}

double loudnessChange(const Bands &bands)
{
    double before = 0.0;
    double after = 0.0;
    for (std::size_t i = 0; i < kMusic.size(); ++i) {
        const double frequency = kMusicFrom * std::exp2(0.5 * static_cast<double>(i));
        const double power = std::pow(10.0, kMusic[i] / 10.0) * KWeighting::powerAt(frequency);
        before += power;
        after += power * std::pow(10.0, gainAt(bands, frequency) / 10.0);
    }
    return after / before;
}

Equalizer::Equalizer(const Bands &bands)
{
    if (std::all_of(bands.begin(), bands.end(), [](const Band &band) { return band.gain == 0.0; })) {
        return;
    }
    m_count = std::min(bands.size(), kMaxBands);
    for (std::size_t i = 0; i < m_count; ++i) {
        m_frequencies[i] = bands[i].frequency;
        m_bells[i] = Bell(bands[i]);
    }
}

void Equalizer::continueFrom(const Equalizer &other)
{
    if (m_count == other.m_count && m_frequencies == other.m_frequencies) {
        m_states = other.m_states;
    }
}

void Equalizer::process(float *stereo, int frames)
{
    for (std::size_t band = 0; band < m_count; ++band) {
        const Bell bell = m_bells[band];
        for (int channel = 0; channel < kChannels; ++channel) {
            State state = m_states[band][channel];
            for (float *sample = stereo + channel; sample < stereo + frames * kChannels; sample += kChannels) {
                const double in = *sample;
                const double out = bell.b0 * in + state.z1;
                state.z1 = bell.b1 * in - bell.a1 * out + state.z2;
                state.z2 = bell.b2 * in - bell.a2 * out;
                *sample = static_cast<float>(out);
            }
            m_states[band][channel] = state;
        }
    }
}

void Equalizer::reset()
{
    m_states = {};
}

} // namespace Puls
