#pragma once

#include <QSet>
#include <QString>
#include <QStringList>

namespace Puls
{

struct Track
{
    qint64 id = 0; // negative for a guest
    QString path; // relative to the library folder, whole for a guest
    qint64 size = 0;
    qint64 mtime = 0; // nanoseconds since 1970

    QString title;
    QString artist;
    QString album;
    QString albumArtist;
    QString genre;
    int year = 0;
    int trackNumber = 0;
    QString link; // where the track came from
    QString youtubeId;

    int duration = 0; // milliseconds
    int bitrate = 0; // kb/s
    int sampleRate = 0;
    QString codec;
    bool hasCover = false;
    bool missing = false;

    int rating = 0; // 0 = not rated, 1 to 5
    bool favorite = false;
    QStringList moods;

    int analysis = 0; // version of the sound analysis, 0 = none yet
    double loudness = 0.0; // LUFS
    double peak = 0.0; // linear
    double energy = 0.0; // 0 calm to 1 wild
    double brightness = 0.0; // 0 dark to 1 bright
    double tempo = 0.0; // beats per minute

    int playCount = 0;
    qint64 lastPlayed = 0; // milliseconds since 1970

    QString searchText;

    // From outside the library. It plays like any other song, but nothing about it is remembered.
    bool isGuest() const { return id < 0; }
    QString folder() const;
    QString fileName() const;
    QString shownTitle() const;
    // The artist tag, or the name in front of the dash in "Artist - Title" when it is empty.
    QString shownArtist() const;
    void updateSearchText();
};

// Lower case without accents and punctuation, for searching and comparing titles.
QString foldText(const QString &text);
// Title without the noise video titles carry: (Official Video), [4K], (MP3_320K) and so on.
QString bareTitle(const QString &title);

// One recording can have many names. It is the same one when all words of the titles agree, whichever
// of them also carries the artist, and so does the length.
class Recording
{
public:
    Recording(const QString &title, const QString &artist, double seconds);
    bool isSameAs(const QString &title, const QString &artist, double seconds) const;
    // Rules most of the others out before anybody has to look at their names.
    bool isAsLongAs(double seconds) const;

private:
    QSet<QString> m_title;
    QSet<QString> m_all; // with the artist
    double m_seconds;
};

// The eleven character video id if the text contains a link to a YouTube video or to its preview, which
// is all that some downloaders leave in the file.
QString youtubeIdIn(const QString &text);
QString youtubeLink(const QString &id);
// The playlist that a link to YouTube leads to or a video was opened from. Endless mixes and lists that
// belong to an account, such as Watch later, give nothing: nobody else can read them.
QString youtubeListIn(const QString &link);
// First http(s) link in the text.
QString linkIn(const QString &text);

} // namespace Puls
