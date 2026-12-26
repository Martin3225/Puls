#include "videoitem.h"

#include "services.h"

#include <MpvController>

#include <QDateTime>

#include <algorithm>
#include <cmath>

namespace Puls
{
namespace
{

constexpr int kTimeRequest = 1;
// Seconds. A picture that is late hurries, one that is early waits for the sound. Only when it is
// off by more than this it has to jump, which takes a while over the network.
constexpr double kTooLate = 1.5;
constexpr double kTooEarly = 6.0;
constexpr double kInStep = 0.1;
constexpr int kJumps = 4; // in a row; over a slow connection more of them would not help

double s_openingTakes = 2.0; // seconds from the address to the first picture, learnt from the last video

} // namespace

VideoItem::VideoItem(QQuickItem *parent)
    : MpvAbstractItem(parent)
{
    // The sound comes from the file on the disk, always.
    setProperty(QStringLiteral("aid"), QStringLiteral("no"));
    setProperty(QStringLiteral("sid"), QStringLiteral("no"));
    setProperty(QStringLiteral("osd-level"), 0);
    setProperty(QStringLiteral("hwdec"), QStringLiteral("auto-safe"));
    setProperty(QStringLiteral("keep-open"), QStringLiteral("yes"));
    setProperty(QStringLiteral("cache"), QStringLiteral("yes"));
    setProperty(QStringLiteral("cache-pause"), QStringLiteral("no")); // the sound does not wait
    setProperty(QStringLiteral("demuxer-max-bytes"), QStringLiteral("32MiB"));
    setProperty(QStringLiteral("demuxer-max-back-bytes"), QStringLiteral("16MiB"));
    setProperty(QStringLiteral("ytdl"), QStringLiteral("no"));
    // Otherwise mpv draws every picture up to 50 ms early and holds the drawing thread, and with it
    // the whole window, until its time comes.
    setProperty(QStringLiteral("video-timing-offset"), 0);
    // YouTube slows down everybody who asks for a whole file at once. In pieces, a jump takes
    // half a second instead of three. The first is for mpv 0.42 and newer, which downloads by itself,
    // the second for the older ones, which leave it to FFmpeg (8.1 and newer).
    setProperty(QStringLiteral("curl-max-request-size"), QStringLiteral("10MiB"));
    setProperty(QStringLiteral("stream-lavf-o"), QStringLiteral("request_size=10485760"));

    connect(this, &MpvAbstractItem::ready, this, [this] {
        m_initialised = true;
        load();
    });
    connect(&services().videoLinks, &VideoLinks::answered, this, [this](const QString &videoId) {
        if (videoId == m_videoId && !m_loaded) {
            load();
        }
    });
    connect(mpvController(), &MpvController::fileLoaded, this, [this] {
        m_loaded = true;
        askForTime();
    });
#if MPVQT_VERSION >= 0x10200
    connect(mpvController(), &MpvController::playbackRestart, this, &VideoItem::arrive);
#else
    observeProperty(QStringLiteral("seeking"), MPV_FORMAT_FLAG); // ends at the same moment
#endif
    connect(mpvController(), &MpvController::endFile, this, [this](const QString &reason) {
        m_loaded = false;
        if (reason == u"error") {
            setReady(false);
            services().videoLinks.forget(m_videoId);
            if (!m_retried) {
                m_retried = true; // the address may just have been too old
                load();
            } else {
                setError(tr("The video could not be loaded."));
            }
        }
    });
    connect(mpvController(), &MpvController::propertyChanged, this, [this](const QString &property, const QVariant &value) {
        if (property == u"video-params/aspect" && value.toDouble() > 0.1 && value.toDouble() != m_aspect) {
            m_aspect = value.toDouble();
            emit aspectChanged();
        } else if (property == u"duration") {
            m_length = value.toDouble();
        } else if (property == u"seeking" && value.isValid() && !value.toBool()) {
            arrive();
        }
    });
    connect(mpvController(), &MpvController::asyncReply, this, [this](const QVariant &data, mpv_event event) {
        if (event.reply_userdata == kTimeRequest && event.error >= 0 && data.isValid()) {
            follow(data.toDouble());
        }
    });
    observeProperty(QStringLiteral("video-params/aspect"), MPV_FORMAT_DOUBLE);
    observeProperty(QStringLiteral("duration"), MPV_FORMAT_DOUBLE);

    m_early.setSingleShot(true);
    connect(&m_early, &QTimer::timeout, this, &VideoItem::load);
    m_ahead.setSingleShot(true);
    m_ahead.setTimerType(Qt::PreciseTimer);
    connect(&m_ahead, &QTimer::timeout, this, &VideoItem::askForTime);
    m_timer.setInterval(250);
    connect(&m_timer, &QTimer::timeout, this, &VideoItem::askForTime);
    connect(&services().player, &Player::playingChanged, this, [this] {
        m_ahead.stop();
        askForTime();
    });
    connect(&services().player, &Player::seeked, this, [this] {
        m_jumps = 0;
        m_jump.invalidate();
        m_ahead.stop();
        askForTime();
    });
    connect(&services().app, &App::visibleChanged, this, &VideoItem::askForTime);
    connect(this, &QQuickItem::visibleChanged, this, &VideoItem::askForTime); // the page with it is closed
    m_timer.start();
}

void VideoItem::setVideoId(const QString &videoId)
{
    if (m_videoId != videoId) {
        m_videoId = videoId;
        m_retried = false;
        emit videoIdChanged();
        load();
    }
}

void VideoItem::load()
{
    if (!m_initialised) {
        return;
    }
    m_early.stop();
    m_ahead.stop();
    m_loaded = false;
    m_length = 0.0;
    m_jumps = 0;
    m_jump.invalidate();
    setReady(false);
    setError({});
    if (m_videoId.isEmpty()) {
        command({QStringLiteral("stop")});
        return;
    }
    const VideoLinks::Stream *stream = services().videoLinks.find(m_videoId);
    if (!stream) {
        command({QStringLiteral("stop")});
        services().videoLinks.request(m_videoId, true);
        return;
    }
    if (stream->url.isEmpty()) {
        command({QStringLiteral("stop")});
        setError(stream->error);
        return;
    }
    // YouTube lets nobody in for the first few seconds, as if an advertisement were on.
    if (const qint64 early = stream->availableAt - QDateTime::currentMSecsSinceEpoch(); early > 0) {
        command({QStringLiteral("stop")});
        m_early.start(static_cast<int>(std::min<qint64>(early + 200, 30'000)));
        return;
    }
    setProperty(QStringLiteral("user-agent"), stream->userAgent);
    setProperty(QStringLiteral("http-header-fields"), stream->headers);
    const double start = services().player.position() + (services().player.isPlaying() ? s_openingTakes : 0.0);
    setProperty(QStringLiteral("start"), QString::number(start, 'f', 3));
    command({QStringLiteral("loadfile"), stream->url});
    m_jump.start();
}

void VideoItem::arrive()
{
    if (m_jump.isValid()) {
        // Rather too early next time than too late.
        const double took = static_cast<double>(m_jump.elapsed()) / 1000.0;
        (m_ready ? m_jumpTakes : s_openingTakes) = std::clamp(1.1 * took + 0.15, 0.3, 5.0);
        m_jump.invalidate();
    }
    if (m_loaded && !m_ready) {
        setReady(true);
        prepareNext();
    }
    askForTime();
}

void VideoItem::prepareNext()
{
    const PlayQueue::Entry *next = services().queue.following(true);
    if (const Track *track = next ? services().library.track(next->track) : nullptr) {
        services().videoLinks.request(track->youtubeId, false);
    }
}

void VideoItem::setReady(bool ready)
{
    if (m_ready != ready) {
        m_ready = ready;
        emit readyChanged();
    }
}

void VideoItem::setError(const QString &error)
{
    if (m_error != error) {
        m_error = error;
        emit errorChanged();
    }
}

void VideoItem::askForTime()
{
    const bool visible = services().app.isVisible() && isVisible();
    if (visible != m_timer.isActive()) {
        visible ? m_timer.start() : m_timer.stop();
    }
    if (m_loaded) {
        setPropertyAsync(QStringLiteral("pause"), !services().player.isPlaying() || !visible || m_ahead.isActive());
        getPropertyAsync(QStringLiteral("time-pos"), kTimeRequest);
    }
}

void VideoItem::follow(double videoTime)
{
    const bool playing = services().player.isPlaying();
    const double wanted = services().player.position();
    m_drift = videoTime - wanted;
    emit driftChanged();
    if ((m_jump.isValid() && m_jump.elapsed() < 10'000) || m_ahead.isActive()) {
        return; // on the way, or waiting
    }
    if (m_length > 0.0 && wanted > m_length - 0.5) {
        return; // the video is over, its last picture stays
    }
    if (std::abs(m_drift) < kInStep) {
        m_jumps = 0;
    }
    if ((m_drift < (playing ? -kTooLate : -kInStep) || m_drift > (playing ? kTooEarly : kInStep)) && m_jumps < kJumps) {
        // The sound does not stop, so aim where it will be by the time the picture gets there.
        ++m_jumps;
        m_jump.start();
        setSpeed(1.0);
        commandAsync({QStringLiteral("seek"), QString::number(wanted + (playing ? m_jumpTakes : 0.0), 'f', 3), QStringLiteral("absolute+exact")});
    } else if (playing && m_drift > kInStep) {
        setSpeed(1.0);
        m_ahead.start(static_cast<int>(std::min(m_drift, kTooEarly) * 1000.0));
        setPropertyAsync(QStringLiteral("pause"), true);
    } else if (playing) {
        // Small differences are worn off by playing a few percent faster or slower.
        setSpeed(std::abs(m_drift) < 0.015 ? 1.0 : m_drift < -kInStep ? 1.4 : 1.0 - 0.6 * m_drift);
    }
}

void VideoItem::setSpeed(double speed)
{
    if (std::abs(speed - m_speed) > 0.002) {
        m_speed = speed;
        setPropertyAsync(QStringLiteral("speed"), speed);
    }
}

} // namespace Puls
