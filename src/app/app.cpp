#include "app.h"

#include "services.h"

#include <KWindowShadow>

#include <QClipboard>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QGuiApplication>
#include <QLocale>
#include <QStandardPaths>
#include <QUrl>

#include <cmath>
#include <utility>

namespace Puls
{

App::App(QObject *parent)
    : QObject(parent)
{
}

App::~App() = default;

App *App::create(QQmlEngine *, QJSEngine *)
{
    QJSEngine::setObjectOwnership(&services().app, QJSEngine::CppOwnership);
    return &services().app;
}

// --- window ---------------------------------------------------------------------------------

void App::attach(QQuickWindow *window)
{
    m_window = window;
    window->installEventFilter(this);
    connect(window, &QWindow::visibilityChanged, this, &App::refreshVisible);
    m_coverage = std::make_unique<Coverage>();
    connect(m_coverage.get(), &Coverage::coveredChanged, this, &App::refreshVisible);
    refreshVisible();
}

bool App::eventFilter(QObject *object, QEvent *event)
{
    if (object == m_window && (event->type() == QEvent::Expose || event->type() == QEvent::Hide || event->type() == QEvent::Show)) {
        refreshVisible();
    }
    return QObject::eventFilter(object, event);
}

void App::refreshVisible()
{
    // The compositor stops exposing windows that are minimised or on another desktop.
    const bool visible = m_window && m_window->isVisible() && m_window->isExposed() && m_window->visibility() != QWindow::Minimized
        && !(m_coverage && m_coverage->isCovered());
    if (visible != m_visible) {
        m_visible = visible;
        emit visibleChanged();
    }
}

void App::setShadow(bool enabled, int radius)
{
    m_shadow.reset();
    if (!enabled || !m_window) {
        return;
    }
    constexpr int kReach = 36;
    constexpr int kDrop = 8; // the light comes from above
    const int corner = kReach + radius;
    const int side = 2 * corner + 1;
    QImage image(side, side, QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < side; ++y) {
        for (int x = 0; x < side; ++x) {
            const auto distance = [&](double shift) {
                const double half = side / 2.0 - kReach;
                const double dx = std::abs(x + 0.5 - side / 2.0) - half + radius;
                const double dy = std::abs(y + 0.5 - shift - side / 2.0) - half + radius;
                return std::hypot(std::max(dx, 0.0), std::max(dy, 0.0)) + std::min(std::max(dx, dy), 0.0) - radius;
            };
            const double soft = std::clamp(1.0 - (distance(kDrop) + 6.0) / (kReach - kDrop + 6.0), 0.0, 1.0);
            const double edge = std::clamp(1.5 - distance(0.0), 0.0, 1.0);
            const double alpha = std::max(0.42 * soft * soft * soft, 0.28 * edge);
            image.setPixel(x, y, qRgba(0, 0, 0, static_cast<int>(alpha * 255.0)));
        }
    }
    const auto tile = [&image](int x, int y, int width, int height) {
        auto result = KWindowShadowTile::Ptr::create();
        result->setImage(image.copy(x, y, width, height));
        return result;
    };
    m_shadow = std::make_unique<KWindowShadow>();
    m_shadow->setPadding({kReach, kReach, kReach, kReach});
    m_shadow->setTopLeftTile(tile(0, 0, corner, corner));
    m_shadow->setTopTile(tile(corner, 0, 1, kReach));
    m_shadow->setTopRightTile(tile(corner + 1, 0, corner, corner));
    m_shadow->setRightTile(tile(side - kReach, corner, kReach, 1));
    m_shadow->setBottomRightTile(tile(corner + 1, corner + 1, corner, corner));
    m_shadow->setBottomTile(tile(corner, side - kReach, 1, kReach));
    m_shadow->setBottomLeftTile(tile(0, corner + 1, corner, corner));
    m_shadow->setLeftTile(tile(0, corner, kReach, 1));
    m_shadow->setWindow(m_window);
    m_shadow->create();
}

void App::quit()
{
    QCoreApplication::exit(0);
}

void App::raise()
{
    if (m_window) {
        m_window->setVisible(true); // show() would also undo that it is maximised
        m_window->raise();
        m_window->requestActivate();
    }
}

void App::setScreenOn(bool on)
{
    if (m_screenWanted != on) {
        m_screenWanted = on;
        emit screenOnChanged();
        m_screen.set(on);
    }
}

// --- texts ----------------------------------------------------------------------------------

QString App::time(double seconds)
{
    const auto whole = static_cast<qint64>(std::max(0.0, seconds));
    const QString rest = QStringLiteral("%1").arg(whole % 60, 2, 10, QLatin1Char('0'));
    if (whole >= 3600) {
        return QStringLiteral("%1:%2:%3").arg(whole / 3600).arg(whole / 60 % 60, 2, 10, QLatin1Char('0')).arg(rest);
    }
    return QStringLiteral("%1:%2").arg(whole / 60).arg(rest);
}

QString App::longTime(double seconds)
{
    const auto minutes = static_cast<qint64>(std::llround(seconds / 60.0));
    if (minutes < 60) {
        return QStringLiteral("%1 min").arg(minutes);
    }
    return minutes < 600 && minutes % 60 != 0 ? QStringLiteral("%1 h %2 min").arg(minutes / 60).arg(minutes % 60)
                                              : QStringLiteral("%1 h").arg(std::llround(static_cast<double>(minutes) / 60.0));
}

QString App::size(double bytes)
{
    const QLocale czech(QLocale::Czech);
    if (bytes >= 1e9) {
        return QStringLiteral("%1 GB").arg(czech.toString(bytes / 1e9, 'f', 1));
    }
    return bytes >= 1e6 ? QStringLiteral("%1 MB").arg(czech.toString(bytes / 1e6, 'f', bytes < 1e7 ? 1 : 0))
                        : QStringLiteral("%1 kB").arg(czech.toString(std::ceil(bytes / 1e3), 'f', 0));
}

QString App::date(double msecs)
{
    if (msecs <= 0) {
        return {};
    }
    const QDate day = QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(msecs)).date();
    const qint64 ago = day.daysTo(QDate::currentDate());
    if (ago == 0) {
        return QStringLiteral("dnes");
    }
    if (ago == 1) {
        return QStringLiteral("včera");
    }
    return QLocale(QLocale::Czech).toString(day, QStringLiteral("d. M. yyyy"));
}

