#include "library.h"

#include "database.h"
#include "dsp/analysis.h"
#include "moods.h"
#include "sync.h"
#include "tagio.h"

#include <QCollator>
#include <QDateTime>
#include <QDirIterator>
#include <QFile>
#include <QPointer>
#include <QRegularExpression>
#include <QSocketNotifier>
#include <QtConcurrentMap>
#include <QtConcurrentRun>

#include <algorithm>
#include <cmath>
#include <optional>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

namespace Puls
{
namespace
{

constexpr double kTargetLoudness = -14.0;

bool isAudioFile(const QString &name)
{
    static const QSet<QString> suffixes{"mp3", "m4a", "aac", "opus", "ogg", "oga", "flac", "wav", "wv", "aiff", "aif", "mka"};
    return suffixes.contains(name.section(u'.', -1).toLower());
}

bool statFile(const QString &file, qint64 &size, qint64 &mtime)
{
    struct stat info{};
    if (::stat(QFile::encodeName(file).constData(), &info) != 0) {
        return false;
    }
    size = info.st_size;
    mtime = static_cast<qint64>(info.st_mtim.tv_sec) * 1'000'000'000 + info.st_mtim.tv_nsec;
    return true;
}

// A hidden copy that a tag edit or a download needs for a moment. After an hour nobody does; the
// program must have been killed. The time of the file itself is that of the song it belongs to.
bool isLeftover(const QFileInfo &info)
{
    static const QRegularExpression name(QStringLiteral("^\\.puls-[0-9a-z]+\\.[0-9a-z]+$"), QRegularExpression::CaseInsensitiveOption);
    return info.isFile() && !info.isSymLink() && name.match(info.fileName()).hasMatch()
        && info.metadataChangeTime().secsTo(QDateTime::currentDateTime()) > 3600;
}

quint64 deviceOf(const QString &folder)
{
    struct stat info{};
    return ::stat(QFile::encodeName(folder).constData(), &info) == 0 ? info.st_dev : 0;
}

} // namespace

Library::Library(Database &database, QObject *parent)
    : QObject(parent)
    , m_database(database)
{
    m_rescanTimer.setSingleShot(true);
    m_rescanTimer.setInterval(1500);
    connect(&m_rescanTimer, &QTimer::timeout, this, &Library::rescan);
    connect(&m_folderWatcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString &folder) {
        if (folder == m_root || folder.startsWith(m_root + u'/')) {
            m_rescanTimer.start();
        } else {
            checkRoot(); // something has happened above it
        }
    });
    // Disks come and go. The kernel says so by itself, nobody has to ask again and again.
    if (m_mounts.open(QIODevice::ReadOnly)) {
        const auto *notifier = new QSocketNotifier(m_mounts.handle(), QSocketNotifier::Exception, this);
        connect(notifier, &QSocketNotifier::activated, this, &Library::checkRoot);
    }
    connect(&m_scanWatcher, &QFutureWatcher<ScanResult>::finished, this, [this] { applyScan(m_scanWatcher.result()); });
    m_analysisPool.setMaxThreadCount(2); // it may take longer, but nobody should notice it
    m_editPool.setMaxThreadCount(1);
    load();
}

Library::~Library()
{
    m_analysisCancelled->store(true);
    m_analysisPool.clear();
    m_analysisPool.waitForDone();
    m_scanWatcher.waitForFinished();
}

