#include "ffmpegsource.h"

#include "framering.h"

#include <algorithm>
#include <cmath>
#include <cstring>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
}

namespace Puls
{
namespace
{

// MP3 frames depend on data from earlier frames, so decoding starts a little before the target.
constexpr double kSeekPreroll = 0.3;
constexpr int kMaxErrors = 1000; // in a row; one frame is about a fiftieth of a second
constexpr float kLoudest = 8.0F; // far above full scale already

std::string errorText(int code)
{
    char text[AV_ERROR_MAX_STRING_SIZE] = {};
    av_strerror(code, text, sizeof text);
    return text;
}

} // namespace

std::unique_ptr<FfmpegSource> FfmpegSource::open(const std::string &path, double startSeconds, std::string &error,
                                                 Resampling resampling)
{
    std::unique_ptr<FfmpegSource> source(new FfmpegSource);
    source->m_fast = resampling == Resampling::Fast;
    int result = avformat_open_input(&source->m_format, path.c_str(), nullptr, nullptr);
    if (result < 0) {
        error = errorText(result);
        return nullptr;
    }
    result = avformat_find_stream_info(source->m_format, nullptr);
    if (result < 0) {
        error = errorText(result);
        return nullptr;
    }
    const AVCodec *decoder = nullptr;
    source->m_stream = av_find_best_stream(source->m_format, AVMEDIA_TYPE_AUDIO, -1, -1, &decoder, 0);
    if (source->m_stream < 0 || !decoder) {
        error = "no playable audio stream";
        return nullptr;
    }
    for (unsigned int i = 0; i < source->m_format->nb_streams; ++i) {
        if (static_cast<int>(i) != source->m_stream) {
            source->m_format->streams[i]->discard = AVDISCARD_ALL; // cover art and the like
        }
    }

    const AVStream *stream = source->m_format->streams[source->m_stream];
    source->m_codec = avcodec_alloc_context3(decoder);
    if (!source->m_codec || avcodec_parameters_to_context(source->m_codec, stream->codecpar) < 0) {
        error = "cannot set up the decoder";
        return nullptr;
    }
    source->m_codec->pkt_timebase = stream->time_base;
    source->m_codec->thread_count = 1;
    result = avcodec_open2(source->m_codec, decoder, nullptr);
    if (result < 0) {
        error = errorText(result);
        return nullptr;
    }
    source->m_frame = av_frame_alloc();
    source->m_packet = av_packet_alloc();
    if (stream->duration != AV_NOPTS_VALUE) {
        source->m_duration = static_cast<double>(stream->duration) * av_q2d(stream->time_base);
    } else if (source->m_format->duration != AV_NOPTS_VALUE) {
        source->m_duration = static_cast<double>(source->m_format->duration) / AV_TIME_BASE;
    }
    if (stream->duration > 0 && std::strstr(source->m_format->iformat->name, "mp4")) {
        source->m_end = (stream->start_time == AV_NOPTS_VALUE ? 0 : stream->start_time) + stream->duration;
    }
    if (startSeconds > 0.0 && !source->seek(startSeconds)) {
        error = "cannot seek";
        return nullptr;
    }
    return source;
}

FfmpegSource::~FfmpegSource()
{
    av_frame_free(&m_frame);
    av_packet_free(&m_packet);
    swr_free(&m_resampler);
    avcodec_free_context(&m_codec);
    avformat_close_input(&m_format);
}

bool FfmpegSource::seek(double seconds)
{
    const AVStream *stream = m_format->streams[m_stream];
    const double base = av_q2d(stream->time_base);
    const double origin = stream->start_time == AV_NOPTS_VALUE ? 0.0 : static_cast<double>(stream->start_time) * base;
    m_seekTarget = origin + seconds;
    const auto timestamp = static_cast<std::int64_t>(std::floor(std::max(origin, m_seekTarget - kSeekPreroll) / base));
    if (av_seek_frame(m_format, m_stream, timestamp, AVSEEK_FLAG_BACKWARD) < 0) {
        return false;
    }
    avcodec_flush_buffers(m_codec);
    return true;
}

int FfmpegSource::read(float *out, int frames)
{
    int done = 0;
    while (done < frames) {
        const std::size_t buffered = m_buffer.size() / kChannels - m_offset;
        if (buffered == 0) {
            if (m_finished || !decodeMore()) {
                break;
            }
            continue;
        }
        const std::size_t count = std::min<std::size_t>(buffered, frames - done);
        std::copy_n(&m_buffer[m_offset * kChannels], count * kChannels, out + done * kChannels);
        m_offset += count;
        done += static_cast<int>(count);
    }
    return done;
}

bool FfmpegSource::decodeMore()
{
    m_buffer.clear();
    m_offset = 0;
    while (true) {
        int result = avcodec_receive_frame(m_codec, m_frame);
        if (result == 0) {
            convert(m_frame);
            av_frame_unref(m_frame);
            if (!m_buffer.empty()) {
                m_errors = 0;
                return true;
            }
            continue;
        }
        if (result == AVERROR_EOF || m_errors > kMaxErrors) {
            m_finished = true;
            flushResampler();
            return !m_buffer.empty();
        }
        if (result != AVERROR(EAGAIN)) {
            ++m_errors; // damaged frame, carry on with the next one
        }
        if (m_inputDone) {
            ++m_errors;
            continue;
        }
        if (av_read_frame(m_format, m_packet) < 0) {
            m_inputDone = true;
            avcodec_send_packet(m_codec, nullptr);
            continue;
        }
        if (m_packet->stream_index == m_stream && avcodec_send_packet(m_codec, m_packet) < 0) {
            ++m_errors;
        }
        av_packet_unref(m_packet);
    }
}

bool FfmpegSource::convert(const AVFrame *frame)
{
    if (!m_resampler || frame->sample_rate != m_inputRate || frame->format != m_inputFormat
        || frame->ch_layout.nb_channels != m_inputChannels) {
        if (m_resampler) {
            flushResampler();
        }
        swr_free(&m_resampler);
        const AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
        AVChannelLayout input{};
        if (frame->ch_layout.order == AV_CHANNEL_ORDER_UNSPEC) {
            av_channel_layout_default(&input, frame->ch_layout.nb_channels);
        } else {
            av_channel_layout_copy(&input, &frame->ch_layout);
        }
        // soxr is the better resampler, but it is optional in FFmpeg builds.
        for (const bool soxr : {true, false}) {
            swr_free(&m_resampler);
            if (swr_alloc_set_opts2(&m_resampler, &stereo, AV_SAMPLE_FMT_FLT, kSampleRate, &input,
                                    static_cast<AVSampleFormat>(frame->format), frame->sample_rate, 0, nullptr) < 0) {
                break;
            }
            if (soxr && m_fast) {
                continue;
            }
            if (soxr) {
                av_opt_set_int(m_resampler, "resampler", SWR_ENGINE_SOXR, 0);
            }
            if (swr_init(m_resampler) >= 0) {
                break;
            }
        }
        av_channel_layout_uninit(&input);
        if (!m_resampler || !swr_is_initialized(m_resampler)) {
            swr_free(&m_resampler);
            ++m_errors;
            return false;
        }
        m_inputRate = frame->sample_rate;
        m_inputFormat = frame->format;
        m_inputChannels = frame->ch_layout.nb_channels;
    }

    if (m_seekTarget >= 0.0) {
        if (frame->best_effort_timestamp != AV_NOPTS_VALUE) {
            const double at = static_cast<double>(frame->best_effort_timestamp)
                * av_q2d(m_format->streams[m_stream]->time_base);
            m_drop = std::max<std::int64_t>(0, std::llround((m_seekTarget - at) * kSampleRate));
        }
        m_seekTarget = -1.0;
    }

    // The encoder fills up the last frame with silence. FFmpeg cuts it off itself only since version 9.
    int samples = frame->nb_samples;
    if (m_end >= 0 && frame->best_effort_timestamp != AV_NOPTS_VALUE) {
        const std::int64_t left = av_rescale_q(m_end - frame->best_effort_timestamp, m_format->streams[m_stream]->time_base, {1, frame->sample_rate});
        if (left > 0 && left < samples) {
            samples = static_cast<int>(left);
        }
    }

    const int capacity = swr_get_out_samples(m_resampler, samples);
    if (capacity < 0) {
        return false;
    }
    m_scratch.resize(static_cast<std::size_t>(capacity) * kChannels);
    auto *out = reinterpret_cast<std::uint8_t *>(m_scratch.data());
    const int produced = swr_convert(m_resampler, &out, capacity, const_cast<const std::uint8_t **>(frame->extended_data), samples);
    append(produced);
    return produced >= 0;
}

void FfmpegSource::flushResampler()
{
    if (!m_resampler) {
        return;
    }
    while (true) {
        m_scratch.resize(4096 * kChannels);
        auto *out = reinterpret_cast<std::uint8_t *>(m_scratch.data());
        const int produced = swr_convert(m_resampler, &out, 4096, nullptr, 0);
        if (produced <= 0) {
            return;
        }
        append(produced);
    }
}

void FfmpegSource::append(int frames)
{
    if (frames <= 0) {
        return;
    }
    const auto skip = static_cast<int>(std::min<std::int64_t>(m_drop, frames));
    m_drop -= skip;
    // Damaged files can decode to anything. A single infinite sample would keep the limiter shut and
    // spoil every average for good.
    std::for_each(m_scratch.begin() + skip * kChannels, m_scratch.begin() + frames * kChannels,
                  [](float &sample) { sample = std::isfinite(sample) ? std::clamp(sample, -kLoudest, kLoudest) : 0.0F; });
    m_buffer.insert(m_buffer.end(), m_scratch.begin() + skip * kChannels, m_scratch.begin() + frames * kChannels);
}

} // namespace Puls
