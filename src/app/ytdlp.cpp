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

struct Text
{
    Q_DECLARE_TR_FUNCTIONS(YtDlp)
};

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
    return Text::tr("The program yt-dlp is missing. Install it in a terminal with: sudo pacman -S yt-dlp deno");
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
        Known{"not a bot", QT_TRANSLATE_NOOP("YtDlp", "YouTube wants proof that you are not a robot now. Try again in a few minutes.")},
        Known{"HTTP Error 429", QT_TRANSLATE_NOOP("YtDlp", "Too many requests at once. Try again in a few minutes.")},
        Known{"confirm your age", QT_TRANSLATE_NOOP("YtDlp", "The video is only for people who are signed in, because it is age restricted.")},
        Known{"Premium", QT_TRANSLATE_NOOP("YtDlp", "This is only for members of YouTube Premium.")},
        Known{"members-only", QT_TRANSLATE_NOOP("YtDlp", "This is only for members of the channel.")},
        Known{"Join this channel", QT_TRANSLATE_NOOP("YtDlp", "This is only for members of the channel.")},
        Known{"rivate video", QT_TRANSLATE_NOOP("YtDlp", "The video is private.")},
        Known{"video is private", QT_TRANSLATE_NOOP("YtDlp", "The video is private.")},
        Known{"your country", QT_TRANSLATE_NOOP("YtDlp", "The video is not available in your country.")},
        Known{"geo restriction", QT_TRANSLATE_NOOP("YtDlp", "The video is not available in your country.")},
        Known{"playlist does not exist", QT_TRANSLATE_NOOP("YtDlp", "The playlist does not exist or is private.")},
        Known{"Premieres in", QT_TRANSLATE_NOOP("YtDlp", "The video has not started yet.")},
        Known{"live event will begin", QT_TRANSLATE_NOOP("YtDlp", "The video has not started yet.")},
        Known{"unavailable", QT_TRANSLATE_NOOP("YtDlp", "The video is no longer on YouTube.")},
        Known{"been removed", QT_TRANSLATE_NOOP("YtDlp", "The video is no longer on YouTube.")},
        Known{"been terminated", QT_TRANSLATE_NOOP("YtDlp", "The video is no longer on YouTube.")},
        Known{"no longer available", QT_TRANSLATE_NOOP("YtDlp", "The video is no longer on YouTube.")},
        Known{"DRM", QT_TRANSLATE_NOOP("YtDlp", "This service protects its songs, they cannot be downloaded.")},
        Known{"Unsupported URL", QT_TRANSLATE_NOOP("YtDlp", "I cannot download from this site.")},
        Known{"is not a valid URL", QT_TRANSLATE_NOOP("YtDlp", "This is not a valid link.")},
        Known{"HTTP Error 404", QT_TRANSLATE_NOOP("YtDlp", "There is nothing at this address.")},
        Known{"No space left", QT_TRANSLATE_NOOP("YtDlp", "There is no space left on the disk.")},
        Known{"HTTP Error 403", QT_TRANSLATE_NOOP("YtDlp", "YouTube refused the download. Updating yt-dlp usually helps: sudo pacman -Syu")},
        Known{"Requested format is not available",
              QT_TRANSLATE_NOOP("YtDlp", "There is no sound here to download. Updating yt-dlp usually helps: sudo pacman -Syu")},
        Known{"Failed to resolve", QT_TRANSLATE_NOOP("YtDlp", "Cannot connect to the internet.")},
        Known{"Name or service not known", QT_TRANSLATE_NOOP("YtDlp", "Cannot connect to the internet.")},
        Known{"name resolution", QT_TRANSLATE_NOOP("YtDlp", "Cannot connect to the internet.")},
        Known{"Network is unreachable", QT_TRANSLATE_NOOP("YtDlp", "Cannot connect to the internet.")},
        Known{"timed out", QT_TRANSLATE_NOOP("YtDlp", "The server does not respond. Try again in a while.")},
        Known{"ffmpeg", QT_TRANSLATE_NOOP("YtDlp", "The program ffmpeg is missing. Install it with: sudo pacman -S ffmpeg")},
    };
    for (const Known &known : kKnown) {
        if (last.contains(QLatin1StringView(known.part), Qt::CaseInsensitive)) {
            return Text::tr(known.meaning);
        }
    }
    if (last.isEmpty()) {
        return Text::tr("yt-dlp ended with an error and did not say which.");
    }
    return last.size() > 220 ? last.first(219) + u'…' : last;
}

} // namespace Puls::YtDlp
