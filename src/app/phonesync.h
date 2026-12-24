#pragma once

#include "core/sync.h"

#include <QObject>
#include <QProcess>
#include <QSet>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <chrono>
#include <deque>
#include <functional>
#include <memory>
#include <optional>

class QDBusMessage;
class QJSEngine;
class QQmlEngine;

namespace Puls
{

class Library;
class Settings;

struct PhoneStorage
{
    QString path; // in the mounted phone
    QString name;

    bool operator==(const PhoneStorage &) const = default;
};
// What a phone offers according to KDE Connect, which has mounted it at `point`. Its own storage goes
// first, memory cards after it. There always is at least one.
QList<PhoneStorage> storagesIn(const QVariantMap &directories, const QString &point);

// Keeps the music in the phone and in the computer alike. KDE Connect makes the phone's storage
// available as a folder and rsync copies the files. Nothing is copied before the user has seen
// what is going to happen, nothing is deleted without being asked for, and when each side has a
// version of its own, it is the user who chooses.
class PhoneSync : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool active READ isActive WRITE setActive NOTIFY activeChanged)
    Q_PROPERTY(State state READ state NOTIFY stateChanged)
    Q_PROPERTY(bool busy READ isBusy NOTIFY stateChanged)
    Q_PROPERTY(bool stopping READ isStopping NOTIFY stateChanged)
    Q_PROPERTY(QString message READ message NOTIFY stateChanged) // how the last attempt ended
    Q_PROPERTY(bool failed READ hasFailed NOTIFY stateChanged)
    Q_PROPERTY(bool folderMissing READ isFolderMissing NOTIFY stateChanged) // that is why it failed
    Q_PROPERTY(QVariantList phones READ phones NOTIFY phonesChanged) // {id, name, reachable}
    Q_PROPERTY(QString phoneId READ phoneId NOTIFY phonesChanged)
    Q_PROPERTY(QString phoneName READ phoneName NOTIFY phonesChanged)
    Q_PROPERTY(bool reachable READ isReachable NOTIFY phonesChanged)
    Q_PROPERTY(QVariantList storages READ storages NOTIFY storagesChanged) // {path, name}, known since the first connection
    Q_PROPERTY(QString usualFolder READ usualFolder NOTIFY usualFolderChanged) // unless the settings name another one
    // {kind, choice, files, bytes, keys, names}; only the first names of long lists. `choice` is what
    // happens to them unless the user decides otherwise.
    Q_PROPERTY(QVariantList groups READ groups NOTIFY planChanged)
    Q_PROPERTY(int files READ files NOTIFY planChanged) // to be copied or moved without any decision
    Q_PROPERTY(int undecided READ undecided NOTIFY planChanged) // these need one
    Q_PROPERTY(double bytes READ bytes NOTIFY planChanged)
    Q_PROPERTY(int alike READ alike NOTIFY planChanged)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QString current READ current NOTIFY progressChanged)
    Q_PROPERTY(double speed READ speed NOTIFY progressChanged) // bytes per second

public:
    enum State {
        Idle, // nothing is known yet
        Connecting,
        Comparing,
        Ready, // the plan waits for a decision
        Working,
        Checking,
    };
    Q_ENUM(State)
    enum Kind { ToPhone, ToComputer, ChangedHere, ChangedThere, MovedHere, MovedThere, Elsewhere, GoneHere, GoneThere, Different, Skipped };
    Q_ENUM(Kind)
    // The side that is right gives the other one its version of a song and its folder. What it does not
    // have, the other one loses. Only differences that need a decision can be left alone.
    enum Choice { LeaveAlone, NewerIsRight, ComputerIsRight, PhoneIsRight };
    Q_ENUM(Choice)

    PhoneSync(Database &database, Library &library, Settings &settings, QObject *parent);
    ~PhoneSync() override;
    static PhoneSync *create(QQmlEngine *, QJSEngine *);

    // Phones are looked for only while the page can be seen.
    bool isActive() const { return m_active; }
    void setActive(bool active);
    State state() const { return m_state; }
    bool isBusy() const { return m_state != Idle && m_state != Ready; }
    bool isStopping() const { return m_state == Working && m_stopped; }
    QString message() const { return m_message; }
    bool hasFailed() const { return m_failed; }
    bool isFolderMissing() const { return m_isFolderMissing; }
    QVariantList phones() const { return m_phones; }
    QString phoneId() const { return phone().value(QStringLiteral("id")).toString(); }
    QString phoneName() const { return phone().value(QStringLiteral("name")).toString(); }
    bool isReachable() const { return phone().value(QStringLiteral("reachable")).toBool(); }
    QVariantList storages() const;
    QString usualFolder() const;
    QVariantList groups() const;
    int files() const;
    int undecided() const { return static_cast<int>(m_plan.different.size() + m_plan.elsewhere.size()); }
    double bytes() const;
    int alike() const { return static_cast<int>(m_plan.same.size()); }
    double progress() const { return m_total > 0 ? std::min(1.0, static_cast<double>(m_done + m_step) / static_cast<double>(m_total)) : 0.0; }
    QString current() const { return m_current; }
    double speed() const { return m_speed; }
    const SyncPlan &plan() const { return m_plan; }

    Q_INVOKABLE void search(); // asks the phones around to answer
    Q_INVOKABLE void compare();
    Q_INVOKABLE void createFolder(); // the missing one, then compares
    // Decisions are the choices for whole kinds, by their number, and for single songs, by "kind:key".
    // Without any, nothing is lost: songs are copied, moves are followed and the rest is left alone.
    Q_INVOKABLE void start(const QVariantMap &decisions = {});
    // What decisions would lead to: the numbers of {files} that are touched at all and of those that
    // are {deletedHere}, {deletedInPhone} and {replacedInPhone} although they may be the newer ones.
    Q_INVOKABLE QVariantMap outcome(const QVariantMap &decisions) const;
    Q_INVOKABLE void stop();
    // How long a phone may say nothing before it is given up.
    void setPatience(std::chrono::milliseconds patience) { m_patience = patience; }

