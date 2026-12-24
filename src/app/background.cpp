#include "background.h"

#include <QProcessEnvironment>

#include <csignal>

#include <sys/prctl.h>
#include <sys/resource.h>

namespace Puls::Background
{

void start(QProcess &process, const QString &program, const QStringList &arguments, const QProcessEnvironment &extra)
{
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(extra);
    process.setProcessEnvironment(environment);
    process.setProgram(program);
    process.setArguments(arguments);
    process.setUnixProcessParameters(QProcess::UnixProcessFlag::CreateNewSession);
    process.setChildProcessModifier([] {
        setpriority(PRIO_PROCESS, 0, 10);
        prctl(PR_SET_PDEATHSIG, SIGTERM);
    });
    process.start();
}

void interrupt(QProcess &process)
{
    if (process.state() != QProcess::NotRunning && process.processId() > 0) {
        ::kill(static_cast<pid_t>(-process.processId()), SIGTERM); // it leads a session of its own
    }
}

void stop(QProcess &process)
{
    interrupt(process);
    if (process.state() != QProcess::NotRunning && !process.waitForFinished(1500) && process.processId() > 0) {
        ::kill(static_cast<pid_t>(-process.processId()), SIGKILL);
        process.waitForFinished(1500);
    }
}

void abandon(std::unique_ptr<QProcess> process)
{
    process->disconnect();
    if (process->state() == QProcess::NotRunning) {
        process.release()->deleteLater(); // it may be the one that is calling
        return;
    }
    if (process->processId() > 0) {
        ::kill(static_cast<pid_t>(-process->processId()), SIGKILL);
    }
    QProcess *left = process.release();
    QObject::connect(left, &QProcess::finished, left, &QObject::deleteLater);
}

} // namespace Puls::Background
