#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QProcess>
#include <QStringList>

namespace Puls
{

class Settings;

// Finds out where the picture of a YouTube video can be streamed from. That takes a few seconds, so
// the answers are kept and the video of the next song can be asked for in advance.
class VideoLinks : public QObject
{
    Q_OBJECT

public:
    struct Stream
    {
        QString url;
        QString userAgent;
        QStringList headers;
        QByteArray info; // what yt-dlp has to know to save it without asking again
        QString error; // set when there is no url
        bool final = false; // the error will be the same the next time
        int height = 0; // the highest that was wanted
        qint64 availableAt = 0; // refused before that; in milliseconds since 1970
        qint64 found = 0;
    };

    VideoLinks(const Settings &settings, QObject *parent);
    ~VideoLinks() override;

    // Null as long as it is not known. A `request` ends with `answered`.
    const Stream *find(const QString &videoId) const;
    // An urgent one does not wait for what was only asked for in advance.
    void request(const QString &videoId, bool urgent);
    void forget(const QString &videoId) { m_streams.remove(videoId); }

    // What to choose from the pictures that YouTube offers.
    static QString format(int height);

signals:
    void answered(const QString &videoId);

private:
    void next();
    void finish(bool ok);
    void answer(const Stream &stream);

    const Settings &m_settings;
    QHash<QString, Stream> m_streams;
    QStringList m_waiting; // the last one is next
    QString m_current;
    int m_height = 0; // for the current one
    bool m_dropped = false;
    QProcess m_process;
};

} // namespace Puls
