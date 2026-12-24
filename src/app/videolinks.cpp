#include "videolinks.h"

#include "background.h"
#include "core/track.h"
#include "settings.h"
#include "ytdlp.h"

#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>

#include <csignal>

namespace Puls
{
namespace
{

constexpr qint64 kGoodFor = 4 * 3600 * 1000; // YouTube's addresses expire after six hours
constexpr qint64 kBadFor = 60 * 1000;

} // namespace

VideoLinks::VideoLinks(const Settings &settings, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
{
    connect(&m_process, &QProcess::finished, this,
            [this](int code, QProcess::ExitStatus status) { finish(code == 0 && status == QProcess::NormalExit); });
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            finish(false);
        }
    });
    connect(&settings, &Settings::videoHeightChanged, this, [this] { m_streams.clear(); });
}

VideoLinks::~VideoLinks()
{
    m_process.disconnect(this);
    Background::stop(m_process);
}

const VideoLinks::Stream *VideoLinks::find(const QString &videoId) const
{
    const auto found = m_streams.constFind(videoId);
    if (found == m_streams.constEnd()) {
        return nullptr;
    }
    const qint64 age = QDateTime::currentMSecsSinceEpoch() - found->found;
    return age < (found->url.isEmpty() ? kBadFor : kGoodFor) ? &*found : nullptr;
}

void VideoLinks::request(const QString &videoId, bool urgent)
{
    if (videoId.isEmpty() || find(videoId) || (m_current == videoId && !m_dropped)) {
        return;
    }
    if (urgent && m_process.state() != QProcess::NotRunning && !m_dropped) {
        m_dropped = true;
        ::kill(static_cast<pid_t>(-m_process.processId()), SIGKILL);
    }
    m_waiting.removeAll(videoId);
    m_waiting.append(videoId);
    next();
}

void VideoLinks::next()
{
    if (!m_current.isEmpty() || m_waiting.isEmpty()) {
        return;
    }
    m_current = m_waiting.takeLast();
    m_waiting.clear(); // whoever skips through the songs is only interested in the last one
    if (YtDlp::program().isEmpty()) {
        Stream stream;
        stream.error = YtDlp::missing();
        answer(stream);
        return;
    }
    const int height = m_settings.videoHeight();
    YtDlp::start(m_process,
                 {QStringLiteral("--no-playlist"), QStringLiteral("-f"),
                  QStringLiteral("bestvideo[height<=?%1][protocol^=http]/bestvideo[height<=?%1]/best[height<=?%1]/best").arg(height),
                  QStringLiteral("--print"), QStringLiteral("%(.{url,http_headers,available_at})j"), QStringLiteral("--"), youtubeLink(m_current)});
}

void VideoLinks::finish(bool ok)
{
    if (std::exchange(m_dropped, false)) {
        m_current.clear();
        next();
        return;
    }
    Stream stream;
    const QJsonObject answered = QJsonDocument::fromJson(m_process.readAllStandardOutput().trimmed()).object();
    if (ok) {
        stream.url = answered.value(u"url").toString();
        stream.availableAt = answered.value(u"available_at").toInteger() * 1000;
        const QJsonObject headers = answered.value(u"http_headers").toObject();
        for (auto header = headers.begin(); header != headers.end(); ++header) {
            if (header.key().compare(u"User-Agent", Qt::CaseInsensitive) == 0) {
                stream.userAgent = header.value().toString();
            } else {
                stream.headers.append(header.key() + QStringLiteral(": ") + header.value().toString());
            }
        }
    }
    if (stream.url.isEmpty()) {
        stream.error = YtDlp::explain(m_process.readAllStandardError());
    }
    answer(stream);
}

void VideoLinks::answer(const Stream &stream)
{
    const QString videoId = std::exchange(m_current, QString());
    Stream dated = stream;
    dated.found = QDateTime::currentMSecsSinceEpoch();
    m_streams.insert(videoId, dated);
    // Not from here: whoever asked may still be in the middle of asking.
    QMetaObject::invokeMethod(this, [this, videoId] {
        emit answered(videoId);
        next();
    }, Qt::QueuedConnection);
}

} // namespace Puls
