#pragma once

#include "core/trackmodel.h"

#include <QSet>
#include <QtQml/qqmlregistration.h>

namespace Puls
{

// Songs chosen by folder, artist, text or an explicit list, sorted. Changes in the library are
// applied row by row, so the view neither jumps nor flickers.
class SongList : public TrackModel
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(Scope scope READ scope WRITE setScope NOTIFY scopeChanged)
    Q_PROPERTY(QString key READ key WRITE setKey NOTIFY scopeChanged)
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY searchChanged)
    Q_PROPERTY(int sort READ sort WRITE setSort NOTIFY sortChanged)
    Q_PROPERTY(bool ascending READ isAscending WRITE setAscending NOTIFY sortChanged)
    Q_PROPERTY(double totalSeconds READ totalSeconds NOTIFY summaryChanged)

public:
    enum Scope { Everything, Folder, Artist, Favorites, Fixed };
    Q_ENUM(Scope)
    enum Sort { ByModified, ByTitle, ByArtist, ByDuration, ByPlays, ByLastPlayed, ByRating };
    Q_ENUM(Sort)

    explicit SongList(QObject *parent = nullptr);

    int size() const override { return static_cast<int>(m_ids.size()); }
    qint64 trackAt(int row) const override { return m_ids.value(row); }

    Scope scope() const { return m_scope; }
    void setScope(Scope scope);
    QString key() const { return m_key; }
    void setKey(const QString &key);
    QString search() const { return m_search; }
    void setSearch(const QString &search);
    int sort() const { return m_sort; }
    void setSort(int sort);
    bool isAscending() const { return m_ascending; }
    void setAscending(bool ascending);
    double totalSeconds() const { return m_total; }

    // All the songs in the order the first page shows them.
    static QList<qint64> everything(int sort, bool ascending);

    // For Scope::Fixed: exactly these songs in exactly this order.
    void setTracks(const QList<qint64> &tracks);
    const QList<qint64> &tracks() const { return m_ids; }

    Q_INVOKABLE void play(int row) const;
    Q_INVOKABLE void playShuffled() const;
    Q_INVOKABLE void playNext() const;
    Q_INVOKABLE void enqueue() const;
    Q_INVOKABLE int rowOf(double track) const;

signals:
    void scopeChanged();
    void searchChanged();
    void sortChanged();
    void summaryChanged();

private:
    QList<qint64> wanted() const;
    void update();
    void scheduleUpdate();

    QList<qint64> m_ids;
    QList<qint64> m_fixed;
    Scope m_scope = Everything;
    QString m_key;
    QString m_search;
    int m_sort = ByModified;
    bool m_ascending = false;
    bool m_scheduled = false;
    double m_total = 0.0;
};

// Folders or artists with the number of their songs.
class GroupList : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(Kind kind READ kind WRITE setKind NOTIFY kindChanged)
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY searchChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum Kind { Folders, Artists };
    Q_ENUM(Kind)
    enum Role { KeyRole = Qt::UserRole + 1, NameRole, ParentRole, SongsRole, CoversRole, SecondsRole };

    explicit GroupList(QObject *parent = nullptr);

    int count() const { return static_cast<int>(m_rows.size()); }
    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : count(); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    Kind kind() const { return m_kind; }
    void setKind(Kind kind);
    QString search() const { return m_search; }
    void setSearch(const QString &search);

    Q_INVOKABLE QString keyAt(int row) const;
    Q_INVOKABLE QString nameAt(int row) const;
    Q_INVOKABLE int rowOf(const QString &key) const;

signals:
    void kindChanged();
    void searchChanged();
    void countChanged();

private:
    struct Group
    {
        QString key;
        QString name;
        QString parent;
        QString sortKey;
        int songs = 0;
        double seconds = 0.0;
        QStringList covers;
        bool operator==(const Group &) const = default;
    };
    void update();
    void scheduleUpdate();

    std::vector<Group> m_rows;
    Kind m_kind = Folders;
    QString m_search;
    bool m_scheduled = false;
};

} // namespace Puls
