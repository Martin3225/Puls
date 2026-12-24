#include "ytdlp.h"

#include "background.h"

#include <QCoreApplication>
#include <QDir>
#include <QProcessEnvironment>
#include <QStandardPaths>

#include <array>

namespace Puls::YtDlp
{
namespace
{

QString tr(const char *text)
{
    return QCoreApplication::translate("YtDlp", text);
}

} // namespace

QString program()
{
    const QString chosen = qEnvironmentVariable("PULS_YTDLP");
    if (!chosen.isEmpty()) {
        return QFile::exists(chosen) ? chosen : QString();
    }
    const QString found = QStandardPaths::findExecutable(QStringLiteral("yt-dlp"));
    return !found.isEmpty() ? found : QStandardPaths::findExecutable(QStringLiteral("yt-dlp"), {QDir::homePath() + QStringLiteral("/.local/bin")});
}

QString missing()
{
    return tr("Chybí program yt-dlp. Nainstaluješ ho v terminálu příkazem: sudo pacman -S yt-dlp deno");
}

void start(QProcess &process, const QStringList &arguments)
{
    QStringList all{QStringLiteral("--ignore-config"), QStringLiteral("--no-warnings")};
    // YouTube needs a JavaScript runtime. Deno is found by yt-dlp itself, Node has to be allowed.
    if (QStandardPaths::findExecutable(QStringLiteral("deno")).isEmpty()
        && !QStandardPaths::findExecutable(QStringLiteral("node")).isEmpty()) {
        all << QStringLiteral("--js-runtimes") << QStringLiteral("node");
    }
    QProcessEnvironment environment;
    environment.insert(QStringLiteral("PYTHONIOENCODING"), QStringLiteral("utf-8"));
    environment.insert(QStringLiteral("PYTHONUNBUFFERED"), QStringLiteral("1"));
    environment.insert(QStringLiteral("NO_COLOR"), QStringLiteral("1"));
    Background::start(process, program(), all + arguments, environment);
}

QString explain(const QByteArray &errors)
{
    QString last;
    for (const QString &line : QString::fromUtf8(errors).split(u'\n', Qt::SkipEmptyParts)) {
        if (line.startsWith(u"ERROR:")) {
            last = line.mid(6).trimmed();
        }
    }
    struct Known
    {
        const char *part;
        const char *meaning;
    };
    static constexpr std::array kKnown{
        Known{"not a bot", QT_TRANSLATE_NOOP("YtDlp", "YouTube teď chce ověření, že nejsi robot. Zkus to za pár minut znovu.")},
        Known{"HTTP Error 429", QT_TRANSLATE_NOOP("YtDlp", "Moc požadavků najednou. Zkus to za pár minut znovu.")},
        Known{"confirm your age", QT_TRANSLATE_NOOP("YtDlp", "Video je jen pro přihlášené, protože má věkové omezení.")},
        Known{"Premium", QT_TRANSLATE_NOOP("YtDlp", "Tohle je jen pro členy YouTube Premium.")},
        Known{"members-only", QT_TRANSLATE_NOOP("YtDlp", "Tohle je jen pro členy kanálu.")},
        Known{"Join this channel", QT_TRANSLATE_NOOP("YtDlp", "Tohle je jen pro členy kanálu.")},
        Known{"rivate video", QT_TRANSLATE_NOOP("YtDlp", "Video je soukromé.")},
        Known{"video is private", QT_TRANSLATE_NOOP("YtDlp", "Video je soukromé.")},
        Known{"your country", QT_TRANSLATE_NOOP("YtDlp", "Video není dostupné v Česku.")},
        Known{"geo restriction", QT_TRANSLATE_NOOP("YtDlp", "Video není dostupné v Česku.")},
        Known{"playlist does not exist", QT_TRANSLATE_NOOP("YtDlp", "Playlist neexistuje, nebo je soukromý.")},
        Known{"Premieres in", QT_TRANSLATE_NOOP("YtDlp", "Video ještě nezačalo.")},
        Known{"live event will begin", QT_TRANSLATE_NOOP("YtDlp", "Video ještě nezačalo.")},
        Known{"unavailable", QT_TRANSLATE_NOOP("YtDlp", "Video už na YouTube není.")},
        Known{"been removed", QT_TRANSLATE_NOOP("YtDlp", "Video už na YouTube není.")},
        Known{"been terminated", QT_TRANSLATE_NOOP("YtDlp", "Video už na YouTube není.")},
        Known{"no longer available", QT_TRANSLATE_NOOP("YtDlp", "Video už na YouTube není.")},
        Known{"DRM", QT_TRANSLATE_NOOP("YtDlp", "Tahle služba svoje skladby chrání, stáhnout nejdou.")},
        Known{"Unsupported URL", QT_TRANSLATE_NOOP("YtDlp", "Z téhle stránky stahovat neumím.")},
        Known{"is not a valid URL", QT_TRANSLATE_NOOP("YtDlp", "Tohle není platný odkaz.")},
        Known{"HTTP Error 404", QT_TRANSLATE_NOOP("YtDlp", "Na téhle adrese nic není.")},
        Known{"No space left", QT_TRANSLATE_NOOP("YtDlp", "Na disku už není místo.")},
        Known{"HTTP Error 403", QT_TRANSLATE_NOOP("YtDlp", "YouTube stažení odmítl. Většinou pomůže aktualizovat yt-dlp: sudo pacman -Syu")},
        Known{"Requested format is not available",
              QT_TRANSLATE_NOOP("YtDlp", "Není tu zvuk, který by šel stáhnout. Většinou pomůže aktualizovat yt-dlp: sudo pacman -Syu")},
        Known{"Failed to resolve", QT_TRANSLATE_NOOP("YtDlp", "Nejde se připojit k internetu.")},
        Known{"Name or service not known", QT_TRANSLATE_NOOP("YtDlp", "Nejde se připojit k internetu.")},
        Known{"name resolution", QT_TRANSLATE_NOOP("YtDlp", "Nejde se připojit k internetu.")},
        Known{"Network is unreachable", QT_TRANSLATE_NOOP("YtDlp", "Nejde se připojit k internetu.")},
        Known{"timed out", QT_TRANSLATE_NOOP("YtDlp", "Server neodpovídá. Zkus to za chvíli znovu.")},
        Known{"ffmpeg", QT_TRANSLATE_NOOP("YtDlp", "Chybí program ffmpeg. Nainstaluješ ho příkazem: sudo pacman -S ffmpeg")},
    };
    for (const Known &known : kKnown) {
        if (last.contains(QLatin1StringView(known.part), Qt::CaseInsensitive)) {
            return tr(known.meaning);
        }
    }
    if (last.isEmpty()) {
        return tr("yt-dlp skončil s chybou a neřekl jakou.");
    }
    return last.size() > 220 ? last.first(219) + u'…' : last;
}

} // namespace Puls::YtDlp
