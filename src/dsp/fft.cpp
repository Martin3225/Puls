#include "fft.h"

#include <cmath>
#include <numbers>
#include <stdexcept>

extern "C" {
#include <libavutil/mem.h>
#include <libavutil/tx.h>
}

namespace Puls
{

void Fft::Free::operator()(void *memory) const
{
    av_free(memory);
}

Fft::Fft(int size)
    : m_size(size)
    , m_in(static_cast<float *>(av_malloc(sizeof(float) * (size + 2))))
    , m_out(static_cast<float *>(av_malloc(sizeof(float) * (size + 2))))
    , m_window(size)
    , m_magnitudes(size / 2 + 1)
{
    const float scale = 1.0F;
    if (av_tx_init(&m_context, &m_transform, AV_TX_FLOAT_RDFT, 0, size, &scale, 0) < 0) {
        throw std::runtime_error("cannot set up the FFT");
    }
    // A full-scale sine wave comes out with magnitude 1.
    for (int i = 0; i < size; ++i) {
        const double hann = 0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * i / size);
        m_window[i] = static_cast<float>(hann * 4.0 / size);
    }
}

Fft::~Fft()
{
    av_tx_uninit(&m_context);
}

const float *Fft::magnitudes(const float *input)
{
    for (int i = 0; i < m_size; ++i) {
        m_in.get()[i] = input[i] * m_window[i];
    }
    m_transform(m_context, m_out.get(), m_in.get(), sizeof(float));
    for (int i = 0; i < bins(); ++i) {
        const float real = m_out.get()[2 * i];
        const float imaginary = m_out.get()[2 * i + 1];
        m_magnitudes[i] = std::sqrt(real * real + imaginary * imaginary);
    }
    return m_magnitudes.data();
}

} // namespace Puls
