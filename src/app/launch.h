#pragma once

class QGuiApplication;
class QQmlApplicationEngine;

namespace Puls
{

// Must run before the application object exists.
void prepareApplication();
// Loads the interface; the services have to exist already. Returns false when it fails.
bool openWindow(QQmlApplicationEngine &engine);

} // namespace Puls
