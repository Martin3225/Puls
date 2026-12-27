#pragma once

#include <QCache>
#include <QColor>
#include <QHash>
#include <QImage>
#include <QMutex>
#include <QObject>
#include <QQuickAsyncImageProvider>
#include <QThreadPool>
#include <QtQml/qqmlregistration.h>

namespace Puls
{

class Library;
class Player;
class Settings;

// Cover pictures out of the songs' files, with small versions kept on disk. Safe to use from
// any thread.
class CoverStore
{
public:
    explicit CoverStore(const QString &folder);
    ~CoverStore();

    // Runs the task on a thread kept for painting. The store does not go before the last one is done.
    void paint(QRunnable *task) { m_painters.start(task); }

    void setFiles(const QHash<qint64, QString> &files);
    void setFile(qint64 track, const QString &file);

    // The whole picture, not larger than kThumbnail.
    QImage thumbnail(qint64 track, const QString &version);
    // A picture of exactly the given size with rounded corners. The cover is never cropped; what
    // it leaves empty is filled with its own blurred copy.
    QImage tile(qint64 track, const QString &version, const QSize &size, int radius);
    // The full quality picture fitted into the box, the radius is a fraction of the box's width.
    QImage rounded(qint64 track, const QSize &box, double radius);
    // Songs without a cover get the colour `otherwise`, or one of their own when it is not valid.
    QImage backdrop(qint64 track, const QString &version, const QColor &otherwise);
    QColor accent(qint64 track, const QString &version);
    // Path of the cached small picture for other programs, empty if there is no cover.
    QString thumbnailFile(qint64 track, const QString &version);

    static constexpr QSize kThumbnail{512, 288};

private:
    QString fileOf(qint64 track);
    QImage picture(qint64 track);
    QString cached(qint64 track, const QString &version) const;

    QString m_folder;
    QMutex m_mutex;
    QHash<qint64, QString> m_files;
    QCache<QString, QImage> m_memory{48 * 1024}; // kilobytes
    QThreadPool m_painters;
};

// image://cover/<track>/<version>/ followed by tile/<radius>, round/<radius>/<width>x<height> or
// blur[/<colour for a song without a cover>]; coverUrl() makes the first part.
class CoverProvider : public QQuickAsyncImageProvider
{
public:
    explicit CoverProvider(CoverStore &store)
        : m_store(store)
    {
    }
    QQuickImageResponse *requestImageResponse(const QString &id, const QSize &requestedSize) override;

private:
    CoverStore &m_store;
};

// Pictures and colours of the song being played.
class Artwork : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QString cover READ cover NOTIFY changed)
    Q_PROPERTY(QString backdrop READ backdrop NOTIFY changed)
    Q_PROPERTY(QColor accent READ accent NOTIFY accentChanged)

public:
    Artwork(CoverStore &store, const Library &library, const Player &player, const Settings &settings, QObject *parent);
    static Artwork *create(QQmlEngine *, QJSEngine *);

    QString cover() const { return m_cover; }
    QString backdrop() const { return m_backdrop; }
    QColor accent() const { return m_accent; }

signals:
    void changed();
    void accentChanged();

protected:
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    void follow();
    void update();
    void setAccent(const QColor &accent);

    CoverStore &m_store;
    const Library &m_library;
    const Player &m_player;
    const Settings &m_settings;
    qint64 m_track = 0;
    QString m_cover;
    QString m_backdrop;
    QColor m_accent = QColor::fromHsvF(0.58F, 0.6F, 0.9F);
};

} // namespace Puls
