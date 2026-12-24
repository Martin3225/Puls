#pragma once

#include <QDate>
#include <QString>

#include <array>
#include <vector>

namespace Puls
{

class Database;
class Library;

// What was listened to in a range of days.
struct Report
{
    struct Bar
    {
        QDate from;
        double seconds = 0.0;
    };
    struct Song
    {
        qint64 track = 0;
        int plays = 0;
        double seconds = 0.0;
    };
    struct Artist
    {
        QString name;
        int plays = 0;
        double seconds = 0.0;
        qint64 track = 0; // the song that was played most, for a picture
    };

    QDate from;
    QDate to; // the first day after it
    double seconds = 0.0;
    int plays = 0; // only songs that were heard to a good part
    int songs = 0; // different ones
    int artists = 0;
    int added = 0; // new songs in the library
    qint64 discovery = 0; // the new song that was played most
    int discoveryPlays = 0;
    int activeDays = 0;
    int longestStreak = 0; // days in a row
    std::vector<Bar> bars;
    std::vector<Song> topSongs; // all of them, the most played first
    std::vector<Artist> topArtists;
    std::array<double, 7 * 24> hours{}; // seconds, starting with Monday at midnight
};

enum class BarStep { Day, Month, Year };

Report makeReport(Database &database, const Library &library, QDate from, QDate to, BarStep step);
QDate firstListeningDay(Database &database); // invalid if there is none

} // namespace Puls
