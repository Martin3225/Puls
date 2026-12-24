#pragma once

#include "output.h"

#include <atomic>
#include <memory>

struct pw_stream;
struct pw_thread_loop;

namespace Puls
{

// Plays through PipeWire. The connection is made on first use, and while inactive the stream
// is suspended, so a paused player costs nothing.
class PipeWireOutput final : public Output
{
public:
    PipeWireOutput();
    ~PipeWireOutput() override;

    bool setActive(bool active) override;
    int latencyFrames() const override { return m_latency.load(std::memory_order_relaxed); }
    void setTitle(const std::string &title) override;

private:
    bool connect();
    void disconnect();
    static void onProcess(void *data);
    static void onStateChanged(void *data, int old, int state, const char *error);

    pw_thread_loop *m_loop = nullptr;
    pw_stream *m_stream = nullptr;
    std::string m_title;
    std::atomic<int> m_latency{0};
    std::atomic<bool> m_broken{false};
};

// Real-time clock without a sound card, for tests of the user interface.
std::unique_ptr<Output> createNullOutput();

} // namespace Puls
