#include "mixer.h"

#include <cmath>
#include <numbers>
#include <thread>

namespace Puls
{
namespace
{

constexpr float kHalfPi = std::numbers::pi_v<float> / 2.0F;
constexpr float kPauseStep = 1.0F / (0.08F * kSampleRate);
constexpr float kGainStep = 0.5F / kSampleRate; // loudness corrections glide, never jump
constexpr float kLimiterRelease = 0.99985F; // a seventh of a second
constexpr float kSlowRelease = 0.999993F; // three seconds
constexpr int kIdleAfterFrames = kSampleRate / 2;
constexpr int kShortestFade = kSampleRate / 100;

// From 0 to a quarter of a circle.
float phase(std::int64_t position, std::int64_t length)
{
    return std::min(1.0F, static_cast<float>(position) / static_cast<float>(length)) * kHalfPi;
}

} // namespace

// --- control thread -------------------------------------------------------------------------

void Mixer::send(const Command &command)
{
    m_waiting.push_back(command);
    passOn();
}

void Mixer::passOn()
{
    while (!m_waiting.empty() && m_commands.push(m_waiting.front())) {
        m_waiting.pop_front();
    }
}

bool Mixer::nextEvent(Event &event)
{
    passOn();
    return m_events.pop(event);
}

void Mixer::start(Deck *deck, int fadeOutFrames, int fadeInFrames, bool keepNext)
{
    send({CommandType::Start, deck, 0, fadeOutFrames, fadeInFrames, keepNext});
}

void Mixer::setNext(Deck *deck, std::uint64_t after)
{
    send({CommandType::SetNext, deck, after, 0, 0, false});
}

void Mixer::dropNext()
{
    send({CommandType::DropNext, nullptr, 0, 0, 0, false});
}

void Mixer::pause()
{
    send({CommandType::Pause, nullptr, 0, 0, 0, false});
}

void Mixer::resume()
{
    send({CommandType::Resume, nullptr, 0, 0, 0, false});
}

void Mixer::stop(int fadeOutFrames)
{
    send({CommandType::Stop, nullptr, 0, fadeOutFrames, 0, false});
}

void Mixer::pump()
{
    while (m_busy.test_and_set(std::memory_order_acquire)) {
        std::this_thread::yield();
    }
    do {
        passOn();
        drainCommands();
    } while (!m_waiting.empty());
    m_busy.clear(std::memory_order_release);
}

// --- audio thread ---------------------------------------------------------------------------

float Mixer::Voice::envelope() const
{
    // Equal power: unrelated songs keep a constant loudness through the fade.
    const float in = inLength > 0 ? std::sin(phase(inPosition, inLength)) : 1.0F;
    return outLength > 0 ? in * outLevel * std::cos(phase(outPosition, outLength)) : in;
}

void Mixer::Voice::advance()
{
    if (inLength > 0 && ++inPosition >= inLength) {
        inLength = 0;
    }
    if (outLength > 0) {
        ++outPosition;
    }
}

void Mixer::Voice::fadeOut(std::int64_t frames)
{
    if (outLength > 0) {
        if (outLength - outPosition <= frames) {
            return; // already leaving sooner
        }
        outLevel *= std::cos(phase(outPosition, outLength));
    }
    outPosition = 0;
    outLength = std::max<std::int64_t>(frames, 1);
}

void Mixer::post(EventType type, const Deck *deck)
{
    m_events.push({type, deck ? deck->serial : 0, deck ? deck->playback : 0});
    m_posted = true;
}

void Mixer::releaseDeck(Deck *deck)
{
    if (deck) {
        post(EventType::Released, deck);
    }
}

void Mixer::release(Voice &voice)
{
    if (m_current >= 0 && &voice == &m_voices[m_current]) {
        m_current = -1;
    }
    releaseDeck(voice.deck);
    voice = Voice{};
}

void Mixer::releaseEverything()
{
    for (Voice &voice : m_voices) {
        if (voice.deck) {
            release(voice);
        }
    }
}

bool Mixer::isEmpty() const
{
    return std::none_of(m_voices.begin(), m_voices.end(), [](const Voice &voice) { return voice.deck; });
}

void Mixer::drainCommands()
{
    Command command;
    while (m_commands.pop(command)) {
        execute(command);
    }
}

void Mixer::execute(const Command &command)
{
    switch (command.type) {
    case CommandType::Start:
        releaseDeck(m_pending.deck);
        m_pending = command;
        if (!command.keepNext) {
            releaseDeck(m_next);
            m_next = nullptr;
        }
        if (m_pauseGain <= 0.0F) {
            // Leaving a pause by picking another song: the paused one must not blip.
            releaseEverything();
            m_effects.reset();
            m_pauseGain = 1.0F;
        }
        m_pauseWanted = false;
        m_pauseReported = false;
        break;
    case CommandType::SetNext:
        if (m_current < 0 && !m_pending.deck) {
            releaseDeck(command.deck);
        } else if (m_pending.deck ? m_pending.deck->serial != command.after
                                  : m_voices[m_current].deck->serial != command.after) {
            releaseDeck(command.deck);
        } else {
            releaseDeck(m_next);
            m_next = command.deck;
        }
        break;
    case CommandType::DropNext:
        releaseDeck(m_next);
        m_next = nullptr;
        break;
    case CommandType::Pause:
        m_pauseWanted = true;
        break;
    case CommandType::Resume:
        m_pauseWanted = false;
        m_pauseReported = false;
        break;
    case CommandType::Stop:
        releaseDeck(m_pending.deck);
        m_pending = Command{};
        releaseDeck(m_next);
        m_next = nullptr;
        if (m_pauseGain <= 0.0F || command.fadeOut <= 0) {
            releaseEverything();
        }
        for (Voice &voice : m_voices) {
            if (voice.deck) {
                voice.fadeOut(command.fadeOut);
            }
        }
        m_current = -1;
        break;
    }
    m_idleFrames = 0;
    m_idleReported = false;
}

int Mixer::addVoice(Deck *deck, std::int64_t fadeInFrames)
{
    int slot = -1;
    std::int64_t leastLeft = 0;
    for (int i = 0; i < kVoices; ++i) {
        if (!m_voices[i].deck) {
            slot = i;
            break;
        }
        const std::int64_t left = m_voices[i].outLength - m_voices[i].outPosition;
        if (slot < 0 || left < leastLeft) {
            slot = i;
            leastLeft = left;
        }
    }
    if (m_voices[slot].deck) {
        release(m_voices[slot]);
    }
    Voice &voice = m_voices[slot];
    voice.deck = deck;
    voice.gain = deck->gain.load(std::memory_order_relaxed);
    voice.inLength = std::max<std::int64_t>(fadeInFrames, 0);
    return slot;
}

void Mixer::switchToPending()
{
    Deck *deck = m_pending.deck;
    if (!deck || !deck->isReady()) {
        return;
    }
    // Asked only now: a deck that failed is marked so before it is marked as finished.
    if (deck->failed.load(std::memory_order_acquire)) {
        m_pending = Command{};
        post(EventType::Failed, deck);
        releaseDeck(deck);
        return;
    }
    for (Voice &voice : m_voices) {
        if (voice.deck) {
            voice.fadeOut(m_pending.fadeOut);
        }
    }
    m_current = addVoice(deck, m_pending.fadeIn);
    m_pending = Command{};
    post(EventType::Started, deck);
}

void Mixer::startNext(std::int64_t fadeFrames)
{
    Deck *deck = m_next;
    m_next = nullptr;
    if (m_current >= 0) {
        Voice &old = m_voices[m_current];
        if (fadeFrames > 0) {
            old.fadeOut(fadeFrames);
        } else {
            release(old);
        }
    }
    m_current = addVoice(deck, fadeFrames);
    post(EventType::Started, deck);
}

// Returns how many frames can be rendered before the next boundary; 0 means "a boundary was
// just handled, look again".
int Mixer::advanceTransition(int frames)
{
    const bool nextReady = m_next && m_next->isReady();
    if (nextReady && m_next->failed.load(std::memory_order_acquire)) {
        post(EventType::Failed, m_next);
        releaseDeck(m_next);
        m_next = nullptr;
    }
    if (m_current < 0) {
        return frames;
    }

    const Deck *deck = m_voices[m_current].deck;
    // `finished` first: once it is set, everything the ring will ever hold is visible.
    if (!deck->finished.load(std::memory_order_acquire)) {
        return frames;
    }
    const auto left = static_cast<std::int64_t>(deck->ring.readable());

    if (m_next && nextReady) {
        const std::int64_t played = deck->startFrame.load(std::memory_order_relaxed)
            + deck->consumed.load(std::memory_order_relaxed);
        std::int64_t fade = std::min<std::int64_t>(m_crossfade.load(std::memory_order_relaxed), (played + left) / 4);
        if (m_next->finished.load(std::memory_order_acquire)) {
            fade = std::min(fade, static_cast<std::int64_t>(m_next->ring.readable()) / 4);
        }
        if (fade < kShortestFade || left < kShortestFade) {
            fade = 0; // play to the very last frame and continue without a gap
        }
        if (left > fade) {
            return static_cast<int>(std::min<std::int64_t>(frames, left - fade));
        }
        startNext(left);
        return 0;
    }

    if (left > 0) {
        return static_cast<int>(std::min<std::int64_t>(frames, left));
    }
    if (m_next || m_pending.deck) {
        return frames; // the follow-up is still being opened; wait in silence
    }
    post(EventType::Ended, deck);
    release(m_voices[m_current]);
    return 0;
}

void Mixer::mixVoice(Voice &voice, const float *in, float *out, int frames)
{
    const float target = voice.deck->gain.load(std::memory_order_relaxed);
    if (!voice.isFading() && voice.gain == target) {
        if (target == 1.0F) {
            for (int i = 0; i < frames * kChannels; ++i) {
                out[i] += in[i];
            }
        } else {
            for (int i = 0; i < frames * kChannels; ++i) {
                out[i] += in[i] * target;
            }
        }
        return;
    }
    for (int i = 0; i < frames; ++i) {
        voice.gain = std::clamp(target, voice.gain - kGainStep, voice.gain + kGainStep);
        const float gain = voice.gain * voice.envelope();
        out[2 * i] += in[2 * i] * gain;
        out[2 * i + 1] += in[2 * i + 1] * gain;
        voice.advance();
    }
}

void Mixer::mixVoices(float *out, int frames)
{
    for (int index = 0; index < kVoices; ++index) {
        Voice &voice = m_voices[index];
        if (!voice.deck) {
            continue;
        }
        Deck *deck = voice.deck;
        const bool finished = deck->finished.load(std::memory_order_acquire);
        int done = 0;
        while (done < frames) {
            std::size_t available = 0;
            const float *in = deck->ring.peek(static_cast<std::size_t>(frames - done), available);
            if (available == 0) {
                break;
            }
            mixVoice(voice, in, out + done * kChannels, static_cast<int>(available));
            deck->ring.consume(available);
            done += static_cast<int>(available);
        }
        deck->consumed.fetch_add(done, std::memory_order_relaxed);

        if (done < frames && !finished && index == m_current) {
            m_underruns.fetch_add(1, std::memory_order_relaxed);
        }
        // A track that has been replaced gets no new data, so running dry is its end, too.
        const bool drained = index != m_current && (done < frames || (finished && deck->ring.readable() == 0));
        if (voice.isGone() || drained) {
            release(voice);
        }
    }
}

void Mixer::applyMaster(float *out, int frames)
{
    m_effects.process(out, frames);
    if (m_tap.isEnabled()) {
        m_tap.write(out, frames);
    }

    const float volume = m_volumeTarget.load(std::memory_order_relaxed);
    const float pauseTarget = m_pauseWanted ? 0.0F : 1.0F;
    if (volume != 1.0F || m_volume != 1.0F || m_pauseGain != 1.0F || pauseTarget != 1.0F) {
        for (int i = 0; i < frames; ++i) {
            m_volume += (volume - m_volume) * 0.002F;
            if (std::abs(volume - m_volume) < 1.0e-4F) { // any closer and the steps would vanish in rounding
                m_volume = volume;
            }
            m_pauseGain = std::clamp(pauseTarget, m_pauseGain - kPauseStep, m_pauseGain + kPauseStep);
            const float gain = m_volume * m_pauseGain;
            out[2 * i] *= gain;
            out[2 * i + 1] *= gain;
        }
    }

    // Two loud songs or an effect can add up above full scale; this keeps the sum from clipping. It
    // comes last, so whoever does not listen at full volume has room to spare. With some effects it
    // could have work at every beat, and then it has to be slow, or the music would pump.
    const float release = m_effects.isRaisingPeaks() ? kSlowRelease : kLimiterRelease;
    for (int i = 0; i < frames; ++i) {
        float &left = out[2 * i];
        float &right = out[2 * i + 1];
        m_limiter = std::max({m_limiter * release, std::abs(left), std::abs(right)});
        if (m_limiter > 1.0F) {
            left /= m_limiter;
            right /= m_limiter;
        }
    }
}

bool Mixer::render(float *out, int frames)
{
    std::fill_n(out, static_cast<std::size_t>(frames) * kChannels, 0.0F);
    if (m_busy.test_and_set(std::memory_order_acquire)) {
        return false; // only possible while the control thread believes the output is stopped
    }
    drainCommands();
    if (m_pauseGain <= 0.0F || isEmpty()) {
        m_volume = m_volumeTarget.load(std::memory_order_relaxed); // nobody can hear it jump
    }

    if (m_pauseWanted && m_pauseGain <= 0.0F) {
        if (!m_pauseReported) {
            m_pauseReported = true;
            if (m_current < 0) {
                releaseEverything(); // stopped during the pause fade, nothing to come back to
            }
            post(EventType::Paused, nullptr);
        }
        const bool posted = std::exchange(m_posted, false);
        m_busy.clear(std::memory_order_release);
        return posted;
    }

    int done = 0;
    while (done < frames) {
        switchToPending();
        const int run = advanceTransition(frames - done);
        if (run > 0) {
            mixVoices(out + done * kChannels, run);
            done += run;
        }
    }
    applyMaster(out, frames);

    if (isEmpty() && !m_pending.deck && !m_effects.isRinging()) {
        m_idleFrames = std::min(m_idleFrames + frames, 2 * kIdleAfterFrames);
        if (m_idleFrames >= kIdleAfterFrames && !m_idleReported) {
            m_idleReported = true;
            post(EventType::Idle, nullptr);
        }
    } else {
        m_idleFrames = 0;
    }
    const bool posted = std::exchange(m_posted, false);
    m_busy.clear(std::memory_order_release);
    return posted;
}

} // namespace Puls
