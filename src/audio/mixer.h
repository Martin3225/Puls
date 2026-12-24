#pragma once

#include "deck.h"
#include "dsp/effects.h"

#include <array>
#include <deque>
#include <utility>

namespace Puls
{

// Recently rendered audio for the visualiser. Written by the audio thread only while enabled.
class AudioTap
{
public:
    static constexpr std::size_t kFrames = 32768;

    void setEnabled(bool enabled) { m_enabled.store(enabled, std::memory_order_relaxed); }
    bool isEnabled() const { return m_enabled.load(std::memory_order_relaxed); }

    void write(const float *stereo, int frames)
    {
        const std::uint64_t end = m_end.load(std::memory_order_relaxed);
        for (int i = 0; i < frames; ++i) {
            m_samples[(end + i) % kFrames].store(0.5F * (stereo[2 * i] + stereo[2 * i + 1]), std::memory_order_relaxed);
        }
        m_end.store(end + frames, std::memory_order_release);
    }

    std::uint64_t end() const { return m_end.load(std::memory_order_acquire); }
    float sample(std::uint64_t index) const { return m_samples[index % kFrames].load(std::memory_order_relaxed); }

private:
    std::atomic<bool> m_enabled{false};
    std::atomic<std::uint64_t> m_end{0};
    std::array<std::atomic<float>, kFrames> m_samples{};
};

// Turns decks into the output signal. Everything that decides what is audible happens here,
// on the audio thread, with sample accuracy:
//  - a crossfade starts exactly N frames before the end of the current deck,
//  - without a crossfade the next deck follows on the very next sample (gapless),
//  - the deck that follows is always the one handed over by setNext(); the mixer never
//    restarts a deck by itself, so a track cannot repeat by accident.
class Mixer
{
public:
    enum class EventType : std::uint8_t {
        Started, // deck became the current one
        Released, // the mixer no longer touches the deck
        Failed, // deck could not be decoded and was skipped
        Ended, // current deck finished and nothing follows
        Paused, // pause fade finished
        Idle, // nothing has been playing for a while
    };

    struct Event
    {
        EventType type = EventType::Idle;
        std::uint64_t serial = 0;
        std::uint64_t playback = 0;
    };

    // --- control thread ---
    // Switches to the deck as soon as it has data; until then the old audio keeps playing.
    void start(Deck *deck, int fadeOutFrames, int fadeInFrames, bool keepNext);
    // `after` is the deck this one should follow. If the mixer has already moved on, the
    // request is stale and the deck comes straight back as Released.
    void setNext(Deck *deck, std::uint64_t after);
    void dropNext();
    void pause();
    void resume();
    void stop(int fadeOutFrames);
    bool nextEvent(Event &event);
    // Runs queued commands while the output is not calling render().
    void pump();

    void setVolume(float linear) { m_volumeTarget.store(linear, std::memory_order_relaxed); }
    void setCrossfade(int frames) { m_crossfade.store(frames, std::memory_order_relaxed); }
    void setSound(const Sound &sound) { m_effects.set(sound); }
    const Effects &effects() const { return m_effects; }
    std::uint64_t underruns() const { return m_underruns.load(std::memory_order_relaxed); }
    AudioTap &tap() { return m_tap; }
    const AudioTap &tap() const { return m_tap; }

    // --- audio thread ---
    // Returns true when there are new events to collect.
    bool render(float *out, int frames);

private:
    enum class CommandType : std::uint8_t { Start, SetNext, DropNext, Pause, Resume, Stop };
    struct Command
    {
        CommandType type = CommandType::Pause;
        Deck *deck = nullptr;
        std::uint64_t after = 0;
        int fadeOut = 0;
        int fadeIn = 0;
        bool keepNext = false;
    };

    struct Voice
    {
        Deck *deck = nullptr;
        // The two fades know nothing about each other: a track can be sent away while it is
        // still coming in, and that must not freeze it at the level it has reached.
        std::int64_t inPosition = 0;
        std::int64_t inLength = 0; // 0: completely in
        std::int64_t outPosition = 0;
        std::int64_t outLength = 0; // 0: staying
        float outLevel = 1.0F; // where the fade-out began
        float gain = 1.0F;

        bool isFading() const { return inLength > 0 || outLength > 0; }
        bool isGone() const { return outLength > 0 && outPosition >= outLength; }
        float envelope() const;
        void advance();
        void fadeOut(std::int64_t frames);
    };

    static constexpr int kVoices = 8;

    void send(const Command &command);
    void passOn();
    void drainCommands();
    void execute(const Command &command);
    void switchToPending();
    int advanceTransition(int frames);
    void startNext(std::int64_t fadeFrames);
    int addVoice(Deck *deck, std::int64_t fadeInFrames);
    void mixVoices(float *out, int frames);
    void mixVoice(Voice &voice, const float *in, float *out, int frames);
    void applyMaster(float *out, int frames);
    void release(Voice &voice);
    void releaseDeck(Deck *deck);
    void releaseEverything();
    bool isEmpty() const;
    void post(EventType type, const Deck *deck);

    std::deque<Command> m_waiting; // control thread only: what the queue has had no room for yet
    MessageQueue<Command, 256> m_commands;
    MessageQueue<Event, 1024> m_events;
    std::atomic<float> m_volumeTarget{1.0F};
    std::atomic<int> m_crossfade{0};
    std::atomic<std::uint64_t> m_underruns{0};
    std::atomic_flag m_busy = ATOMIC_FLAG_INIT;
    AudioTap m_tap;
    Effects m_effects;

    // Audio thread state.
    std::array<Voice, kVoices> m_voices{};
    int m_current = -1;
    Deck *m_next = nullptr;
    Command m_pending;
    bool m_pauseWanted = false;
    bool m_pauseReported = false;
    float m_pauseGain = 1.0F;
    float m_volume = 1.0F;
    float m_limiter = 0.0F;
    int m_idleFrames = 0;
    bool m_idleReported = false;
    bool m_posted = false;
};

} // namespace Puls