void Library::load()
{
    Statement query = m_database.prepare(
        "SELECT id, path, size, mtime, title, artist, album, album_artist, genre, year, track_number, link, youtube_id, "
        "duration, bitrate, sample_rate, codec, has_cover, missing, rating, favorite, moods, analysis, loudness, peak, "
        "energy, brightness, tempo, "
        "(SELECT COUNT(*) FROM plays WHERE track = tracks.id AND complete), "
        "(SELECT MAX(started) FROM plays WHERE track = tracks.id AND complete) FROM tracks");
    while (query.step()) {
        int column = 0;
        Track track;
        track.id = query.integer(column++);
        track.path = query.text(column++);
        track.size = query.integer(column++);
        track.mtime = query.integer(column++);
        track.title = query.text(column++);
        track.artist = query.text(column++);
        track.album = query.text(column++);
        track.albumArtist = query.text(column++);
        track.genre = query.text(column++);
        track.year = static_cast<int>(query.integer(column++));
        track.trackNumber = static_cast<int>(query.integer(column++));
        track.link = query.text(column++);
        track.youtubeId = query.text(column++);
        track.duration = static_cast<int>(query.integer(column++));
        track.bitrate = static_cast<int>(query.integer(column++));
        track.sampleRate = static_cast<int>(query.integer(column++));
        track.codec = query.text(column++);
        track.hasCover = query.integer(column++) != 0;
        track.missing = query.integer(column++) != 0;
        track.rating = static_cast<int>(query.integer(column++));
        track.favorite = query.integer(column++) != 0;
        track.moods = Moods::known(query.text(column++).split(u'\n', Qt::SkipEmptyParts));
        track.analysis = static_cast<int>(query.integer(column++));
        track.loudness = query.real(column++);
        track.peak = query.real(column++);
        track.energy = query.real(column++);
        track.brightness = query.real(column++);
        track.tempo = query.real(column++);
        track.playCount = static_cast<int>(query.integer(column++));
        track.lastPlayed = query.integer(column++);
        track.updateSearchText();
        m_present += track.missing ? 0 : 1;
        m_index.insert(track.id, m_tracks.size());
        m_tracks.push_back(std::move(track));
    }
}

void Library::setRoot(const QString &root)
{
    const QString clean = QDir::cleanPath(root);
    if (clean == m_root) {
        return;
    }
    m_root = clean;
    emit rootChanged();
    emit availableChanged(); // there is something to say about another folder now
    rescan();
}

QString Library::trouble() const
{
    if (m_root.isEmpty()) {
        return tr("First choose your music folder in Settings.");
    }
    if (m_available) {
        return {};
    }
    return QDir(m_root).exists() ? tr("The music folder is empty, its disk is probably not connected. If it is meant to be empty, choose it again in Settings.")
                                 : tr("The music folder is not available now.");
}

void Library::choose(const QString &root)
{
    m_chosen = true;
    if (QDir::cleanPath(root) == m_root) {
        rescan();
    } else {
        setRoot(root);
    }
}

Track *Library::find(qint64 id)
{
    if (id < 0) {
        const auto place = static_cast<std::size_t>(-id - 1);
        return place < m_guests.size() ? &m_guests[place] : nullptr;
    }
    const auto found = m_index.constFind(id);
    return found == m_index.constEnd() ? nullptr : &m_tracks[*found];
}

const Track *Library::track(qint64 id) const
{
    return const_cast<Library *>(this)->find(id);
}

const Track *Library::findByYoutubeId(const QString &id) const
{
    const auto found = std::find_if(m_tracks.begin(), m_tracks.end(), [&id](const Track &track) {
        return !track.missing && track.youtubeId == id;
    });
    return id.isEmpty() || found == m_tracks.end() ? nullptr : &*found;
}

const Track *Library::findByPath(const QString &path) const
{
    const auto found = std::find_if(m_tracks.begin(), m_tracks.end(), [&path](const Track &track) {
        return !track.missing && track.path == path;
    });
    return found == m_tracks.end() ? nullptr : &*found;
}

const Track *Library::findSimilar(const Recording &recording) const
{
    const auto found = std::find_if(m_tracks.begin(), m_tracks.end(), [&recording](const Track &track) {
        const double seconds = track.duration / 1000.0;
        return !track.missing && recording.isAsLongAs(seconds) && recording.isSameAs(track.shownTitle(), track.shownArtist(), seconds);
    });
    return found == m_tracks.end() ? nullptr : &*found;
}

float Library::levellingGain(const Track &track)
{
    if (track.analysis == 0 || track.loudness <= -60.0) {
        return 1.0F;
    }
    double gain = std::pow(10.0, (kTargetLoudness - track.loudness) / 20.0);
    if (gain > 1.0 && track.peak > 0.0) {
        gain = std::clamp(0.97 / track.peak, 1.0, gain); // quiet songs are raised only as far as they fit
    }
    return static_cast<float>(gain);
}

