#pragma once

#include <QProcess>
#include <QString>
#include <QStringList>

#include <memory>

// Helper programs run with a low priority, so that they never disturb the music or other programs.
namespace Puls::Background
{

void start(QProcess &process, const QString &program, const QStringList &arguments, const QProcessEnvironment &extra = {});
// Asks the program and everything it has started to end.
void interrupt(QProcess &process);
// The same, but waits for it and does not take no for an answer.
void stop(QProcess &process);
// Kills it without waiting. A program that hangs in a dead connection does not even notice that.
void abandon(std::unique_ptr<QProcess> process);

} // namespace Puls::Background
