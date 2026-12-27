#pragma once

#include <QProcess>
#include <QString>
#include <QStringList>

namespace Puls::YtDlp
{

QString program(); // empty when it is not installed
QString missing(); // what to tell the user then
QString installCommand(); // what gets it on this system

void start(QProcess &process, const QStringList &arguments);

// The last error of yt-dlp in words that say what to do about it. The original goes to the log.
QString explain(const QByteArray &errors);
// Whether the video cannot be had at all, so that there is no sense in trying it again.
bool isFinal(const QByteArray &errors);

} // namespace Puls::YtDlp
