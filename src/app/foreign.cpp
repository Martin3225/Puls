#include "foreign.h"

namespace Puls
{

Settings *Settings::create(QQmlEngine *, QJSEngine *)
{
    QJSEngine::setObjectOwnership(&services().settings, QJSEngine::CppOwnership);
    return &services().settings;
}

SoundSettings *SoundSettings::create(QQmlEngine *, QJSEngine *)
{
    QJSEngine::setObjectOwnership(&services().sound, QJSEngine::CppOwnership);
    return &services().sound;
}

Visualizer *Visualizer::create(QQmlEngine *, QJSEngine *)
{
    QJSEngine::setObjectOwnership(&services().visualizer, QJSEngine::CppOwnership);
    return &services().visualizer;
}

Downloads *Downloads::create(QQmlEngine *, QJSEngine *)
{
    QJSEngine::setObjectOwnership(&services().downloads, QJSEngine::CppOwnership);
    return &services().downloads;
}

Playlists *Playlists::create(QQmlEngine *, QJSEngine *)
{
    QJSEngine::setObjectOwnership(&services().playlists, QJSEngine::CppOwnership);
    return &services().playlists;
}

MixList *MixList::create(QQmlEngine *, QJSEngine *)
{
    QJSEngine::setObjectOwnership(&services().mixes, QJSEngine::CppOwnership);
    return &services().mixes;
}

PhoneSync *PhoneSync::create(QQmlEngine *, QJSEngine *)
{
    QJSEngine::setObjectOwnership(&services().phoneSync, QJSEngine::CppOwnership);
    return &services().phoneSync;
}

Artwork *Artwork::create(QQmlEngine *, QJSEngine *)
{
    QJSEngine::setObjectOwnership(&services().artwork, QJSEngine::CppOwnership);
    return &services().artwork;
}

} // namespace Puls
