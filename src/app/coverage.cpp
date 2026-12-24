#include "coverage.h"

#ifdef PULS_KWAYLAND
#include <KWayland/Client/connection_thread.h>
#include <KWayland/Client/plasmawindowmanagement.h>
#include <KWayland/Client/registry.h>
#endif

#include <QGuiApplication>

#include <algorithm>

namespace Puls
{

#ifdef PULS_KWAYLAND

using namespace KWayland::Client;

struct Coverage::Desktop
{
    Registry registry;
    std::unique_ptr<PlasmaWindowManagement> windows;
};

namespace
{

// An empty list means everywhere.
bool meet(const QStringList &one, const QStringList &other)
{
    return one.isEmpty() || other.isEmpty() || std::any_of(one.begin(), one.end(), [&other](const QString &place) { return other.contains(place); });
}

bool hides(const PlasmaWindow &above, const PlasmaWindow &below)
{
    if (above.pid() == below.pid() || above.isMinimized() || above.skipTaskbar() || !above.geometry().contains(below.geometry())) {
        return false;
    }
    // Which desktop is shown is not known here. Where ours is, that one is.
    const bool together = below.plasmaVirtualDesktops().isEmpty() ? above.plasmaVirtualDesktops().isEmpty() || above.isActive()
                                                                 : meet(above.plasmaVirtualDesktops(), below.plasmaVirtualDesktops());
    return together && meet(above.plasmaActivities(), below.plasmaActivities());
}

} // namespace

Coverage::Coverage(QObject *parent)
    : QObject(parent)
{
    m_soon.setSingleShot(true);
    m_soon.setInterval(100);
    connect(&m_soon, &QTimer::timeout, this, &Coverage::refresh);

    ConnectionThread *connection = QGuiApplication::platformName().startsWith(u"wayland") ? ConnectionThread::fromApplication(this) : nullptr;
    if (!connection) {
        return;
    }
    m_desktop = std::make_unique<Desktop>();
    connect(&m_desktop->registry, &Registry::plasmaWindowManagementAnnounced, this, [this](quint32 name, quint32 version) {
        const auto soon = [this] {
            if (!m_soon.isActive()) {
                m_soon.start();
            }
        };
        m_desktop->windows.reset(m_desktop->registry.createPlasmaWindowManagement(name, version));
        PlasmaWindowManagement *windows = m_desktop->windows.get();
        connect(windows, &PlasmaWindowManagement::windowCreated, this, [this, soon](PlasmaWindow *window) {
            connect(window, &PlasmaWindow::geometryChanged, this, soon);
            connect(window, &PlasmaWindow::minimizedChanged, this, soon);
            connect(window, &PlasmaWindow::plasmaVirtualDesktopEntered, this, soon);
            connect(window, &PlasmaWindow::plasmaVirtualDesktopLeft, this, soon);
            connect(window, &PlasmaWindow::unmapped, this, soon);
            soon();
        });
        connect(windows, &PlasmaWindowManagement::stackingOrderUuidsChanged, this, soon);
        connect(windows, &PlasmaWindowManagement::activeWindowChanged, this, soon);
    });
    m_desktop->registry.create(connection);
    m_desktop->registry.setup();
}

Coverage::~Coverage() = default;

void Coverage::refresh()
{
    const QList<PlasmaWindow *> windows = m_desktop->windows->windows();
    const QList<QByteArray> order = m_desktop->windows->stackingOrderUuids(); // from the bottom
    const auto ours = std::find_if(windows.begin(), windows.end(), [](const PlasmaWindow *window) { return window->pid() == QCoreApplication::applicationPid(); });
    bool covered = false;
    if (ours != windows.end()) {
        const qsizetype place = order.indexOf((*ours)->uuid());
        covered = place >= 0 && std::any_of(windows.begin(), windows.end(), [&](const PlasmaWindow *window) {
            return order.indexOf(window->uuid()) > place && hides(*window, **ours);
        });
    }
    if (covered != m_covered) {
        m_covered = covered;
        emit coveredChanged();
    }
}

#else

struct Coverage::Desktop
{
};

Coverage::Coverage(QObject *parent)
    : QObject(parent)
{
}

Coverage::~Coverage() = default;

void Coverage::refresh()
{
}

#endif

} // namespace Puls
