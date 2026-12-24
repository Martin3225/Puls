#pragma once

#include <QDir>
#include <QStandardPaths>
#include <QString>

// Where the player keeps its own files. PULS_HOME puts everything into one folder, which is how
// the tests and experiments stay away from the real profile.
namespace Puls::Paths
{

inline QString folder(QStandardPaths::StandardLocation location, const QString &name)
{
    const QString home = qEnvironmentVariable("PULS_HOME");
    const QString path = home.isEmpty() ? QStandardPaths::writableLocation(location) + QStringLiteral("/puls") : home + u'/' + name;
    QDir().mkpath(path);
    return path;
}

inline QString config() { return folder(QStandardPaths::GenericConfigLocation, QStringLiteral("config")); }
inline QString data() { return folder(QStandardPaths::GenericDataLocation, QStringLiteral("data")); }
inline QString cache() { return folder(QStandardPaths::GenericCacheLocation, QStringLiteral("cache")); }

} // namespace Puls::Paths
