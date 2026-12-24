#include "inhibition.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>

#include <utility>

namespace Puls
{

Inhibition::Inhibition(Kind kind, const QString &reason, QObject *parent)
    : QObject(parent)
    , m_service(kind == Screen ? QStringLiteral("org.freedesktop.ScreenSaver") : QStringLiteral("org.freedesktop.PowerManagement.Inhibit"))
    , m_path(kind == Screen ? QStringLiteral("/org/freedesktop/ScreenSaver") : QStringLiteral("/org/freedesktop/PowerManagement/Inhibit"))
    , m_reason(reason)
{
}

void Inhibition::set(bool wanted)
{
    if (m_wanted == wanted) {
        return;
    }
    m_wanted = wanted;
    if (wanted) {
        ask();
    } else {
        release();
    }
}

void Inhibition::ask()
{
    if (m_asking || m_cookie != 0) {
        return;
    }
    m_asking = true;
    QDBusMessage message = QDBusMessage::createMethodCall(m_service, m_path, m_service, QStringLiteral("Inhibit"));
    message << QStringLiteral("Puls") << m_reason;
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        watcher->deleteLater();
        m_asking = false;
        const QDBusPendingReply<uint> reply = *watcher;
        if (!reply.isError()) {
            m_cookie = reply.value();
            if (!m_wanted) {
                release(); // changed their mind before the answer came
            }
        }
    });
}

void Inhibition::release()
{
    if (m_cookie != 0) {
        QDBusMessage message = QDBusMessage::createMethodCall(m_service, m_path, m_service, QStringLiteral("UnInhibit"));
        message << std::exchange(m_cookie, 0U);
        QDBusConnection::sessionBus().send(message);
    }
}

} // namespace Puls
