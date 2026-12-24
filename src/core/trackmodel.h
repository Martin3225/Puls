#pragma once

#include "track.h"

#include <QAbstractListModel>
#include <QVariantMap>

namespace Puls
{

class Library;

// Base of every list of songs shown on screen: rows are track ids, the rest comes from the library.
class TrackModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum Role {
        TrackIdRole = Qt::UserRole + 1,
        TitleRole,
        ArtistRole,
        AlbumRole,
        FolderRole,
        DurationRole,
        ModifiedRole,
        CoverRole,
        LinkRole,
        RatingRole,
        FavoriteRole,
        PlayCountRole,
    };

    explicit TrackModel(Library *library, QObject *parent = nullptr);

    int count() const { return rowCount(); }
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    virtual int size() const = 0;
    Q_INVOKABLE virtual qint64 trackAt(int row) const = 0;

signals:
    void countChanged();

protected:
    void refresh(qint64 track);
    Library *m_library;
};

// Everything the interface may want to know about one song.
QVariantMap describeTrack(const Track &track, const QString &absolutePath);
// Address of the cover for Image.source; changes whenever the file does.
QString coverUrl(const Track &track);

} // namespace Puls
