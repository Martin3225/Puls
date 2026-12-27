#include "videostore.h"

#include "background.h"
#include "services.h"
#include "settings.h"
#include "videolinks.h"
#include "ytdlp.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QStorageInfo>

#include <algorithm>
#include <utility>

namespace Puls
{
namespace
{

constexpr qint64 kGigabyte = 1'000'000'000;
constexpr qint64 kLeftFree = 2 * kGigabyte; // on the disk, for everything else

} // namespace

VideoStore::VideoStore(VideoLinks &links, const Settings &settings, const QString &folder, QObject *parent)
    : QObject(parent)
    , m_links(links)
    , m_settings(settings)
    , m_folder(folder)
    , m_unfinished(folder + QStringLiteral("/.unfinished"))
{
    QDir(m_unfinished).removeRecursively();
    for (const QFileInfo &file : QDir(folder).entryInfoList(QDir::Files)) {
        const QStringList name = file.fileName().split(u'.'); // no id has a dot
        const int height = name.value(1).toInt();
        if (name.size() == 3 && height > m_videos.value(name[0]).height) {
            m_videos.insert(name[0], {file.filePath(), height, file.size(), file.lastModified().toMSecsSinceEpoch()});
        }
    }
    connect(&m_links, &VideoLinks::answered, this, &VideoStore::next);
    connect(&m_process, &QProcess::finished, this,
            [this](int code, QProcess::ExitStatus status) { finish(code == 0 && status == QProcess::NormalExit); });
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            finish(false);
        }
    });
}

VideoStore::~VideoStore()
{
    m_process.disconnect(this);
    Background::stop(m_process);
    QDir(m_unfinished).removeRecursively();
}

VideoStore *VideoStore::create(QQmlEngine *, QJSEngine *)
{
    QJSEngine::setObjectOwnership(&services().videoStore, QJSEngine::CppOwnership);
    return &services().videoStore;
}

double VideoStore::size() const
{
    qint64 size = 0;
    for (const Video &video : m_videos) {
        size += video.size;
    }
    return static_cast<double>(size);
}

QString VideoStore::find(const QString &videoId)
{
    const auto found = m_videos.constFind(videoId);
    if (found == m_videos.constEnd()) {
        return {};
    }
    if (!QFile::exists(found->file)) { // somebody has tidied up
        m_videos.erase(found);
        emit changed();
        return {};
    }
    return found->file;
}

void VideoStore::markSeen(const QString &videoId)
{
    const auto found = m_videos.find(videoId);
    if (found == m_videos.end()) {
        return;
    }
    const QDateTime now = QDateTime::currentDateTime();
    found->seen = now.toMSecsSinceEpoch();
    QFile file(found->file);
    if (file.open(QIODevice::ReadWrite | QIODevice::ExistingOnly)) {
        file.setFileTime(now, QFileDevice::FileModificationTime);
    }
}

void VideoStore::remove(const QString &videoId)
{
    if (const auto found = m_videos.constFind(videoId); found != m_videos.constEnd()) {
        QFile::remove(found->file);
        m_videos.erase(found);
        emit changed();
    }
}

void VideoStore::clear()
{
    m_waiting.clear();
    for (const Video &video : std::as_const(m_videos)) {
        QFile::remove(video.file);
    }
    m_videos.clear();
    emit changed();
}

bool VideoStore::isWanted(const QString &videoId)
{
    return !videoId.isEmpty() && videoId != m_current && (find(videoId).isEmpty() || m_videos.value(videoId).height < m_settings.videoHeight());
}

void VideoStore::keep(const QStringList &videoIds)
{
    m_waiting.clear();
    if (m_settings.videoSpace() == 0) {
        return;
    }
    for (const QString &videoId : videoIds) {
        if (isWanted(videoId) && !m_waiting.contains(videoId)) {
            m_waiting.append(videoId);
        }
    }
    next();
}

void VideoStore::next()
{
    while (m_current.isEmpty() && !m_waiting.isEmpty()) {
        const QString videoId = m_waiting.constFirst();
        const VideoLinks::Stream *stream = m_links.find(videoId);
        if (!stream) {
            m_links.request(videoId, false); // comes back here with the answer, whichever video it is for
            return;
        }
        m_waiting.removeFirst();
        if (stream->url.isEmpty() || !QDir().mkpath(m_unfinished) || QStorageInfo(m_folder).bytesAvailable() < kLeftFree) {
            continue;
        }
        // What is known about the video goes along, so that YouTube does not have to be asked again.
        const QString known = m_unfinished + QStringLiteral("/known.json");
        QFile file(known);
        if (!file.open(QIODevice::WriteOnly) || file.write(stream->info) != stream->info.size()) {
            continue;
        }
        file.close();
        QStringList arguments{QStringLiteral("--no-playlist"), QStringLiteral("--no-mtime"), QStringLiteral("--quiet"),
                              QStringLiteral("-f"), VideoLinks::format(stream->height)};
        if (m_settings.videoSpace() > 0) { // one that long would push out all the others
            arguments << QStringLiteral("--max-filesize") << QString::number(m_settings.videoSpace() * kGigabyte);
        }
        arguments << QStringLiteral("-P") << m_unfinished << QStringLiteral("-o") << QStringLiteral("video.%(ext)s")
                  << QStringLiteral("--load-info-json") << known;
        m_current = videoId;
        m_height = stream->height;
        YtDlp::start(m_process, arguments);
    }
}

void VideoStore::finish(bool ok)
{
    const QString videoId = std::exchange(m_current, QString());
    if (!ok) {
        YtDlp::explain(m_process.readAllStandardError()); // for the log; nobody waits for this
    }
    const QFileInfoList files = QDir(m_unfinished).entryInfoList({QStringLiteral("video.*")}, QDir::Files);
    if (ok && files.size() == 1 && files.constFirst().size() > 0) {
        const QString name = m_folder + u'/' + videoId + u'.' + QString::number(m_height) + u'.' + files.constFirst().suffix();
        const qint64 size = files.constFirst().size();
        const QString old = find(videoId); // in a lower quality; whoever plays it now still can
        if (QFile::rename(files.constFirst().filePath(), name)) {
            if (!old.isEmpty()) {
                QFile::remove(old);
            }
            m_videos.insert(videoId, {name, m_height, size, QDateTime::currentMSecsSinceEpoch()});
            makeRoom();
            emit changed();
        }
    }
    QDir(m_unfinished).removeRecursively();
    next();
}

// Only when something has been added. A limit that was lowered by mistake deletes nothing by itself.
void VideoStore::makeRoom()
{
    const qint64 limit = m_settings.videoSpace() * kGigabyte;
    qint64 size = static_cast<qint64>(this->size());
    while (limit > 0 && size > limit) {
        const auto oldest = std::min_element(m_videos.constBegin(), m_videos.constEnd(), [](const Video &a, const Video &b) { return a.seen < b.seen; });
        size -= oldest->size;
        QFile::remove(oldest->file);
        m_videos.erase(oldest);
    }
}

} // namespace Puls
