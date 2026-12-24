// SPDX-License-Identifier: MIT
#pragma once

#include "biquad.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace BassPulse
{

struct BassParameters
{
    float lowCutHz = 45.0F;
    float highCutHz = 150.0F;
    float attackSeconds = 0.012F;
    float releaseSeconds = 0.170F;
    float gateDb = -61.9F;
    float gainDoublingSeconds = 8.0F;
    float responseCurve = 0.72F;
    float headroom = 0.30F;
};

class BassProcessor
{
public:
    void configure(unsigned int sampleRate, unsigned int channels)
    {
        m_sampleRate = std::max(sampleRate, 8000U);
        m_channels.assign(std::clamp(channels, 1U, 64U), {});
        configureFilters();
        resetEnvelope();
    }

    void setParameters(const BassParameters &parameters)
    {
        BassParameters sanitized = parameters;
        sanitized.highCutHz = std::clamp(sanitized.highCutHz, 60.0F, 300.0F);
        sanitized.lowCutHz = std::clamp(
            sanitized.lowCutHz,
            20.0F,
            sanitized.highCutHz - 10.0F);
        sanitized.attackSeconds = std::clamp(sanitized.attackSeconds, 0.002F, 0.100F);
        sanitized.releaseSeconds = std::clamp(sanitized.releaseSeconds, 0.030F, 0.800F);
        sanitized.gateDb = std::clamp(sanitized.gateDb, -90.0F, -20.0F);
        sanitized.gainDoublingSeconds = std::clamp(
            sanitized.gainDoublingSeconds,
            1.0F,
            30.0F);
        sanitized.responseCurve = std::clamp(sanitized.responseCurve, 0.25F, 2.0F);
        sanitized.headroom = std::clamp(sanitized.headroom, 0.0F, 0.6F);

        if (sanitized.lowCutHz == m_parameters.lowCutHz
            && sanitized.highCutHz == m_parameters.highCutHz
            && sanitized.attackSeconds == m_parameters.attackSeconds
            && sanitized.releaseSeconds == m_parameters.releaseSeconds
            && sanitized.gateDb == m_parameters.gateDb
            && sanitized.gainDoublingSeconds == m_parameters.gainDoublingSeconds
            && sanitized.responseCurve == m_parameters.responseCurve
            && sanitized.headroom == m_parameters.headroom) {
            return;
        }

        const bool filterChanged = sanitized.lowCutHz != m_parameters.lowCutHz
            || sanitized.highCutHz != m_parameters.highCutHz;
        m_parameters = sanitized;
        m_gateLinear = std::pow(10.0F, m_parameters.gateDb / 20.0F);
        if (filterChanged) {
            configureFilters();
        }
    }

    const BassParameters &parameters() const
    {
        return m_parameters;
    }

    float processInterleaved(const float *samples, std::size_t sampleCount)
    {
        if (!samples || m_channels.empty() || sampleCount < m_channels.size()) {
            return m_envelope;
        }

        double energy = 0.0;
        const std::size_t channelCount = m_channels.size();
        const std::size_t frameCount = sampleCount / channelCount;
        const std::size_t consumedSamples = frameCount * channelCount;

        for (std::size_t index = 0; index < consumedSamples; ++index) {
            const std::size_t channelIndex = index % channelCount;
            const float filtered = m_channels[channelIndex].process(samples[index]);
            energy += static_cast<double>(filtered) * static_cast<double>(filtered);
        }

        const float rms = static_cast<float>(std::sqrt(energy / static_cast<double>(consumedSamples)));
        const float seconds = static_cast<float>(frameCount) / static_cast<float>(m_sampleRate);
        return updateEnvelope(rms, seconds);
    }

    float envelope() const
    {
        return m_envelope;
    }

    void resetEnvelope()
    {
        m_envelope = 0.0F;
        m_gain = kInitialGain;
        m_fastRamp = true;
        m_silenceSeconds = 0.0F;
    }

    float gain() const
    {
        return m_gain;
    }

private:
    void configureFilters()
    {
        for (auto &channel : m_channels) {
            channel.configure(
                static_cast<float>(m_sampleRate),
                m_parameters.lowCutHz,
                m_parameters.highCutHz);
        }
    }

    // Automatic sensitivity modelled on cava's autosens: the gain falls
    // whenever the calibrated level overshoots 1 and rises slowly while bass is
    // present but stays below it, so the strongest hits settle at 1 regardless
    // of the source volume. Unlike cava's fixed 2 % per frame, the fall is
    // proportional to the overshoot in decibels: a slight overshoot trims the
    // gain gently, a sudden +20 dB jump is corrected within one kick.
    // All rates are per second so behaviour does not depend on the quantum.
    //
    // The calibrated range only drives the output up to 1 - headroom. The
    // reserve above it is filled by overshoots (up to +6 dB), i.e. only by hits
    // louder than what the gain is currently calibrated for. A long sustained
    // bass line therefore settles below the maximum zoom instead of pinning it.
    float updateEnvelope(float rms, float seconds)
    {
        float target = 0.0F;
        if (rms > m_gateLinear) {
            m_silenceSeconds = 0.0F;
            const float normalized = rms * m_gain;
            if (normalized > 1.0F) {
                m_gain *= std::pow(normalized, -seconds / kOvershootCorrectionSeconds);
                m_fastRamp = false;
            } else {
                const float doubling = m_fastRamp
                    ? kFastRampDoublingSeconds
                    : m_parameters.gainDoublingSeconds;
                m_gain *= std::exp2(seconds / doubling);
            }
            // Never let a gate-level signal be stretched to full scale.
            m_gain = std::clamp(m_gain, kMinGain, 0.5F / m_gateLinear);
            target = calibratedToOutput(normalized);
        } else {
            // Silence keeps the gain (like cava). A longer pause usually means
            // a new track, so re-arm the fast ramp to recalibrate quickly.
            m_silenceSeconds += seconds;
            if (m_silenceSeconds >= kRearmSilenceSeconds) {
                m_fastRamp = true;
            }
        }

        const float timeConstant = target > m_envelope
            ? m_parameters.attackSeconds
            : m_parameters.releaseSeconds;
        const float coefficient = std::exp(-seconds / timeConstant);
        m_envelope = coefficient * m_envelope + (1.0F - coefficient) * target;
        m_envelope = std::clamp(m_envelope, 0.0F, 1.0F);
        return m_envelope;
    }

    float calibratedToOutput(float normalized) const
    {
        const float ceiling = 1.0F - m_parameters.headroom;
        if (normalized <= 1.0F) {
            // Soft compression keeps medium-strength beats visible.
            return ceiling * std::pow(normalized, m_parameters.responseCurve);
        }
        const float overshootDb = 20.0F * std::log10(normalized);
        return std::min(
            1.0F,
            ceiling + m_parameters.headroom * overshootDb / kReserveRangeDb);
    }

    // Maps 0.12 RMS (a well-mastered bass line) to full scale before any
    // calibration has happened.
    static constexpr float kInitialGain = 1.0F / 0.12F;
    static constexpr float kMinGain = 0.5F;
    static constexpr float kOvershootCorrectionSeconds = 0.15F;
    static constexpr float kFastRampDoublingSeconds = 0.12F;
    static constexpr float kRearmSilenceSeconds = 1.5F;
    static constexpr float kReserveRangeDb = 6.0F;

    unsigned int m_sampleRate = 48000;
    std::vector<BassBandChannel> m_channels;
    BassParameters m_parameters;
    float m_gateLinear = 0.0008F;
    float m_envelope = 0.0F;
    float m_gain = kInitialGain;
    float m_silenceSeconds = 0.0F;
    bool m_fastRamp = true;
};

} // namespace BassPulse