signals:
    void activeChanged();
    void stateChanged();
    void phonesChanged();
    void storagesChanged();
    void usualFolderChanged();
    void planChanged();
    void progressChanged();

private slots:
    void lookForPhones();

private:
    using Answer = std::function<void(const QDBusMessage &)>;
    struct Step
    {
        bool inPhone = true; // makes no sense without the connection
        std::function<void()> work;
    };
    struct Decision
    {
        QVariantMap choices;
        QString place;
    };
    // What decisions make of the plan. Files are where they will be after the moves.
    struct Work
    {
        SyncMoves moves;
        QList<SyncItem> toPhone; // new ones
        QList<SyncItem> toComputer;
        QList<SyncItem> versionsForPhone; // in the place of others
        QList<SyncItem> versionsForComputer;
        QStringList deletedInPhone;
        QStringList deletedHere;
    };
    // A file on its way from the phone.
    struct Arrival
    {
        QString file; // where it waits
        QString path; // where it belongs
        std::optional<FileState> known; // the version that it replaces
        qint64 time = 0; // which it used to have here
        qint64 phoneTime = 0; // of the version in the phone
        bool isNews = true; // not just what was here the last time
    };
    struct Outcome
    {
        QStringList errors;
        QHash<QString, FileState> placed; // files that are in their place on the computer now
    };

    QVariantMap phone() const;
    void ask(const QString &path, const QString &interface, const QString &method, const QVariantList &arguments, int timeout, const Answer &answer);
    void setState(State state, const QString &message = {}, bool failed = false, bool isFolderMissing = false);
    void fail(const QString &message, bool isFolderMissing = false);
    void failWithoutPhone(const QString &message);
    void forget();
    void begin(bool isCreating = false);
    void mount();
    void useStorage(const QString &point, const QList<PhoneStorage> &storages);
    void unmountSoon();
    void unmount();
    void hangUp(const QString &phone);
    std::unique_ptr<QProcess> makeLister();
    std::unique_ptr<QProcess> makeWorker();
    void runOutOfPatience();
    void list();
    void listed();
    void finished();
    static Choice usualChoice(Kind kind);
    Work workFor(const QVariantMap &decisions) const;
    void carryOut(const QVariantMap &decisions);
    void next();
    void inBackground(const std::function<Outcome()> &job); // on another thread, then `next`
    void letLibraryCatchUp();
    void arrived(const QHash<QString, FileState> &placed);
    void copy(const QString &from, const QString &to, const QList<SyncItem> &items, const QStringList &options = {});
    void runWithPhone(const QString &program, const QStringList &arguments, const QByteArray &input = {});
    // Gives the names, a few at a time, to a script that says something after each.
    void runInPhone(const QString &script, int each, const QStringList &names);
    void readProgress();
    void addErrors(const QByteArray &errors);
    static QString explain(const QString &error);
    QString staging() const { return stagingIn(m_folder); }
    static QString stagingIn(const QString &folder);

    Database &m_database;
    Library &m_library;
    Settings &m_settings;
    bool m_active = false;
    State m_state = Idle;
    QString m_message;
    bool m_failed = false;
    bool m_isFolderMissing = false;
    QVariantList m_phones;
    QList<PhoneStorage> m_storages;
    int m_question = 0; // answers to older questions are not listened to
    int m_attempt = 0;

    // What is being worked with, whatever the settings say in the meantime.
    QString m_phone;
    QString m_root; // the folder with music in the computer
    QString m_inside; // the one in the phone, as it is written in the settings
    QString m_storage; // of the phone, as a folder here
    QString m_folder; // with music in the phone
    QString m_place; // the phone and the pair of folders, as they are remembered
    bool m_isCreating = false; // the folder in the phone, if it is not there
    QString m_mounted; // the phone we have mounted ourselves
    QTimer m_unmountTimer;
    bool m_isOutdated = false; // the settings have changed during the work

    std::unique_ptr<QProcess> m_listHere;
    std::unique_ptr<QProcess> m_listThere;
    QTimer m_waiting; // a sleeping phone lets everybody wait for ever
    std::optional<std::chrono::milliseconds> m_patience; // instead of what is usual
    FolderListing m_here; // as it was before the work, but with the moves already done
    FolderListing m_there;
    Edits m_edits; // as they were when the folders were compared
    SyncPlan m_plan;
    std::optional<Decision> m_decision; // of the user about the plan on the screen

    std::unique_ptr<QProcess> m_worker;
    bool m_copying = false; // the worker is rsync and tells how far it is
    bool m_isLost = false; // the phone has stopped answering in the middle of the work
    std::deque<Step> m_steps;
    std::deque<Step> m_landing; // what has arrived goes to its place even when the rest is given up
    bool m_isLanding = false;
    QStringList m_errors;
    QList<SyncCopy> m_copies; // to the phone
    QHash<QString, Arrival> m_arrivals; // from it, by the place on the computer
    SyncMoves m_moves;
    QSet<QString> m_placed; // new versions that are in their place in the phone, by the name on the computer
    QByteArray m_output;
    bool m_stopped = false;
    qint64 m_total = 0;
    qint64 m_done = 0;
    qint64 m_step = 0;
    QString m_current;
    double m_speed = 0.0;
};

} // namespace Puls
