#include "engine.h"

#include <cassert>
#include <chrono>
#include <cmath>
#include <pthread.h>
#include <sys/eventfd.h>
#include <unistd.h>

namespace Puls
{
namespace
{

constexpr int kChunkFrames = 4096;
constexpr int kSkipFade = kSampleRate / 4;
constexpr int kStartFade = kSampleRate / 200;
constexpr int kSeekFade = kSampleRate / 33;

// Silence trimming, used only together with a crossfade: rips from videos often begin and end
// with seconds of nothing, which would swallow the whole fade.
constexpr float kSilence = 0.0015F;
constexpr std::int64_t kLongestLead = 15 * kSampleRate;
constexpr std::size_t kLongestHeld = 8 * kSampleRate;
constexpr std::size_t kKeptTail = kSampleRate / 10;
constexpr int kKeptLead = kSampleRate / 200;

bool isSilent(const float *frame)
{
    return std::abs(frame[0]) < kSilence && std::abs(frame[1]) < kSilence;
}

std::int64_t nowNs()
{
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

} // namespace

Engine::Engine(std::unique_ptr<Output> output, SourceFactory factory, EngineListener &listener)
    : Engine(std::move(output), std::move(factory), listener, Options{})
{
}

Engine::Engine(std::unique_ptr<Output> output, SourceFactory factory, EngineListener &listener, Options options)
    : m_output(std::move(output))
    , m_factory(std::move(factory))
    , m_listener(listener)
    , m_notify(eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK))
{
    m_output->setRender([this](float *out, int frames) { render(out, frames); });
    m_output->setLostHandler([this] {
        m_lost.store(true, std::memory_order_release);
        eventfd_write(m_notify, 1);
    });
    if (options.decodeThread) {
        m_thread = std::thread([this] { decodeLoop(); });
        pthread_setname_np(m_thread.native_handle(), "puls-decode");
    }
}

Engine::~Engine()
{
    m_output.reset(); // no render() calls from here on
    {
        const std::lock_guard lock(m_mutex);
        m_quit = true;
    }
    m_wake.notify_all();
    if (m_thread.joinable()) {
        m_thread.join();
    }
    close(m_notify);
}

// --- control --------------------------------------------------------------------------------

// The same playback once more, as things are now.
Engine::Request Engine::again(const Job &job)
{
    Request request = job.request;
    request.path = job.path;
    request.gain = job.deck.gain.load(std::memory_order_relaxed);
    return request;
}

Engine::JobPointer Engine::addJob(const Request &request)
{
    auto job = std::make_shared<Job>(++m_lastSerial, request);
    job->trim = m_crossfading.load(std::memory_order_relaxed);
    job->leadDone = request.start > 0.0;
    job->deck.startFrame.store(std::llround(request.start * kSampleRate), std::memory_order_relaxed);
    job->deck.gain.store(request.gain, std::memory_order_relaxed);
    m_jobs.emplace(job->deck.serial, job);
    {
        const std::lock_guard lock(m_mutex);
        m_work.push_back(job);
    }
    m_wake.notify_all();
    return job;
}

void Engine::retire(std::uint64_t serial)
{
    if (const auto found = m_jobs.find(serial); found != m_jobs.end()) {
        found->second->retired.store(true, std::memory_order_relaxed);
    }
}

void Engine::revive(Job &job)
{
    if (job.retired.exchange(false, std::memory_order_relaxed)) {
        const std::lock_guard lock(m_mutex);
        m_wake.notify_all();
    }
}

void Engine::activate()
{
    if (!m_outputActive) {
        m_outputActive = m_output->setActive(true);
    }
    const std::lock_guard lock(m_mutex);
    m_decodeAhead = m_outputActive;
    m_wake.notify_all();
}

void Engine::wakeOutput()
{
    activate();
    if (!m_outputActive) {
        m_listener.outputLost();
    }
}

void Engine::afterCommand()
{
    if (!m_outputActive) {
        m_mixer.pump();
        dispatch();
    }
}

void Engine::startJob(const JobPointer &job, bool keepNext, int fadeOut, int fadeIn)
{
    for (const auto &[serial, other] : m_jobs) {
        if (other != job && !(keepNext && serial == m_nextSerial)) {
            other->retired.store(true, std::memory_order_relaxed);
        }
    }
    if (!keepNext) {
        m_nextSerial = 0;
    }
    m_target = job->deck.serial;
    m_pendingStart = m_target;
    m_playing = true;
    m_mixer.start(&job->deck, fadeOut, fadeIn, keepNext);
    wakeOutput();
    drop(m_cued);
}

void Engine::play(const Request &request)
{
    drop(m_wantedNext);
    startJob(addJob(request), false, kSkipFade, kStartFade);
}

void Engine::cue(const Request &request)
{
    drop(m_wantedNext);
    hold(request, false);
}

// From now on the playback exists only as a request.
void Engine::hold(const Request &request, bool midway)
{
    std::optional<Request> before = std::exchange(m_cued, request);
    m_cuedMidway = midway;
    m_playing = false;
    forgetDecks();
    drop(before);
}

// Forgets a request. If its playback does not exist in any other form, that was its end.
void Engine::drop(std::optional<Request> &held)
{
    const auto dropped = std::exchange(held, std::nullopt);
    if (dropped && !isPlaybackAlive(dropped->playback)) {
        m_listener.playbackHeard(dropped->playback, 0.0, true);
    }
}

void Engine::forgetDecks()
{
    m_target = 0;
    m_pendingStart = 0;
    m_nextSerial = 0;
    for (const auto &[serial, job] : m_jobs) {
        job->retired.store(true, std::memory_order_relaxed);
        job->abandoned = true;
    }
    m_mixer.stop(kSkipFade);
    afterCommand();
}

void Engine::seek(double seconds)
{
    seconds = std::max(0.0, seconds);
    if (m_cued) {
        m_cued->start = seconds;
        return;
    }
    const auto found = m_jobs.find(m_target);
    if (found == m_jobs.end()) {
        return;
    }
    const JobPointer old = found->second;
    Request request = again(*old);
    request.start = seconds;
    if (!m_playing) {
        // What is lined up stays lined up. This has to be written down before the decks go:
        // a playback nothing refers to any more is reported as over.
        if (const auto armed = m_jobs.find(m_nextSerial); !m_wantedNext && armed != m_jobs.end()) {
            m_wantedNext = again(*armed->second);
        }
        hold(request, old->announced);
        return;
    }
    const JobPointer job = addJob(request);
    job->announced = old->announced;
    startJob(job, true, kSeekFade, kSeekFade);
}

// A seek has to open the file again. If that is no longer possible, the track simply goes on: the
// mixer has not let go of the old deck and its file is still open.
bool Engine::undoSeek(std::uint64_t playback)
{
    const auto found = m_jobs.find(m_sounding);
    if (found == m_jobs.end() || found->second->deck.playback != playback || found->second->abandoned) {
        return false;
    }
    m_target = m_sounding;
    revive(*found->second);
    return true;
}

void Engine::setNext(const Request &request)
{
    std::optional<Request> before = std::exchange(m_wantedNext, request);
    if (m_playing) {
        armNext();
    }
    drop(before);
}

void Engine::armNext()
{
    if (!m_wantedNext || m_target == 0) {
        return;
    }
    retire(m_nextSerial);
    const JobPointer job = addJob(*m_wantedNext);
    m_wantedNext.reset();
    m_nextSerial = job->deck.serial;
    m_mixer.setNext(&job->deck, m_target);
    afterCommand();
}

void Engine::clearNext()
{
    drop(m_wantedNext);
    if (m_nextSerial != 0) {
        retire(m_nextSerial);
        m_nextSerial = 0;
        m_mixer.dropNext();
        afterCommand();
    }
}

void Engine::pause()
{
    if (m_playing) {
        m_playing = false;
        m_mixer.pause();
        afterCommand();
    }
}

void Engine::resume()
{
    if (m_playing) {
        return;
    }
    if (m_cued) {
        const JobPointer job = addJob(*m_cued);
        job->announced = m_cuedMidway;
        startJob(job, false, kSkipFade, kStartFade);
        armNext();
        return;
    }
    if (m_target == 0) {
        return;
    }
    m_playing = true;
    m_mixer.resume();
    wakeOutput();
    armNext();
}

void Engine::stop()
{
    m_playing = false;
    drop(m_cued);
    drop(m_wantedNext);
    forgetDecks();
}

double Engine::position() const
{
    if (m_cued) {
        return m_cued->start;
    }
    const auto found = m_jobs.find(m_target);
    if (found == m_jobs.end()) {
        return 0.0;
    }
    const Deck &deck = found->second->deck;
    const std::int64_t start = deck.startFrame.load(std::memory_order_relaxed);
    const std::int64_t frame = start + deck.consumed.load(std::memory_order_relaxed) - m_output->latencyFrames();
    return static_cast<double>(std::max(start, frame)) / kSampleRate;
}

std::uint64_t Engine::currentPlayback() const
{
    if (m_cued) {
        return m_cued->playback;
    }
    const auto found = m_jobs.find(m_target);
    return found == m_jobs.end() ? 0 : found->second->deck.playback;
}

void Engine::setGain(std::uint64_t playback, float gain)
{
    for (const auto &[serial, job] : m_jobs) {
        if (job->deck.playback == playback) {
            job->deck.gain.store(gain, std::memory_order_relaxed);
        }
    }
    for (auto *request : {&m_cued, &m_wantedNext}) {
        if (*request && (*request)->playback == playback) {
            (*request)->gain = gain;
        }
    }
}

void Engine::setPath(std::uint64_t playback, const std::string &path)
{
    for (const auto &[serial, job] : m_jobs) {
        if (job->deck.playback == playback) {
            job->path = path;
        }
    }
    for (auto *request : {&m_cued, &m_wantedNext}) {
        if (*request && (*request)->playback == playback) {
            (*request)->path = path;
        }
    }
}

void Engine::setCrossfade(double seconds)
{
    seconds = std::clamp(seconds, 0.0, static_cast<double>(kMaxCrossfadeSeconds));
    m_crossfading.store(seconds > 0.0, std::memory_order_relaxed);
    m_mixer.setCrossfade(static_cast<int>(seconds * kSampleRate));
}

bool Engine::reviveOutput()
{
    m_outputActive = false;
    if (m_playing) {
        activate();
        return m_outputActive;
    }
    return true;
}

std::uint64_t Engine::audibleTapFrame() const
{
    std::uint32_t before = 0;
    std::uint64_t frame = 0;
    std::int64_t time = 0;
    do {
        before = m_clockSequence.load(std::memory_order_acquire);
        frame = m_clockFrame.load(std::memory_order_relaxed);
        time = m_clockTime.load(std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_acquire);
    } while ((before & 1U) != 0 || before != m_clockSequence.load(std::memory_order_relaxed));

    const std::int64_t elapsed = (nowNs() - time) * kSampleRate / 1'000'000'000;
    const std::int64_t audible = static_cast<std::int64_t>(frame) + elapsed - m_output->latencyFrames();
    return static_cast<std::uint64_t>(
        std::clamp<std::int64_t>(audible, 0, static_cast<std::int64_t>(m_mixer.tap().end())));
}

bool Engine::isPlaybackAlive(std::uint64_t playback) const
{
    if ((m_cued && m_cued->playback == playback) || (m_wantedNext && m_wantedNext->playback == playback)) {
        return true;
    }
    return std::any_of(m_jobs.begin(), m_jobs.end(), [playback](const auto &item) {
        return item.second->deck.playback == playback;
    });
}

double Engine::audibleSeconds(std::uint64_t playback) const
{
    std::int64_t frames = 0;
    for (const auto &[serial, job] : m_jobs) {
        if (job->deck.playback == playback) {
            frames += job->deck.consumed.load(std::memory_order_relaxed);
        }
    }
    return static_cast<double>(frames) / kSampleRate;
}

void Engine::dispatch()
{
    eventfd_t ignored = 0;
    eventfd_read(m_notify, &ignored);
    if (m_lost.exchange(false, std::memory_order_acq_rel)) {
        m_outputActive = false;
        m_listener.outputLost();
    }
    if (m_dispatching) {
        return; // called from a listener; the loop below picks the new events up
    }
    m_dispatching = true;
    Mixer::Event event;
    while (m_mixer.nextEvent(event)) {
        handle(event);
    }
    m_dispatching = false;
}

void Engine::handle(const Mixer::Event &event)
{
    const auto found = m_jobs.find(event.serial);
    const JobPointer job = found == m_jobs.end() ? nullptr : found->second;
    switch (event.type) {
    case Mixer::EventType::Started: {
        m_sounding = event.serial;
        if (event.serial == m_nextSerial) {
            m_nextSerial = 0;
        }
        if (!job || job->abandoned) {
            break;
        }
        if (m_pendingStart != 0 && event.serial != m_pendingStart) {
            // The mixer moved on by itself just before a newer command reached it. The
            // command wins, so a track it was meant to keep in line has to be lined up again.
            if (!job->retired.load(std::memory_order_relaxed)) {
                m_wantedNext = again(*job);
                job->retired.store(true, std::memory_order_relaxed);
                armNext();
            }
            break;
        }
        const bool automatic = m_pendingStart == 0;
        m_pendingStart = 0;
        m_target = event.serial;
        revive(*job); // it may have been written off by a command that arrived too late
        if (!std::exchange(job->announced, true)) {
            m_listener.playbackStarted(event.playback, automatic);
        }
        break;
    }
    case Mixer::EventType::Released: {
        if (!job) {
            break;
        }
        job->retired.store(true, std::memory_order_relaxed);
        {
            const std::lock_guard lock(m_mutex);
            std::erase(m_work, job);
        }
        m_jobs.erase(event.serial);
        if (event.serial == m_nextSerial) {
            m_nextSerial = 0;
        }
        const double seconds = static_cast<double>(job->deck.consumed.load(std::memory_order_relaxed)) / kSampleRate;
        const bool last = !isPlaybackAlive(event.playback);
        if (seconds > 0.0 || last) {
            m_listener.playbackHeard(event.playback, seconds, last);
        }
        break;
    }
    case Mixer::EventType::Failed: {
        if (event.serial == m_nextSerial) {
            m_nextSerial = 0;
        } else if (event.serial == m_pendingStart) {
            m_pendingStart = 0;
            if (undoSeek(event.playback)) {
                break;
            }
        } else {
            break;
        }
        m_listener.playbackFailed(event.playback, job ? job->message : std::string());
        break;
    }
    case Mixer::EventType::Ended:
        if (event.serial == m_target) {
            m_target = 0;
            m_listener.playbackEnded(event.playback);
        }
        break;
    case Mixer::EventType::Paused:
    case Mixer::EventType::Idle:
        if (event.type == Mixer::EventType::Idle ? m_target == 0 : !m_playing) {
            m_output->setActive(false);
            m_outputActive = false;
            const std::lock_guard lock(m_mutex);
            m_decodeAhead = false;
        }
        break;
    }
}

// --- audio thread ---------------------------------------------------------------------------

void Engine::render(float *out, int frames)
{
    if (m_mixer.tap().isEnabled()) {
        const std::uint32_t sequence = m_clockSequence.load(std::memory_order_relaxed);
        m_clockSequence.store(sequence + 1, std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_release);
        m_clockFrame.store(m_mixer.tap().end(), std::memory_order_relaxed);
        m_clockTime.store(nowNs(), std::memory_order_relaxed);
        m_clockSequence.store(sequence + 2, std::memory_order_release);
    }
    if (m_mixer.render(out, frames)) {
        eventfd_write(m_notify, 1);
    }
}

// --- decode thread --------------------------------------------------------------------------

bool Engine::needsData(Job &job)
{
    if (job.deck.finished.load(std::memory_order_relaxed)) {
        return false;
    }
    if (job.retired.load(std::memory_order_relaxed)) {
        // Possibly still audible: it only needs enough to fade out without a click.
        return job.opened && job.deck.ring.readable() < 2 * kSkipFade;
    }
    if (job.deck.ring.readable() < kDeckRefillBelow) {
        job.filling = true;
    }
    if (job.deck.ring.writable() < kChunkFrames + job.held.size() / kChannels) {
        job.filling = false;
    }
    return job.filling;
}

Engine::JobPointer Engine::pickJob()
{
    JobPointer best;
    for (const JobPointer &job : m_work) {
        if (needsData(*job) && (!best || job->deck.ring.readable() < best->deck.ring.readable())) {
            best = job;
        }
    }
    return best;
}

void Engine::decodeLoop()
{
    std::unique_lock lock(m_mutex);
    while (!m_quit) {
        const JobPointer job = pickJob();
        if (job) {
            lock.unlock();
            for (int i = 0; i < 8 && needsData(*job); ++i) {
                feed(*job);
            }
            lock.lock();
            continue;
        }
        // Everything is full. Sleep until the first buffer drops to the refill mark; while
        // paused there is nothing to wait for except a new command.
        double seconds = -1.0;
        if (m_decodeAhead) {
            for (const JobPointer &waiting : m_work) {
                if (waiting->retired.load(std::memory_order_relaxed)
                    || waiting->deck.finished.load(std::memory_order_relaxed)) {
                    continue;
                }
                const double left = (static_cast<double>(waiting->deck.ring.readable()) - kDeckRefillBelow) / kSampleRate;
                seconds = seconds < 0.0 ? std::max(left, 0.05) : std::min(seconds, std::max(left, 0.05));
            }
        }
        if (seconds < 0.0) {
            m_wake.wait(lock);
        } else {
            m_wake.wait_for(lock, std::chrono::duration<double>(seconds));
        }
    }
}

void Engine::decodePending(int chunks)
{
    for (JobPointer job = pickJob(); job && chunks > 0; job = pickJob(), --chunks) {
        feed(*job);
    }
}

void Engine::feed(Job &job)
{
    Deck &deck = job.deck;
    if (!job.opened) {
        job.opened = true;
        job.source = m_factory(job.request.path, job.request.start, job.message);
    }
    float chunk[kChunkFrames * kChannels];
    const int count = job.source ? job.source->read(chunk, kChunkFrames) : 0;
    if (count <= 0) {
        if (!job.source || (!job.decoded && job.request.start <= 0.0)) {
            deck.failed.store(true, std::memory_order_release); // no file, or a file without a sound
        } else if (!job.leadDone && job.skipped > 0) {
            // There is nothing but silence in it. Then that is what somebody wants to hear.
            job.held.assign(static_cast<std::size_t>(job.skipped) * kChannels, 0.0F);
            deck.startFrame.fetch_sub(job.skipped, std::memory_order_relaxed);
            deck.ring.write(job.held.data(), static_cast<std::size_t>(job.skipped));
        } else {
            deck.ring.write(job.held.data(), std::min(job.held.size() / kChannels, kKeptTail));
        }
        job.held.clear();
        job.source.reset();
        deck.finished.store(true, std::memory_order_release);
        return;
    }
    job.decoded = true;
    if (!job.trim) {
        deck.ring.write(chunk, count);
        return;
    }

    int first = 0;
    if (!job.leadDone) {
        while (first < count && isSilent(chunk + first * kChannels)) {
            ++first;
        }
        if (first == count && job.skipped < kLongestLead) {
            job.skipped += count;
            deck.startFrame.fetch_add(count, std::memory_order_relaxed);
            return;
        }
        first = std::max(0, first - kKeptLead);
        deck.startFrame.fetch_add(first, std::memory_order_relaxed);
        job.leadDone = true;
    }
    int last = count;
    while (last > first && isSilent(chunk + (last - 1) * kChannels)) {
        --last;
    }
    if (last > first || job.held.size() / kChannels > kLongestHeld) {
        deck.ring.write(job.held.data(), job.held.size() / kChannels);
        job.held.clear();
        deck.ring.write(chunk + first * kChannels, last - first);
        first = last;
    }
    job.held.insert(job.held.end(), chunk + first * kChannels, chunk + count * kChannels);
}

} // namespace Puls
