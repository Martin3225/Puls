#pragma once

#include <QProcess>
#include <QString>
#include <QStringList>

namespace Puls::YtDlp
{

QString program(); // empty when it is not installed
QString missing(); // what to tell the user then

void start(QProcess &process, const QStringList &arguments);

// The last error of yt-dlp in words that say what to do about it.
QString explain(const QByteArray &errors);

} // namespace Puls::YtDlp
