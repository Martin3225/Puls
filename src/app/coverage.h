#pragma once

#include <QObject>
#include <QTimer>

#include <memory>

namespace Puls
{

// Knows whether another window, a full-screen game for instance, hides the whole window of the
// player. Wayland does not tell and lets programs draw under it in vain. KDE does, but only to
// programs whose installed .desktop file asks for it; others stay "not covered" for ever.
class Coverage : public QObject
{
    Q_OBJECT

public:
    explicit Coverage(QObject *parent = nullptr);
    ~Coverage() override;

    bool isCovered() const { return m_covered; }

signals:
    void coveredChanged();

private:
    struct Desktop;

    void refresh();

    std::unique_ptr<Desktop> m_desktop;
    QTimer m_soon; // many things change at once when windows are moved around
    bool m_covered = false;
};

} // namespace Puls
