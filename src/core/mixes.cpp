#include "mixes.h"

#include "database.h"
#include "library.h"
#include "moods.h"

#include <QDateTime>
#include <QHash>
#include <QJsonArray>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <limits>

namespace Puls
{
namespace
{

constexpr double kDayMs = 86'400'000.0;

// Tempo is often measured as half or double of what one would tap.
double tempoDistance(double a, double b)
{
    if (a <= 0.0 || b <= 0.0) {
        return 0.5;
    }
    const double octaves = std::abs(std::log2(a / b));
    return std::min(octaves, std::abs(octaves - 1.0));
}

double difference(const Track &a, const Track &b)
{
    double distance = 0.0;
    if (a.analysis && b.analysis) {
        const double energy = a.energy - b.energy;
        const double brightness = a.brightness - b.brightness;
        const double tempo = tempoDistance(a.tempo, b.tempo);
        distance = std::sqrt(2.0 * energy * energy + brightness * brightness + tempo * tempo);
    } else {
        distance = 0.6; // nothing is known about the sound
    }
    if (!a.shownArtist().isEmpty() && a.shownArtist().compare(b.shownArtist(), Qt::CaseInsensitive) == 0) {
        distance -= 0.18;
    }
    if (a.folder() == b.folder() && !a.folder().isEmpty()) {
        distance -= 0.15;
    }
    for (const QString &mood : a.moods) {
        distance -= b.moods.contains(mood) ? 0.12 : 0.0;
    }
    return distance;
}

// Moves songs so that an artist does not follow itself, as far as there are enough others.
void spreadArtists(std::vector<const Track *> &songs)
{
    for (std::size_t i = 1; i < songs.size(); ++i) {
        const QString last = songs[i - 1]->shownArtist();
        if (last.isEmpty() || songs[i]->shownArtist() != last) {
            continue;
        }
        const auto other = std::find_if(songs.begin() + static_cast<std::ptrdiff_t>(i) + 1, songs.end(),
                                        [&last](const Track *track) { return track->shownArtist() != last; });
        if (other == songs.end()) {
            return;
        }
        std::rotate(songs.begin() + static_cast<std::ptrdiff_t>(i), other, other + 1);
    }
}

// How often a song was played around this time of day, on working days and weekends apart.
QHash<qint64, double> usualNow(Database &database, qint64 nowMs)
{
    const QDateTime now = QDateTime::fromMSecsSinceEpoch(nowMs);
    const double hour = now.time().msecsSinceStartOfDay() / 3'600'000.0;
    const bool weekend = now.date().dayOfWeek() > 5;
    QHash<qint64, double> scores;
    database.attempt([&] {
        Statement query = database.prepare("SELECT track, started FROM plays WHERE complete AND started > ?");
        query.bind(nowMs - static_cast<qint64>(200 * kDayMs));
        while (query.step()) {
            const QDateTime started = QDateTime::fromMSecsSinceEpoch(query.integer(1));
            double apart = std::abs(started.time().msecsSinceStartOfDay() / 3'600'000.0 - hour);
            apart = std::min(apart, 24.0 - apart);
            if (apart < 2.0) {
                scores[query.integer(0)] += (1.0 - apart / 2.0) * ((started.date().dayOfWeek() > 5) == weekend ? 1.0 : 0.4);
            }
        }
    });
    return scores;
}

QSet<qint64> heardBetween(Database &database, qint64 fromMs, qint64 toMs)
{
    QSet<qint64> tracks;
    database.attempt([&] {
        Statement query = database.prepare("SELECT DISTINCT track FROM plays WHERE complete AND started >= ? AND started < ?");
        query.bind(fromMs, toMs);
        while (query.step()) {
            tracks.insert(query.integer(0));
        }
    });
    return tracks;
}

std::vector<const Track *> candidates(const MixRules &rules, const Library &library, Database &database, qint64 nowMs)
{
    const bool between = rules.heardToMs > 0;
    const QSet<qint64> heard = between ? heardBetween(database, rules.heardFromMs, rules.heardToMs) : QSet<qint64>();
    std::vector<const Track *> songs;
    for (const Track &track : library.tracks()) {
        if (!track.missing && rules.matches(track, nowMs) && (!between || heard.contains(track.id))) {
            songs.push_back(&track);
        }
    }
    return songs;
}

template<typename Key>
void sortBy(std::vector<const Track *> &songs, Key key)
{
    std::vector<std::pair<double, const Track *>> keyed;
    keyed.reserve(songs.size());
    for (const Track *track : songs) {
        keyed.emplace_back(key(*track), track);
    }
    std::stable_sort(keyed.begin(), keyed.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
    std::transform(keyed.begin(), keyed.end(), songs.begin(), [](const auto &each) { return each.second; });
}

} // namespace

bool MixRules::needsAnalysis() const
{
    return energyFrom > 0.0 || energyTo < 1.0 || brightnessFrom > 0.0 || brightnessTo < 1.0 || tempoFrom > 0 || tempoTo > 0;
}

bool MixRules::matches(const Track &track, qint64 nowMs) const
{
    const auto isOneOf = [](const QStringList &list, auto test) { return list.isEmpty() || std::any_of(list.begin(), list.end(), test); };
    const auto within = [nowMs](qint64 timeMs, int days) { return nowMs - timeMs <= static_cast<qint64>(days * kDayMs); };
    const QString folder = track.folder();
    if (!isOneOf(folders, [&folder](const QString &wanted) { return folder == wanted || (!wanted.isEmpty() && folder.startsWith(wanted + u'/')); })
        || !isOneOf(artists, [&track](const QString &wanted) { return track.shownArtist().compare(wanted, Qt::CaseInsensitive) == 0; })) {
        return false;
    }
    if (needsAnalysis()) {
        const bool sounds = track.analysis != 0 && track.loudness > -60.0 && track.energy >= energyFrom && track.energy <= energyTo
            && track.brightness >= brightnessFrom && track.brightness <= brightnessTo && (tempoFrom == 0 || track.tempo >= tempoFrom)
            && (tempoTo == 0 || (track.tempo > 0.0 && track.tempo <= tempoTo));
        // What somebody has said about a song counts more than what was measured.
        const bool said = !moods.isEmpty() && isOneOf(moods, [&track](const QString &mood) { return track.moods.contains(mood, Qt::CaseInsensitive); });
        if (!said && (!sounds || (!moods.isEmpty() && !track.moods.isEmpty()))) {
            return false;
        }
    } else if (!isOneOf(moods, [&track](const QString &mood) { return track.moods.contains(mood, Qt::CaseInsensitive); })) {
        return false;
    }
    return track.playCount >= playsFrom && (playsTo < 0 || track.playCount <= playsTo) && (unheardDays == 0 || track.lastPlayed == 0 || !within(track.lastPlayed, unheardDays))
        && (heardWithinDays == 0 || (track.lastPlayed != 0 && within(track.lastPlayed, heardWithinDays)))
        && (addedWithinDays == 0 || within(track.mtime / 1'000'000, addedWithinDays)) && track.rating >= ratingFrom
        && (!liked || track.favorite || track.rating >= 4) && (minutesTo == 0 || track.duration <= minutesTo * 60'000) && track.id != similarTo;
}

QList<qint64> makeMix(const MixRules &rules, const Library &library, Database &database, qint64 nowMs, std::mt19937_64 &random)
{
    std::vector<const Track *> songs = candidates(rules, library, database, nowMs);
    std::shuffle(songs.begin(), songs.end(), random); // also decides between songs that are equal below
    std::uniform_real_distribution<double> chance(1e-9, 1.0);
    // Weighted drawing without putting back: the smallest key comes first.
    const auto drawn = [&chance, &random](double weight) { return -std::log(chance(random)) / std::max(weight, 1e-6); };

    switch (rules.order) {
    case MixRules::Order::Random:
        break;
    case MixRules::Order::Clever:
        sortBy(songs, [&](const Track &track) {
            double weight = 1.0 + 0.25 * track.rating + (track.favorite ? 1.0 : 0.0) + 0.25 * std::log1p(track.playCount);
            if (track.lastPlayed != 0) {
                const double days = std::max(0.0, static_cast<double>(nowMs - track.lastPlayed) / kDayMs);
                weight *= 0.05 + 0.95 * (1.0 - std::exp(-days / 6.0));
            }
            return drawn(weight);
        });
        break;
    case MixRules::Order::MostPlayed:
        sortBy(songs, [](const Track &track) { return -static_cast<double>(track.playCount); });
        break;
    case MixRules::Order::LeastPlayed:
        sortBy(songs, [](const Track &track) { return static_cast<double>(track.playCount); });
        break;
    case MixRules::Order::Newest:
        sortBy(songs, [](const Track &track) { return -static_cast<double>(track.mtime); });
        break;
    case MixRules::Order::LongestUnheard:
        sortBy(songs, [](const Track &track) { return static_cast<double>(track.lastPlayed); });
        break;
    case MixRules::Order::Usual: {
        const QHash<qint64, double> scores = usualNow(database, nowMs);
        std::erase_if(songs, [&scores](const Track *track) { return !scores.contains(track->id); });
        sortBy(songs, [&](const Track &track) { return drawn(scores.value(track.id)); });
        break;
    }
    case MixRules::Order::Similar: {
        const Track *model = library.track(rules.similarTo);
        if (!model) {
            return {};
        }
        sortBy(songs, [model](const Track &track) { return difference(*model, track); });
        // The closest ones, but not always the same and not simply from close to far.
        const std::size_t pool = std::min(songs.size(), static_cast<std::size_t>(std::max(30, rules.limit * 3 / 2)));
        songs.resize(pool);
        double place = 0.0;
        sortBy(songs, [&](const Track &) { return drawn(std::exp(-3.0 * (place += 1.0) / static_cast<double>(pool))); });
        break;
    }
    }
    if (rules.limit > 0 && songs.size() > static_cast<std::size_t>(rules.limit)) {
        songs.resize(static_cast<std::size_t>(rules.limit));
    }
    if (rules.order == MixRules::Order::Clever || rules.order == MixRules::Order::Usual) {
        spreadArtists(songs);
    }
    QList<qint64> ids;
    ids.reserve(static_cast<qsizetype>(songs.size()));
    for (const Track *track : songs) {
        ids.append(track->id);
    }
    return ids;
}

int countMatches(const MixRules &rules, const Library &library, Database &database, qint64 nowMs)
{
    const std::vector<const Track *> songs = candidates(rules, library, database, nowMs);
    if (rules.order != MixRules::Order::Usual) {
        return static_cast<int>(songs.size());
    }
    const QHash<qint64, double> scores = usualNow(database, nowMs);
    return static_cast<int>(std::count_if(songs.begin(), songs.end(), [&scores](const Track *track) { return scores.contains(track->id); }));
}

// --- storage --------------------------------------------------------------------------------

QJsonObject MixRules::toJson() const
{
    static const MixRules standard;
    QJsonObject object;
    const auto number = [&object](const char *name, auto value, auto usual) {
        if (value != usual) {
            object.insert(QLatin1StringView(name), static_cast<double>(value));
        }
    };
    const auto list = [&object](const char *name, const QStringList &value) {
        if (!value.isEmpty()) {
            object.insert(QLatin1StringView(name), QJsonArray::fromStringList(value));
        }
    };
    object.insert(QStringLiteral("order"), static_cast<int>(order));
    object.insert(QStringLiteral("limit"), limit);
    list("folders", folders);
    list("artists", artists);
    list("moods", moods);
    number("energyFrom", energyFrom, standard.energyFrom);
    number("energyTo", energyTo, standard.energyTo);
    number("brightnessFrom", brightnessFrom, standard.brightnessFrom);
    number("brightnessTo", brightnessTo, standard.brightnessTo);
    number("tempoFrom", tempoFrom, standard.tempoFrom);
    number("tempoTo", tempoTo, standard.tempoTo);
    number("playsFrom", playsFrom, standard.playsFrom);
    number("playsTo", playsTo, standard.playsTo);
    number("unheardDays", unheardDays, standard.unheardDays);
    number("heardWithinDays", heardWithinDays, standard.heardWithinDays);
    number("addedWithinDays", addedWithinDays, standard.addedWithinDays);
    number("ratingFrom", ratingFrom, standard.ratingFrom);
    number("minutesTo", minutesTo, standard.minutesTo);
    if (liked) {
        object.insert(QStringLiteral("liked"), true);
    }
    return object;
}

MixRules MixRules::fromJson(const QJsonObject &object)
{
    MixRules rules;
    const auto list = [&object](const char *name) {
        QStringList result;
        for (const QJsonValue &value : object.value(QLatin1StringView(name)).toArray()) {
            result.append(value.toString());
        }
        return result;
    };
    const auto whole = [&object](const char *name, int usual, int from, int to) {
        return std::clamp(object.value(QLatin1StringView(name)).toInt(usual), from, to);
    };
    const auto part = [&object](const char *name, double usual) { return std::clamp(object.value(QLatin1StringView(name)).toDouble(usual), 0.0, 1.0); };
    constexpr int kMost = std::numeric_limits<int>::max();
    rules.order = static_cast<Order>(whole("order", static_cast<int>(rules.order), 0, static_cast<int>(Order::Usual)));
    rules.limit = whole("limit", rules.limit, 0, kMost);
    rules.folders = list("folders");
    rules.artists = list("artists");
    rules.moods = Moods::known(list("moods"));
    rules.energyFrom = part("energyFrom", rules.energyFrom);
    rules.energyTo = part("energyTo", rules.energyTo);
    rules.brightnessFrom = part("brightnessFrom", rules.brightnessFrom);
    rules.brightnessTo = part("brightnessTo", rules.brightnessTo);
    rules.tempoFrom = whole("tempoFrom", 0, 0, 400);
    rules.tempoTo = whole("tempoTo", 0, 0, 400);
    rules.playsFrom = whole("playsFrom", 0, 0, kMost);
    rules.playsTo = whole("playsTo", -1, -1, kMost);
    rules.unheardDays = whole("unheardDays", 0, 0, 36500);
    rules.heardWithinDays = whole("heardWithinDays", 0, 0, 36500);
    rules.addedWithinDays = whole("addedWithinDays", 0, 0, 36500);
    rules.ratingFrom = whole("ratingFrom", 0, 0, 5);
    rules.minutesTo = whole("minutesTo", 0, 0, 10000);
    rules.liked = object.value(u"liked").toBool();
    return rules;
}

} // namespace Puls
