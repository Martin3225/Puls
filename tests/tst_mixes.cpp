#include "core/database.h"
#include "core/library.h"
#include "core/mixes.h"
#include "core/statistics.h"

#include <QDateTime>
#include <QHash>
#include <QSet>
#include <QTest>

using namespace Puls;

namespace
{

constexpr qint64 kDay = 86'400'000;

qint64 at(int year, int month, int day, int hour = 12, int minute = 0)
{
    return QDateTime(QDate(year, month, day), QTime(hour, minute)).toMSecsSinceEpoch();
}

const qint64 kNow = at(2026, 12, 23, 20);

struct Song
{
    QString path;
    QString artist;
    double energy = 0.5;
    double brightness = 0.5;
    double tempo = 120.0;
    int analysis = 1;
    int addedDaysAgo = 500;
    int rating = 0;
    bool favorite = false;
    QString moods;
    int minutes = 3;
    bool missing = false;
};

} // namespace

class MixesTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<Database> m_database;
    std::unique_ptr<Library> m_library;
    std::mt19937_64 m_random{42};

    void add(const Song &song)
    {
        m_database->run("INSERT INTO tracks (path, size, mtime, title, artist, duration, analysis, loudness, energy, brightness, tempo, rating, favorite, moods, missing) "
                        "VALUES (?, 1, ?, ?, ?, ?, ?, -14.0, ?, ?, ?, ?, ?, ?, ?)",
                        song.path, (kNow - song.addedDaysAgo * kDay) * 1'000'000, song.path.section('/', -1), song.artist, song.minutes * 60'000, song.analysis,
                        song.energy, song.brightness, song.tempo, song.rating, song.favorite, song.moods, song.missing);
    }
    void play(qint64 track, qint64 when, int times = 1, bool complete = true)
    {
        for (int i = 0; i < times; ++i) {
            m_database->run("INSERT INTO plays (track, started, heard, complete) VALUES (?, ?, ?, ?)", track, when + i * 1000, complete ? 180'000 : 5'000, complete);
        }
    }
    void open() { m_library = std::make_unique<Library>(*m_database); }
    QList<qint64> mix(const MixRules &rules) { return makeMix(rules, *m_library, *m_database, kNow, m_random); }
    QStringList names(const MixRules &rules)
    {
        QStringList result;
        for (const qint64 id : mix(rules)) {
            result.append(m_library->track(id)->fileName());
        }
        result.sort();
        return result;
    }

