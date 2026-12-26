#pragma once

#include <QAbstractListModel>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QSet>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

#include <memory>
#include <vector>

class QJSEngine;
class QQmlEngine;

namespace Puls
{

class Library;
class Settings;
struct TagChanges;

// Gets songs from links: finds out what is behind a link, leaves out what is in the library already,
// and puts the rest there with tags and picture. A playlist has a row of its own above its songs.
class Downloads : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool available READ isAvailable NOTIFY availableChanged)
    Q_PROPERTY(QString installCommand READ installCommand CONSTANT)
    Q_PROPERTY(int count READ count NOTIFY countsChanged)
    Q_PROPERTY(int pending READ pending NOTIFY countsChanged)

public:
    enum State {
        Waiting,
        Looking, // finding out what is behind the link
        Asking, // a long playlist that waits for a yes
        Loading,
        Saving,
        Done,
        Known, // is in the library already
        Failed,
        Cancelled,
    };
    Q_ENUM(State)
    enum Role {
        NumberRole = Qt::UserRole + 1,
        StateRole,
        TitleRole,
        DetailRole,
        PictureRole,
        ProgressRole, // 0 to 1, or -1 when there is nothing to measure
        IsListRole,
        InListRole,
        TrackRole,
        ListLinkRole, // the playlist from which a single video was opened
    };

    Downloads(Library &library, Settings &settings, QObject *parent);
    ~Downloads() override;
    static Downloads *create(QQmlEngine *, QJSEngine *);

    static bool isAvailable();
    static QString installCommand();
    int count() const { return static_cast<int>(m_items.size()); }
    int pending() const;

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // Starts with every link in the text and returns how many there were.
    Q_INVOKABLE int add(const QString &text);
    Q_INVOKABLE void retry(int number);
    Q_INVOKABLE void cancel(int number); // of a playlist: everything that has not finished
    Q_INVOKABLE void accept(int number); // a long playlist, or a song that is there already
    Q_INVOKABLE void addList(int number);
    Q_INVOKABLE void clearFinished();
    Q_INVOKABLE QStringList folders() const; // inside the library, the first one is the library itself
    Q_INVOKABLE void checkAvailable() { emit availableChanged(); }

    // A playlist that is being followed, see Playlists.
    struct Order
    {
        QString link;
        QString folder;
        QSet<QString> settled; // songs that have had their turn, they are not even looked at
        bool whole = false; // wanted without asking, however many songs there are
    };
    struct Answer
    {
        int fresh = 0; // songs that are on their way, or wait for a yes
        QStringList settled; // songs that are in the library already
    };
    // Gets the new songs of a playlist from what yt-dlp has said about it. Without any there is no row.
    Answer addSongs(const Order &order, const QJsonObject &info);
    // What yt-dlp calls a playlist, and the folder of its own inside another one.
    static QString nameOf(const QJsonObject &list);
    static QString folderFor(const QJsonObject &list, const QString &parent);

    static QStringList linksIn(const QString &text);
    // Tags from what yt-dlp knows about the video.
    static TagChanges tagsFor(const QJsonObject &info);
    static QString fileNameFor(const QJsonObject &info);
    static QString safeName(const QString &name, int bytes);

signals:
    void availableChanged();
    void countsChanged();
    void message(const QString &text);
    // Of a playlist: a song that is in the library now or can never be, and a yes to all of them.
    void settled(const QString &list, const QString &song);
    void accepted(const QString &list);

private:
    struct Item
    {
        int number = 0;
        State state = Waiting;
        bool isList = false;
        bool examined = false; // it is known what it is and that it is not in the library
        bool accepted = false; // wanted even though it is there already
        int list = 0; // number of the row of its playlist
        QString link;
        QString videoId;
        QString listLink;
        QString folder; // relative to the library
        QString title;
        QString channel;
        double seconds = 0.0;
        QString picture;
        double progress = -1.0;
        double speed = 0.0; // bytes per second
        QString note;
        QString path; // of the finished file, relative to the library
        qint64 track = 0;
        int skipped = 0; // songs of a playlist that were there already
        int trackNumber = 0;
        QString album;

        // What tells it from the other songs of a playlist.
        QString key() const { return videoId.isEmpty() ? link : videoId; }
    };
    struct Songs
    {
        std::vector<Item> items;
        int fresh = 0;
        int busy = 0; // on their way already
        int skipped = 0; // in the library
        int gone = 0; // nobody can have them
        QStringList settled;
    };
    struct Job;

    int rowOf(int number) const;
    Item *find(int number);
    void changed(int number);
    void changed(const Item &item);
    void insert(int row, std::vector<Item> items);
    void setState(Item &item, State state, const QString &note = {});
    void next();
    static bool isSameVideo(const Item &one, const Item &other);
    void look(Item &item);
    void looked(Job &job, bool ok);
    void lookedAtList(int number, const QJsonObject &info);
    Songs readList(Item &list, const QJsonObject &info, const QSet<QString> &settled);
    void offerSongs(int list, Songs songs, bool whole);
    void settle(const Item &song);
    void fail(Item &item, const QByteArray &errors);
    void load(Item &item, const QByteArray &info);
    void readProgress(Job &job);
    void loaded(Job &job, bool ok);
    void save(int number, std::shared_ptr<Job> job, const QJsonObject &info, const QString &file, const QByteArray &picture);
    void findFinished();
    bool isKnown(Item &item); // and says where it is
    bool dropKnown(Item &item);
    void finishList(int number);
    void startJob(const std::shared_ptr<Job> &job, const QStringList &arguments);
    void endJob(int number);

    Library &m_library;
    Settings &m_settings;
    std::vector<Item> m_items;
    std::vector<std::shared_ptr<Job>> m_jobs;
    int m_lastNumber = 0;
    QNetworkAccessManager m_network;
};

} // namespace Puls
