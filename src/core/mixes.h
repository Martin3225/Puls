#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

#include <random>

namespace Puls
{

class Database;
class Library;
struct Track;

// What belongs into a mix and in which order. Everything that is not set does not matter.
struct MixRules
{
    enum class Order {
        Random, // every song has the same chance
        Clever, // liked and long unheard songs have a better one, no artist twice in a row
        MostPlayed,
        LeastPlayed,
        Newest,
        LongestUnheard,
        Usual, // what usually plays at this time of day
        Similar, // to `similarTo`
    };

    Order order = Order::Clever;
    int limit = 100; // 0 = all
    QStringList folders; // with everything inside
    QStringList artists;
    QStringList moods; // one of them is enough
    double energyFrom = 0.0;
    double energyTo = 1.0;
    double brightnessFrom = 0.0;
    double brightnessTo = 1.0;
    int tempoFrom = 0;
    int tempoTo = 0;
    int playsFrom = 0;
    int playsTo = -1;
    int unheardDays = 0; // not played for so long, or never
    int heardWithinDays = 0;
    int addedWithinDays = 0;
    int ratingFrom = 0;
    bool liked = false; // a heart, or at least four stars
    int minutesTo = 0;
    qint64 similarTo = 0;
    qint64 heardFromMs = 0; // played between these two times
    qint64 heardToMs = 0;

    bool needsAnalysis() const;
    bool matches(const Track &track, qint64 nowMs) const;

    QJsonObject toJson() const;
    static MixRules fromJson(const QJsonObject &object);
};

// Picks the songs. The same rules give another selection every time, unless the order is a fixed one.
QList<qint64> makeMix(const MixRules &rules, const Library &library, Database &database, qint64 nowMs, std::mt19937_64 &random);
int countMatches(const MixRules &rules, const Library &library, Database &database, qint64 nowMs);

} // namespace Puls
