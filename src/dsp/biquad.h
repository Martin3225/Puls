// SPDX-License-Identifier: MIT
#pragma once

#include <algorithm>
#include <cmath>

namespace BassPulse
{

class Biquad
{
public:
    enum class Type {
        LowPass,
        HighPass,
    };

    void configure(Type type, float sampleRate, float frequency, float q = 0.70710678F)
    {
        const float safeRate = std::max(sampleRate, 8000.0F);
        const float safeFrequency = std::clamp(frequency, 1.0F, safeRate * 0.45F);
        constexpr float pi = 3.14159265358979323846F;
        const float omega = 2.0F * pi * safeFrequency / safeRate;
        const float cosine = std::cos(omega);
        const float sine = std::sin(omega);
        const float alpha = sine / (2.0F * std::max(q, 0.01F));

        float b0;
        float b1;
        float b2;
        if (type == Type::LowPass) {
            b0 = (1.0F - cosine) * 0.5F;
            b1 = 1.0F - cosine;
            b2 = b0;
        } else {
            b0 = (1.0F + cosine) * 0.5F;
            b1 = -(1.0F + cosine);
            b2 = b0;
        }

        const float a0 = 1.0F + alpha;
        m_b0 = b0 / a0;
        m_b1 = b1 / a0;
        m_b2 = b2 / a0;
        m_a1 = (-2.0F * cosine) / a0;
        m_a2 = (1.0F - alpha) / a0;
        reset();
    }

    float process(float input)
    {
        // Transposed Direct Form II is both compact and numerically stable.
        const float output = m_b0 * input + m_z1;
        m_z1 = m_b1 * input - m_a1 * output + m_z2;
        m_z2 = m_b2 * input - m_a2 * output;
        return output;
    }

    void reset()
    {
        m_z1 = 0.0F;
        m_z2 = 0.0F;
    }

private:
    float m_b0 = 1.0F;
    float m_b1 = 0.0F;
    float m_b2 = 0.0F;
    float m_a1 = 0.0F;
    float m_a2 = 0.0F;
    float m_z1 = 0.0F;
    float m_z2 = 0.0F;
};

struct BassBandChannel
{
    Biquad highPass;
    Biquad lowPass;

    void configure(float sampleRate, float lowCutHz, float highCutHz)
    {
        highPass.configure(Biquad::Type::HighPass, sampleRate, lowCutHz);
        lowPass.configure(Biquad::Type::LowPass, sampleRate, highCutHz);
    }

    float process(float sample)
    {
        return lowPass.process(highPass.process(sample));
    }
};

} // namespace BassPulse
