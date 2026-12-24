#include "launch.h"

#include "covers.h"
#include "icons.h"
#include "services.h"

#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSGRendererInterface>

extern void qml_register_types_Puls();

// Both live in a static library, where the linker drops what nobody refers to.
static void keepModule()
{
    Q_INIT_RESOURCE(qmlcache_puls_app);
    [[maybe_unused]] volatile auto registration = &qml_register_types_Puls;
}

namespace Puls
{

void prepareApplication()
{
    // libmpv draws with OpenGL, so the whole window has to.
    QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
    QQuickWindow::setDefaultAlphaBuffer(true);
    keepModule();
}

bool openWindow(QQmlApplicationEngine &engine)
{
    engine.addImageProvider(QStringLiteral("cover"), new CoverProvider(services().covers));
    engine.addImageProvider(QStringLiteral("icon"), new IconProvider);
    engine.loadFromModule("Puls", "Main");
    if (engine.rootObjects().isEmpty()) {
        return false;
    }
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    if (!window) {
        return false;
    }
    services().app.attach(window);
    if (services().settings.windowMaximized()) {
        window->showMaximized();
    } else {
        window->show();
    }
    return true;
}

} // namespace Puls