// --- scanning -------------------------------------------------------------------------------

void Library::rescan()
{
    if (m_root.isEmpty()) {
        return;
    }
    if (m_scanning) {
        m_scanAgain = true;
        return;
    }
    m_scanning = true;
    emit scanningChanged();
    QHash<QString, Known> known;
    known.reserve(static_cast<qsizetype>(m_tracks.size()));
    for (const Track &track : m_tracks) {
        known.insert(track.path, {track.id, track.size, track.mtime, track.missing, track.duration, track.title, track.youtubeId});
    }
    m_scanWatcher.setFuture(QtConcurrent::run(&Library::scan, m_root, known, m_chosen));
}

// Whether the folder has appeared, disappeared or become a different one.
void Library::checkRoot()
{
    if (!m_root.isEmpty() && (!m_available || deviceOf(m_root) != m_device)) {
        m_rescanTimer.start();
    }
}

void Library::watch(const QStringList &folders)
{
    const QStringList before = m_folderWatcher.directories();
    const QSet<QString> watched(before.begin(), before.end());
    const QSet<QString> wanted(folders.begin(), folders.end());
    if (const QSet<QString> gone = watched - wanted; !gone.isEmpty()) {
        m_folderWatcher.removePaths(gone.values());
    }
    if (const QSet<QString> fresh = wanted - watched; !fresh.isEmpty()) {
        m_folderWatcher.addPaths(fresh.values());
    }
}

Library::ScanResult Library::scan(const QString &root, const QHash<QString, Known> &known, bool chosen)
{
    ScanResult result;
    result.root = root;
    result.chosen = chosen;
    result.device = deviceOf(root);
    // The nearest folder above tells when the root appears or gets another name.
    QString above = root;
    do {
        above = QFileInfo(above).path();
    } while (!QFileInfo(above).isDir());
    result.folders.append(above);
    result.available = QDir(root).exists();
    if (!result.available) {
        return result;
    }

    QSet<QString> seen;
    std::vector<Track> candidates;
    result.folders.append(root);
    QDirIterator iterator(root, QDir::Files | QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot | QDir::Readable,
                          QDirIterator::Subdirectories);
    while (iterator.hasNext()) {
        const QFileInfo info = iterator.nextFileInfo();
        const QString path = info.filePath().mid(root.size() + 1);
        if (!isSyncable(path)) {
            // "... Title.m4a" is a song, ".tempa_1.m4a" is not; the same rule as for the phone
            if (isLeftover(info)) {
                QFile::remove(info.filePath());
            }
            continue;
        }
        if (info.isDir()) {
            result.folders.append(info.filePath());
            continue;
        }
        if (!isAudioFile(info.fileName())) {
            continue;
        }
        Track track;
        track.path = path;
        if (!statFile(info.filePath(), track.size, track.mtime) || track.size == 0) {
            continue;
        }
        const auto old = known.constFind(track.path);
        if (old != known.constEnd() && old->size == track.size && old->mtime == track.mtime) {
            seen.insert(track.path);
            if (old->missing) {
                result.returned.append(old->id);
            }
            continue;
        }
        track.id = old == known.constEnd() ? 0 : old->id;
        candidates.push_back(std::move(track));
    }

    QtConcurrent::blockingMap(candidates, [&root](Track &track) {
        if (!readTags(root + u'/' + track.path, track)) {
            track.size = -1;
        }
    });
    for (Track &track : candidates) {
        if (track.size >= 0) {
            seen.insert(track.path);
            result.changed.push_back(std::move(track));
        }
    }
    if (seen.isEmpty() && !chosen && std::any_of(known.begin(), known.end(), [](const Known &song) { return !song.missing; })) {
        result.available = false; // an empty mount point, not a deleted collection
        return result;
    }

    // Moved or renamed songs keep their statistics. Two copies of one song may look the same, so those
    // that are as old as they were find their places first.
    QSet<qint64> moved;
    for (const bool sameAge : {true, false}) {
        for (auto item = known.cbegin(); item != known.cend(); ++item) {
            if (item->missing || seen.contains(item.key()) || moved.contains(item->id)) {
                continue;
            }
            const auto place = std::find_if(result.changed.begin(), result.changed.end(), [&item, sameAge](const Track &track) {
                return track.id == 0 && (!sameAge || track.mtime == item->mtime)
                    && ((!item->youtubeId.isEmpty() && track.youtubeId == item->youtubeId)
                        || (track.size == item->size && track.duration == item->duration && track.title == item->title));
            });
            if (place != result.changed.end()) {
                place->id = item->id;
                moved.insert(item->id);
            } else if (!sameAge) {
                result.vanished.append(item->id);
            }
        }
    }
    return result;
}

