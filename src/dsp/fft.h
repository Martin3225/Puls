#pragma once

#include <memory>
#include <vector>

struct AVTXContext;

namespace Puls
{

// Magnitude spectrum of a block of samples with a Hann window. Sizes are powers of two.
class Fft
{
public:
    explicit Fft(int size);
    ~Fft();
    Fft(const Fft &) = delete;
    Fft &operator=(const Fft &) = delete;

    int size() const { return m_size; }
    int bins() const { return m_size / 2 + 1; }
    // `input` holds size() samples. The result stays valid until the next call.
    const float *magnitudes(const float *input);

private:
    using Transform = void (*)(AVTXContext *, void *, void *, std::ptrdiff_t);

    struct Free
    {
        void operator()(void *memory) const;
    };

    int m_size;
    AVTXContext *m_context = nullptr;
    Transform m_transform = nullptr;
    std::unique_ptr<float, Free> m_in;
    std::unique_ptr<float, Free> m_out;
    std::vector<float> m_window;
    std::vector<float> m_magnitudes;
};

} // namespace Puls
