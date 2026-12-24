#include "pipewireoutput.h"

#include "framering.h"

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>

namespace Puls
{
namespace
{

class NullOutput final : public Output
{
public:
    NullOutput()
        : m_thread([this] { run(); })
    {
    }

    ~NullOutput() override
    {
        {
            const std::lock_guard lock(m_mutex);
            m_quit = true;
        }
        m_wake.notify_all();
        m_thread.join();
    }

    bool setActive(bool active) override
    {
        const std::lock_guard lock(m_mutex);
        m_active = active;
        m_wake.notify_all();
        return true;
    }

private:
    void run()
    {
        constexpr int kBlock = 1024;
        std::vector<float> block(kBlock * kChannels);
        auto next = std::chrono::steady_clock::now();
        std::unique_lock lock(m_mutex);
        while (!m_quit) {
            if (!m_active) {
                m_wake.wait(lock);
                next = std::chrono::steady_clock::now();
                continue;
            }
            lock.unlock();
            m_render(block.data(), kBlock);
            lock.lock();
            next += std::chrono::nanoseconds(1'000'000'000LL * kBlock / kSampleRate);
            m_wake.wait_until(lock, next, [this] { return m_quit || !m_active; });
        }
    }

    std::mutex m_mutex;
    std::condition_variable m_wake;
    bool m_active = false;
    bool m_quit = false;
    std::thread m_thread;
};

} // namespace

std::unique_ptr<Output> createNullOutput()
{
    return std::make_unique<NullOutput>();
}

PipeWireOutput::PipeWireOutput() = default;

PipeWireOutput::~PipeWireOutput()
{
    disconnect();
}

bool PipeWireOutput::connect()
{
    static const pw_stream_events events = [] {
        pw_stream_events table{};
        table.version = PW_VERSION_STREAM_EVENTS;
        table.state_changed = [](void *data, pw_stream_state old, pw_stream_state state, const char *error) {
            onStateChanged(data, old, state, error);
        };
        table.process = onProcess;
        return table;
    }();

    pw_init(nullptr, nullptr);
    m_loop = pw_thread_loop_new("puls-audio", nullptr);
    if (!m_loop || pw_thread_loop_start(m_loop) < 0) {
        disconnect();
        return false;
    }
    m_broken = false;
    pw_thread_loop_lock(m_loop);
    // Large blocks: the player reacts through fades anyway and the CPU wakes up less often.
    m_stream = pw_stream_new_simple(
        pw_thread_loop_get_loop(m_loop), "Puls",
        pw_properties_new(PW_KEY_MEDIA_TYPE, "Audio", PW_KEY_MEDIA_CATEGORY, "Playback", PW_KEY_MEDIA_ROLE, "Music",
                          PW_KEY_APP_NAME, "Puls", PW_KEY_APP_ID, "puls", PW_KEY_APP_ICON_NAME, "puls",
                          PW_KEY_NODE_NAME, "puls", PW_KEY_NODE_LATENCY, "2048/48000", PW_KEY_MEDIA_NAME,
                          m_title.empty() ? "Puls" : m_title.c_str(), nullptr),
        &events, this);
    int result = -1;
    if (m_stream) {
        std::uint8_t buffer[1024];
        spa_pod_builder builder = SPA_POD_BUILDER_INIT(buffer, sizeof buffer);
        spa_audio_info_raw info{};
        info.format = SPA_AUDIO_FORMAT_F32;
        info.rate = kSampleRate;
        info.channels = kChannels;
        info.position[0] = SPA_AUDIO_CHANNEL_FL;
        info.position[1] = SPA_AUDIO_CHANNEL_FR;
        const spa_pod *params[] = {spa_format_audio_raw_build(&builder, SPA_PARAM_EnumFormat, &info)};
        result = pw_stream_connect(m_stream, PW_DIRECTION_OUTPUT, PW_ID_ANY,
                                   static_cast<pw_stream_flags>(PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS
                                                                | PW_STREAM_FLAG_RT_PROCESS | PW_STREAM_FLAG_INACTIVE),
                                   params, 1);
    }
    pw_thread_loop_unlock(m_loop);
    if (result < 0) {
        disconnect();
        return false;
    }
    return true;
}

void PipeWireOutput::disconnect()
{
    if (!m_loop) {
        return;
    }
    if (m_stream) {
        pw_thread_loop_lock(m_loop);
        pw_stream_destroy(m_stream);
        m_stream = nullptr;
        pw_thread_loop_unlock(m_loop);
    }
    pw_thread_loop_stop(m_loop);
    pw_thread_loop_destroy(m_loop);
    m_loop = nullptr;
    m_latency = 0;
    pw_deinit();
}

bool PipeWireOutput::setActive(bool active)
{
    if (m_broken) {
        disconnect();
    }
    if (!m_loop) {
        if (!active) {
            return true;
        }
        if (!connect()) {
            return false;
        }
    }
    pw_thread_loop_lock(m_loop);
    const int result = pw_stream_set_active(m_stream, active);
    pw_thread_loop_unlock(m_loop);
    return result >= 0;
}

void PipeWireOutput::setTitle(const std::string &title)
{
    m_title = title;
    if (!m_loop || !m_stream || m_broken) {
        return;
    }
    const spa_dict_item items[] = {SPA_DICT_ITEM_INIT(PW_KEY_MEDIA_NAME, m_title.c_str())};
    const spa_dict dict = SPA_DICT_INIT(items, 1);
    pw_thread_loop_lock(m_loop);
    pw_stream_update_properties(m_stream, &dict);
    pw_thread_loop_unlock(m_loop);
}

void PipeWireOutput::onStateChanged(void *data, int, int state, const char *)
{
    auto *self = static_cast<PipeWireOutput *>(data);
    if (state == PW_STREAM_STATE_ERROR || (state == PW_STREAM_STATE_UNCONNECTED && self->m_stream)) {
        // The sound server went away. The control thread rebuilds the connection.
        if (!self->m_broken.exchange(true) && self->m_lost) {
            self->m_lost();
        }
    }
}

void PipeWireOutput::onProcess(void *data)
{
    auto *self = static_cast<PipeWireOutput *>(data);
    pw_buffer *buffer = pw_stream_dequeue_buffer(self->m_stream);
    if (!buffer) {
        return;
    }
    spa_data &plane = buffer->buffer->datas[0];
    constexpr int kStride = kChannels * sizeof(float);
    int frames = plane.data ? static_cast<int>(plane.maxsize / kStride) : 0;
    if (buffer->requested > 0) {
        frames = std::min(frames, static_cast<int>(buffer->requested));
    }

    pw_time time{};
    if (pw_stream_get_time_n(self->m_stream, &time, sizeof time) == 0 && time.rate.denom > 0) {
        const auto delay = static_cast<double>(time.delay) * time.rate.num / time.rate.denom * kSampleRate;
        self->m_latency.store(static_cast<int>(std::max(0.0, delay)) + static_cast<int>(time.buffered),
                              std::memory_order_relaxed);
    }

    if (frames > 0) {
        self->m_render(static_cast<float *>(plane.data), frames);
    }
    plane.chunk->offset = 0;
    plane.chunk->stride = kStride;
    plane.chunk->size = static_cast<std::uint32_t>(frames * kStride);
    pw_stream_queue_buffer(self->m_stream, buffer);
}

} // namespace Puls
