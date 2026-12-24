#include "phonesync.h"

#include "app.h"
#include "background.h"
#include "core/database.h"
#include "core/files.h"
#include "core/library.h"
#include "settings.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDir>
#include <QFile>
#include <QFutureWatcher>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QtConcurrentRun>

#include <algorithm>
#include <array>
#include <memory>
#include <utility>

using namespace std::chrono_literals;

namespace Puls
{
namespace
{

const QString kService = QStringLiteral("org.kde.kdeconnect");
const QString kDaemonPath = QStringLiteral("/modules/kdeconnect");
const QString kDaemon = QStringLiteral("org.kde.kdeconnect.daemon");
const QString kSftp = QStringLiteral("org.kde.kdeconnect.device.sftp");

const QString kOwnStorage = QStringLiteral("/storage/emulated/0"); // of every phone with Android

// How long a phone may say nothing while it is being read, while it works and after "Zastavit". rsync
// gives up by itself after two minutes.
constexpr std::chrono::milliseconds kReading = 60s;
constexpr std::chrono::milliseconds kWorking = 150s;
constexpr std::chrono::milliseconds kStopping = 15s;

// Runs a program if there is something at $1.
const QString kInStorage = QStringLiteral("test -d \"$1\" || { echo 'Transport endpoint is not connected' >&2; exit 9; }; shift; exec \"$@\"");
// Creates the folder $1 before that.
const QString kWithFolder = QStringLiteral("mkdir -p -- \"$1\" && shift && exec \"$@\"");
// When the phone goes away, an ordinary folder of this computer stays in its place. Nothing may be
// written there. $1 is the folder in the phone and $2 the file system it has to be on.
const QString kOnlyInPhone = QStringLiteral("test \"$(stat -c %d -- \"$1\" 2>/dev/null)\" = \"$2\" || { echo 'Transport endpoint is not connected' >&2; exit 9; }; "
                                            "shift 2; exec \"$@\"");

// The scripts below run for one file after another and $0 is always the folder with music in the
// phone. They end with 255 when it is gone, which stops xargs, and tell about files that are no longer
// what they were when the folders were compared.
const QString kChanged = QStringLiteral("puls-changed: ");
const QString kCommon = QStringLiteral(R"sh(
alive() { test -d "$0" || { echo 'Transport endpoint is not connected' >&2; exit 255; }; }
changed() { alive; printf 'puls-changed: %s\n' "$1" >&2; exit 1; }
# Folders that $1 has left empty disappear.
tidy() { folder=${1%/*}; while test "$folder" != "$0" && rmdir -- "$folder" 2>/dev/null; do folder=${folder%/*}; done; }
)sh");
// Moves $1 to $2, but never over an existing file. $3 is the name to report.
const QString kMove = kCommon + QStringLiteral(R"sh(
test -f "$1" || changed "$3"
mkdir -p -- "$(dirname -- "$2")" && mv -n -T -- "$1" "$2" && tidy "$1" && printf '\0'
)sh");
// Puts $1 in the place of $2, whose size and time are $3, and prints the name $4. The new version is
// complete when that happens. Not every phone lets a file be replaced in one step.
const QString kReplace = kCommon + QStringLiteral(R"sh(
test -f "$1" || { alive; exit 0; }
test "$(stat -c '%s %Y' -- "$2" 2>/dev/null)" = "$3" || changed "$4"
mv -f -T -- "$1" "$2" 2>/dev/null || { rm -f -- "$2" && mv -f -T -- "$1" "$2"; } || { alive; exit 1; }
printf '%s\0' "$4"
)sh");
// Deletes $1, whose size and time are $2. $3 is the name to report.
const QString kDelete = kCommon + QStringLiteral(R"sh(
state=$(stat -c '%s %Y' -- "$1" 2>/dev/null) || { alive; exit 0; }
test "$state" = "$2" || changed "$3"
rm -f -- "$1" && tidy "$1" && printf '\0'
)sh");
const QString kDeleteEmpty = kCommon + QStringLiteral(R"sh(
alive
test -s "$1" || rm -f -- "$1"
printf '\0'
)sh");

// The size and the time the way the scripts read them.
QString stateText(const FileState &state)
{
    constexpr qint64 kSecond = 1'000'000'000;
    return QStringLiteral("%1 %2").arg(state.size).arg((state.mtime - (state.mtime % kSecond + kSecond) % kSecond) / kSecond);
}

bool isLostConnection(const QString &error)
{
    static constexpr std::array kParts{"Transport endpoint", "Input/output error", "Connection reset", "Connection timed out", "timeout in data", "No such device", "Socket not connected"};
    return std::any_of(kParts.begin(), kParts.end(), [&error](const char *part) { return error.contains(QLatin1StringView(part)); });
}

QString devicePath(const QString &id)
{
    return kDaemonPath + QStringLiteral("/devices/") + id;
}

// A folder that plays the phone in tests, and another one for its memory card.
QString pretendedPhone()
{
    return qEnvironmentVariable("PULS_PHONE");
}
QString pretendedCard()
{
    return qEnvironmentVariable("PULS_PHONE_CARD");
}

QProcessEnvironment plainLanguage()
{
    QProcessEnvironment environment;
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
    return environment;
}

QByteArray joined(const QStringList &paths)
{
    QByteArray list;
    for (const QString &path : paths) {
        list += QFile::encodeName(path) + '\0';
    }
    return list;
}

// How the user's decisions call a file.
QString keyOf(const SyncItem &item)
{
    return item.path;
}
QString keyOf(const SyncMove &move)
{
    return move.here;
}
QString keyOf(const SyncPlan::Skipped &item)
{
    return item.path;
}

qint64 bytesOf(const auto &items)
{
    qint64 bytes = 0;
    for (const auto &item : items) {
        bytes += item.size;
    }
    return bytes;
}

} // namespace

QList<PhoneStorage> storagesIn(const QVariantMap &directories, const QString &point)
{
    QList<PhoneStorage> storages;
    for (auto directory = directories.cbegin(); directory != directories.cend(); ++directory) {
        const QString path = directory.key().startsWith(point) ? QDir::cleanPath(directory.key().mid(point.size())) : QString();
        if (path.isEmpty() || path == u"/" || path == u".") {
            storages.clear(); // an old KDE Connect in the phone only says where everything begins
            break;
        }
        storages.append({path, directory.value().toString()});
    }
    if (storages.isEmpty()) {
        return {{kOwnStorage, {}}};
    }
    std::stable_partition(storages.begin(), storages.end(), [](const PhoneStorage &storage) { return storage.path == kOwnStorage; });
    return storages;
}

PhoneSync::PhoneSync(Database &database, Library &library, Settings &settings, QObject *parent)
    : QObject(parent)
    , m_database(database)
    , m_library(library)
    , m_settings(settings)
{
    // What is on the screen belongs to one phone and one pair of folders.
    connect(&settings, &Settings::phoneChanged, this, &PhoneSync::phonesChanged);
    connect(&settings, &Settings::phoneChanged, this, &PhoneSync::forget);
    connect(&settings, &Settings::phoneChanged, this, [this] { // another phone has other cards
        m_storages.clear();
        m_settings.setPhoneStorage({});
        emit storagesChanged();
    });
    connect(&settings, &Settings::phoneStorageChanged, this, &PhoneSync::storagesChanged);
    connect(&settings, &Settings::phoneStorageChanged, this, &PhoneSync::forget);
    connect(&settings, &Settings::phoneFolderChanged, this, &PhoneSync::forget);
    connect(&library, &Library::rootChanged, this, &PhoneSync::forget);
    connect(&library, &Library::rootChanged, this, &PhoneSync::usualFolderChanged);

    m_unmountTimer.setSingleShot(true);
    m_unmountTimer.setInterval(60'000);
    connect(&m_unmountTimer, &QTimer::timeout, this, &PhoneSync::unmount);

    m_waiting.setSingleShot(true);
    connect(&m_waiting, &QTimer::timeout, this, &PhoneSync::runOutOfPatience);
    m_listHere = makeLister();
    m_listThere = makeLister();
    m_worker = makeWorker();
}

PhoneSync::~PhoneSync()
{
    for (std::unique_ptr<QProcess> *process : {&m_listHere, &m_listThere, &m_worker}) {
        (*process)->disconnect(this);
        Background::stop(**process);
        Background::abandon(std::move(*process));
    }
    if (!m_mounted.isEmpty()) {
        hangUp(m_mounted);
    }
}

std::unique_ptr<QProcess> PhoneSync::makeLister()
{
    auto process = std::make_unique<QProcess>();
    connect(process.get(), &QProcess::finished, this, &PhoneSync::listed);
    connect(process.get(), &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            fail(tr("The program find is missing."));
        }
    });
    connect(process.get(), &QProcess::readyReadStandardOutput, this, [this] {
        if (m_waiting.isActive()) {
            m_waiting.start();
        }
    });
    return process;
}

std::unique_ptr<QProcess> PhoneSync::makeWorker()
{
    auto process = std::make_unique<QProcess>();
    connect(process.get(), &QProcess::readyReadStandardOutput, this, [this] {
        if (m_waiting.isActive() && (!m_stopped || m_isLanding)) {
            m_waiting.start();
        }
        if (m_copying) {
            readProgress();
        }
    });
    connect(process.get(), &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        m_waiting.stop();
        if (!m_copying) {
            for (const QByteArray &name : m_worker->readAllStandardOutput().split('\0')) {
                if (!name.isEmpty()) {
                    m_placed.insert(QFile::decodeName(name));
                }
            }
        }
        const QByteArray errors = m_worker->readAllStandardError();
        if (!m_stopped && (code != 0 || status != QProcess::NormalExit)) {
            addErrors(errors.isEmpty() ? m_worker->program().toUtf8() + ": " + QByteArray::number(code) : errors);
        }
        next();
    });
    connect(process.get(), &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            m_waiting.stop();
            m_errors.append(tr("The program %1 cannot be started.").arg(m_worker->program()));
            next();
        }
    });
    return process;
}

void PhoneSync::runOutOfPatience()
{
    if (m_state != Working) {
        Background::interrupt(*m_listHere);
        Background::interrupt(*m_listThere);
        failWithoutPhone(tr("The phone does not respond. Unlock it and try again."));
        return;
    }
    // What has already arrived goes to its place, but everything else needs the phone. The program that
    // waits for it may hang where nobody can reach it, so it is left alone.
    m_isLost = true;
    m_steps.clear();
    std::erase_if(m_landing, [](const Step &step) { return step.inPhone; });
    Background::abandon(std::exchange(m_worker, makeWorker()));
    next();
}

// --- phones ---------------------------------------------------------------------------------

void PhoneSync::ask(const QString &path, const QString &interface, const QString &method, const QVariantList &arguments, int timeout, const Answer &answer)
{
    QDBusMessage message = QDBusMessage::createMethodCall(kService, path, interface, method);
    message.setArguments(arguments);
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message, timeout), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [watcher, answer] {
        watcher->deleteLater();
        answer(watcher->reply());
    });
}

void PhoneSync::setActive(bool active)
{
    if (m_active == active) {
        return;
    }
    m_active = active;
    emit activeChanged();
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (active) {
        m_unmountTimer.stop();
        if (pretendedPhone().isEmpty()) {
            bus.connect(kService, kDaemonPath, kDaemon, QStringLiteral("deviceListChanged"), this, SLOT(lookForPhones()));
        }
        lookForPhones();
    } else {
        bus.disconnect(kService, kDaemonPath, kDaemon, QStringLiteral("deviceListChanged"), this, SLOT(lookForPhones()));
        unmountSoon();
    }
}

QVariantMap PhoneSync::phone() const
{
    // The chosen one, or the only one. When there are more of them, it must not depend on which
    // happens to be near.
    for (const QVariant &entry : m_phones) {
        const QVariantMap phone = entry.toMap();
        if (phone.value(QStringLiteral("id")).toString() == m_settings.phone()) {
            return phone;
        }
    }
    return m_settings.phone().isEmpty() && m_phones.size() == 1 ? m_phones.constFirst().toMap() : QVariantMap();
}

void PhoneSync::lookForPhones()
{
    const auto describe = [](const QString &id, const QString &name, bool reachable) {
        return QVariantMap{{QStringLiteral("id"), id}, {QStringLiteral("name"), name}, {QStringLiteral("reachable"), reachable}};
    };
    if (!pretendedPhone().isEmpty()) {
        m_phones = {describe(QStringLiteral("test"), tr("Test phone"), QDir(pretendedPhone()).exists())};
        emit phonesChanged();
        return;
    }
    const int question = ++m_question;
    ask(kDaemonPath, kDaemon, QStringLiteral("devices"), {false, true}, 10'000, [this, question, describe](const QDBusMessage &reply) {
        if (question != m_question) {
            return;
        }
        const QStringList ids = reply.type() == QDBusMessage::ReplyMessage ? reply.arguments().value(0).toStringList() : QStringList();
        auto found = std::make_shared<QVariantList>();
        auto waiting = std::make_shared<qsizetype>(ids.size());
        const auto finish = [this, found] {
            std::sort(found->begin(), found->end(), [](const QVariant &a, const QVariant &b) {
                return a.toMap().value(QStringLiteral("name")).toString() < b.toMap().value(QStringLiteral("name")).toString();
            });
            if (m_phones != *found) {
                m_phones = *found;
                emit phonesChanged();
            }
        };
        if (ids.isEmpty()) {
            finish();
        }
        for (const QString &id : ids) {
            ask(devicePath(id), QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("GetAll"), {QStringLiteral("org.kde.kdeconnect.device")}, 10'000,
                [this, question, id, describe, found, waiting, finish](const QDBusMessage &reply) {
                    if (question != m_question) {
                        return;
                    }
                    if (reply.type() == QDBusMessage::ReplyMessage) {
                        const QVariantMap device = qdbus_cast<QVariantMap>(reply.arguments().value(0));
                        const QString type = device.value(QStringLiteral("type")).toString();
                        if (type != u"desktop" && type != u"laptop" && type != u"tv") {
                            found->append(describe(id, device.value(QStringLiteral("name")).toString(), device.value(QStringLiteral("isReachable")).toBool()));
                        }
                    }
                    if (--*waiting == 0) {
                        finish();
                    }
                });
        }
    });
}

void PhoneSync::search()
{
    if (pretendedPhone().isEmpty()) {
        ask(kDaemonPath, kDaemon, QStringLiteral("forceOnNetworkChange"), {}, 10'000, [](const QDBusMessage &) {});
    }
    lookForPhones();
}

// The phone itself is an empty path, whatever it calls its storage.
QVariantList PhoneSync::storages() const
{
    const auto describe = [](const QString &path, const QString &name) { return QVariantMap{{QStringLiteral("path"), path}, {QStringLiteral("name"), name}}; };
    const QString chosen = m_settings.phoneStorage();
    const QString own = m_storages.isEmpty() ? QString() : m_storages.constFirst().name;
    QVariantList storages{describe({}, own.isEmpty() ? tr("Internal storage") : own)};
    bool isKnown = chosen.isEmpty();
    for (const PhoneStorage &storage : m_storages.mid(1)) {
        storages.append(describe(storage.path, storage.name));
        isKnown = isKnown || storage.path == chosen;
    }
    if (!isKnown) {
        storages.append(describe(chosen, chosen.section(u'/', -1))); // it is not in the phone now
    }
    return storages;
}

// Phones keep music in "Music". A library with another name gets a folder of its own there.
QString PhoneSync::usualFolder() const
{
    const QString music = QStringLiteral("Music");
    const QString name = QDir(m_library.root()).dirName();
    return m_library.root().isEmpty() || name.isEmpty() || name.compare(music, Qt::CaseInsensitive) == 0 ? music : music + u'/' + name;
}

void PhoneSync::useStorage(const QString &point, const QList<PhoneStorage> &storages)
{
    if (m_storages != storages) {
        m_storages = storages;
        emit storagesChanged();
    }
    const QString chosen = m_settings.phoneStorage();
    const bool isThere = std::any_of(storages.begin(), storages.end(), [&chosen](const PhoneStorage &storage) { return storage.path == chosen; });
    if (!chosen.isEmpty() && !isThere) { // nothing else may take the place of a card that is out
        fail(tr("The chosen storage is not in the phone now. Insert the card or choose another one below."));
        return;
    }
    m_storage = point + (chosen.isEmpty() ? storages.constFirst().path : chosen);
    list();
}

void PhoneSync::mount()
{
    if (!pretendedPhone().isEmpty()) {
        QList<PhoneStorage> storages{{pretendedPhone(), {}}};
        if (!pretendedCard().isEmpty()) {
            storages.append({pretendedCard(), tr("Test card")});
        }
        useStorage({}, storages);
        return;
    }
    const int attempt = ++m_attempt;
    const QString id = m_phone;
    const QString sftp = devicePath(id) + QStringLiteral("/sftp");
    const auto refused = [this](const QDBusMessage &reply) {
        const bool missing = reply.errorName().contains(u"UnknownObject") || reply.errorName().contains(u"UnknownMethod");
        fail(missing ? tr("The phone does not share its files. In KDE Connect in the phone turn on “Filesystem expose”.")
                     : tr("KDE Connect does not respond: %1").arg(reply.errorMessage()));
    };
    const auto findFolder = [this, attempt, sftp, refused] {
        ask(sftp, kSftp, QStringLiteral("mountPoint"), {}, 10'000, [this, attempt, sftp, refused](const QDBusMessage &reply) {
            if (attempt != m_attempt) {
                return;
            }
            const QString point = reply.arguments().value(0).toString();
            if (reply.type() != QDBusMessage::ReplyMessage || point.isEmpty()) {
                refused(reply);
                return;
            }
            ask(sftp, kSftp, QStringLiteral("getDirectories"), {}, 10'000, [this, attempt, point](const QDBusMessage &reply) {
                if (attempt == m_attempt) {
                    useStorage(point, storagesIn(qdbus_cast<QVariantMap>(reply.arguments().value(0)), point));
                }
            });
        });
    };
    ask(sftp, kSftp, QStringLiteral("isMounted"), {}, 10'000, [this, attempt, id, sftp, refused, findFolder](const QDBusMessage &reply) {
        if (attempt != m_attempt) {
            return;
        }
        if (reply.type() != QDBusMessage::ReplyMessage) {
            refused(reply);
            return;
        }
        if (reply.arguments().value(0).toBool()) {
            findFolder();
            return;
        }
        ask(sftp, kSftp, QStringLiteral("mountAndWait"), {}, 45'000, [this, attempt, id, sftp, refused, findFolder](const QDBusMessage &reply) {
            const bool isMounted = reply.type() == QDBusMessage::ReplyMessage && reply.arguments().value(0).toBool();
            if (isMounted) {
                m_mounted = id;
            }
            if (attempt != m_attempt) {
                unmountSoon(); // nobody waits for it any more
                return;
            }
            if (reply.type() != QDBusMessage::ReplyMessage) {
                refused(reply);
                return;
            }
            if (isMounted) {
                findFolder();
                return;
            }
            ask(sftp, kSftp, QStringLiteral("getMountError"), {}, 10'000, [this, attempt](const QDBusMessage &reply) {
                if (attempt == m_attempt) {
                    const QString reason = reply.arguments().value(0).toString();
                    fail(reason.isEmpty() ? tr("Cannot connect to the files in the phone.") : tr("Cannot connect to the files in the phone: %1").arg(reason));
                }
            });
        });
    });
}

// The connection stays open for a while, in case there is something more to do.
void PhoneSync::unmountSoon()
{
    if (!m_mounted.isEmpty() && !m_active && !isBusy()) {
        m_unmountTimer.start();
    }
}

void PhoneSync::unmount()
{
    if (!m_mounted.isEmpty() && !isBusy()) {
        hangUp(m_mounted);
    }
}

void PhoneSync::hangUp(const QString &phone)
{
    if (pretendedPhone().isEmpty()) {
        QDBusConnection::sessionBus().asyncCall(QDBusMessage::createMethodCall(kService, devicePath(phone) + QStringLiteral("/sftp"), kSftp, QStringLiteral("unmount")));
    }
    m_mounted.clear();
}

// --- comparing ------------------------------------------------------------------------------

void PhoneSync::setState(State state, const QString &message, bool failed, bool isFolderMissing)
{
    m_state = state;
    m_message = message;
    m_failed = failed;
    m_isFolderMissing = isFolderMissing;
    emit stateChanged();
    if (!isBusy()) {
        unmountSoon();
    }
}

void PhoneSync::fail(const QString &message, bool isFolderMissing)
{
    ++m_attempt;
    m_waiting.stop();
    m_steps.clear();
    m_landing.clear();
    m_decision.reset();
    m_plan = {};
    setState(Idle, message, true, isFolderMissing);
    emit planChanged();
}

// A connection that has failed once may never work again, so the next attempt gets a new one.
void PhoneSync::failWithoutPhone(const QString &message)
{
    hangUp(m_phone);
    fail(message);
}

// The settings have changed and what is on the screen belongs to another phone or folder.
void PhoneSync::forget()
{
    if (m_state == Connecting || m_state == Comparing) {
        stop();
    } else if (m_state == Working || m_state == Checking) {
        m_isOutdated = true; // the work is finished where it has begun
    } else if (m_state == Ready) {
        m_plan = {};
        setState(Idle);
        emit planChanged();
    }
}

void PhoneSync::compare()
{
    if (!isBusy()) {
        m_decision.reset();
        begin();
    }
}

void PhoneSync::createFolder()
{
    if (m_isFolderMissing) {
        m_decision.reset();
        begin(true);
    }
}

void PhoneSync::start(const QVariantMap &decisions)
{
    // The list may have been on the screen for hours. Before anything is touched, both sides are
    // read once more, and only if they still ask for the same the work begins.
    if (m_state == Ready) {
        m_decision = Decision{decisions, m_place};
        begin();
    }
}

void PhoneSync::begin(bool isCreating)
{
    m_isCreating = isCreating;
    if (QStandardPaths::findExecutable(QStringLiteral("rsync")).isEmpty()) {
        fail(tr("The program rsync is missing. Install the package rsync and try again."));
        return;
    }
    if (const QString trouble = m_library.trouble(); !trouble.isEmpty()) {
        fail(trouble);
        return;
    }
    if (!isReachable()) {
        fail(tr("The phone is out of reach. It has to be on the same network with KDE Connect running."));
        return;
    }
    m_inside = QDir::cleanPath(u'/' + (m_settings.phoneFolder().isEmpty() ? usualFolder() : m_settings.phoneFolder())).mid(1);
    if (m_inside.isEmpty()) {
        fail(tr("The name of the music folder in the phone is missing."));
        return;
    }
    m_phone = phoneId();
    m_settings.setPhone(m_phone); // no other phone will take its place when this one is away
    m_root = m_library.root();
    const QString storage = m_settings.phoneStorage();
    m_place = QStringList{m_phone, storage.isEmpty() ? m_inside : storage + u'/' + m_inside, m_root}.join(u'\n');
    QDir(stagingIn(m_root)).removeRecursively(); // of a synchronisation that was cut off
    m_stopped = m_isLost = m_isOutdated = false;
    m_errors.clear();
    setState(Connecting);
    mount();
}

void PhoneSync::list()
{
    m_folder = m_storage + u'/' + m_inside;
    for (std::unique_ptr<QProcess> *process : {&m_listHere, &m_listThere}) {
        Background::abandon(std::exchange(*process, makeLister())); // the last one may still wait for the phone
    }
    setState(m_state == Working ? Checking : Comparing);
    m_waiting.start(m_patience.value_or(kReading));
    Background::start(*m_listHere, QStringLiteral("find"), listingArguments(m_root, Where::Here), plainLanguage());
    QStringList inPhone{QStringLiteral("-c"), kInStorage, QStringLiteral("sh"), m_storage};
    if (std::exchange(m_isCreating, false)) {
        inPhone << QStringLiteral("sh") << QStringLiteral("-c") << kWithFolder << QStringLiteral("sh") << m_folder;
    }
    Background::start(*m_listThere, QStringLiteral("sh"), inPhone + QStringList{QStringLiteral("find")} + listingArguments(m_folder, Where::InPhone), plainLanguage());
}

void PhoneSync::listed()
{
    if ((m_state != Comparing && m_state != Checking) || m_listHere->state() != QProcess::NotRunning || m_listThere->state() != QProcess::NotRunning) {
        return;
    }
    m_waiting.stop();
    const auto broken = [](const QProcess &process) { return process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0; };
    const auto errorOf = [](QProcess &process) { return QString::fromUtf8(process.readAllStandardError()).trimmed().section(u'\n', 0, 0); };
    // Half a listing would make the other half look deleted.
    if (broken(*m_listHere)) {
        fail(tr("The music folder in the computer cannot be read: %1").arg(errorOf(*m_listHere)));
        return;
    }
    if (broken(*m_listThere)) {
        const QString error = errorOf(*m_listThere);
        if (isLostConnection(error)) {
            failWithoutPhone(explain(error));
        } else if (error.contains(m_folder) && error.contains(u"No such file")) {
            fail(tr("There is no folder %1 in the phone. You can create it or enter another one below.").arg(m_inside), true);
        } else {
            fail(explain(error));
        }
        return;
    }
    const FolderListing here = parseListing(m_listHere->readAllStandardOutput());
    const FolderListing there = parseListing(m_listThere->readAllStandardOutput());
    const bool checking = m_state == Checking;
    // What is left when a disk or a phone goes away is an ordinary empty folder, and that must not
    // look like everything had been deleted.
    if ((here.files.isEmpty() && m_library.count() > 0) || (checking && here.device != m_here.device)) {
        fail(tr("The music folder in the computer is not available now."));
        return;
    }
    if (there.device == 0 || (checking && there.device != m_there.device) || (pretendedPhone().isEmpty() && !there.fileSystem.startsWith(u"fuse"))) {
        failWithoutPhone(explain(QStringLiteral("Transport endpoint is not connected")));
        return;
    }

    SyncPlan plan;
    const bool remembered = m_database.attempt([&] {
        if (checking) {
            for (SyncCopy &copy : m_copies) {
                copy.confirmed = copy.confirmed || m_placed.contains(copy.here);
            }
            const BothSides after{here.files, there.files};
            rememberMoves(m_database, m_place, m_moves, after);
            rememberCopies(m_database, m_place, m_copies, m_here.files, after, m_edits);
        }
        // What is edited from now on is noticed the next time.
        const Edits edits = loadEdits(m_database);
        plan = compareFolders(here.files, there.files, loadManifest(m_database, m_place), edits);
        storeManifest(m_database, m_place, plan, here.files, there.files, edits);
        m_edits = edits;
    });
    if (!remembered) {
        fail(tr("The database cannot be used, so there is no telling what is new since last time."));
        return;
    }
    m_here = here;
    m_there = there;
    const SyncPlan shown = std::exchange(m_plan, plan);
    if (checking) {
        finished();
        return;
    }
    if (const auto decision = std::exchange(m_decision, std::nullopt)) {
        if (decision->place == m_place && shown.wantsTheSameAs(m_plan)) {
            carryOut(decision->choices);
            return;
        }
        setState(Ready, tr("Something has changed meanwhile. Please go through it again."), true);
    } else {
        setState(Ready);
    }
    emit planChanged();
}

void PhoneSync::finished()
{
    m_library.rescan();
    QString message;
    bool trouble = false;
    if (m_stopped) {
        message = tr("Stopped. What was already copied stays.");
    } else if (!m_errors.isEmpty()) {
        message = explain(m_errors.constFirst());
        trouble = true;
    } else if (files() > 0) {
        message = tr("Done, but something is left. Please go through it below.");
    } else if (undecided() > 0) {
        message = tr("Done. What was not decided stays as it was.");
    } else if (!m_plan.skipped.isEmpty()) {
        message = tr("Done, except for the files left out.");
    } else {
        message = tr("Done, the computer and the phone have the same music.");
    }
    if (m_isOutdated) {
        m_plan = {};
    }
    setState(m_isOutdated ? Idle : Ready, message, trouble);
    emit planChanged();
}

QVariantList PhoneSync::groups() const
{
    static constexpr qsizetype kShownNames = 200;
    QVariantList groups;
    const auto add = [&groups](Kind kind, const auto &items, qint64 bytes, const auto &describe) {
        if (items.isEmpty()) {
            return;
        }
        QStringList keys;
        QStringList names;
        for (const auto &item : items.first(std::min(items.size(), kShownNames))) {
            keys.append(keyOf(item));
            names.append(describe(item));
        }
        groups.append(QVariantMap{{QStringLiteral("kind"), kind},
                                  {QStringLiteral("choice"), usualChoice(kind)},
                                  {QStringLiteral("files"), items.size()},
                                  {QStringLiteral("bytes"), static_cast<double>(bytes)},
                                  {QStringLiteral("keys"), keys},
                                  {QStringLiteral("names"), names}});
    };
    const auto name = [](const SyncItem &item) { return item.path; };
    const auto onlyHere = [](const SyncItem &item) { return item.namesake.isEmpty() ? item.path : tr("%1  ·  the phone has the same name at %2").arg(item.path, item.namesake); };
    const auto onlyInPhone = [](const SyncItem &item) { return item.namesake.isEmpty() ? item.path : tr("%1  ·  the computer has the same name at %2").arg(item.path, item.namesake); };
    const auto places = [](const SyncMove &move) {
        const QString file = Files::fileName(move.here);
        if (file != Files::fileName(move.there)) {
            return tr("computer %1, phone %2").arg(move.here, move.there);
        }
        const auto folder = [](const QString &path) { return path.contains(u'/') ? path.section(u'/', 0, -2) : tr("main folder"); };
        return tr("%1  ·  computer %2, phone %3").arg(file, folder(move.here), folder(move.there));
    };
    const auto versions = [](const SyncItem &item) {
        const QString newer = item.newer > 0 ? tr("the one in the computer is newer") : item.newer < 0 ? tr("the one in the phone is newer") : tr("equally old");
        return tr("%1  ·  computer %2, phone %3, %4").arg(item.path, App::size(static_cast<double>(item.size)), App::size(static_cast<double>(item.otherSize)), newer);
    };
    add(ToPhone, m_plan.toPhone, bytesOf(m_plan.toPhone), onlyHere);
    add(ToComputer, m_plan.toComputer, bytesOf(m_plan.toComputer), onlyInPhone);
    add(ChangedHere, m_plan.changedHere, bytesOf(m_plan.changedHere), name);
    add(ChangedThere, m_plan.changedThere, bytesOf(m_plan.changedThere), name);
    add(MovedHere, m_plan.movedHere, bytesOf(m_plan.movedHere), places);
    add(MovedThere, m_plan.movedThere, bytesOf(m_plan.movedThere), places);
    add(Elsewhere, m_plan.elsewhere, bytesOf(m_plan.elsewhere), places);
    add(GoneHere, m_plan.goneHere, bytesOf(m_plan.goneHere), onlyInPhone);
    add(GoneThere, m_plan.goneThere, bytesOf(m_plan.goneThere), onlyHere);
    add(Different, m_plan.different, bytesOf(m_plan.different), versions);
    add(Skipped, m_plan.skipped, 0, [](const SyncPlan::Skipped &item) { return item.path + QStringLiteral("  ·  ") + item.reason; });
    return groups;
}

int PhoneSync::files() const
{
    return static_cast<int>(m_plan.toPhone.size() + m_plan.toComputer.size() + m_plan.changedHere.size() + m_plan.changedThere.size() + m_plan.movedHere.size()
                            + m_plan.movedThere.size() + m_plan.goneHere.size() + m_plan.goneThere.size());
}

double PhoneSync::bytes() const
{
    return static_cast<double>(bytesOf(m_plan.toPhone) + bytesOf(m_plan.toComputer) + bytesOf(m_plan.changedHere) + bytesOf(m_plan.changedThere)
                               + bytesOf(m_plan.goneHere) + bytesOf(m_plan.goneThere) + bytesOf(m_plan.different));
}

// --- working --------------------------------------------------------------------------------

QString PhoneSync::stagingIn(const QString &folder)
{
    return folder + u'/' + kStagingFolder;
}

PhoneSync::Choice PhoneSync::usualChoice(Kind kind)
{
    switch (kind) {
    case ToPhone:
    case ChangedHere:
    case MovedHere:
    case GoneThere:
        return ComputerIsRight;
    case ToComputer:
    case ChangedThere:
    case MovedThere:
    case GoneHere:
        return PhoneIsRight;
    case Elsewhere:
    case Different:
    case Skipped:
        break;
    }
    return LeaveAlone;
}

PhoneSync::Work PhoneSync::workFor(const QVariantMap &decisions) const
{
    Work work;
    const auto decide = [&decisions](Kind kind, const auto &items, const auto &carryOut) {
        const QString number = QString::number(kind);
        const QVariant all = decisions.value(number, usualChoice(kind));
        for (const auto &item : items) {
            carryOut(item, decisions.value(number + u':' + keyOf(item), all).toInt());
        }
    };
    const auto onlyHere = [&work](const SyncItem &item, int choice) {
        if (choice == ComputerIsRight) {
            work.toPhone.append(item);
        } else if (choice == PhoneIsRight) {
            work.deletedHere.append(item.path);
        }
    };
    const auto onlyInPhone = [&work](const SyncItem &item, int choice) {
        if (choice == PhoneIsRight) {
            work.toComputer.append(item);
        } else if (choice == ComputerIsRight) {
            work.deletedInPhone.append(item.path);
        }
    };
    const auto inTwoPlaces = [&work](const SyncMove &move, int choice) {
        if (choice == ComputerIsRight) {
            work.moves.inPhone.insert(move.there, move.here);
        } else if (choice == PhoneIsRight) {
            work.moves.here.insert(move.here, move.hereAsThere);
        }
    };
    decide(ToPhone, m_plan.toPhone, onlyHere);
    decide(GoneThere, m_plan.goneThere, onlyHere);
    decide(ToComputer, m_plan.toComputer, onlyInPhone);
    decide(GoneHere, m_plan.goneHere, onlyInPhone);
    decide(MovedHere, m_plan.movedHere, inTwoPlaces);
    decide(MovedThere, m_plan.movedThere, inTwoPlaces);
    decide(Elsewhere, m_plan.elsewhere, inTwoPlaces);
    const auto placeHere = [&work](const QString &path) { return work.moves.here.value(path, path); };
    const auto placeInPhone = [&work](const QString &path) { return work.moves.inPhone.value(path, path); };
    const auto giveToPhone = [&](const QString &here, const QString &there, qint64 size) {
        work.versionsForPhone.append({.path = placeHere(here), .to = placeInPhone(there), .size = size});
    };
    const auto giveToComputer = [&](const QString &here, const QString &there, qint64 size) {
        work.versionsForComputer.append({.path = placeInPhone(there), .to = placeHere(here), .size = size});
    };
    for (const SyncItem &item : m_plan.changedHere) {
        giveToPhone(item.path, item.to, item.size);
    }
    for (const SyncItem &item : m_plan.changedThere) {
        giveToComputer(item.to, item.path, item.size);
    }
    decide(Different, m_plan.different, [&](const SyncItem &item, int choice) {
        const int side = choice == NewerIsRight ? item.newer : choice == ComputerIsRight ? 1 : choice == PhoneIsRight ? -1 : 0;
        if (side > 0) {
            giveToPhone(item.path, item.to, item.size);
        } else if (side < 0) {
            giveToComputer(item.path, item.to, item.otherSize);
        }
    });
    return work;
}

QVariantMap PhoneSync::outcome(const QVariantMap &decisions) const
{
    const Work work = workFor(decisions);
    const qsizetype deleted = work.deletedHere.size() + work.deletedInPhone.size();
    return {{QStringLiteral("files"), work.toPhone.size() + work.toComputer.size() + work.versionsForPhone.size() + work.versionsForComputer.size() + work.moves.here.size()
                                          + work.moves.inPhone.size() + deleted},
            {QStringLiteral("deletedHere"), work.deletedHere.size()},
            {QStringLiteral("deletedInPhone"), work.deletedInPhone.size()},
            {QStringLiteral("replacedInPhone"), work.versionsForPhone.size() - m_plan.changedHere.size()}};
}

void PhoneSync::carryOut(const QVariantMap &decisions)
{
    const Work work = workFor(decisions);
    const QString root = m_root;
    const qint64 incoming = bytesOf(work.toComputer) + bytesOf(work.versionsForComputer);
    if (incoming > 0 && QStorageInfo(root).bytesAvailable() < incoming + 200'000'000) {
        setState(Ready, tr("There is not enough space in the computer."), true);
        emit planChanged();
        return;
    }

    // From here on every file is looked for where it will be after the moves.
    BothSides sides{std::exchange(m_here.files, {}), std::exchange(m_there.files, {})};
    applyMoves(work.moves, sides, m_edits);
    m_here.files = std::move(sides.computer);
    m_there.files = std::move(sides.phone);

    m_copies.clear();
    m_arrivals.clear();
    m_placed.clear();
    m_moves = work.moves;
    m_steps.clear();
    m_landing.clear();
    m_done = m_step = 0;
    m_total = bytesOf(work.toPhone) + bytesOf(work.versionsForPhone) + incoming;
    m_current.clear();
    m_speed = 0.0;
    setState(Working);
    emit progressChanged();

    // Nobody else would ever clean up what a cut-off transfer has left in the phone. Empty files are of
    // the same kind, but they are only a trouble where a song should be.
    QSet<QString> expected;
    for (const SyncItem &item : work.toPhone) {
        expected.insert(item.to);
    }
    QSet<QString> expectedNames;
    for (const QString &path : expected + QSet<QString>(work.moves.inPhone.cbegin(), work.moves.inPhone.cend())) {
        expectedNames.insert(Files::nameKey(path));
    }
    QStringList rubbish;
    for (const QString &leftover : std::as_const(m_there.leftovers)) {
        if (leftover == kStagingFolder || expected.contains(unfinishedCopyOf(leftover))) {
            rubbish.append(m_folder + u'/' + leftover);
        }
    }
    if (!rubbish.isEmpty()) {
        m_steps.push_back({.work = [this, rubbish] {
            runWithPhone(QStringLiteral("xargs"), {QStringLiteral("-0"), QStringLiteral("rm"), QStringLiteral("-rf"), QStringLiteral("--")}, joined(rubbish));
        }});
    }
    QStringList inTheWay;
    for (const QString &path : std::as_const(m_there.empty)) {
        if (expectedNames.contains(Files::nameKey(path))) {
            inTheWay.append(m_folder + u'/' + path);
        }
    }
    if (!inTheWay.isEmpty()) {
        m_steps.push_back({.work = [this, inTheWay] { runInPhone(kDeleteEmpty, 1, inTheWay); }});
    }

    if (!work.moves.here.isEmpty()) {
        m_steps.push_back({.inPhone = false, .work = [this, root, moves = work.moves.here] {
            inBackground([root, moves] {
                Outcome outcome;
                for (auto move = moves.cbegin(); move != moves.cend(); ++move) {
                    if (const QString error = moveFile(root, move.key(), move.value()); !error.isEmpty()) {
                        outcome.errors.append(error);
                    }
                }
                return outcome;
            });
        }});
    }
    if (!work.moves.inPhone.isEmpty()) {
        QStringList names;
        for (auto move = work.moves.inPhone.cbegin(); move != work.moves.inPhone.cend(); ++move) {
            names << m_folder + u'/' + move.key() << m_folder + u'/' + move.value() << move.key();
        }
        m_steps.push_back({.work = [this, names] { runInPhone(kMove, 3, names); }});
    }
    if (!m_moves.isEmpty()) {
        m_steps.push_back({.inPhone = false, .work = [this] { letLibraryCatchUp(); }});
    }

    if (!work.versionsForPhone.isEmpty()) {
        QStringList names;
        for (const SyncItem &item : work.versionsForPhone) {
            names << staging() + u'/' + item.path << m_folder + u'/' + item.to << stateText(m_there.files.value(item.to)) << item.path;
            m_copies.append({.here = item.path, .there = item.to});
        }
        m_steps.push_back({.work = [this, root, versions = work.versionsForPhone, names] {
            m_landing.push_back({.work = [this, names] { runInPhone(kReplace, 4, names); }});
            m_landing.push_back({.work = [this] { runWithPhone(QStringLiteral("rm"), {QStringLiteral("-rf"), QStringLiteral("--"), staging()}); }});
            copy(root, staging(), versions);
        }});
    }
    if (!work.toPhone.isEmpty()) {
        for (const SyncItem &item : work.toPhone) {
            m_copies.append({.here = item.path, .there = item.to, .confirmed = true});
        }
        m_steps.push_back({.work = [this, root, songs = work.toPhone] { copy(root, m_folder, songs, {QStringLiteral("--ignore-existing")}); }});
    }

    if (incoming > 0) {
        const QString waiting = stagingIn(root);
        for (const SyncItem &item : work.toComputer) {
            m_arrivals.insert(item.to, {.file = waiting + u'/' + item.path, .path = item.to, .time = item.time});
        }
        for (const SyncItem &item : work.versionsForComputer) {
            m_arrivals.insert(item.to, {.file = waiting + u'/' + item.path, .path = item.to, .known = m_here.files.value(item.to)});
        }
        for (const SyncItem &item : work.toComputer + work.versionsForComputer) {
            m_arrivals[item.to].phoneTime = m_there.files.value(item.path).mtime;
        }
        for (const SyncItem &item : std::as_const(m_plan.goneHere)) {
            if (const auto arrival = m_arrivals.find(item.to); arrival != m_arrivals.end()) {
                arrival->isNews = false;
            }
        }
        m_steps.push_back({.inPhone = false, .work = [this, waiting] {
            inBackground([waiting] { return Outcome{QDir().mkpath(waiting) ? QStringList() : QStringList(tr("The music folder cannot be written to.")), {}}; });
        }});
        m_steps.push_back({.work = [this, root, waiting, items = work.toComputer + work.versionsForComputer] {
            m_landing.push_back({.inPhone = false, .work = [this, root, waiting] {
                inBackground([root, waiting, arrivals = m_arrivals] {
                    Outcome outcome;
                    // After a power cut a song that was only half written, or one that is not in its
                    // place although it was noted, would look like a new version for the phone.
                    const Outcome broken{QStringList(tr("The disk with the music reported an error while writing.")), {}};
                    if (!Files::flush(waiting)) {
                        return broken;
                    }
                    for (const Arrival &arrival : arrivals) {
                        if (!QFile::exists(arrival.file)) {
                            continue;
                        }
                        if (const QString error = putInPlace(arrival.file, root, arrival.path, arrival.known, arrival.time); !error.isEmpty()) {
                            outcome.errors.append(error);
                        } else if (const std::optional<FileState> state = stateOf(root + u'/' + arrival.path)) {
                            outcome.placed.insert(arrival.path, *state);
                        }
                    }
                    QDir(waiting).removeRecursively();
                    return Files::flush(root) ? outcome : broken;
                });
            }});
            copy(m_folder, waiting, items);
        }});
    }

    if (!work.deletedInPhone.isEmpty()) {
        QStringList names;
        for (const QString &path : work.deletedInPhone) {
            names << m_folder + u'/' + path << stateText(m_there.files.value(path)) << path;
        }
        m_steps.push_back({.work = [this, names] { runInPhone(kDelete, 3, names); }});
    }
    if (!work.deletedHere.isEmpty()) {
        QHash<QString, FileState> files;
        for (const QString &path : work.deletedHere) {
            files.insert(path, m_here.files.value(path));
        }
        m_steps.push_back({.inPhone = false, .work = [this, root, files] {
            inBackground([root, files] {
                Outcome outcome;
                for (auto file = files.cbegin(); file != files.cend(); ++file) {
                    if (stateOf(root + u'/' + file.key()) != *file) {
                        outcome.errors.append(tr("%1 has changed in the computer meanwhile, it stays as it is.").arg(file.key()));
                    } else if (!Files::moveToTrash(root + u'/' + file.key())) {
                        outcome.errors.append(tr("%1 cannot be moved to the trash.").arg(file.key()));
                    }
                }
                return outcome;
            });
        }});
    }
    next();
}

void PhoneSync::next()
{
    if (m_state != Working) {
        return;
    }
    m_done += m_step;
    m_step = 0;
    m_isLanding = !m_landing.empty();
    std::deque<Step> &steps = m_isLanding ? m_landing : m_steps;
    if (!steps.empty()) {
        const Step step = std::move(steps.front());
        steps.pop_front();
        step.work();
        return;
    }
    m_current.clear();
    emit progressChanged();
    if (m_isLost) {
        m_library.rescan();
        failWithoutPhone(tr("The phone stopped responding. What was already copied stays."));
        return;
    }
    list();
}

void PhoneSync::inBackground(const std::function<Outcome()> &job)
{
    auto *watcher = new QFutureWatcher<Outcome>(this);
    connect(watcher, &QFutureWatcher<Outcome>::finished, this, [this, watcher] {
        watcher->deleteLater();
        const Outcome outcome = watcher->result();
        m_errors += outcome.errors;
        if (!outcome.placed.isEmpty()) {
            arrived(outcome.placed);
        }
        next();
    });
    watcher->setFuture(QtConcurrent::run(job));
}

// The library finds a song that was moved by its size and time. It has to look before a new version
// changes them, otherwise the song would lose its statistics.
void PhoneSync::letLibraryCatchUp()
{
    if (m_library.root() != m_root) {
        next();
        return;
    }
    auto *context = new QObject(this);
    // A scan that is running already may have missed the move.
    connect(&m_library, &Library::scanFinished, context, [this, context, left = m_library.isScanning() ? 2 : 1]() mutable {
        if (--left == 0) {
            context->deleteLater();
            next();
        }
    });
    m_library.rescan();
}

// Notes at once that both sides are the same now. Should the phone go away before the check, the next
// comparison would otherwise see a change on either side.
void PhoneSync::arrived(const QHash<QString, FileState> &placed)
{
    m_database.attempt([&] {
        const Edits before = loadEdits(m_database);
        QHash<QString, qint64> versions;
        for (auto file = placed.cbegin(); file != placed.cend(); ++file) {
            const Arrival arrival = m_arrivals.value(file.key());
            versions.insert(file.key(), arrival.isNews ? std::max<qint64>(arrival.phoneTime / 1'000'000, 1) : 0);
        }
        if (m_library.root() == m_root) {
            m_library.refresh(versions);
        }
        const Edits after = loadEdits(m_database);
        QHash<QString, SyncedState> states;
        for (auto file = placed.cbegin(); file != placed.cend(); ++file) {
            // An edit that the user has made in the meantime is not in the phone yet.
            const qint64 known = m_edits.value(file.key());
            const qint64 edited = before.value(file.key()) == known ? after.value(file.key()) : known;
            states.insert(file.key(), {file->size, file->mtime, m_arrivals.value(file.key()).phoneTime, edited});
        }
        Database::Transaction transaction(m_database);
        remember(m_database, m_place, states);
        transaction.commit();
    });
}

void PhoneSync::copy(const QString &from, const QString &to, const QList<SyncItem> &items, const QStringList &options)
{
    QStringList names;
    for (const SyncItem &item : items) {
        names.append(QStringLiteral("./") + item.path); // otherwise a leading # makes it a comment
    }
    // The list is exact, so everything in it is copied whatever rsync thinks of the times. The
    // number of bytes in the output makes rsync report a file only after it has arrived.
    runWithPhone(QStringLiteral("rsync"),
                 QStringList{QStringLiteral("--times"), QStringLiteral("--omit-dir-times"), QStringLiteral("--chmod=D755,F644"), QStringLiteral("--ignore-times"),
                             QStringLiteral("--from0"), QStringLiteral("--files-from=-"), QStringLiteral("--no-human-readable"), QStringLiteral("--8-bit-output"),
                             QStringLiteral("--info=progress2"), QStringLiteral("--out-format=file:%b %n"), QStringLiteral("--timeout=120")}
                     + options + QStringList{from + u'/', to + u'/'},
                 joined(names));
    m_copying = true;
}

void PhoneSync::runInPhone(const QString &script, int each, const QStringList &names)
{
    runWithPhone(QStringLiteral("xargs"),
                 {QStringLiteral("-0"), QStringLiteral("-n"), QString::number(each), QStringLiteral("sh"), QStringLiteral("-c"), script, m_folder}, joined(names));
}

void PhoneSync::runWithPhone(const QString &program, const QStringList &arguments, const QByteArray &input)
{
    m_output.clear();
    m_copying = false;
    m_waiting.start(m_patience.value_or(kWorking));
    Background::start(*m_worker, QStringLiteral("sh"),
                      QStringList{QStringLiteral("-c"), kOnlyInPhone, QStringLiteral("sh"), m_folder, QString::number(m_there.device), program} + arguments, plainLanguage());
    m_worker->write(input);
    m_worker->closeWriteChannel();
}

void PhoneSync::readProgress()
{
    m_output += m_worker->readAllStandardOutput();
    m_output.replace('\r', '\n');
    const qsizetype end = m_output.lastIndexOf('\n');
    if (end < 0) {
        return;
    }
    for (const QByteArray &line : m_output.first(end).split('\n')) {
        if (line.startsWith("file:")) {
            m_current = QFile::decodeName(line.sliced(line.indexOf(' ') + 1));
            continue;
        }
        // "     1238099  12%   10.00MB/s    0:00:01 (xfr#5, to-chk=169/396)", newer ones say "1238099B"
        const QList<QByteArray> parts = line.simplified().split(' ');
        if (parts.size() < 3 || !parts[1].endsWith('%')) {
            continue;
        }
        QByteArray digits = parts[0];
        digits.replace(",", "");
        digits.truncate(std::find_if_not(digits.begin(), digits.end(), [](char character) { return character >= '0' && character <= '9'; }) - digits.begin());
        m_step = digits.toLongLong();
        double factor = 1.0;
        QByteArray speed = parts[2];
        for (const auto &[unit, value] : {std::pair{"kB/s", 1024.0}, std::pair{"MB/s", 1048576.0}, std::pair{"GB/s", 1073741824.0}}) {
            if (speed.endsWith(unit)) {
                factor = value;
                speed.chop(4);
            }
        }
        m_speed = speed.toDouble() * factor;
    }
    m_output.remove(0, end + 1);
    emit progressChanged();
}

void PhoneSync::addErrors(const QByteArray &errors)
{
    for (const QString &line : QString::fromUtf8(errors).split(u'\n', Qt::SkipEmptyParts)) {
        // The phone may refuse to take over the time of a file. That does not matter: it is remembered.
        if (line.contains(u"failed to set times") || line.startsWith(u"rsync error: some files") || line.startsWith(u"xargs:") || m_errors.size() >= 20) {
            continue;
        }
        m_errors.append(line.startsWith(kChanged) ? tr("%1 has changed in the phone meanwhile, it stays as it is.").arg(line.sliced(kChanged.size())) : line.trimmed());
    }
}

QString PhoneSync::explain(const QString &error)
{
    if (isLostConnection(error)) {
        return tr("The connection to the phone was lost. Try again, only the rest will be copied.");
    }
    if (error.contains(u"No space left")) {
        return tr("There is no space left in the phone.");
    }
    if (error.contains(u"Permission denied")) {
        return tr("Permission is missing: %1").arg(error);
    }
    if (error.contains(u"Operation not permitted")) {
        return tr("Writing was refused, the phone may be out of space: %1").arg(error);
    }
    return error.isEmpty() ? tr("The phone could not be read.") : tr("Something was not copied: %1").arg(error);
}

void PhoneSync::stop()
{
    if (m_state == Connecting || m_state == Comparing) {
        ++m_attempt;
        m_waiting.stop();
        m_decision.reset();
        m_plan = {};
        setState(Idle);
        emit planChanged();
        Background::interrupt(*m_listHere);
        Background::interrupt(*m_listThere);
    } else if (m_state == Working && !m_stopped) {
        m_stopped = true;
        m_steps.clear();
        if (!m_isLanding && m_worker->state() != QProcess::NotRunning) {
            m_waiting.start(m_patience.value_or(kStopping));
            Background::interrupt(*m_worker);
        }
        emit stateChanged();
    }
}

} // namespace Puls
