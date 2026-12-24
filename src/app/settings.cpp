#include "settings.h"

#include <QProcess>
#include <QStandardPaths>
#include <QUrl>

namespace Puls
{

QString Settings::guessMusicFolder()
{
    QProcess process;
    process.start(QStringLiteral("gsettings"),
                  {QStringLiteral("get"), QStringLiteral("com.github.neithern.g4music"), QStringLiteral("music-dir")});
    if (process.waitForFinished(1000) && process.exitCode() == 0) {
        QString value = QString::fromUtf8(process.readAllStandardOutput()).trimmed();
        value = value.mid(1, value.size() - 2); // the quotes
        const QUrl url(value);
        const QString folder = url.isLocalFile() ? url.toLocalFile() : value;
        if (folder.startsWith(u'/') && QDir(folder).exists() && QDir(folder) != QDir::home()) {
            return QDir::cleanPath(folder);
        }
    }
    const QString standard = QStandardPaths::writableLocation(QStandardPaths::MusicLocation);
    return !standard.isEmpty() && QDir(standard).exists() && QDir(standard) != QDir::home() ? standard : QString();
}

} // namespace Puls