void Library::store(Track &track)
{
    if (track.id == 0) {
        m_database.run("INSERT INTO tracks (path, size, mtime) VALUES (?, ?, ?)", track.path, track.size, track.mtime);
        track.id = m_database.lastInsertId();
    }
    m_database.run("UPDATE tracks SET path = ?, size = ?, mtime = ?, title = ?, artist = ?, album = ?, album_artist = ?, "
                   "genre = ?, year = ?, track_number = ?, link = ?, youtube_id = ?, duration = ?, bitrate = ?, "
                   "sample_rate = ?, codec = ?, has_cover = ?, missing = 0 WHERE id = ?",
                   track.path, track.size, track.mtime, track.title, track.artist, track.album, track.albumArtist,
                   track.genre, track.year, track.trackNumber, track.link, track.youtubeId, track.duration, track.bitrate,
                   track.sampleRate, track.codec, track.hasCover, track.id);
}

void Library::applyScan(const ScanResult &result)
{
    m_scanning = false;
    const QSet<qint64> edited = std::exchange(m_editedMeanwhile, {});
    if (result.root == m_root) {
        m_chosen = m_chosen && !result.chosen;
        if (m_available != result.available) {
            m_available = result.available;
            emit availableChanged();
        }
        int added = 0;
        if (result.available && (!result.changed.empty() || !result.vanished.isEmpty() || !result.returned.isEmpty())) {
            std::vector<Track> changed;
            const bool stored = m_database.attempt([&] {
                Database::Transaction transaction(m_database);
                for (Track track : result.changed) {
                    if (track.id == 0) {
                        ++added;
                        // The path may belong to a row that was marked as missing long ago.
                        Statement query = m_database.prepare("SELECT id FROM tracks WHERE path = ?");
                        if (query.bind(track.path).step()) {
                            track.id = query.integer(0);
                        }
                    } else if (edited.contains(track.id)) {
                        continue; // the scan may have read what the edit has changed since then
                    }
                    store(track);
                    if (const Track *old = find(track.id)) {
                        track.rating = old->rating;
                        track.favorite = old->favorite;
                        track.moods = old->moods;
                        track.playCount = old->playCount;
                        track.lastPlayed = old->lastPlayed;
                        if (track.duration == old->duration) {
                            track.analysis = old->analysis;
                            track.loudness = old->loudness;
                            track.peak = old->peak;
                            track.energy = old->energy;
                            track.brightness = old->brightness;
                            track.tempo = old->tempo;
                        } else {
                            m_database.run("UPDATE tracks SET analysis = 0 WHERE id = ?", track.id);
                        }
                    }
                    changed.push_back(std::move(track));
                }
                for (const auto &[ids, missing] : {std::pair(result.vanished, true), std::pair(result.returned, false)}) {
                    for (const qint64 id : ids) {
                        m_database.run("UPDATE tracks SET missing = ? WHERE id = ?", missing, id);
                    }
                }
                transaction.commit();
            });
            // What the database has refused would have no id, so it does not count here either.
            if (stored) {
                for (Track &track : changed) {
                    if (Track *old = find(track.id)) {
                        *old = std::move(track);
                    } else {
                        m_index.insert(track.id, m_tracks.size());
                        m_tracks.push_back(std::move(track));
                    }
                }
                for (const auto &[ids, missing] : {std::pair(result.vanished, true), std::pair(result.returned, false)}) {
                    for (const qint64 id : ids) {
                        find(id)->missing = missing;
                    }
                }
                m_present = static_cast<int>(
                    std::count_if(m_tracks.begin(), m_tracks.end(), [](const Track &track) { return !track.missing; }));
                emit tracksReset();
            } else {
                added = 0;
            }
        }
        m_device = result.device;
        watch(result.folders);
        emit scanFinished(added, static_cast<int>(result.vanished.size()));
    }
    emit scanningChanged();
    if (m_scanAgain || result.root != m_root) {
        m_scanAgain = false;
        rescan();
    }
}

