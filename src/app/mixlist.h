#pragma once

#include "core/mixes.h"
#include "songlist.h"

#include <QAbstractListModel>
#include <QSortFilterProxyModel>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <vector>

class QJSEngine;
class QQmlEngine;

namespace Puls
{

struct Services;

// The mixes on offer: ready-made ones and those the user has described by rules.
class MixList : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool active READ isActive WRITE setActive NOTIFY activeChanged)
    Q_PROPERTY(QStringList groups READ groups NOTIFY groupsChanged)

public:
    enum Role {
        KeyRole = Qt::UserRole + 1,
        NameRole,
        NoteRole,
        IconRole,
        SongsRole,
        CoversRole,
        GroupRole,
        OwnRole, // made by the user
    };

    MixList(Services &services, QObject *parent);
    static MixList *create(QQmlEngine *, QJSEngine *);

    // Counts songs only while the page can be seen.
    bool isActive() const { return m_active; }
    void setActive(bool active);
    QStringList groups() const;

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // Every call gives a new selection.
    Q_INVOKABLE void play(const QString &key);
    Q_INVOKABLE void fill(const QString &key, Puls::SongList *list);
    Q_INVOKABLE void playSimilar(double track);
    Q_INVOKABLE QString nameOf(const QString &key) const;
    Q_INVOKABLE bool isFixed(const QString &key) const; // always the same songs in the same order

    // For the editor. Rules travel as the map that is also stored.
    Q_INVOKABLE QVariantMap rulesOf(const QString &key) const;
    Q_INVOKABLE int count(const QVariantMap &rules) const;
    Q_INVOKABLE QString save(const QString &key, const QString &name, const QVariantMap &rules);
    Q_INVOKABLE void remove(const QString &key);

signals:
    void activeChanged();
    void groupsChanged();

private:
    struct Mix
    {
        QString key;
        QString name;
        QString note;
        QString icon;
        QString group;
        MixRules rules;
        bool own = false;
        int songs = 0;
        QStringList covers;
    };

    void load();
    void refresh();
    void scheduleRefresh();
    const Mix *find(const QString &key) const;
    QList<qint64> songsOf(const Mix &mix);

    Services &m_services;
    std::vector<Mix> m_mixes;
    std::mt19937_64 m_random{std::random_device{}()};
    QTimer m_timer;
    bool m_active = false;
    bool m_stale = true;
};

// The mixes of one group.
class MixGroup : public QSortFilterProxyModel
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString group READ group WRITE setGroup NOTIFY groupChanged)

public:
    explicit MixGroup(QObject *parent = nullptr);

    QString group() const { return m_group; }
    void setGroup(const QString &group);

signals:
    void groupChanged();

protected:
    bool filterAcceptsRow(int row, const QModelIndex &parent) const override;

private:
    QString m_group;
};

} // namespace Puls
