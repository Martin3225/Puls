#pragma once

#include <cmath>
#include <complex>
#include <numbers>

namespace Puls
{

// K-weighting filter of BS.1770 for 48 kHz: how loud the ear finds the different tones.
class KWeighting
{
public:
    double process(double input)
    {
        const double shelf = kShelfB0 * input + m_a1;
        m_a1 = kShelfB1 * input - kShelfA1 * shelf + m_a2;
        m_a2 = kShelfB2 * input - kShelfA2 * shelf;
        const double out = shelf + m_b1;
        m_b1 = -2.0 * shelf - kPassA1 * out + m_b2;
        m_b2 = shelf - kPassA2 * out;
        return out;
    }

    // What the filter does to the power of a tone.
    static double powerAt(double frequency)
    {
        const std::complex<double> z = std::polar(1.0, -2.0 * std::numbers::pi * frequency / 48000.0);
        const std::complex<double> shelf = (kShelfB0 + z * (kShelfB1 + z * kShelfB2)) / (1.0 + z * (kShelfA1 + z * kShelfA2));
        const std::complex<double> pass = (1.0 + z * (-2.0 + z)) / (1.0 + z * (kPassA1 + z * kPassA2));
        return std::norm(shelf * pass);
    }

private:
    static constexpr double kShelfB0 = 1.53512485958697;
    static constexpr double kShelfB1 = -2.69169618940638;
    static constexpr double kShelfB2 = 1.19839281085285;
    static constexpr double kShelfA1 = -1.69065929318241;
    static constexpr double kShelfA2 = 0.73248077421585;
    static constexpr double kPassA1 = -1.99004745483398;
    static constexpr double kPassA2 = 0.99007225036621;

    double m_a1 = 0.0;
    double m_a2 = 0.0;
    double m_b1 = 0.0;
    double m_b2 = 0.0;
};

// Loudness in LUFS of a K-weighted power summed over the channels.
inline double toLufs(double power)
{
    return power > 0.0 ? -0.691 + 10.0 * std::log10(power) : -200.0;
}

} // namespace Puls