// --- opened files ---------------------------------------------------------------------------

QFuture<QList<qint64>> Library::open(const QStringList &files)
{
    QHash<QString, qint64> known;
    for (const Track &track : m_tracks) {
        if (isThere(track)) {
            known.insert(track.path, track.id);
        }
    }
    return QtConcurrent::run(&Library::readOpened, files, m_root, known).then(this, [this](const std::vector<Track> &opened) { return welcome(opened); });
}

std::vector<Track> Library::readOpened(const QStringList &files, const QString &root, const QHash<QString, qint64> &known)
{
    QStringList wanted;
    for (const QString &file : files) {
        if (!QFileInfo(file).isDir()) {
            wanted.append(file);
            continue;
        }
        QStringList inside;
        QDirIterator iterator(file, QDir::Files | QDir::Readable, QDirIterator::Subdirectories);
        while (iterator.hasNext()) {
            if (const QString path = iterator.next(); isAudioFile(path)) {
                inside.append(path);
            }
        }
        QCollator order; // 2 before 10
        order.setNumericMode(true);
        std::sort(inside.begin(), inside.end(), [&order](const QString &a, const QString &b) {
            const int folders = order.compare(a.section(u'/', 0, -2), b.section(u'/', 0, -2));
            return folders != 0 ? folders < 0 : order.compare(a, b) < 0;
        });
        wanted.append(inside);
    }

    // A link may lead to the library as well as out of it.
    const QString realRoot = QFileInfo(root).canonicalFilePath();
    const auto knownAs = [&known](const QString &path, const QString &folder) {
        return path.startsWith(folder + u'/') ? known.value(path.mid(folder.size() + 1)) : 0;
    };
    std::vector<Track> tracks;
    for (const QString &file : wanted) {
        const QFileInfo info(file);
        if (!info.isFile()) {
            continue;
        }
        Track track;
        track.path = QDir::cleanPath(info.absoluteFilePath());
        track.id = knownAs(track.path, root);
        if (track.id == 0) {
            track.id = knownAs(info.canonicalFilePath(), realRoot);
        }
        tracks.push_back(std::move(track));
    }
    QtConcurrent::blockingMap(tracks, [](Track &track) {
        if (track.id == 0 && (!statFile(track.path, track.size, track.mtime) || !readTags(track.path, track) || track.duration <= 0)) {
            track.size = -1; // no music, whatever its name says
        }
    });
    std::erase_if(tracks, [](const Track &track) { return track.size < 0; });
    return tracks;
}

QList<qint64> Library::welcome(const std::vector<Track> &opened)
{
    QList<qint64> ids;
    for (Track track : opened) {
        if (track.id == 0) {
            const auto before = std::find_if(m_guests.begin(), m_guests.end(), [&track](const Track &guest) { return guest.path == track.path; });
            track.id = -(before - m_guests.begin()) - 1;
            if (before == m_guests.end()) {
                m_guests.push_back(track);
            } else if (before->size != track.size || before->mtime != track.mtime) {
                *before = track;
                emit trackChanged(track.id);
            }
        }
        ids.append(track.id);
    }
    emit guestsChanged();
    return ids;
}

// --- sound analysis -------------------------------------------------------------------------

int Library::unanalysed() const
{
    return static_cast<int>(std::count_if(m_tracks.begin(), m_tracks.end(), [](const Track &track) {
        return !track.missing && track.analysis != kAnalysisVersion;
    }));
}

