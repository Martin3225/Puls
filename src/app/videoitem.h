#pragma once

#include <MpvAbstractItem>

#include <QElapsedTimer>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

namespace Puls
{

// The picture of a video without its sound, kept in step with the song that plays from the disk.
// Exists only while the video is shown.
class VideoItem : public MpvAbstractItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString videoId READ videoId WRITE setVideoId NOTIFY videoIdChanged) // on YouTube
    Q_PROPERTY(bool ready READ isReady NOTIFY readyChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(double aspect READ aspect NOTIFY aspectChanged)
    Q_PROPERTY(double drift READ drift NOTIFY driftChanged)

public:
    explicit VideoItem(QQuickItem *parent = nullptr);

    QString videoId() const { return m_videoId; }
    void setVideoId(const QString &videoId);
    bool isReady() const { return m_ready; }
    QString error() const { return m_error; }
    double aspect() const { return m_aspect; }
    // How far the picture is ahead of the sound, in seconds.
    double drift() const { return m_drift; }

signals:
    void videoIdChanged();
    void readyChanged();
    void errorChanged();
    void aspectChanged();
    void driftChanged();

private:
    void load();
    void open(const QString &source);
    void giveUp(const QString &error, bool final); // or try it again later
    void arrive(); // the picture moves, after the start or after a jump
    void prepareNext();
    void keep(); // on the disk, this video and the one of the next song
    void setReady(bool ready);
    void setError(const QString &error);
    void askForTime();
    void follow(double videoTime);
    void setSpeed(double speed);

    QString m_videoId;
    QString m_error;
    bool m_initialised = false;
    bool m_loaded = false;
    bool m_ready = false;
    bool m_saved = false; // plays from the disk
    bool m_retried = false;
    int m_attempts = 0; // after an error that may pass
    double m_aspect = 16.0 / 9.0;
    double m_length = 0.0; // of the video; may end before the song does
    double m_drift = 0.0;
    double m_speed = 1.0;
    int m_jumps = 0; // since the picture was last in step
    QElapsedTimer m_jump; // valid until the picture moves again
    QTimer m_timer;
    QTimer m_early; // until the address becomes valid
    QTimer m_again; // until the next attempt
    QTimer m_stay; // until it is clear that the video is really being watched
    QTimer m_ahead; // until the sound catches up with the picture
};

} // namespace Puls