private slots:
    void init()
    {
        m_library.reset();
        m_database = std::make_unique<Database>(":memory:");
    }

    void report()
    {
        for (int i = 1; i <= 4; ++i) {
            add({.path = QStringLiteral("%1.m4a").arg(i), .artist = i < 3 ? "Ann" : i == 3 ? "ann" : "Bob", .addedDaysAgo = i == 4 ? 10 : 500});
        }
        play(1, at(2026, 11, 30, 23, 59)); // the month before
        play(1, at(2026, 12, 1, 0, 0), 2);
        play(2, at(2026, 12, 2, 8), 3);
        play(4, at(2026, 12, 3, 8), 4);
        play(4, at(2026, 12, 7, 20)); // a Monday
        play(3, at(2026, 12, 7, 21), 1, false); // only a few seconds of it
        play(1, at(2027, 1, 1, 0, 0)); // the month after
        open();

        const Report report = makeReport(*m_database, *m_library, QDate(2026, 12, 1), QDate(2027, 1, 1), BarStep::Day);
        QCOMPARE(report.plays, 10);
        QCOMPARE(report.seconds, 10 * 180.0 + 5.0);
        QCOMPARE(report.songs, 4);
        QCOMPARE(report.artists, 2); // however the name is written
        QCOMPARE(report.activeDays, 4);
        QCOMPARE(report.longestStreak, 3);
        QCOMPARE(report.added, 1);
        QCOMPARE(report.discovery, 4);
        QCOMPARE(report.bars.size(), 31U);
        QCOMPARE(report.bars[0].seconds, 360.0);
        QCOMPARE(report.bars[1].seconds, 540.0);
        QCOMPARE(report.bars[3].seconds, 0.0);
        QCOMPARE(report.bars[6].seconds, 185.0);
        QCOMPARE(report.topSongs[0].track, 4);
        QCOMPARE(report.topSongs[0].plays, 5);
        QCOMPARE(report.topSongs[1].track, 2);
        QCOMPARE(report.topArtists[0].name, QString("Ann")); // 2 + 3 plays, and more seconds than Bob's five
        QCOMPARE(report.topArtists[0].track, 2);
        QCOMPARE(report.hours[0 * 24 + 20], 180.0);
        QCOMPARE(report.hours[0 * 24 + 21], 5.0);
        QCOMPARE(report.hours[1 * 24 + 0], 360.0);

        const Report year = makeReport(*m_database, *m_library, QDate(2026, 1, 1), QDate(2027, 1, 1), BarStep::Month);
        QCOMPARE(year.bars.size(), 12U);
        QCOMPARE(year.bars[10].seconds, 180.0);
        QCOMPARE(year.bars[11].seconds, report.seconds);
        QCOMPARE(firstListeningDay(*m_database), QDate(2026, 11, 30));
        const Report nothing = makeReport(*m_database, *m_library, QDate(2020, 1, 1), QDate(2021, 1, 1), BarStep::Month);
        QCOMPARE(nothing.plays, 0);
        QCOMPARE(nothing.discovery, 0);
    }

    void daysOfTheClockChange()
    {
        add({.path = "a.m4a"});
        for (const QDate day : {QDate(2026, 3, 29), QDate(2026, 10, 25)}) {
            play(1, day.startOfDay().toMSecsSinceEpoch());
            play(1, day.endOfDay().toMSecsSinceEpoch());
        }
        open();
        for (const QDate day : {QDate(2026, 3, 29), QDate(2026, 10, 25)}) {
            const Report report = makeReport(*m_database, *m_library, day, day.addDays(1), BarStep::Day);
            QCOMPARE(report.plays, 2);
            QCOMPARE(report.bars.size(), 1U);
            QCOMPARE(report.bars[0].seconds, 360.0);
        }
    }

    void rules()
    {
        add({.path = "Klid/calm", .artist = "A", .energy = 0.1, .rating = 4});
        add({.path = "Klid/Noc/night", .artist = "B", .energy = 0.2, .brightness = 0.1, .addedDaysAgo = 3});
        add({.path = "Rock/loud", .artist = "a", .energy = 0.9, .tempo = 170.0, .favorite = true, .minutes = 12});
        add({.path = "Rock/said", .artist = "C", .energy = 0.9, .moods = "Klidná\nVeselá"}); // written before Puls spoke English
        add({.path = "unknown", .artist = "D", .analysis = 0});
        add({.path = "gone", .artist = "A", .energy = 0.1, .missing = true});
        play(1, kNow - 2 * kDay, 2);
        play(3, kNow - 100 * kDay, 6);
        play(4, kNow - 380 * kDay);
        open();
        using Order = MixRules::Order;

        QCOMPARE(names({}), QStringList({"calm", "loud", "night", "said", "unknown"}));
        QCOMPARE(names({.folders = {"Klid"}}), QStringList({"calm", "night"}));
        QCOMPARE(names({.folders = {"Kli"}}), QStringList());
        QCOMPARE(names({.artists = {"A"}}), QStringList({"calm", "loud"}));
        QCOMPARE(names({.energyTo = 0.36}), QStringList({"calm", "night"}));
        QCOMPARE(names({.moods = {"calm"}, .energyTo = 0.36}), QStringList({"calm", "night", "said"})); // what was said wins
        QCOMPARE(names({.moods = {"Energetic"}, .energyFrom = 0.66}), QStringList({"loud"})); // said is called something else
        QCOMPARE(names({.moods = {"Happy"}}), QStringList({"said"}));
        QCOMPARE(names({.brightnessTo = 0.3}), QStringList({"night"}));
        QCOMPARE(names({.tempoFrom = 150}), QStringList({"loud"}));
        QCOMPARE(names({.playsTo = 0}), QStringList({"night", "unknown"}));
        QCOMPARE(names({.playsFrom = 2}), QStringList({"calm", "loud"}));
        QCOMPARE(names({.playsFrom = 1, .unheardDays = 60}), QStringList({"loud", "said"}));
        QCOMPARE(names({.unheardDays = 60}), QStringList({"loud", "night", "said", "unknown"}));
        QCOMPARE(names({.heardWithinDays = 7}), QStringList({"calm"}));
        QCOMPARE(names({.addedWithinDays = 7}), QStringList({"night"}));
        QCOMPARE(names({.ratingFrom = 3}), QStringList({"calm"}));
        QCOMPARE(names({.liked = true}), QStringList({"calm", "loud"}));
        QCOMPARE(names({.minutesTo = 10}), QStringList({"calm", "night", "said", "unknown"}));
        QCOMPARE(names({.heardFromMs = kNow - 390 * kDay, .heardToMs = kNow - 350 * kDay}), QStringList({"said"}));

        QCOMPARE(mix({.order = Order::MostPlayed, .playsFrom = 1}), QList<qint64>({3, 1, 4}));
        QCOMPARE(mix({.order = Order::LongestUnheard, .playsFrom = 1}), QList<qint64>({4, 3, 1}));
        QCOMPARE(mix({.order = Order::Newest, .limit = 1}), QList<qint64>({2}));
        QCOMPARE(mix({.limit = 2}).size(), 2);
        QCOMPARE(countMatches({.limit = 2}, *m_library, *m_database, kNow), 5);
    }

    void pureRandomIsFair()
    {
        for (int i = 0; i < 10; ++i) {
            add({.path = QString::number(i), .artist = i < 5 ? "Same" : QString::number(i), .rating = i % 6, .favorite = i == 0});
        }
        play(1, kNow - 1000, 50);
        open();
        QHash<qint64, int> first;
        for (int round = 0; round < 4000; ++round) {
            const QList<qint64> songs = mix({.order = MixRules::Order::Random, .limit = 0});
            QCOMPARE(QSet<qint64>(songs.begin(), songs.end()).size(), 10);
            ++first[songs[0]];
        }
        for (const int count : first) {
            QVERIFY2(count > 300 && count < 500, qPrintable(QString::number(count)));
        }
        QCOMPARE(first.size(), 10);
    }

    void cleverRandom()
    {
        for (int i = 0; i < 40; ++i) {
            add({.path = QString::number(i), .artist = QString::number(i % 4), .favorite = i == 7});
        }
        play(1, kNow - 3'600'000); // an hour ago
        play(2, kNow - 60 * kDay);
        open();
        QHash<qint64, int> chosen;
        for (int round = 0; round < 1500; ++round) {
            const QList<qint64> songs = mix({.limit = 10});
            QCOMPARE(QSet<qint64>(songs.begin(), songs.end()).size(), 10);
            for (qsizetype i = 0; i < songs.size(); ++i) {
                ++chosen[songs[i]];
            }
        }
        QVERIFY2(chosen[1] < 60, qPrintable(QString::number(chosen[1]))); // it has just played
        QVERIFY(chosen[2] > 200);
        QVERIFY2(chosen[8] > 1.4 * chosen[3], qPrintable(QStringLiteral("%1 %2").arg(chosen[8]).arg(chosen[3]))); // the favourite one

        const QList<qint64> all = mix({.limit = 0});
        int repeats = 0;
        for (qsizetype i = 1; i < all.size(); ++i) {
            repeats += m_library->track(all[i])->artist == m_library->track(all[i - 1])->artist;
        }
        QVERIFY2(repeats <= 4, qPrintable(QString::number(repeats))); // only where nobody else is left
    }

    void similar()
    {
        add({.path = "Klid/model", .artist = "A", .energy = 0.2, .brightness = 0.2, .tempo = 80.0});
        add({.path = "Klid/close", .artist = "A", .energy = 0.22, .brightness = 0.22, .tempo = 160.0}); // the same beat
        for (int i = 0; i < 100; ++i) {
            add({.path = QStringLiteral("Rock/%1").arg(i), .artist = "R", .energy = 0.6 + i * 0.004, .brightness = 0.7, .tempo = 130.0});
        }
        add({.path = "unknown", .artist = "A", .analysis = 0});
        open();
        int close = 0;
        for (int round = 0; round < 100; ++round) {
            const QList<qint64> songs = mix({.order = MixRules::Order::Similar, .limit = 20, .similarTo = 1});
            QCOMPARE(songs.size(), 20);
            QVERIFY(!songs.contains(1));
            QVERIFY(!songs.contains(102)); // the most distant one
            close += songs.contains(2);
        }
        QVERIFY2(close > 60, qPrintable(QString::number(close)));
        QCOMPARE(mix({.order = MixRules::Order::Similar, .similarTo = 12345}), QList<qint64>());
    }

    void usualAtThisTime()
    {
        for (int i = 0; i < 3; ++i) {
            add({.path = QString::number(i)});
        }
        for (int week = 1; week < 6; ++week) {
            play(1, at(2026, 12, 23, 20, 30) - week * 7 * kDay); // Wednesday evenings
            play(2, at(2026, 12, 23, 7) - week * 7 * kDay); // mornings
        }
        play(3, at(2026, 12, 19, 21)); // one Saturday
        open();
        const QList<qint64> songs = mix({.order = MixRules::Order::Usual});
        QVERIFY(songs.contains(1) && songs.contains(3) && !songs.contains(2));
        QCOMPARE(countMatches({.order = MixRules::Order::Usual}, *m_library, *m_database, kNow), 2);
    }

    void storage()
    {
        MixRules rules{.order = MixRules::Order::LeastPlayed, .limit = 25, .folders = {"Klid", "A/B"}, .moods = {"Happy"}, .energyFrom = 0.25,
                       .tempoTo = 90, .playsTo = 0, .unheardDays = 30, .ratingFrom = 3, .liked = true, .minutesTo = 4};
        const QJsonObject stored = rules.toJson();
        QCOMPARE(MixRules::fromJson(stored).toJson(), stored);
        const MixRules back = MixRules::fromJson(stored);
        QCOMPARE(back.folders, rules.folders);
        QCOMPARE(back.playsTo, 0);
        QCOMPARE(back.energyFrom, 0.25);
        QCOMPARE(back.energyTo, 1.0);
        QVERIFY(back.liked);

        // Nonsense in the database does no harm.
        const MixRules odd = MixRules::fromJson({{"order", 77}, {"limit", -5}, {"energyFrom", "x"}, {"energyTo", 9}, {"folders", 3}, {"playsTo", -9}});
        QCOMPARE(int(odd.order), int(MixRules::Order::Usual));
        QCOMPARE(odd.limit, 0);
        QCOMPARE(odd.energyFrom, 0.0);
        QCOMPARE(odd.energyTo, 1.0);
        QCOMPARE(odd.playsTo, -1);
        QCOMPARE(MixRules::fromJson({}).toJson(), MixRules().toJson());
    }
};

QTEST_GUILESS_MAIN(MixesTest)
#include "tst_mixes.moc"