void Library::analyse(qint64 id)
{
    const Track *wanted = track(id);
    if (!wanted || !isThere(*wanted) || wanted->analysis == kAnalysisVersion || m_analysisRunning.contains(id)) {
        return;
    }
    if (m_analysisQueue.removeAll(id) == 0) {
        ++m_analysisTotal;
    }
    m_analysisQueue.append(id);
    analyseNext();
    emit analysisProgress();
}

void Library::analyseEverything()
{
    if (!m_available) {
        return;
    }
    QList<const Track *> wanted;
    for (const Track &track : m_tracks) {
        if (!track.missing && track.analysis != kAnalysisVersion && !m_analysisRunning.contains(track.id)
            && !m_analysisQueue.contains(track.id)) {
            wanted.append(&track);
        }
    }
    // Newest first: those are the ones most likely to be played.
    std::sort(wanted.begin(), wanted.end(), [](const Track *a, const Track *b) { return a->mtime > b->mtime; });
    for (const Track *track : wanted) {
        m_analysisQueue.prepend(track->id);
    }
    m_analysisTotal += static_cast<int>(wanted.size());
    for (int i = 0; i < m_analysisPool.maxThreadCount(); ++i) {
        analyseNext();
    }
    emit analysisProgress();
}

void Library::cancelAnalysis()
{
    m_analysisTotal -= static_cast<int>(m_analysisQueue.size());
    m_analysisQueue.clear();
    emit analysisProgress();
}

void Library::analyseNext()
{
    if (m_analysisQueue.isEmpty() || m_analysisRunning.size() >= m_analysisPool.maxThreadCount()) {
        return;
    }
    const qint64 id = m_analysisQueue.takeLast();
    m_analysisRunning.insert(id);
    const std::string file = QFile::encodeName(absolutePath(*track(id))).toStdString();
    m_analysisPool.start([self = QPointer<Library>(this), cancelled = m_analysisCancelled, id, file] {
        setpriority(PRIO_PROCESS, static_cast<id_t>(::gettid()), 19); // on Linux this is only this thread
        const auto analysis = analyseSound(file, *cancelled);
        // A broken file is not worth another try, one whose disk has just been taken away is.
        const bool gone = !analysis && ::access(file.c_str(), F_OK) != 0;
        if (!cancelled->load()) {
            QMetaObject::invokeMethod(self, [self, id, analysis, gone] { self->finishAnalysis(id, analysis, gone); }, Qt::QueuedConnection);
        }
    });
}

void Library::finishAnalysis(qint64 id, const std::optional<SoundAnalysis> &analysis, bool gone)
{
    m_analysisRunning.remove(id);
    ++m_analysisDone;
    if (Track *track = gone ? nullptr : find(id)) {
        const SoundAnalysis found = analysis.value_or(SoundAnalysis{});
        track->analysis = kAnalysisVersion;
        track->loudness = found.loudness;
        track->peak = found.peak;
        track->energy = found.energy;
        track->brightness = found.brightness;
        track->tempo = found.tempo;
        m_database.attempt([&] {
            m_database.run("UPDATE tracks SET analysis = ?, loudness = ?, peak = ?, energy = ?, brightness = ?, tempo = ? "
                           "WHERE id = ?",
                           kAnalysisVersion, found.loudness, found.peak, found.energy, found.brightness, found.tempo, id);
        });
        emit trackAnalysed(id);
    }
    analyseNext();
    if (m_analysisQueue.isEmpty() && m_analysisRunning.isEmpty()) {
        m_analysisTotal = 0;
        m_analysisDone = 0;
    }
    emit analysisProgress();
}

// --- changes made by the user ---------------------------------------------------------------

