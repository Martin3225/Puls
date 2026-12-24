#pragma once

#include "services.h"

#include <QJSEngine>
#include <QtQml/qqmlregistration.h>

// Makes the classes of the core, which knows nothing about QML, available there.
namespace Puls
{

struct LibraryForeign
{
    Q_GADGET
    QML_FOREIGN(Puls::Library)
    QML_NAMED_ELEMENT(Library)
    QML_SINGLETON
public:
    static Library *create(QQmlEngine *, QJSEngine *)
    {
        QJSEngine::setObjectOwnership(&services().library, QJSEngine::CppOwnership);
        return &services().library;
    }
};

struct PlayerForeign
{
    Q_GADGET
    QML_FOREIGN(Puls::Player)
    QML_NAMED_ELEMENT(Player)
    QML_SINGLETON
public:
    static Player *create(QQmlEngine *, QJSEngine *)
    {
        QJSEngine::setObjectOwnership(&services().player, QJSEngine::CppOwnership);
        return &services().player;
    }
};

struct PlayQueueForeign
{
    Q_GADGET
    QML_FOREIGN(Puls::PlayQueue)
    QML_NAMED_ELEMENT(Queue)
    QML_SINGLETON
public:
    static PlayQueue *create(QQmlEngine *, QJSEngine *)
    {
        QJSEngine::setObjectOwnership(&services().queue, QJSEngine::CppOwnership);
        return &services().queue;
    }
};

struct TrackModelForeign
{
    Q_GADGET
    QML_FOREIGN(Puls::TrackModel)
    QML_ANONYMOUS
};

} // namespace Puls