QString App::plural(int count, const QString &one, const QString &few, const QString &many)
{
    return QLocale(QLocale::Czech).toString(count) + u' ' + (count == 1 ? one : count >= 2 && count <= 4 ? few : many);
}

QString App::songs(int count)
{
    return plural(count, QStringLiteral("skladba"), QStringLiteral("skladby"), QStringLiteral("skladeb"));
}

// --- actions --------------------------------------------------------------------------------

QVariantMap App::details(double track) const
{
    const Track *found = services().library.track(static_cast<qint64>(track));
    return found ? describeTrack(*found, services().library.absolutePath(*found)) : QVariantMap();
}

bool App::copyLink(double track)
{
    const Track *found = services().library.track(static_cast<qint64>(track));
    if (!found) {
        return false;
    }
    if (found->link.isEmpty()) {
        notify(tr("U téhle skladby není uložený žádný odkaz"));
        return false;
    }
    QGuiApplication::clipboard()->setText(found->link);
    notify(tr("Odkaz zkopírován"));
    return true;
}

void App::openLink(double track)
{
    const Track *found = services().library.track(static_cast<qint64>(track));
    if (found && !found->link.isEmpty()) {
        openUrl(found->link);
    }
}

void App::openUrl(const QString &url)
{
    const QUrl parsed(url);
    if (parsed.scheme() == u"https" || parsed.scheme() == u"http") {
        QDesktopServices::openUrl(parsed);
    }
}

void App::showInFolder(double track)
{
    const Track *found = services().library.track(static_cast<qint64>(track));
    if (!found) {
        return;
    }
    const QString file = services().library.absolutePath(*found);
    QDBusMessage message = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.FileManager1"),
                                                          QStringLiteral("/org/freedesktop/FileManager1"),
                                                          QStringLiteral("org.freedesktop.FileManager1"), QStringLiteral("ShowItems"));
    message << QStringList{QUrl::fromLocalFile(file).toString(QUrl::FullyEncoded)} << QString();
    if (!QDBusConnection::sessionBus().send(message)) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(file.section(u'/', 0, -2)));
    }
}

void App::copyText(const QString &text)
{
    QGuiApplication::clipboard()->setText(text);
}

QString App::clipboardText() const
{
    return QGuiApplication::clipboard()->text();
}

QString App::pictureFile(const QString &name)
{
    QString folder = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    if (const QString home = qEnvironmentVariable("PULS_HOME"); !home.isEmpty()) {
        folder = home + QStringLiteral("/pictures");
    }
    if (folder.isEmpty() || !QDir().mkpath(folder)) {
        return {};
    }
    QString file = folder + u'/' + name + QStringLiteral(".png");
    for (int number = 2; QFile::exists(file); ++number) {
        file = folder + u'/' + name + QStringLiteral(" (%1).png").arg(number);
    }
    return file;
}

void App::playNext(double track)
{
    services().queue.insertNext({static_cast<qint64>(track)});
    notify(tr("Zahraje se jako další"));
}

void App::enqueue(double track)
{
    services().queue.append({static_cast<qint64>(track)});
    notify(tr("Přidáno na konec fronty"));
}

void App::open(const QList<QUrl> &urls)
{
    QStringList files;
    QStringList links;
    for (const QUrl &url : urls) {
        if (url.isLocalFile()) {
            files.append(url.toLocalFile());
        } else {
            links.append(url.toString());
        }
    }
    if (!links.isEmpty()) {
        emit linksOpened(links.join(u'\n'));
    }
    if (!files.isEmpty()) {
        services().library.open(files).then(this, [this](const QList<qint64> &songs) {
            if (songs.isEmpty()) {
                notify(tr("Není tu žádná hudba, kterou umím přehrát"));
            }
            services().player.playNow(songs);
        });
    }
}

void App::notify(const QString &text)
{
    emit toast(text);
}

} // namespace Puls
