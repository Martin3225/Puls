#include "inhibition.h"
#include "language.h"
#include "launch.h"
#include "mpris.h"
#include "services.h"

#include <KDBusService>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDir>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QSocketNotifier>
#include <QTimer>
#include <QUrl>

extern "C" {
#include <libavutil/log.h>
}

#include <chrono>
#include <clocale>
#include <csignal>
#include <memory>
#include <sys/eventfd.h>
#include <unistd.h>

using namespace std::chrono_literals;

namespace
{

int g_quitEvent = -1;

void requestQuit(int)
{
    const std::uint64_t one = 1;
    [[maybe_unused]] const auto written = ::write(g_quitEvent, &one, sizeof(one));
}

// What somebody has started Puls with, now or while it was already running: a command from the
// menu of the icon, music to play or links to download.
void obey(Puls::Services &services, const QStringList &arguments, const QString &folder, bool running)
{
    QList<QUrl> urls;
    bool command = false;
    for (const QString &argument : arguments.mid(1)) {
        if (argument == u"--toggle") {
            services.player.toggle();
            command = true;
        } else if (argument == u"--next") {
            services.player.next();
            command = true;
        } else if (argument == u"--previous") {
            services.player.previous();
            command = true;
        } else {
            urls.append(QUrl::fromUserInput(argument, folder));
        }
    }
    services.app.open(urls);
    if (running && !command) {
        services.app.raise();
    }
}

// There is no window to say it in.
int giveUp(const QString &reason)
{
    const QString text = Puls::App::tr("The database with the statistics cannot be opened: %1.\nIt is in the file %2/puls.db. If you rename it, Puls starts with an empty one.")
                             .arg(reason, Puls::Paths::data());
    qCritical().noquote() << text;
    QDBusMessage message = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"),
                                                          QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("Notify"));
    message.setArguments({QStringLiteral("Puls"), 0U, QStringLiteral("puls"), Puls::App::tr("Puls cannot start"), text, QStringList(), QVariantMap(), 0});
    QDBusConnection::sessionBus().call(message, QDBus::Block, 3000);
    return 1;
}

} // namespace

int main(int argc, char **argv)
{
    av_log_set_level(AV_LOG_FATAL); // broken files are reported by the player itself
    Puls::prepareApplication();
    QGuiApplication application(argc, argv);
    std::setlocale(LC_NUMERIC, "C"); // libmpv insists
    QGuiApplication::setApplicationName(QStringLiteral("puls"));
    QGuiApplication::setApplicationDisplayName(QStringLiteral("Puls"));
    QGuiApplication::setApplicationVersion(QStringLiteral(PULS_VERSION));
    QGuiApplication::setOrganizationDomain(QStringLiteral("puls.app"));
    QGuiApplication::setDesktopFileName(QStringLiteral("puls"));
    QGuiApplication::setQuitOnLastWindowClosed(false); // the window decides itself, see Main.qml

    Puls::chooseLanguage(Puls::Settings(nullptr).language());

    // Two of them would write into the same database. The second one hands its arguments over and
    // ends right here, before it touches anything.
    KDBusService instance(KDBusService::Unique);

    // Logging out or "kill" must not lose the queue and the statistics.
    g_quitEvent = ::eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    QSocketNotifier quitNotifier(g_quitEvent, QSocketNotifier::Read);
    QObject::connect(&quitNotifier, &QSocketNotifier::activated, &application, &Puls::App::quit);
    std::signal(SIGTERM, requestQuit);
    std::signal(SIGINT, requestQuit);
    std::signal(SIGHUP, requestQuit);

    std::unique_ptr<Puls::Services> started;
    try {
        started = std::make_unique<Puls::Services>();
    } catch (const Puls::DatabaseError &error) {
        return giveUp(QString::fromUtf8(error.what()));
    }
    Puls::Services &services = *started;
    QQmlApplicationEngine engine;
    if (!Puls::openWindow(engine)) {
        return 1;
    }
    Puls::Mpris mpris(services);
    Puls::Inhibition sleep(Puls::Inhibition::Sleep, Puls::App::tr("Music is playing"), nullptr);

    // Closed while playing, it goes on without a window. When the music ends, so does the program.
    QTimer unneeded;
    unneeded.setSingleShot(true);
    unneeded.setInterval(10min);
    QObject::connect(&unneeded, &QTimer::timeout, &application, &Puls::App::quit);
    QQuickWindow *window = services.app.window();
    const auto update = [&] {
        sleep.set(services.player.isPlaying());
        if (window->isVisible() || services.player.isPlaying() || services.downloads.pending() > 0 || services.phoneSync.isBusy()) {
            unneeded.stop();
        } else {
            unneeded.start();
        }
    };
    // Bound to the timer, because the window hides once more at the very end, when only the engine is left.
    QObject::connect(window, &QWindow::visibleChanged, &unneeded, update);
    QObject::connect(&services.player, &Puls::Player::playingChanged, &unneeded, update);
    QObject::connect(&services.downloads, &Puls::Downloads::countsChanged, &unneeded, update);
    QObject::connect(&services.phoneSync, &Puls::PhoneSync::stateChanged, &unneeded, update);

    QObject::connect(&instance, &KDBusService::activateRequested, &application,
                     [&services](const QStringList &arguments, const QString &folder) { obey(services, arguments, folder, true); });
    obey(services, QGuiApplication::arguments(), QDir::currentPath(), false);

    const int code = QGuiApplication::exec();
    sleep.set(false);
    return code;
}
