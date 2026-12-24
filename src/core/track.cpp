#include "track.h"

#include <QRegularExpression>

#include <cmath>

namespace Puls
{

QString Track::folder() const
{
    return path.section(u'/', 0, -2);
}

QString Track::fileName() const
{
    return path.section(u'/', -1);
}

QString Track::shownTitle() const
{
    return title.isEmpty() ? fileName().section(u'.', 0, -2) : title;
}

QString Track::shownArtist() const
{
    if (!artist.isEmpty()) {
        return artist;
    }
    static const QRegularExpression dash(QStringLiteral("\\s[-–—]\\s"));
    const QString text = shownTitle();
    const qsizetype at = text.indexOf(dash);
    return at > 0 ? text.first(at).trimmed() : QString();
}

void Track::updateSearchText()
{
    searchText = foldText(shownTitle() + u' ' + artist + u' ' + album + u' ' + fileName().section(u'.', 0, -2));
}

QString foldText(const QString &text)
{
    const QString decomposed = text.normalized(QString::NormalizationForm_KD).toCaseFolded();
    QString result;
    result.reserve(decomposed.size());
    for (const QChar character : decomposed) {
        if (character.isLetterOrNumber()) {
            result.append(character);
        } else if (!character.isMark() && character != u'\'' && character != u'’' && !result.isEmpty()
                   && result.back() != u' ') {
            result.append(u' ');
        }
    }
    return result.trimmed();
}

QString bareTitle(const QString &title)
{
    static const QRegularExpression noise(
        QStringLiteral("[\\(\\[][^\\)\\]]*(official|video|audio|lyric|visuali[sz]er|remaster|upgrade|mp3|\\bhd\\b|\\bhq\\b|\\b4k\\b|"
                       "explicit|full song)[^\\)\\]]*[\\)\\]]"),
        QRegularExpression::CaseInsensitiveOption);
    QString bare = title;
    bare.remove(noise);
    return bare.simplified();
}

static QSet<QString> wordsOf(const QString &text)
{
    const QStringList words = foldText(text).split(u' ', Qt::SkipEmptyParts);
    return QSet<QString>(words.begin(), words.end());
}

Recording::Recording(const QString &title, const QString &artist, double seconds)
    : m_title(wordsOf(bareTitle(title)))
    , m_all(m_title + wordsOf(artist))
    , m_seconds(seconds)
{
}

bool Recording::isSameAs(const QString &title, const QString &artist, double seconds) const
{
    if (m_title.isEmpty() || m_seconds < 1.0 || std::abs(seconds - m_seconds) > 3.0) {
        return false;
    }
    const QSet<QString> other = wordsOf(bareTitle(title));
    return !other.isEmpty() && m_all.contains(other) && (other + wordsOf(artist)).contains(m_title);
}

QString youtubeIdIn(const QString &text)
{
    static const QRegularExpression pattern(
        QStringLiteral("(?:youtu\\.be/|ytimg\\.com/vi(?:_webp)?/|youtube(?:-nocookie)?\\.com/(?:watch\\?(?:[^\\s#]*&)?v=|shorts/|embed/|live/|v/))"
                       "([A-Za-z0-9_-]{11})(?![A-Za-z0-9_-])"));
    return pattern.match(text).captured(1);
}

QString youtubeLink(const QString &id)
{
    return QStringLiteral("https://www.youtube.com/watch?v=") + id;
}

QString linkIn(const QString &text)
{
    static const QRegularExpression pattern(QStringLiteral("https?://[^\\s<>\"]+"));
    return pattern.match(text).captured(0);
}

} // namespace Puls
