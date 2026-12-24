#include "trackmodel.h"

#include "library.h"

namespace Puls
{

TrackModel::TrackModel(Library *library, QObject *parent)
    : QAbstractListModel(parent)
    , m_library(library)
{
    connect(this, &QAbstractItemModel::rowsInserted, this, &TrackModel::countChanged);
    connect(this, &QAbstractItemModel::rowsRemoved, this, &TrackModel::countChanged);
    connect(this, &QAbstractItemModel::modelReset, this, &TrackModel::countChanged);
    if (library) {
        connect(library, &Library::trackChanged, this, &TrackModel::refresh);
    }
}

int TrackModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : size();
}

QHash<int, QByteArray> TrackModel::roleNames() const
{
    return {
        {TrackIdRole, "trackId"}, {TitleRole, "title"},       {ArtistRole, "artist"},     {AlbumRole, "album"},
        {FolderRole, "folder"},   {DurationRole, "duration"}, {ModifiedRole, "modified"}, {CoverRole, "cover"},
        {LinkRole, "link"},       {RatingRole, "rating"},     {FavoriteRole, "favorite"}, {PlayCountRole, "playCount"},
    };
}

QVariant TrackModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= size()) {
        return {};
    }
    const qint64 id = trackAt(index.row());
    if (role == TrackIdRole) {
        return id;
    }
    const Track *track = m_library ? m_library->track(id) : nullptr;
    if (!track) {
        return {};
    }
    switch (role) {
    case Qt::DisplayRole:
    case TitleRole:
        return track->shownTitle();
    case ArtistRole:
        return track->artist;
    case AlbumRole:
        return track->album;
    case FolderRole:
        return track->folder();
    case DurationRole:
        return track->duration;
    case ModifiedRole:
        return static_cast<double>(track->mtime / 1'000'000);
    case CoverRole:
        return coverUrl(*track);
    case LinkRole:
        return track->link;
    case RatingRole:
        return track->rating;
    case FavoriteRole:
        return track->favorite;
    case PlayCountRole:
        return track->playCount;
    default:
        return {};
    }
}

void TrackModel::refresh(qint64 track)
{
    const int rows = size();
    for (int row = 0; row < rows; ++row) {
        if (trackAt(row) == track) {
            emit dataChanged(index(row), index(row));
        }
    }
}

QString coverUrl(const Track &track)
{
    if (!track.hasCover) {
        return {};
    }
    // Size and time identify the version of the file; an edit may keep one of them, not the picture.
    return QStringLiteral("image://cover/%1/%2").arg(track.id).arg(qHashMulti(0, track.mtime, track.size, track.title), 0, 36);
}

QVariantMap describeTrack(const Track &track, const QString &absolutePath)
{
    return {
        {"trackId", track.id},
        {"guest", track.isGuest()},
        {"title", track.shownTitle()},
        {"artist", track.artist},
        {"shownArtist", track.shownArtist()},
        {"album", track.album},
        {"albumArtist", track.albumArtist},
        {"genre", track.genre},
        {"year", track.year},
        {"trackNumber", track.trackNumber},
        {"folder", track.folder()},
        {"file", absolutePath},
        {"link", track.link},
        {"youtubeId", track.youtubeId},
        {"duration", track.duration},
        {"bitrate", track.bitrate},
        {"sampleRate", track.sampleRate},
        {"codec", track.codec},
        {"cover", coverUrl(track)},
        {"modified", static_cast<double>(track.mtime / 1'000'000)},
        {"rating", track.rating},
        {"favorite", track.favorite},
        {"moods", track.moods},
        {"playCount", track.playCount},
        {"lastPlayed", static_cast<double>(track.lastPlayed)},
        {"tempo", track.tempo},
        {"loudness", track.loudness},
    };
}

} // namespace Puls
