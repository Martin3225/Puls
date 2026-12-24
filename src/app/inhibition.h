#pragma once

#include <QObject>
#include <QString>

namespace Puls
{

// Asks the desktop not to turn something off: the screen, or the whole computer. Works over the
// two D-Bus interfaces that all desktops share.
class Inhibition : public QObject
{
    Q_OBJECT

public:
    enum Kind { Screen, Sleep };

    Inhibition(Kind kind, const QString &reason, QObject *parent);

    void set(bool wanted);

private:
    void ask();
    void release();

    QString m_service;
    QString m_path;
    QString m_reason;
    bool m_wanted = false;
    bool m_asking = false;
    unsigned int m_cookie = 0;
};

} // namespace Puls
