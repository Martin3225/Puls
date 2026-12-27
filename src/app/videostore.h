#pragma once

#include <QHash>
#include <QObject>
#include <QProcess>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QQmlEngine;

namespace Puls
{

class Settings;
class VideoLinks;

// The videos that have been watched, saved whole and without sound, so that the next time they play
// from the disk. Nothing but the folder remembers them: a file is called by the id of the video and by
// the quality that was wanted, and the time of its last change says when it was seen for the last time.
class VideoStore : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(double size READ size NOTIFY changed) // in bytes

public:
    VideoStore(VideoLinks &links, const Settings &settings, const QString &folder, QObject *parent);
    ~VideoStore() override;
    static VideoStore *create(QQmlEngine *, QJSEngine *);

    int count() const { return static_cast<int>(m_videos.size()); }
    double size() const;

    // The file with the video, empty when it is not saved. It may be in another quality than is wanted now.
    QString find(const QString &videoId);
    void markSeen(const QString &videoId);
    void remove(const QString &videoId);
    // Saves these videos one after another, instead of those that were still to come. Leaves out what
    // is here in the wanted quality or a better one.
    void keep(const QStringList &videoIds);
    Q_INVOKABLE void clear();

signals:
    void changed();

private:
    struct Video
    {
        QString file;
        int height = 0; // the highest that was wanted; the video itself may be lower
        qint64 size = 0;
        qint64 seen = 0; // in milliseconds since 1970
    };

    bool isWanted(const QString &videoId);
    void next();
    void finish(bool ok);
    void makeRoom();

    VideoLinks &m_links;
    const Settings &m_settings;
    const QString m_folder;
    const QString m_unfinished; // the folder for the one that is being saved
    QHash<QString, Video> m_videos;
    QStringList m_waiting;
    QString m_current;
    int m_height = 0; // of the current one
    QProcess m_process;
};

} // namespace Puls
