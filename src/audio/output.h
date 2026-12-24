#pragma once

#include <functional>
#include <string>

namespace Puls
{

// Where the rendered audio goes. Constructing an output must not touch the audio system;
// that happens on the first setActive(true).
class Output
{
public:
    using Render = std::function<void(float *out, int frames)>;

    virtual ~Output() = default;
    void setRender(Render render) { m_render = std::move(render); }
    void setLostHandler(std::function<void()> handler) { m_lost = std::move(handler); }

    virtual bool setActive(bool active) = 0;
    // Delay between render() and the sound leaving the speakers.
    virtual int latencyFrames() const { return 0; }
    virtual void setTitle(const std::string &) {}

protected:
    Render m_render;
    std::function<void()> m_lost; // may be called from any thread
};

} // namespace Puls
