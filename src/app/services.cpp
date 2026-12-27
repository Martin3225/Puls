#include "services.h"

#include "audio/ffmpegsource.h"
#include "audio/pipewireoutput.h"
#include "songlist.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QThreadPool>

#include <chrono>

using namespace std::chrono_literals;

namespace Puls
{
namespace
{

constexpr auto kCalmStart = 3s; // the window comes first

Services *g_services = nullptr;

std::unique_ptr<Output> createOutput()
{
    if (qEnvironmentVariable("PULS_AUDIO_OUTPUT") == u"null") {
        return createNullOutput();
    }
    return std::make_unique<PipeWireOutput>();
}

QString sessionFile()
{
    return Paths::data() + QStringLiteral("/session.json");
}

} // namespace

Services &services()
{
    Q_ASSERT(g_services);
    return *g_services;
}

Services::Services()
    : database((g_services = this, Paths::data() + QStringLiteral("/puls.db")))
    , library(database)
    , queue(&library)
    , player(
          queue,
          [this](qint64 id) -> std::optional<Player::Playable> {
              const Track *track = library.track(id);
              if (!track || !library.isThere(*track)) {
                  return std::nullopt;
              }
              library.analyse(id); // asked for the current and the next song only
              return Player::Playable{QFile::encodeName(library.absolutePath(*track)).toStdString(), Library::levellingGain(*track),
                                      track->duration, track->shownTitle()};
          },
          createOutput(),
          [](const std::string &path, double start, std::string &error) { return FfmpegSource::open(path, start, error); })
    , sound(settings, player, nullptr)
    , covers(Paths::cache() + QStringLiteral("/covers"))
    , artwork(covers, library, player, settings, nullptr)
    , app(nullptr)
    , visualizer(player, app, nullptr)
    , videoLinks(settings, nullptr)
    , videoStore(videoLinks, settings, Paths::data() + QStringLiteral("/videos"), nullptr)
    , downloads(library, settings, nullptr)
    , playlists(database, library, downloads, settings, nullptr)
    , mixes(*this, nullptr)
    , phoneSync(database, library, settings, nullptr)
{
    database.onTrouble = [this](const QString &reason) { app.notify(App::tr("The database of Puls cannot be used: %1. Statistics and ratings are not being saved now.").arg(reason)); };
    player.setVolume(settings.volume());
    player.setCrossfade(settings.crossfade());
    player.setLevelling(settings.levelling());
    QObject::connect(&settings, &Settings::volumeChanged, &player, [this] { player.setVolume(settings.volume()); });
    QObject::connect(&settings, &Settings::crossfadeChanged, &player, [this] { player.setCrossfade(settings.crossfade()); });
    QObject::connect(&settings, &Settings::levellingChanged, &player, [this] { player.setLevelling(settings.levelling()); });

    const auto updateFiles = [this] {
        QHash<qint64, QString> files;
        for (const std::vector<Track> &tracks : {std::cref(library.tracks()), std::cref(library.guests())}) {
            for (const Track &track : tracks) {
                files.insert(track.id, library.absolutePath(track));
            }
        }
        covers.setFiles(files);
    };
    QObject::connect(&library, &Library::tracksReset, &player, updateFiles);
    QObject::connect(&library, &Library::rootChanged, &player, updateFiles);
    QObject::connect(&library, &Library::guestsChanged, &player, updateFiles);
    QObject::connect(&library, &Library::trackChanged, &player, &Player::refreshTrack);
    QObject::connect(&library, &Library::trackAnalysed, &player, &Player::refreshTrack);
    const auto measure = [this] {
        if (settings.autoAnalysis()) {
            library.analyseEverything();
        }
    };
    QObject::connect(&library, &Library::scanFinished, &library, measure);
    QObject::connect(&settings, &Settings::autoAnalysisChanged, &library, [this, measure] {
        library.cancelAnalysis();
        measure();
    });
    QObject::connect(&player, &Player::heard, &library, &Library::addPlay);
    // The play button or a media key before anything has been chosen.
    QObject::connect(&player, &Player::nothingQueued, &library, [this] {
        const QList<qint64> all = SongList::everything(settings.sort(), settings.ascending());
        player.playTracks(all, queue.isShuffled() && !all.isEmpty() ? QRandomGenerator::global()->bounded(static_cast<int>(all.size())) : 0);
    });
    QObject::connect(&player, &Player::problem, &app, [this](const QString &message) { app.notify(message); });

    QObject::connect(&downloads, &Downloads::message, &app, [this](const QString &message) { app.notify(message); });

    if (settings.syncAtStart()) {
        QTimer::singleShot(kCalmStart, &playlists, &Playlists::checkAll);
    }

    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(3000);
    QObject::connect(&m_saveTimer, &QTimer::timeout, &player, [this] { saveSession(); });
    QObject::connect(&queue, &PlayQueue::changed, &m_saveTimer, qOverload<>(&QTimer::start));
    QObject::connect(&player, &Player::trackChanged, &m_saveTimer, qOverload<>(&QTimer::start));
    QObject::connect(&player, &Player::playingChanged, &m_saveTimer, qOverload<>(&QTimer::start));

    if (settings.musicFolder().isEmpty()) {
        settings.setMusicFolder(Settings::guessMusicFolder());
    }
    QObject::connect(&settings, &Settings::musicFolderChanged, &library, [this] { library.setRoot(settings.musicFolder()); });
    if (!settings.musicFolder().isEmpty()) {
        library.setRoot(settings.musicFolder());
    }
    // The last session waits until it is known which files are still there. As long as the music is
    // not there at all, the session stays as it was saved.
    if (library.count() > 0 && QDir(settings.musicFolder()).exists()) {
        restoreSession();
    }
    QObject::connect(&library, &Library::scanFinished, &player, [this] {
        if (library.isAvailable()) {
            m_restored ? player.refreshFiles() : restoreSession();
        }
    });
}

Services::~Services()
{
    saveSession();
    player.finish();
    // Tasks on other threads use what is about to go.
    QThreadPool::globalInstance()->waitForDone();
    g_services = nullptr;
}

void Services::saveSession()
{
    if (!m_restored) {
        return;
    }
    QVariantMap state = queue.save();
    state.insert(QStringLiteral("position"), player.position());
    QSaveFile file(sessionFile());
    if (file.open(QIODevice::WriteOnly)) {
        file.write(QJsonDocument(QJsonObject::fromVariantMap(state)).toJson(QJsonDocument::Compact));
        file.commit();
    }
}

void Services::restoreSession()
{
    m_restored = true;
    if (player.trackId() != 0) {
        return; // somebody was faster than the scan
    }
    QFile file(sessionFile());
    if (!file.open(QIODevice::ReadOnly)) {
        return;
    }
    const QVariantMap state = QJsonDocument::fromJson(file.readAll()).toVariant().toMap();
    if (!state.isEmpty()) {
        const bool same = queue.restore(state);
        player.cueCurrent(same ? state.value(QStringLiteral("position")).toDouble() : 0.0);
    }
}

} // namespace Puls
