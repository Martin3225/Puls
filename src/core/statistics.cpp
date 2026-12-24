#include "statistics.h"

#include "database.h"
#include "library.h"

#include <QDateTime>
#include <QHash>
#include <QSet>

#include <algorithm>
#include <tuple>

namespace Puls
{
namespace
{

QDate stepAfter(QDate day, BarStep step)
{
    switch (step) {
    case BarStep::Day:
        return day.addDays(1);
    case BarStep::Month:
        return day.addMonths(1);
    default:
        return day.addYears(1);
    }
}

} // namespace

QDate firstListeningDay(Database &database)
{
    QDate day;
    database.attempt([&] {
        Statement query = database.prepare("SELECT MIN(started) FROM plays");
        if (query.step() && !query.isNull(0)) {
            day = QDateTime::fromMSecsSinceEpoch(query.integer(0)).date();
        }
    });
    return day;
}

Report makeReport(Database &database, const Library &library, QDate from, QDate to, BarStep step)
{
    Report report;
    report.from = from;
    report.to = to;
    for (QDate day = from; day < to; day = stepAfter(day, step)) {
        report.bars.push_back({day, 0.0});
    }
    const qint64 begin = from.startOfDay().toMSecsSinceEpoch();
    const qint64 end = to.startOfDay().toMSecsSinceEpoch();

    QHash<qint64, Report::Song> songs;
    QHash<QString, Report::Artist> artists;
    QHash<QString, int> bestOfArtist;
    QSet<QDate> days;
    database.attempt([&] {
        Statement query = database.prepare("SELECT track, started, heard, complete FROM plays WHERE started >= ? AND started < ? ORDER BY started");
        query.bind(begin, end);
        while (query.step()) {
            const qint64 id = query.integer(0);
            const QDateTime started = QDateTime::fromMSecsSinceEpoch(query.integer(1));
            const double seconds = query.integer(2) / 1000.0;
            const int plays = query.integer(3) != 0 ? 1 : 0;
            const QDate day = started.date();
            report.seconds += seconds;
            report.plays += plays;
            report.hours[(day.dayOfWeek() - 1) * 24 + started.time().hour()] += seconds;
            days.insert(day);
            const auto bar = std::upper_bound(report.bars.begin(), report.bars.end(), day, [](QDate wanted, const Report::Bar &each) { return wanted < each.from; });
            if (bar != report.bars.begin()) {
                std::prev(bar)->seconds += seconds;
            }
            Report::Song &song = songs[id];
            song.track = id;
            song.plays += plays;
            song.seconds += seconds;
        }
    });

    for (const Report::Song &song : songs) {
        report.topSongs.push_back(song);
        const Track *track = library.track(song.track);
        const QString name = track ? track->shownArtist() : QString();
        if (name.isEmpty()) {
            continue;
        }
        Report::Artist &artist = artists[name.toCaseFolded()];
        artist.plays += song.plays;
        artist.seconds += song.seconds;
        int &best = bestOfArtist[name.toCaseFolded()];
        if (artist.track == 0 || song.plays > best) {
            artist.name = name;
            artist.track = song.track;
            best = song.plays;
        }
    }
    report.topArtists.assign(artists.begin(), artists.end());
    const auto more = [](const auto &a, const auto &b) { return std::tie(a.plays, a.seconds, a.track) > std::tie(b.plays, b.seconds, b.track); };
    std::sort(report.topSongs.begin(), report.topSongs.end(), more);
    std::sort(report.topArtists.begin(), report.topArtists.end(), more);
    report.songs = static_cast<int>(report.topSongs.size());
    report.artists = static_cast<int>(report.topArtists.size());

    const qint64 beginNs = begin * 1'000'000;
    const qint64 endNs = end * 1'000'000;
    for (const Track &track : library.tracks()) {
        if (!track.missing && track.mtime >= beginNs && track.mtime < endNs) {
            ++report.added;
            if (const auto song = songs.constFind(track.id); song != songs.constEnd() && song->plays > report.discoveryPlays) {
                report.discovery = track.id;
                report.discoveryPlays = song->plays;
            }
        }
    }

    QList<QDate> sorted(days.begin(), days.end());
    std::sort(sorted.begin(), sorted.end());
    int streak = 0;
    for (qsizetype i = 0; i < sorted.size(); ++i) {
        streak = i > 0 && sorted[i - 1].addDays(1) == sorted[i] ? streak + 1 : 1;
        report.longestStreak = std::max(report.longestStreak, streak);
    }
    report.activeDays = static_cast<int>(sorted.size());
    return report;
}

} // namespace Puls
