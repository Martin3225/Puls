#include "listening.h"

#include "core/trackmodel.h"
#include "services.h"

#include <QLocale>

#include <algorithm>

namespace Puls
{
namespace
{

constexpr int kShownSongs = 50;
constexpr int kShownArtists = 20;

} // namespace

Statistics::Statistics(QObject *parent)
    : QObject(parent)
{
    m_timer.setSingleShot(true);
    m_timer.setInterval(0);
    connect(&m_timer, &QTimer::timeout, this, &Statistics::update);
    connect(&services().library, &Library::playAdded, this, &Statistics::scheduleUpdate);
    connect(&services().library, &Library::tracksReset, this, &Statistics::scheduleUpdate);
}

void Statistics::setActive(bool active)
{
    if (m_active != active) {
        m_active = active;
        emit activeChanged();
        if (m_active && m_stale) {
            update();
        }
    }
}

void Statistics::setPeriod(int period)
{
    if (m_period != period) {
        m_period = period;
        update();
    }
}

void Statistics::setDay(QDate day)
{
    if (m_day != day && day.isValid()) {
        m_day = day;
        update();
    }
}

std::pair<QDate, QDate> Statistics::range() const
{
    switch (m_period) {
    case Week: {
        const QDate monday = m_day.addDays(1 - m_day.dayOfWeek());
        return {monday, monday.addDays(7)};
    }
    case Month: {
        const QDate from(m_day.year(), m_day.month(), 1);
        return {from, from.addMonths(1)};
    }
    case Year:
        return {QDate(m_day.year(), 1, 1), QDate(m_day.year() + 1, 1, 1)};
    default: {
        const QDate today = QDate::currentDate();
        const QDate first = m_first.isValid() ? m_first : today;
        const bool byYears = first.addYears(2) <= today;
        return {QDate(first.year(), byYears ? 1 : first.month(), 1), byYears ? QDate(today.year() + 1, 1, 1) : QDate(today.year(), today.month(), 1).addMonths(1)};
    }
    }
}

void Statistics::scheduleUpdate()
{
    m_stale = true;
    if (m_active) {
        m_timer.start();
    }
}

void Statistics::update()
{
    m_stale = false;
    m_first = firstListeningDay(services().database);
    const auto [from, to] = range();
    m_step = m_period == Week || m_period == Month ? BarStep::Day : m_period == Year || from.addYears(2) > to ? BarStep::Month : BarStep::Year;
    m_report = makeReport(services().database, services().library, from, to, m_step);
    emit changed();
}

QString Statistics::title() const
{
    const auto [from, to] = range();
    const QDate last = to.addDays(-1);
    switch (m_period) {
    case Week:
        if (from.month() == last.month()) {
            return tr("%1–%2", "days of one month").arg(from.day()).arg(QLocale().toString(last, tr("d MMMM yyyy", "date")));
        }
        return QLocale().toString(from, tr("d MMMM", "date")) + QStringLiteral(" – ") + QLocale().toString(last, tr("d MMMM yyyy", "date"));
    case Month:
        return QLocale().standaloneMonthName(from.month()) + u' ' + QString::number(from.year());
    case Year:
        return QString::number(from.year());
    default:
        return m_first.isValid() ? tr("since %1").arg(QLocale().toString(m_first, tr("d MMMM yyyy", "date"))) : tr("all time");
    }
}

bool Statistics::hasPrevious() const
{
    return m_period != Everything && m_first.isValid() && m_first < range().first;
}

bool Statistics::hasNext() const
{
    return m_period != Everything && range().second <= QDate::currentDate();
}

void Statistics::previous()
{
    if (hasPrevious()) {
        setDay(range().first.addDays(-1));
    }
}

void Statistics::next()
{
    if (hasNext()) {
        setDay(range().second);
    }
}

QVariantMap Statistics::describe(qint64 track) const
{
    const Track *found = services().library.track(track);
    if (!found) {
        return {};
    }
    return {
        {"track", static_cast<double>(track)},
        {"title", found->shownTitle()},
        {"artist", found->shownArtist()},
        {"cover", coverUrl(*found)},
        {"missing", found->missing},
    };
}

QVariantMap Statistics::discovery() const
{
    QVariantMap map = describe(m_report.discovery);
    map.insert(QStringLiteral("plays"), m_report.discoveryPlays);
    return map;
}

QVariantList Statistics::bars() const
{
    QVariantList list;
    for (const Report::Bar &bar : m_report.bars) {
        QString label;
        QString name;
        switch (m_step) {
        case BarStep::Day:
            label = m_period == Week ? QLocale().standaloneDayName(bar.from.dayOfWeek(), QLocale::ShortFormat)
                : bar.from.day() % 7 == 1  ? tr("%1", "day of the month").arg(bar.from.day())
                                          : QString();
            name = QLocale().toString(bar.from, tr("dddd d MMMM", "date"));
            break;
        case BarStep::Month:
            label = QLocale().standaloneMonthName(bar.from.month(), QLocale::ShortFormat);
            name = QLocale().standaloneMonthName(bar.from.month()) + u' ' + QString::number(bar.from.year());
            break;
        case BarStep::Year:
            label = name = QString::number(bar.from.year());
            break;
        }
        list.append(QVariantMap{{"label", label}, {"name", name}, {"seconds", bar.seconds}, {"future", bar.from > QDate::currentDate()}});
    }
    return list;
}

QVariantList Statistics::topSongs() const
{
    QVariantList list;
    const double most = m_report.topSongs.empty() ? 0.0 : m_report.topSongs.front().plays;
    for (const Report::Song &song : m_report.topSongs) {
        if (list.size() >= kShownSongs || song.plays == 0) {
            break;
        }
        QVariantMap map = describe(song.track);
        if (map.isEmpty()) {
            continue;
        }
        map.insert(QStringLiteral("plays"), song.plays);
        map.insert(QStringLiteral("seconds"), song.seconds);
        map.insert(QStringLiteral("share"), song.plays / most);
        list.append(map);
    }
    return list;
}

QVariantList Statistics::topArtists() const
{
    QVariantList list;
    const double most = m_report.topArtists.empty() ? 0.0 : m_report.topArtists.front().plays;
    for (const Report::Artist &artist : m_report.topArtists) {
        if (list.size() >= kShownArtists || artist.plays == 0) {
            break;
        }
        QVariantMap map = describe(artist.track);
        map.insert(QStringLiteral("artist"), artist.name);
        map.insert(QStringLiteral("plays"), artist.plays);
        map.insert(QStringLiteral("seconds"), artist.seconds);
        map.insert(QStringLiteral("share"), artist.plays / most);
        list.append(map);
    }
    return list;
}

QVariantList Statistics::hours() const
{
    const double most = *std::max_element(m_report.hours.begin(), m_report.hours.end());
    QVariantList list;
    list.reserve(static_cast<qsizetype>(m_report.hours.size()));
    for (const double seconds : m_report.hours) {
        list.append(most > 0.0 ? seconds / most : 0.0);
    }
    return list;
}

QString Statistics::hourName(int index) const
{
    const int hour = index % 24;
    return tr("%1, %2:00–%3:00").arg(QLocale().standaloneDayName(index / 24 + 1)).arg(hour).arg(hour + 1);
}

double Statistics::hourSeconds(int index) const
{
    return index >= 0 && index < static_cast<int>(m_report.hours.size()) ? m_report.hours[index] : 0.0;
}

QString Statistics::busiest() const
{
    if (isEmpty()) {
        return {};
    }
    static const std::array<QString, 7> days{tr("on Mondays"), tr("on Tuesdays"), tr("on Wednesdays"), tr("on Thursdays"), tr("on Fridays"), tr("on Saturdays"), tr("on Sundays")};
    std::array<double, 7> perDay{};
    std::array<double, 24> perHour{};
    for (std::size_t i = 0; i < m_report.hours.size(); ++i) {
        perDay[i / 24] += m_report.hours[i];
        perHour[i % 24] += m_report.hours[i];
    }
    const auto day = std::max_element(perDay.begin(), perDay.end()) - perDay.begin();
    const auto hour = std::max_element(perHour.begin(), perHour.end()) - perHour.begin();
    if (m_report.activeDays < 3) {
        return tr("Mostly between %1:00 and %2:00").arg(hour).arg(hour + 1);
    }
    return tr("Mostly %1 and between %2:00 and %3:00").arg(days[day]).arg(hour).arg(hour + 1);
}

void Statistics::playTop(int count) const
{
    QList<qint64> tracks;
    for (const Report::Song &song : m_report.topSongs) {
        const Track *track = services().library.track(song.track);
        if (track && !track->missing && song.plays > 0 && tracks.size() < count) {
            tracks.append(song.track);
        }
    }
    if (!tracks.isEmpty()) {
        services().player.playTracks(tracks, 0);
    }
}

} // namespace Puls
