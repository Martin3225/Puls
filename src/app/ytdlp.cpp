#include "ytdlp.h"

#include "background.h"

#include <QCoreApplication>
#include <QDir>
#include <QProcessEnvironment>
#include <QStandardPaths>

#include <algorithm>
#include <array>

namespace Puls::YtDlp
{
namespace
{

struct Text
{
    Q_DECLARE_TR_FUNCTIONS(YtDlp)
};

struct Known
{
    const char *part;
    const char *meaning;
    bool final = false; // it will not be any different the next time
};
constexpr std::array kKnown{
    Known{"not a bot", QT_TRANSLATE_NOOP("YtDlp", "YouTube wants proof that you are not a robot now. Try again in a few minutes.")},
    Known{"HTTP Error 429", QT_TRANSLATE_NOOP("YtDlp", "Too many requests at once. Try again in a few minutes.")},
    Known{"try again later", QT_TRANSLATE_NOOP("YtDlp", "Too many requests at once. Try again in a few minutes.")}, // calls the video unavailable
    Known{"HTTP Error 50", QT_TRANSLATE_NOOP("YtDlp", "The server does not respond. Try again in a while.")},
    Known{"confirm your age", QT_TRANSLATE_NOOP("YtDlp", "The video is only for people who are signed in, because it is age restricted."), true},
    Known{"Premium", QT_TRANSLATE_NOOP("YtDlp", "This is only for members of YouTube Premium."), true},
    Known{"members-only", QT_TRANSLATE_NOOP("YtDlp", "This is only for members of the channel."), true},
    Known{"Join this channel", QT_TRANSLATE_NOOP("YtDlp", "This is only for members of the channel."), true},
    Known{"rivate video", QT_TRANSLATE_NOOP("YtDlp", "The video is private."), true},
    Known{"video is private", QT_TRANSLATE_NOOP("YtDlp", "The video is private."), true},
    Known{"your country", QT_TRANSLATE_NOOP("YtDlp", "The video is not available in your country."), true},
    Known{"geo restriction", QT_TRANSLATE_NOOP("YtDlp", "The video is not available in your country."), true},
    Known{"playlist does not exist", QT_TRANSLATE_NOOP("YtDlp", "The playlist does not exist or is private.")},
    Known{"Premieres in", QT_TRANSLATE_NOOP("YtDlp", "The video has not started yet.")},
    Known{"live event will begin", QT_TRANSLATE_NOOP("YtDlp", "The video has not started yet.")},
    Known{"been removed", QT_TRANSLATE_NOOP("YtDlp", "The video is no longer on YouTube."), true},
    Known{"was removed", QT_TRANSLATE_NOOP("YtDlp", "The video is no longer on YouTube."), true},
    Known{"been terminated", QT_TRANSLATE_NOOP("YtDlp", "The video is no longer on YouTube."), true},
    Known{"no longer available", QT_TRANSLATE_NOOP("YtDlp", "The video is no longer on YouTube."), true},
    Known{"unavailable", QT_TRANSLATE_NOOP("YtDlp", "The video is no longer on YouTube.")}, // YouTube says it by mistake, too
    Known{"DRM", QT_TRANSLATE_NOOP("YtDlp", "This service protects its songs, they cannot be downloaded."), true},
    Known{"Unsupported URL", QT_TRANSLATE_NOOP("YtDlp", "I cannot download from this site."), true},
    Known{"is not a valid URL", QT_TRANSLATE_NOOP("YtDlp", "This is not a valid link."), true},
    Known{"HTTP Error 404", QT_TRANSLATE_NOOP("YtDlp", "There is nothing at this address.")},
    Known{"No space left", QT_TRANSLATE_NOOP("YtDlp", "There is no space left on the disk.")},
    Known{"HTTP Error 403", QT_TRANSLATE_NOOP("YtDlp", "YouTube refused the download. Updating yt-dlp usually helps.")},
    Known{"Requested format is not available",
          QT_TRANSLATE_NOOP("YtDlp", "There is no sound here to download. Updating yt-dlp usually helps.")},
    Known{"Failed to resolve", QT_TRANSLATE_NOOP("YtDlp", "Cannot connect to the internet.")},
    Known{"Name or service not known", QT_TRANSLATE_NOOP("YtDlp", "Cannot connect to the internet.")},
    Known{"name resolution", QT_TRANSLATE_NOOP("YtDlp", "Cannot connect to the internet.")},
    Known{"Network is unreachable", QT_TRANSLATE_NOOP("YtDlp", "Cannot connect to the internet.")},
    Known{"timed out", QT_TRANSLATE_NOOP("YtDlp", "The server does not respond. Try again in a while.")},
    Known{"ffmpeg", QT_TRANSLATE_NOOP("YtDlp", "The program ffmpeg is missing. Install the package ffmpeg and try again.")},
};

// What yt-dlp has said last, and what is known about it.
QString lastError(const QByteArray &errors)
{
    QString last;
    for (const QString &line : QString::fromUtf8(errors).split(u'\n', Qt::SkipEmptyParts)) {
        if (line.startsWith(u"ERROR:")) {
            last = line.mid(6).trimmed();
        }
    }
    return last;
}

const Known *recognise(const QString &error)
{
    const auto found = std::find_if(kKnown.begin(), kKnown.end(), [&error](const Known &known) { return error.contains(QLatin1StringView(known.part), Qt::CaseInsensitive); });
    return found == kKnown.end() ? nullptr : &*found;
}

// ~/.local/bin is where installCommand() puts things, and not every desktop has it in PATH.
QString find(const QString &name)
{
    const QString found = QStandardPaths::findExecutable(name);
    return !found.isEmpty() ? found : QStandardPaths::findExecutable(name, {QDir::homePath() + QStringLiteral("/.local/bin")});
}

} // namespace

QString program()
{
    const QString chosen = qEnvironmentVariable("PULS_YTDLP");
    if (!chosen.isEmpty()) {
        return QFile::exists(chosen) ? chosen : QString();
    }
    return find(QStringLiteral("yt-dlp"));
}

QString missing()
{
    return Text::tr("The program yt-dlp is missing. The page Downloads shows how to install it.");
}

QString installCommand()
{
    // YouTube also needs a JavaScript runtime, Deno or Node 22 and newer.
    const auto has = [](const char *manager) { return !QStandardPaths::findExecutable(QLatin1StringView(manager)).isEmpty(); };
    if (has("pacman")) {
        return QStringLiteral("sudo pacman -S yt-dlp deno");
    }
    if (has("dnf")) {
        return QStringLiteral("sudo dnf install yt-dlp nodejs");
    }
    if (has("zypper")) {
        return QStringLiteral("sudo zypper install yt-dlp nodejs-default");
    }
    // Debian and Ubuntu have both too old for YouTube, so they come from their authors.
    const QString download = QStringLiteral("mkdir -p ~/.local/bin && cd ~/.local/bin "
                                            "&& curl -fL -o yt-dlp https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp_linux "
                                            "-o deno.zip https://github.com/denoland/deno/releases/latest/download/deno-x86_64-unknown-linux-gnu.zip "
                                            "&& unzip -o deno.zip && rm deno.zip && chmod +x yt-dlp deno");
    return has("apt") ? QStringLiteral("sudo apt install curl unzip && ") + download : download;
}

void start(QProcess &process, const QStringList &arguments)
{
    QStringList all{QStringLiteral("--ignore-config"), QStringLiteral("--no-warnings")};
    // YouTube needs a JavaScript runtime.
    if (const QString deno = find(QStringLiteral("deno")); !deno.isEmpty()) {
        all << QStringLiteral("--js-runtimes") << QStringLiteral("deno:") + deno;
    } else if (!find(QStringLiteral("node")).isEmpty()) {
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
    const QString last = lastError(errors);
    if (!last.isEmpty()) {
        qWarning("yt-dlp: %s", qPrintable(last));
    }
    if (const Known *known = recognise(last)) {
        return Text::tr(known->meaning);
    }
    if (last.isEmpty()) {
        return Text::tr("yt-dlp ended with an error and did not say which.");
    }
    return last.size() > 220 ? last.first(219) + u'…' : last;
}

bool isFinal(const QByteArray &errors)
{
    const Known *known = recognise(lastError(errors));
    return known && known->final;
}

} // namespace Puls::YtDlp
