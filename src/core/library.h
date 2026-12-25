#pragma once

#include "track.h"

#include <QFile>
#include <QFileSystemWatcher>
#include <QFuture>
#include <QFutureWatcher>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QThreadPool>
#include <QTimer>

#include <atomic>
#include <memory>
#include <vector>

namespace Puls
{

class Database;
struct TagChanges;
struct SoundAnalysis;

// All songs in the music folder, held in memory and mirrored in the database.
class Library : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString root READ root NOTIFY rootChanged)
    Q_PROPERTY(bool available READ isAvailable NOTIFY availableChanged)
    Q_PROPERTY(QString trouble READ trouble NOTIFY availableChanged)
    Q_PROPERTY(bool scanning READ isScanning NOTIFY scanningChanged)
    Q_PROPERTY(int count READ count NOTIFY tracksReset)
    Q_PROPERTY(int analysed READ analysed NOTIFY analysisProgress)
    Q_PROPERTY(int analysisTotal READ analysisTotal NOTIFY analysisProgress)
    Q_PROPERTY(int unanalysed READ unanalysed NOTIFY analysisProgress)

public:
    explicit Library(Database &database, QObject *parent = nullptr);
    ~Library() override;

    void setRoot(const QString &root);
    QString root() const { return m_root; }
    bool isAvailable() const { return m_available; }
    QString trouble() const; // why there is nothing to work with, empty when there is
    bool isScanning() const { return m_scanning; }
    int count() const { return m_present; }

    const Track *track(qint64 id) const;
    const std::vector<Track> &tracks() const { return m_tracks; }
    const std::vector<Track> &guests() const { return m_guests; }
    const Track *findByYoutubeId(const QString &id) const;
    const Track *findByPath(const QString &path) const;
    const Track *findSimilar(const Recording &recording) const; // perhaps under another link
    QString absolutePath(const Track &track) const { return track.isGuest() ? track.path : m_root + u'/' + track.path; }
    bool isThere(const Track &track) const { return track.isGuest() || (!track.missing && m_available); }
    // Volume correction that brings every song to the same loudness, 1 when unknown.
    static float levellingGain(const Track &track);

    // The songs in these files and folders. What the library does not have becomes a guest until the
    // program ends; what is not music is left out.
    QFuture<QList<qint64>> open(const QStringList &files);

    void rescan();
    // The user has picked this folder. Any other time an empty one means that its disk is missing.
    Q_INVOKABLE void choose(const QString &root);
    // These files have been replaced, although neither their time nor their size has to show it. The
    // numbers say when the new versions were made, or 0 if they are what the library already knows.
    void refresh(const QHash<QString, qint64> &files);
    // Measures the loudness, energy and tempo of one song or of all that have not been measured.
    // Nothing is measured unless somebody asks.
    void analyse(qint64 id);
    Q_INVOKABLE void analyseEverything();
    Q_INVOKABLE void cancelAnalysis();
    int analysed() const { return m_analysisDone; }
    int analysisTotal() const { return m_analysisTotal; }
    int unanalysed() const;

    // The file is written on another thread; the result is an empty string or what went wrong.
    QFuture<QString> editTags(qint64 id, const TagChanges &changes);
    Q_INVOKABLE void setRating(qint64 id, int rating);
    Q_INVOKABLE void setFavorite(qint64 id, bool favorite);
    Q_INVOKABLE void setMoods(qint64 id, const QStringList &moods);
    void addPlay(qint64 id, qint64 startedMs, qint64 heardMs, bool complete);

signals:
    void rootChanged();
    void availableChanged();
    void scanningChanged();
    void tracksReset(); // songs were added, removed or moved
    void guestsChanged();
    void trackChanged(qint64 id);
    void scanFinished(int added, int removed);
    void analysisProgress();
    void trackAnalysed(qint64 id);
    void playAdded(qint64 id);

private:
    struct Known
    {
        qint64 id = 0;
        qint64 size = 0;
        qint64 mtime = 0;
        bool missing = false;
        int duration = 0;
        QString title;
        QString youtubeId;
    };
    struct ScanResult
    {
        QString root;
        bool available = false;
        bool chosen = false; // by the user, so it may be empty
        quint64 device = 0; // the file system the root is on, 0 when there is no root
        std::vector<Track> changed; // id 0 for songs never seen before
        QList<qint64> vanished;
        QList<qint64> returned;
        QStringList folders;
    };

    static ScanResult scan(const QString &root, const QHash<QString, Known> &known, bool chosen);
    static std::vector<Track> readOpened(const QStringList &files, const QString &root, const QHash<QString, qint64> &known);
    QList<qint64> welcome(const std::vector<Track> &opened);
    void load();
    void applyScan(const ScanResult &result);
    void watch(const QStringList &folders);
    void checkRoot();
    void store(Track &track);
    Track *find(qint64 id);
    QString rereadTags(qint64 id);
    void analyseNext();
    void finishAnalysis(qint64 id, const std::optional<SoundAnalysis> &analysis, bool gone);

    Database &m_database;
    QString m_root;
    std::vector<Track> m_tracks;
    QHash<qint64, std::size_t> m_index;
    std::vector<Track> m_guests; // the first one has the id -1, the next one -2
    int m_present = 0;
    bool m_available = true;
    quint64 m_device = 0;
    bool m_scanning = false;
    bool m_scanAgain = false;
    bool m_chosen = false; // the root, since the last scan
    QFutureWatcher<ScanResult> m_scanWatcher;
    QFileSystemWatcher m_folderWatcher;
    QFile m_mounts{QStringLiteral("/proc/self/mountinfo")};
    QTimer m_rescanTimer;
    QThreadPool m_editPool; // one edit after another, two of the same song must not overtake each other
    QSet<qint64> m_editedMeanwhile; // while a scan was running

    QThreadPool m_analysisPool;
    std::shared_ptr<std::atomic<bool>> m_analysisCancelled = std::make_shared<std::atomic<bool>>(false);
    QList<qint64> m_analysisQueue; // the last one is next
    QSet<qint64> m_analysisRunning;
    int m_analysisDone = 0;
    int m_analysisTotal = 0;
};

} // namespace Puls
