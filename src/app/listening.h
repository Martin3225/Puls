#pragma once

#include "core/statistics.h"

#include <QDate>
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

namespace Puls
{

// The numbers behind the page with statistics and the recap. Counts only while somebody looks.
class Statistics : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool active READ isActive WRITE setActive NOTIFY activeChanged)
    Q_PROPERTY(int period READ period WRITE setPeriod NOTIFY changed)
    Q_PROPERTY(QString day READ dayText WRITE setDayText NOTIFY changed) // any day of the period, as 2026-12-31
    Q_PROPERTY(QString title READ title NOTIFY changed)
    Q_PROPERTY(bool hasPrevious READ hasPrevious NOTIFY changed)
    Q_PROPERTY(bool hasNext READ hasNext NOTIFY changed)
    Q_PROPERTY(bool empty READ isEmpty NOTIFY changed)
    Q_PROPERTY(double seconds READ seconds NOTIFY changed)
    Q_PROPERTY(int plays READ plays NOTIFY changed)
    Q_PROPERTY(int songs READ songs NOTIFY changed)
    Q_PROPERTY(int artists READ artists NOTIFY changed)
    Q_PROPERTY(int added READ added NOTIFY changed)
    Q_PROPERTY(int activeDays READ activeDays NOTIFY changed)
    Q_PROPERTY(int longestStreak READ longestStreak NOTIFY changed)
    Q_PROPERTY(QVariantMap discovery READ discovery NOTIFY changed)
    // {label, name, seconds}: the label is short and sometimes empty, the name is a full one.
    Q_PROPERTY(QVariantList bars READ bars NOTIFY changed)
    // {track, title, artist, cover, plays, seconds, share}
    Q_PROPERTY(QVariantList topSongs READ topSongs NOTIFY changed)
    Q_PROPERTY(QVariantList topArtists READ topArtists NOTIFY changed)
    // Seven days with 24 hours each, 0 to 1.
    Q_PROPERTY(QVariantList hours READ hours NOTIFY changed)
    Q_PROPERTY(QString busiest READ busiest NOTIFY changed)

public:
    enum Period { Week, Month, Year, Everything };
    Q_ENUM(Period)

    explicit Statistics(QObject *parent = nullptr);

    bool isActive() const { return m_active; }
    void setActive(bool active);
    int period() const { return m_period; }
    void setPeriod(int period);
    QString dayText() const { return m_day.toString(Qt::ISODate); }
    void setDayText(const QString &day) { setDay(QDate::fromString(day, Qt::ISODate)); }
    void setDay(QDate day);

    QString title() const;
    bool hasPrevious() const;
    bool hasNext() const;
    bool isEmpty() const { return m_report.seconds < 1.0; }
    double seconds() const { return m_report.seconds; }
    int plays() const { return m_report.plays; }
    int songs() const { return m_report.songs; }
    int artists() const { return m_report.artists; }
    int added() const { return m_report.added; }
    int activeDays() const { return m_report.activeDays; }
    int longestStreak() const { return m_report.longestStreak; }
    QVariantMap discovery() const;
    QVariantList bars() const;
    QVariantList topSongs() const;
    QVariantList topArtists() const;
    QVariantList hours() const;
    QString busiest() const;

    Q_INVOKABLE void previous();
    Q_INVOKABLE void next();
    Q_INVOKABLE QString hourName(int index) const; // of `hours`: "Friday, 20:00–21:00"
    Q_INVOKABLE double hourSeconds(int index) const;
    Q_INVOKABLE void playTop(int count) const;

signals:
    void activeChanged();
    void changed();

private:
    std::pair<QDate, QDate> range() const;
    void update();
    void scheduleUpdate();
    QVariantMap describe(qint64 track) const;

    bool m_active = false;
    bool m_stale = true;
    int m_period = Month;
    QDate m_day = QDate::currentDate();
    QDate m_first;
    BarStep m_step = BarStep::Day;
    Report m_report;
    QTimer m_timer;
};

} // namespace Puls