QFuture<QString> Library::editTags(qint64 id, const TagChanges &changes)
{
    const Track *track = find(id);
    if (!track || track->missing) {
        return QtFuture::makeReadyValueFuture(tr("The song is no longer in the library."));
    }
    // This is written down before the file is touched. If the program ends in the middle, the next
    // scan finds a size that cannot be right and reads the tags again. And the phone learns about the
    // edit in any case, although neither the time nor, thanks to padding, the size has to show it.
    qint64 before = 0;
    qint64 now = 0;
    const bool noted = m_database.attempt([&] {
        Statement query = m_database.prepare("SELECT edited FROM tracks WHERE id = ?");
        before = query.bind(id).step() ? query.integer(0) : 0;
        now = std::max(QDateTime::currentMSecsSinceEpoch(), before + 1);
        m_database.run("UPDATE tracks SET edited = ?, size = 0 WHERE id = ?", now, id);
    });
    if (!noted) {
        return QtFuture::makeReadyValueFuture(tr("The database cannot be written, the song stays unchanged."));
    }
    return QtConcurrent::run(&m_editPool, [file = absolutePath(*track), changes] { return writeTags(file, changes); })
        .then(this, [this, id, before, now](const QString &error) {
            if (error.isEmpty()) {
                // A synchronisation may have seen the note and still have copied the old version.
                m_database.attempt([&] { m_database.run("UPDATE tracks SET edited = MAX(edited + 1, ?) WHERE id = ?", QDateTime::currentMSecsSinceEpoch(), id); });
                return rereadTags(id);
            }
            m_database.attempt([&] {
                m_database.run("UPDATE tracks SET size = ? WHERE id = ?", find(id)->size, id);
                m_database.run("UPDATE tracks SET edited = ? WHERE id = ? AND edited = ?", before, id, now);
            });
            return error;
        });
}

QString Library::rereadTags(qint64 id)
{
    Track *old = find(id);
    const QString file = absolutePath(*old);
    Track fresh = *old;
    if (!readTags(file, fresh) || !statFile(file, fresh.size, fresh.mtime)) {
        return tr("The file cannot be read after saving.");
    }
    if (m_scanning) {
        m_editedMeanwhile.insert(id);
    }
    m_database.attempt([&] { store(fresh); });
    *old = fresh;
    emit trackChanged(id);
    return {};
}

void Library::refresh(const QHash<QString, qint64> &files)
{
    m_database.attempt([&] {
        Database::Transaction transaction(m_database);
        for (Track &track : m_tracks) {
            if (const auto version = files.constFind(track.path); version != files.cend()) {
                track.size = 0;
                m_database.run("UPDATE tracks SET size = 0 WHERE id = ?", track.id);
                if (*version > 0) { // news for every other phone
                    m_database.run("UPDATE tracks SET edited = MAX(edited + 1, ?) WHERE id = ?", *version, track.id);
                }
            }
        }
        transaction.commit();
    });
    rescan();
}

void Library::setRating(qint64 id, int rating)
{
    if (Track *track = find(id)) {
        track->rating = std::clamp(rating, 0, 5);
        m_database.attempt([&] { m_database.run("UPDATE tracks SET rating = ? WHERE id = ?", track->rating, id); });
        emit trackChanged(id);
    }
}

void Library::setFavorite(qint64 id, bool favorite)
{
    if (Track *track = find(id)) {
        track->favorite = favorite;
        m_database.attempt([&] { m_database.run("UPDATE tracks SET favorite = ? WHERE id = ?", favorite, id); });
        emit trackChanged(id);
    }
}

void Library::setMoods(qint64 id, const QStringList &moods)
{
    if (Track *track = find(id)) {
        track->moods = Moods::known(moods);
        m_database.attempt([&] { m_database.run("UPDATE tracks SET moods = ? WHERE id = ?", track->moods.join(u'\n'), id); });
        emit trackChanged(id);
    }
}

void Library::addPlay(qint64 id, qint64 startedMs, qint64 heardMs, bool complete)
{
    Track *track = find(id);
    if (!track || track->isGuest()) {
        return;
    }
    m_database.attempt([&] {
        m_database.run("INSERT INTO plays (track, started, heard, complete) VALUES (?, ?, ?, ?)", id, startedMs, heardMs, complete);
    });
    if (complete) {
        ++track->playCount;
        track->lastPlayed = std::max(track->lastPlayed, startedMs);
        emit trackChanged(id);
    }
    emit playAdded(id);
}

} // namespace Puls
