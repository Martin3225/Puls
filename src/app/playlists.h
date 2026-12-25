#pragma once

#include <QAbstractListModel>
#include <QJsonObject>
#include <QProcess>
#include <QSet>
#include <QtQml/qqmlregistration.h>

#include <memory>
#include <optional>
#include <vector>

class QJSEngine;
class QQmlEngine;

namespace Puls
{

class Database;
class Downloads;
class Library;
class Settings;

// Playlists that the library follows: what somebody adds to them on YouTube is downloaded here. Every
// song has one turn, so a song that the user has deleted does not come back. Nothing is ever deleted.
class Playlists : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(bool checking READ isChecking NOTIFY checkingChanged)

public:
    enum Role {
        NameRole = Qt::UserRole + 1,
        FolderRole,
        DetailRole,
        BusyRole,
        FailedRole,
    };

    Playlists(Database &database, Library &library, Downloads &downloads, const Settings &settings, QObject *parent);
    ~Playlists() override;
    static Playlists *create(QQmlEngine *, QJSEngine *);

    int count() const { return static_cast<int>(m_items.size()); }
    bool isChecking() const { return m_current != 0 || !m_waiting.isEmpty(); }

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // Follows the playlist behind a link and gets its songs, into a folder of the library or, when
    // `own`, into a new one with the name of the playlist. Returns what is wrong with the link, if anything.
    Q_INVOKABLE QString add(const QString &text, const QString &folder, bool own);
    // A playlist that could be added, if there is one in the text.
    Q_INVOKABLE QString linkIn(const QString &text);
    Q_INVOKABLE void remove(int row); // the songs stay
    Q_INVOKABLE void setFolder(int row, const QString &folder); // for the songs to come
    Q_INVOKABLE void check(int row);
    Q_INVOKABLE void checkAll();

signals:
    void countChanged();
    void checkingChanged();

private:
    struct Item
    {
        qint64 id = 0;
        QString link;
        QString name; // empty until the first look, as well as the folder of its own
        std::optional<QString> folder;
        bool whole = false; // the user has agreed to more songs than one would expect
        qint64 checked = 0; // milliseconds since 1970
        QSet<QString> settled; // songs that have had their turn
        QString news; // what the last look has brought
        QString error;
    };

    void load();
    Item *find(qint64 id);
    Item *findByLink(const QString &link);
    void changed(const Item &item);
    void request(qint64 id);
    void next();
    void finish();
    void looked(qint64 id, const QJsonObject &info, const QByteArray &errors);
    void settle(Item &item, const QStringList &songs);
    void store(const Item &item);

    Database &m_database;
    Library &m_library;
    Downloads &m_downloads;
    const Settings &m_settings;
    std::vector<Item> m_items;
    QList<qint64> m_waiting; // the first one is next
    qint64 m_current = 0; // the one that is being looked at
    std::unique_ptr<QProcess> m_process;
};

} // namespace Puls
