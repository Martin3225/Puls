#include "player.h"

#include <QDateTime>

#include <cmath>
#include <utility>

namespace Puls
{
namespace
{

constexpr double kRestartAfter = 3.0; // "previous" within this many seconds goes to the previous song
constexpr double kShortestHeard = 3.0; // shorter listens are not worth remembering
constexpr qint64 kCompleteAfterMs = 240'000;
constexpr int kReviveAttempts = 6;
constexpr int kReviveStep = 500; // milliseconds; every attempt waits longer than the one before

} // namespace

Player::Player(PlayQueue &queue, Resolver resolver, std::unique_ptr<Output> output, SourceFactory factory,
               Engine::Options options, QObject *parent)
    : QObject(parent)
    , m_queue(queue)
    , m_resolver(std::move(resolver))
    , m_engine(std::make_unique<Engine>(std::move(output), std::move(factory), static_cast<EngineListener &>(*this), options))
    , m_notifier(std::make_unique<QSocketNotifier>(m_engine->notifyFd(), QSocketNotifier::Read))
{
    connect(m_notifier.get(), &QSocketNotifier::activated, this, [this] { m_engine->dispatch(); });
    connect(&m_queue, &PlayQueue::changed, this, [this] { lineUpNext(); });
    m_reviveTimer.setSingleShot(true);
    connect(&m_reviveTimer, &QTimer::timeout, this, &Player::reviveOutput);
}

Player::~Player()
{
    m_notifier.reset();
}

// --- commands -------------------------------------------------------------------------------

std::optional<Engine::Request> Player::prepare(const PlayQueue::Entry &entry, double start)
{
    const auto playable = m_resolver(entry.track);
    if (!playable) {
        return std::nullopt;
    }
    const quint64 id = ++m_lastPlayback;
    m_playbacks.insert(id, {entry.id, entry.track, playable->duration, 0, 0.0, playable->title});
    return Engine::Request{id, playable->path, start, m_levelling ? playable->gain : 1.0F};
}

void Player::show(const Playback &playback)
{
    m_track = playback.track;
    m_duration = playback.duration;
    m_engine->setTitle(playback.title.toStdString());
    emit trackChanged();
}

void Player::setPlaying(bool playing)
{
    if (m_playing != playing) {
        m_playing = playing;
        emit playingChanged();
    }
}

void Player::startEntry(const PlayQueue::Entry &wanted, double start, bool paused)
{
    // Files that cannot even be found are passed over right here.
    PlayQueue::Entry entry = wanted;
    std::optional<Engine::Request> request = prepare(entry, start);
    while (!request) {
        m_queue.markBroken(entry.id);
        m_queue.setCurrent(entry.id);
        const PlayQueue::Entry *following = m_queue.following(false);
        if (!following) {
            emit problem(tr("The song cannot be played, the file is missing."));
            stop();
            return;
        }
        entry = *following;
        request = prepare(entry, 0.0);
    }

    m_starting = true; // the queue signals must not line up a follower for the old song
    m_queue.setCurrent(entry.id);
    m_starting = false;
    m_current = request->playback;
    m_next = 0;
    if (paused) {
        m_engine->cue(*request);
    } else {
        m_engine->play(*request);
    }
    show(m_playbacks.value(m_current));
    setPlaying(!paused);
    lineUpNext();
}

// Goes on without anybody asking for it. Whoever has paused in the meantime stays paused.
void Player::proceed(const PlayQueue::Entry *entry)
{
    if (entry) {
        startEntry(*entry, 0.0, !m_playing);
    } else {
        stop();
    }
}

void Player::lineUpNext(bool force)
{
    if (m_starting || m_current == 0) {
        return;
    }
    const PlayQueue::Entry *following = m_queue.following(true);
    if (!force && following && m_next != 0 && m_playbacks.value(m_next).entry == following->id) {
        return;
    }
    m_next = 0;
    while (following) {
        if (const auto request = prepare(*following, 0.0)) {
            m_next = request->playback;
            m_engine->setNext(*request);
            break;
        }
        m_queue.markBroken(following->id);
        following = m_queue.following(true);
    }
    if (m_next == 0) {
        m_engine->clearNext();
    }
    m_playbacks.removeIf([this](const auto &item) {
        return item.key() != m_current && item.key() != m_next && !m_engine->isPlaybackAlive(item.key());
    });
}

void Player::playTracks(const QList<qint64> &tracks, int index)
{
    if (tracks.isEmpty()) {
        return;
    }
    m_starting = true;
    m_queue.assign(tracks, std::clamp<int>(index, 0, static_cast<int>(tracks.size()) - 1));
    m_starting = false;
    startEntry(*m_queue.current());
}

void Player::playNow(const QList<qint64> &tracks)
{
    m_starting = true;
    const int row = m_queue.insertNext(tracks);
    m_starting = false;
    if (!tracks.isEmpty()) {
        playRow(row);
    }
}

void Player::playRow(int row)
{
    if (const PlayQueue::Entry *entry = m_queue.entryAt(row)) {
        startEntry(*entry);
    }
}

void Player::toggle()
{
    if (m_playing) {
        pause();
    } else {
        play();
    }
}

void Player::play()
{
    if (m_playing) {
        return;
    }
    if (m_current != 0) {
        m_engine->resume();
        setPlaying(true);
    } else if (const PlayQueue::Entry *entry = m_queue.current() ? m_queue.current() : m_queue.entryAt(0)) {
        startEntry(*entry);
    } else {
        emit nothingQueued();
    }
}

void Player::pause()
{
    if (m_playing) {
        m_engine->pause();
        setPlaying(false);
    }
}

void Player::next()
{
    if (const PlayQueue::Entry *entry = m_queue.following(false)) {
        startEntry(*entry);
    }
}

void Player::previous()
{
    const PlayQueue::Entry *entry = m_queue.preceding();
    if (!entry || position() > kRestartAfter) {
        seek(0.0);
    } else {
        startEntry(*entry);
    }
}

void Player::stop()
{
    m_current = 0;
    m_next = 0;
    m_engine->stop();
    setPlaying(false);
    if (m_track != 0) {
        m_track = 0;
        m_duration = 0;
        emit trackChanged();
    }
}

void Player::seek(double seconds)
{
    if (m_current == 0) {
        return;
    }
    seconds = std::max(0.0, seconds);
    if (m_duration > 0) {
        // The length is only what the file says. A song that is already past it must not jump back.
        seconds = std::min(seconds, std::max(position(), duration() - 0.05));
    }
    m_engine->seek(seconds);
    emit seeked(seconds);
}

void Player::cueCurrent(double seconds)
{
    if (const PlayQueue::Entry *entry = m_queue.current()) {
        startEntry(*entry, seconds, true);
    }
}

void Player::refreshTrack(qint64 track)
{
    const auto playable = m_resolver(track);
    for (auto item = m_playbacks.begin(); playable && item != m_playbacks.end(); ++item) {
        if (item->track == track) {
            m_engine->setGain(item.key(), m_levelling ? playable->gain : 1.0F);
        }
    }
    if (track == m_track) {
        emit trackChanged();
    }
}

void Player::refreshFiles()
{
    for (auto item = m_playbacks.cbegin(); item != m_playbacks.cend(); ++item) {
        if (const auto playable = m_resolver(item->track)) {
            m_engine->setPath(item.key(), playable->path);
        }
    }
    m_queue.forgive();
}

void Player::finish()
{
    m_engine->stop();
    // The last song has been audible until this very moment.
    const auto left = std::exchange(m_playbacks, {});
    for (auto item = left.cbegin(); item != left.cend(); ++item) {
        m_playbacks.insert(item.key(), item.value());
        playbackHeard(item.key(), m_engine->audibleSeconds(item.key()), true);
    }
    m_current = 0;
    m_next = 0;
    m_playing = false;
}

// --- settings -------------------------------------------------------------------------------

void Player::setVolume(double volume)
{
    volume = std::clamp(volume, 0.0, 1.0);
    m_engine->setVolume(static_cast<float>(volume * volume * volume)); // the scale the ear expects
    if (m_volume != volume) {
        m_volume = volume;
        emit volumeChanged();
    }
}

void Player::setCrossfade(double seconds)
{
    seconds = std::clamp(seconds, 0.0, static_cast<double>(kMaxCrossfadeSeconds));
    if (m_crossfade == seconds) {
        return;
    }
    const bool switched = (m_crossfade > 0.0) != (seconds > 0.0);
    m_crossfade = seconds;
    m_engine->setCrossfade(seconds);
    if (switched) {
        lineUpNext(true); // the buffered song was prepared for the other kind of transition
    }
    emit crossfadeChanged();
}

void Player::setLevelling(bool levelling)
{
    if (m_levelling == levelling) {
        return;
    }
    m_levelling = levelling;
    for (auto item = m_playbacks.cbegin(); item != m_playbacks.cend(); ++item) {
        const auto playable = m_resolver(item->track);
        m_engine->setGain(item.key(), levelling && playable ? playable->gain : 1.0F);
    }
    emit levellingChanged();
}

// --- what the engine reports ----------------------------------------------------------------

void Player::playbackStarted(std::uint64_t playback, bool automatic)
{
    const auto found = m_playbacks.find(playback);
    if (automatic && (found == m_playbacks.end() || !m_queue.entry(found->entry))) {
        // Taken out of the queue in the very moment it began. The queue decides, always.
        m_next = 0;
        proceed(m_queue.following(true));
        return;
    }
    if (found == m_playbacks.end()) {
        return;
    }
    found->started = QDateTime::currentMSecsSinceEpoch();
    m_reported.remove(found->track);
    if (!automatic) {
        return;
    }
    m_next = 0;
    m_current = playback;
    m_starting = true;
    m_queue.setCurrent(found->entry);
    m_starting = false;
    show(*found);
    lineUpNext();
}

void Player::playbackFailed(std::uint64_t playback, const std::string &)
{
    const Playback failed = m_playbacks.value(playback);
    m_queue.markBroken(failed.entry);
    // A song that is only next in line is tried again whenever the library changes. Saying it once
    // is enough then.
    if (playback == m_current || !m_reported.contains(failed.track)) {
        m_reported.insert(failed.track);
        emit problem(tr("Cannot play: %1").arg(failed.title));
    }
    if (playback == m_current) {
        proceed(m_queue.following(false));
    } else {
        lineUpNext(true);
    }
}

void Player::playbackHeard(std::uint64_t playback, double seconds, bool last)
{
    const auto found = m_playbacks.find(playback);
    if (found == m_playbacks.end()) {
        return;
    }
    found->heard += seconds;
    if (!last) {
        return;
    }
    const Playback done = *found;
    m_playbacks.erase(found);
    // Not every file says how long it is.
    const qint64 half = done.duration > 0 ? done.duration / 2 : kCompleteAfterMs;
    if (done.heard >= std::min(kShortestHeard, static_cast<double>(half) / 1000.0) && done.started > 0) {
        const auto heardMs = static_cast<qint64>(std::llround(done.heard * 1000.0));
        emit heard(done.track, done.started, heardMs, heardMs >= std::min(half, kCompleteAfterMs));
    }
}

void Player::playbackEnded(std::uint64_t playback)
{
    if (playback != m_current) {
        return;
    }
    // Normally the follower is lined up long before this; it may have been unreadable.
    if (const PlayQueue::Entry *entry = m_queue.following(true)) {
        proceed(entry);
        return;
    }
    // The end of the queue: be ready to start over.
    m_current = 0;
    m_next = 0;
    if (const PlayQueue::Entry *first = m_queue.entryAt(0)) {
        m_starting = true;
        m_queue.setCurrent(first->id);
        m_starting = false;
        cueCurrent(0.0);
    } else {
        stop();
    }
    setPlaying(false);
}

void Player::outputLost()
{
    if (!m_reviveTimer.isActive()) {
        m_reviveAttempt = 1;
        m_reviveTimer.start(kReviveStep);
    }
}

void Player::reviveOutput()
{
    if (m_engine->reviveOutput()) {
        return;
    }
    if (++m_reviveAttempt <= kReviveAttempts) {
        m_reviveTimer.start(m_reviveAttempt * kReviveStep);
    } else {
        pause();
        emit problem(tr("The sound server PipeWire does not respond."));
    }
}

} // namespace Puls
