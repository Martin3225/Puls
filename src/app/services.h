#pragma once

#include "app.h"
#include "core/database.h"
#include "core/library.h"
#include "core/player.h"
#include "core/playqueue.h"
#include "covers.h"
#include "downloads.h"
#include "mixlist.h"
#include "phonesync.h"
#include "playlists.h"
#include "settings.h"
#include "soundsettings.h"
#include "videolinks.h"
#include "videostore.h"
#include "visualizer.h"

#include <QTimer>

namespace Puls
{

// Everything that lives as long as the program, in the order it depends on each other.
struct Services
{
    Services();
    ~Services();
    Services(const Services &) = delete;
    Services &operator=(const Services &) = delete;

    void saveSession();

    Settings settings{nullptr};
    Database database;
    Library library;
    PlayQueue queue;
    Player player;
    SoundSettings sound;
    CoverStore covers;
    Artwork artwork;
    App app;
    Visualizer visualizer;
    VideoLinks videoLinks;
    VideoStore videoStore;
    Downloads downloads;
    Playlists playlists;
    MixList mixes;
    PhoneSync phoneSync;

private:
    void restoreSession();

    QTimer m_saveTimer;
    bool m_restored = false;
};

Services &services();

} // namespace Puls
