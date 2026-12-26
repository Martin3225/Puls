#pragma once

#include "source.h"

#include <cstdint>
#include <vector>

struct AVCodecContext;
struct AVFormatContext;
struct AVFrame;
struct AVPacket;
struct SwrContext;

namespace Puls
{

// Decodes any audio file FFmpeg understands. Encoder delay and padding are removed and seeks
// are accurate to the sample.
class FfmpegSource final : public AudioSource
{
public:
    enum class Resampling { Best, Fast };
    static std::unique_ptr<FfmpegSource> open(const std::string &path, double startSeconds, std::string &error,
                                              Resampling resampling = Resampling::Best);
    ~FfmpegSource() override;

    int read(float *out, int frames) override;
    double durationSeconds() const { return m_duration; }

private:
    FfmpegSource() = default;
    bool seek(double seconds);
    bool decodeMore();
    bool convert(const AVFrame *frame);
    void flushResampler();
    void append(int frames);

    AVFormatContext *m_format = nullptr;
    AVCodecContext *m_codec = nullptr;
    SwrContext *m_resampler = nullptr;
    AVFrame *m_frame = nullptr;
    AVPacket *m_packet = nullptr;
    int m_stream = -1;
    int m_inputRate = 0;
    int m_inputFormat = -1;
    int m_inputChannels = 0;
    int m_errors = 0;
    double m_duration = 0.0;
    std::int64_t m_end = -1; // of the sound in an MP4, on the stream's own clock; negative when unknown
    double m_seekTarget = -1.0; // seconds on the stream's own clock, negative when not seeking
    std::int64_t m_drop = 0; // output frames still to be thrown away after a seek
    bool m_fast = false;
    bool m_inputDone = false;
    bool m_finished = false;
    std::vector<float> m_buffer;
    std::size_t m_offset = 0; // frames of m_buffer already handed out
    std::vector<float> m_scratch;
};

} // namespace Puls
