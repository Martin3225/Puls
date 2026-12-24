#include "mpris.h"

#include "services.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QFutureWatcher>
#include <QUrl>
#include <QtConcurrentRun>

#include <cmath>

namespace Puls
{
namespace
{

const QString kService = QStringLiteral("org.mpris.MediaPlayer2.puls");
const QString kPath = QStringLiteral("/org/mpris/MediaPlayer2");
const QString kPlayer = QStringLiteral("org.mpris.MediaPlayer2.Player");

} // namespace

// --- org.mpris.MediaPlayer2 -----------------------------------------------------------------

MprisRootAdaptor::MprisRootAdaptor(Mpris &mpris)
    : QDBusAbstractAdaptor(&mpris)
    , m_mpris(mpris)
{
}

void MprisRootAdaptor::Raise()
{
    m_mpris.services().app.raise();
}

void MprisRootAdaptor::Quit()
{
    QMetaObject::invokeMethod(qApp, [] { App::quit(); }, Qt::QueuedConnection); // after the answer has been sent
}

// --- org.mpris.MediaPlayer2.Player ----------------------------------------------------------

MprisPlayerAdaptor::MprisPlayerAdaptor(Mpris &mpris)
    : QDBusAbstractAdaptor(&mpris)
    , m_mpris(mpris)
{
}

bool MprisPlayerAdaptor::hasTrack() const
{
    return m_mpris.services().player.trackId() != 0;
}

QString MprisPlayerAdaptor::playbackStatus() const
{
    if (!hasTrack()) {
        return QStringLiteral("Stopped");
    }
    return m_mpris.services().player.isPlaying() ? QStringLiteral("Playing") : QStringLiteral("Paused");
}

QString MprisPlayerAdaptor::loopStatus() const
{
    switch (m_mpris.services().queue.repeat()) {
    case PlayQueue::Repeat::All:
        return QStringLiteral("Playlist");
    case PlayQueue::Repeat::One:
        return QStringLiteral("Track");
    default:
        return QStringLiteral("None");
    }
}

void MprisPlayerAdaptor::setLoopStatus(const QString &status)
{
    m_mpris.services().queue.setRepeat(status == u"Track" ? PlayQueue::Repeat::One : status == u"Playlist" ? PlayQueue::Repeat::All : PlayQueue::Repeat::Off);
}

bool MprisPlayerAdaptor::shuffle() const
{
    return m_mpris.services().queue.isShuffled();
}

void MprisPlayerAdaptor::setShuffle(bool shuffle)
{
    m_mpris.services().queue.setShuffled(shuffle);
}

QVariantMap MprisPlayerAdaptor::metadata() const
{
    return m_mpris.metadata();
}

double MprisPlayerAdaptor::volume() const
{
    return m_mpris.services().player.volume();
}

void MprisPlayerAdaptor::setVolume(double volume)
{
    m_mpris.services().settings.setVolume(std::clamp(volume, 0.0, 1.0));
}

qlonglong MprisPlayerAdaptor::position() const
{
    return hasTrack() ? std::llround(m_mpris.services().player.position() * 1e6) : 0;
}

bool MprisPlayerAdaptor::canPlay() const
{
    return hasTrack() || m_mpris.services().library.count() > 0; // an empty queue is filled with everything
}

bool MprisPlayerAdaptor::canGoNext() const
{
    return m_mpris.services().queue.following(false) != nullptr;
}

void MprisPlayerAdaptor::Next()
{
    m_mpris.services().player.next();
}

void MprisPlayerAdaptor::Previous()
{
    m_mpris.services().player.previous();
}

void MprisPlayerAdaptor::Pause()
{
    m_mpris.services().player.pause();
}

void MprisPlayerAdaptor::PlayPause()
{
    m_mpris.services().player.toggle();
}

void MprisPlayerAdaptor::Stop()
{
    m_mpris.services().player.pause();
}

void MprisPlayerAdaptor::Play()
{
    m_mpris.services().player.play();
}

void MprisPlayerAdaptor::Seek(qlonglong offset)
{
    Player &player = m_mpris.services().player;
    const double target = player.position() + static_cast<double>(offset) / 1e6;
    if (hasTrack() && offset > 0 && player.duration() > 0.0 && target >= player.duration()) {
        player.next();
    } else if (hasTrack()) {
        player.seek(std::max(0.0, target));
    }
}

void MprisPlayerAdaptor::SetPosition(const QDBusObjectPath &track, qlonglong position)
{
    Player &player = m_mpris.services().player;
    const double target = static_cast<double>(position) / 1e6;
    // Late requests that belong to the song before are ignored, as the specification asks.
    if (hasTrack() && track == Mpris::trackPath(player.trackId()) && target >= 0.0 && target <= player.duration()) {
        player.seek(target);
    }
}

void MprisPlayerAdaptor::OpenUri(const QString &)
{
}

// --- signals --------------------------------------------------------------------------------

Mpris::Mpris(Services &services, QObject *parent)
    : QObject(parent)
    , m_services(services)
    , m_player(new MprisPlayerAdaptor(*this))
{
    new MprisRootAdaptor(*this);
    m_timer.setSingleShot(true);
    m_timer.setInterval(0);
    connect(&m_timer, &QTimer::timeout, this, [this] {
        QVariantMap values;
        for (const QString &name : std::as_const(m_changed)) {
            values.insert(name, m_player->property(name.toLatin1().constData()));
        }
        m_changed.clear();
        QDBusMessage message = QDBusMessage::createSignal(kPath, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"));
        message << kPlayer << values << QStringList();
        QDBusConnection::sessionBus().send(message);
    });

    const QString status = QStringLiteral("PlaybackStatus");
    const QString next = QStringLiteral("CanGoNext");
    connect(&services.player, &Player::trackChanged, this, [this, status, next] {
        updateMetadata();
        announce({status, next, QStringLiteral("CanGoPrevious"), QStringLiteral("CanPlay"), QStringLiteral("CanPause"), QStringLiteral("CanSeek")});
    });
    connect(&services.library, &Library::tracksReset, this, [this] { announce({QStringLiteral("CanPlay")}); });
    connect(&services.player, &Player::playingChanged, this, [this, status] { announce({status}); });
    connect(&services.player, &Player::volumeChanged, this, [this] { announce({QStringLiteral("Volume")}); });
    connect(&services.player, &Player::seeked, this, [this](double seconds) { emit m_player->Seeked(std::llround(seconds * 1e6)); });
    connect(&services.queue, &PlayQueue::modeChanged, this, [this, next] { announce({QStringLiteral("LoopStatus"), QStringLiteral("Shuffle"), next}); });
    connect(&services.queue, &PlayQueue::nextTrackChanged, this, [this, next] { announce({next}); });
    connect(&services.library, &Library::trackChanged, this, [this](qint64 track) {
        if (track == m_services.player.trackId()) {
            updateMetadata();
        }
    });
    updateMetadata();

    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.registerObject(kPath, this);
    if (!bus.registerService(kService)) {
        // Somebody has the name; the specification offers this one to the others.
        bus.registerService(kService + QStringLiteral(".instance") + QString::number(QCoreApplication::applicationPid()));
    }
}

Mpris::~Mpris()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.unregisterObject(kPath);
    bus.unregisterService(kService);
}

QDBusObjectPath Mpris::trackPath(qint64 track)
{
    if (track == 0) {
        return QDBusObjectPath(QStringLiteral("/org/mpris/MediaPlayer2/TrackList/NoTrack"));
    }
    return QDBusObjectPath(track < 0 ? QStringLiteral("/org/puls/guest/%1").arg(-track) : QStringLiteral("/org/puls/track/%1").arg(track));
}

void Mpris::updateMetadata()
{
    const quint64 question = ++m_question;
    const Track *track = m_services.library.track(m_services.player.trackId());
    if (!track) {
        m_metadata = {{QStringLiteral("mpris:trackid"), QVariant::fromValue(trackPath(0))}};
        announce({QStringLiteral("Metadata")});
        return;
    }
    QVariantMap metadata{
        {QStringLiteral("mpris:trackid"), QVariant::fromValue(trackPath(track->id))},
        {QStringLiteral("mpris:length"), static_cast<qlonglong>(track->duration) * 1000},
        {QStringLiteral("xesam:title"), track->shownTitle()},
        {QStringLiteral("xesam:artist"), QStringList{track->shownArtist()}},
        {QStringLiteral("xesam:url"), QUrl::fromLocalFile(m_services.library.absolutePath(*track)).toString(QUrl::FullyEncoded)},
    };
    if (!track->album.isEmpty()) {
        metadata.insert(QStringLiteral("xesam:album"), track->album);
    }
    // The picture may have to be made first. Everything is then announced at once, so that widgets
    // do not flash an empty cover.
    const QString version = coverUrl(*track).section(u'/', -1);
    auto *watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher, metadata, question]() mutable {
        watcher->deleteLater();
        if (question != m_question) {
            return;
        }
        if (!watcher->result().isEmpty()) {
            metadata.insert(QStringLiteral("mpris:artUrl"), QUrl::fromLocalFile(watcher->result()).toString(QUrl::FullyEncoded));
        }
        m_metadata = metadata;
        announce({QStringLiteral("Metadata")});
    });
    watcher->setFuture(QtConcurrent::run([&covers = m_services.covers, id = track->id, version, hasCover = track->hasCover] {
        return hasCover ? covers.thumbnailFile(id, version) : QString();
    }));
}

void Mpris::announce(const QStringList &properties)
{
    for (const QString &property : properties) {
        if (!m_changed.contains(property)) {
            m_changed.append(property);
        }
    }
    m_timer.start();
}

} // namespace Puls
