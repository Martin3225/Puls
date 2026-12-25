#pragma once

#include "audio/engine.h"
#include "playqueue.h"

#include <QHash>
#include <QObject>
#include <QSet>
#include <QSocketNotifier>
#include <QTimer>

#include <cmath>
#include <functional>
#include <memory>
#include <optional>

namespace Puls
{

// Connects the queue with the audio engine. The engine reports what is audible and this class
// follows; it never guesses from timers or positions that a song has changed.
class Player : public QObject, private EngineListener
{
    Q_OBJECT
    Q_PROPERTY(qint64 trackId READ trackId NOTIFY trackChanged)
    Q_PROPERTY(bool playing READ isPlaying NOTIFY playingChanged)
    Q_PROPERTY(double duration READ duration NOTIFY trackChanged)
    Q_PROPERTY(double volume READ volume WRITE setVolume NOTIFY volumeChanged)
    Q_PROPERTY(double crossfade READ crossfade WRITE setCrossfade NOTIFY crossfadeChanged)
    Q_PROPERTY(bool levelling READ levelling WRITE setLevelling NOTIFY levellingChanged)

public:
    struct Playable
    {
        std::string path;
        float gain = 1.0F;
        qint64 duration = 0; // milliseconds
        QString title;
    };
    using Resolver = std::function<std::optional<Playable>(qint64 track)>;

    Player(PlayQueue &queue, Resolver resolver, std::unique_ptr<Output> output, SourceFactory factory,
           Engine::Options options = {}, QObject *parent = nullptr);
    ~Player() override;

    qint64 trackId() const { return m_track; }
    bool isPlaying() const { return m_playing; }
    double duration() const { return static_cast<double>(m_duration) / 1000.0; }
    Q_INVOKABLE double position() const { return m_engine->position(); }

    Q_INVOKABLE void playTracks(const QList<qint64> &tracks, int index);
    // Plays them at once; the rest of the queue comes after them.
    void playNow(const QList<qint64> &tracks);
    Q_INVOKABLE void playRow(int row);
    Q_INVOKABLE void toggle();
    Q_INVOKABLE void play();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void next();
    Q_INVOKABLE void previous();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void seek(double seconds);

    double volume() const { return m_volume; }
    void setVolume(double volume);
    // The scale the ear expects: what a volume does to the samples, as a factor, and the way back.
    static double factorOf(double volume) { return volume * volume * volume; }
    static double volumeFor(double factor) { return std::cbrt(factor); }
    double crossfade() const { return m_crossfade; }
    void setCrossfade(double seconds);
    bool levelling() const { return m_levelling; }
    void setLevelling(bool levelling);

    // Shows the current entry of the queue as paused at a position, e.g. after a restart.
    void cueCurrent(double seconds);
    // The file or the loudness of a song changed.
    void refreshTrack(qint64 track);
    // Files may have been moved, or have come back.
    void refreshFiles();
    // Reports the song in progress as heard. Call before quitting.
    void finish();

    Engine &engine() { return *m_engine; }

signals:
    void trackChanged();
    void playingChanged();
    void volumeChanged();
    void crossfadeChanged();
    void levellingChanged();
    void seeked(double seconds);
    void problem(const QString &message);
    void nothingQueued(); // asked to play with an empty queue
    void heard(qint64 track, qint64 startedMs, qint64 heardMs, bool complete);

private:
    struct Playback
    {
        quint64 entry = 0;
        qint64 track = 0;
        qint64 duration = 0;
        qint64 started = 0;
        double heard = 0.0;
        QString title;
    };

    void playbackStarted(std::uint64_t playback, bool automatic) override;
    void playbackFailed(std::uint64_t playback, const std::string &message) override;
    void playbackHeard(std::uint64_t playback, double seconds, bool last) override;
    void playbackEnded(std::uint64_t playback) override;
    void outputLost() override;

    std::optional<Engine::Request> prepare(const PlayQueue::Entry &entry, double start);
    void startEntry(const PlayQueue::Entry &entry, double start = 0.0, bool paused = false);
    void proceed(const PlayQueue::Entry *entry);
    void lineUpNext(bool force = false);
    void show(const Playback &playback);
    void setPlaying(bool playing);
    void reviveOutput();

    PlayQueue &m_queue;
    Resolver m_resolver;
    std::unique_ptr<Engine> m_engine;
    std::unique_ptr<QSocketNotifier> m_notifier;
    QHash<quint64, Playback> m_playbacks;
    quint64 m_lastPlayback = 0;
    quint64 m_current = 0;
    quint64 m_next = 0;
    qint64 m_track = 0;
    qint64 m_duration = 0;
    bool m_playing = false;
    bool m_starting = false;
    QSet<qint64> m_reported; // songs that could not be played and somebody has been told
    QTimer m_reviveTimer;
    int m_reviveAttempt = 0;
    double m_volume = 1.0;
    double m_crossfade = 0.0;
    bool m_levelling = true;
};

} // namespace Puls
