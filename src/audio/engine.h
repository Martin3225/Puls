#pragma once

#include "mixer.h"
#include "output.h"
#include "source.h"

#include <condition_variable>
#include <cstdint>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace Puls
{

// Receives what actually happened in the audio, in order, on the control thread.
class EngineListener
{
public:
    virtual ~EngineListener() = default;
    // `automatic`: it followed the previous track by itself, nobody pressed anything.
    virtual void playbackStarted(std::uint64_t playback, bool automatic) = 0;
    virtual void playbackFailed(std::uint64_t playback, const std::string &message) = 0;
    // `seconds` of the playback have been audible. `last`: this playback is over for good, which
    // is said exactly once about every playback the engine has ever been given.
    virtual void playbackHeard(std::uint64_t playback, double seconds, bool last) = 0;
    // Finished and nothing was lined up to follow.
    virtual void playbackEnded(std::uint64_t playback) = 0;
    virtual void outputLost() = 0;
};

// Control-side face of the audio core. All methods belong to one thread (the GUI thread).
class Engine
{
public:
    // One playback of one track. Playing a track again, even on repeat, needs a new id.
    struct Request
    {
        std::uint64_t playback = 0;
        std::string path;
        double start = 0.0;
        float gain = 1.0F;
    };

    struct Options
    {
        bool decodeThread = true; // tests decode synchronously through decodePending()
    };

    Engine(std::unique_ptr<Output> output, SourceFactory factory, EngineListener &listener, Options options);
    Engine(std::unique_ptr<Output> output, SourceFactory factory, EngineListener &listener);
    ~Engine();
    Engine(const Engine &) = delete;
    Engine &operator=(const Engine &) = delete;

    void play(const Request &request);
    // Remembers what to play without touching the audio device.
    void cue(const Request &request);
    void seek(double seconds);
    // What follows the current playback. Replaces any earlier choice.
    void setNext(const Request &request);
    void clearNext();
    void pause();
    void resume();
    void stop();

    bool isPlaying() const { return m_playing; }
    double position() const;
    std::uint64_t currentPlayback() const;
    // Whether the playback is audible, buffered or waiting for its turn.
    bool isPlaybackAlive(std::uint64_t playback) const;
    // How much of the playback has been heard so far and not been reported yet.
    double audibleSeconds(std::uint64_t playback) const;
    void setGain(std::uint64_t playback, float gain);
    // The file has been moved. What is open stays open, but a seek has to find it again.
    void setPath(std::uint64_t playback, const std::string &path);
    void setVolume(float linear) { m_mixer.setVolume(linear); }
    void setCrossfade(double seconds);
    void setSound(const Sound &sound) { m_mixer.setSound(sound); }
    // By how much the equalizer and the effects turn the music down to keep it as loud as it was.
    float loudnessCorrection() const { return m_mixer.effects().correction(); }
    void setTitle(const std::string &title) { m_output->setTitle(title); }
    bool reviveOutput();

    AudioTap &tap() { return m_mixer.tap(); }
    // Index into the tap of the sample that is leaving the speakers right now.
    std::uint64_t audibleTapFrame() const;
    std::uint64_t underruns() const { return m_mixer.underruns(); }

    // Readable whenever dispatch() has something to do.
    int notifyFd() const { return m_notify; }
    void dispatch();

    // Test hooks.
    void render(float *out, int frames);
    void decodePending(int chunks = std::numeric_limits<int>::max());
    std::size_t liveDecks() const { return m_jobs.size(); }

private:
    struct Job
    {
        Job(std::uint64_t serial, const Request &wanted)
            : deck(serial, wanted.playback)
            , request(wanted)
            , path(wanted.path)
        {
        }

        Deck deck;
        const Request request; // both threads read it
        std::string path; // where the file is now
        bool announced = false; // the listener knows this playback has started
        bool abandoned = false; // stopped or cued away; whatever it still reports is history
        std::atomic<bool> retired{false};
        // Decode thread only.
        std::unique_ptr<AudioSource> source;
        bool opened = false;
        bool filling = true;
        bool decoded = false; // there has been some sound
        bool trim = false;
        bool leadDone = false;
        std::vector<float> held; // silence that may turn out to be the end of the track
        std::int64_t skipped = 0;
        std::string message;
    };
    using JobPointer = std::shared_ptr<Job>;

    static Request again(const Job &job);
    JobPointer addJob(const Request &request);
    void startJob(const JobPointer &job, bool keepNext, int fadeOut, int fadeIn);
    void retire(std::uint64_t serial);
    void revive(Job &job);
    bool undoSeek(std::uint64_t playback);
    void hold(const Request &request, bool midway);
    void drop(std::optional<Request> &held);
    void forgetDecks();
    void armNext();
    void activate();
    void wakeOutput();
    void afterCommand();
    void handle(const Mixer::Event &event);

    void decodeLoop();
    JobPointer pickJob();
    static bool needsData(Job &job);
    void feed(Job &job);

    std::unique_ptr<Output> m_output;
    SourceFactory m_factory;
    EngineListener &m_listener;
    Mixer m_mixer;
    int m_notify = -1;

    std::unordered_map<std::uint64_t, JobPointer> m_jobs; // by deck serial
    std::uint64_t m_lastSerial = 0;
    std::uint64_t m_target = 0; // deck that is, or is about to be, the current one
    std::uint64_t m_pendingStart = 0; // started by a command the mixer has not confirmed yet
    std::uint64_t m_nextSerial = 0;
    std::uint64_t m_sounding = 0; // the last one the mixer has started
    std::optional<Request> m_cued;
    bool m_cuedMidway = false; // the cued playback has already been announced and partly heard
    std::optional<Request> m_wantedNext;
    bool m_playing = false;
    bool m_outputActive = false;
    bool m_dispatching = false;
    std::atomic<bool> m_lost{false};
    std::atomic<bool> m_crossfading{false};

    // Clock of the last render call, guarded by a sequence counter.
    std::atomic<std::uint32_t> m_clockSequence{0};
    std::atomic<std::uint64_t> m_clockFrame{0};
    std::atomic<std::int64_t> m_clockTime{0};

    std::thread m_thread;
    std::mutex m_mutex; // guards m_work, m_quit, m_decodeAhead
    std::condition_variable m_wake;
    std::vector<JobPointer> m_work;
    bool m_quit = false;
    bool m_decodeAhead = false; // audio is being consumed, so buffers need topping up
};

} // namespace Puls
