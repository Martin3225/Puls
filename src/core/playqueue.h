#pragma once

#include "trackmodel.h"

#include <QList>

#include <vector>

namespace Puls
{

// The list of songs being played. What is on screen is exactly what will play, top to bottom:
// shuffling reorders the list itself instead of keeping a second, hidden order.
class PlayQueue : public TrackModel
{
    Q_OBJECT
    Q_PROPERTY(int currentIndex READ currentIndex NOTIFY currentIndexChanged)
    Q_PROPERTY(bool shuffled READ isShuffled WRITE setShuffled NOTIFY modeChanged)
    Q_PROPERTY(Repeat repeat READ repeat WRITE setRepeat NOTIFY modeChanged)
    Q_PROPERTY(qint64 nextTrack READ nextTrack NOTIFY nextTrackChanged)

public:
    enum class Repeat { Off, All, One };
    Q_ENUM(Repeat)

    struct Entry
    {
        quint64 id = 0; // unique, also when the same song is in the queue twice
        qint64 track = 0;
        double order = 0.0; // place in the unshuffled list
        bool broken = false; // could not be played, skip it
    };

    explicit PlayQueue(Library *library = nullptr, QObject *parent = nullptr);

    int size() const override { return static_cast<int>(m_entries.size()); }
    qint64 trackAt(int row) const override;

    void assign(const QList<qint64> &tracks, int start);
    // Returns the row of the first one.
    Q_INVOKABLE int insertNext(const QList<qint64> &tracks);
    Q_INVOKABLE void append(const QList<qint64> &tracks);
    Q_INVOKABLE void removeAt(int row);
    Q_INVOKABLE void move(int from, int to);
    // Leaves only the song that is playing.
    Q_INVOKABLE void clearOthers();

    int currentIndex() const { return m_current; }
    const Entry *entryAt(int row) const;
    const Entry *entry(quint64 id) const;
    const Entry *current() const { return entryAt(m_current); }
    bool setCurrent(quint64 id);
    void markBroken(quint64 id);
    // Whatever could not be played gets another chance.
    void forgive();

    // What plays after the current song. `automatic` is the end of a song, as opposed to
    // somebody pressing "next"; only the former honours Repeat::One.
    const Entry *following(bool automatic) const;
    const Entry *preceding() const;
    qint64 nextTrack() const;

    bool isShuffled() const { return m_shuffled; }
    void setShuffled(bool shuffled);
    Repeat repeat() const { return m_repeat; }
    void setRepeat(Repeat repeat);
    // Off, the whole queue, one song.
    Q_INVOKABLE void cycleRepeat();

    QVariantMap save() const;
    // False when the song that was current is gone; the one that came after it takes its place.
    bool restore(const QVariantMap &state);

signals:
    void currentIndexChanged();
    void modeChanged();
    void changed(); // whatever may influence what plays next
    void nextTrackChanged(); // or may have

private:
    void insert(int row, const QList<qint64> &tracks, double order, double step);
    void updateCurrent(int row);
    void shuffleRest();

    std::vector<Entry> m_entries;
    quint64 m_lastId = 0;
    int m_current = -1;
    int m_resumeAt = 0; // where to go on when the current song was taken out of the queue
    bool m_shuffled = false;
    Repeat m_repeat = Repeat::Off;
};

} // namespace Puls
