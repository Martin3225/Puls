#pragma once

#include <QAbstractListModel>
#include <QJsonObject>
#include <QNetworkAccessManager>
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

    static QStringList linksIn(const QString &text);
    // Tags from what yt-dlp knows about the video.
    static TagChanges tagsFor(const QJsonObject &info);
    static QString fileNameFor(const QJsonObject &info);
    static QString safeName(const QString &name, int bytes);

signals:
    void availableChanged();
    void countsChanged();
    void message(const QString &text);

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
