#pragma once

#include <functional>
#include <memory>
#include <string>

namespace Puls
{

// Something that yields 48 kHz stereo float frames. Used from the decode thread only.
class AudioSource
{
public:
    virtual ~AudioSource() = default;
    // Produces up to `frames` frames and returns how many; 0 means the end.
    virtual int read(float *out, int frames) = 0;
};

using SourceFactory = std::function<
    std::unique_ptr<AudioSource>(const std::string &path, double startSeconds, std::string &error)>;

} // namespace Puls
