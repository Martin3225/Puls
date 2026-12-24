#include "core/database.h"
#include "core/files.h"
#include "core/library.h"
#include "core/sync.h"
#include "core/tagio.h"
#include "phonesync.h"
#include "settings.h"

#include <QDirIterator>
#include <QElapsedTimer>
#include <QProcess>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <fcntl.h>
#include <linux/fs.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace Puls;

namespace
{

constexpr qint64 kSecond = 1'000'000'000;
const QString kPlace = "test\nMusic/Hudba\n/music";

QStringList paths(const QList<SyncItem> &items)
{
    QStringList result;
    for (const SyncItem &item : items) {
        result.append(item.path);
    }
    return result;
}

// Songs in two places, the one on the computer first.
QStringList places(const QList<SyncMove> &moves)
{
    QStringList result;
    for (const SyncMove &move : moves) {
        result.append(move.here + '|' + move.there);
    }
    return result;
}

QVariantMap decide(PhoneSync::Kind kind, PhoneSync::Choice choice, const QString &song = {})
{
    return {{QString::number(kind) + (song.isEmpty() ? QString() : ':' + song), choice}};
}

QStringList skipped(const SyncPlan &plan)
{
    QStringList result;
    for (const SyncPlan::Skipped &item : plan.skipped) {
        result.append(item.path);
    }
    return result;
}

qint64 modified(const QString &file)
{
    struct stat info{};
    return ::stat(QFile::encodeName(file).constData(), &info) == 0 ? info.st_mtim.tv_sec * kSecond + info.st_mtim.tv_nsec : -1;
}

void setModified(const QString &file, qint64 time)
{
    const timespec times[2] = {{0, UTIME_OMIT}, {time / kSecond, time % kSecond}};
    QCOMPARE(::utimensat(AT_FDCWD, QFile::encodeName(file).constData(), times, 0), 0);
}

QByteArray read(const QString &file)
{
    QFile in(file);
    return in.open(QIODevice::ReadOnly) ? in.readAll() : QByteArray("missing");
}

QStringList files(const QString &folder)
{
    QStringList result;
    QDirIterator iterator(folder, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (iterator.hasNext()) {
        result.append(QDir(folder).relativeFilePath(iterator.next()));
    }
    result.sort();
    return result;
}

} // namespace

class SyncTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_folder;
    QString m_music;
    QString m_phone; // the folder with music in it
    QString m_trash;
    std::unique_ptr<Settings> m_settings;
    std::unique_ptr<Database> m_database;
    std::unique_ptr<Library> m_library;
    std::unique_ptr<PhoneSync> m_sync;
    qint64 m_clock = 1'700'000'000;
    QByteArray m_programs;

    // Every file gets a time of its own.
    void put(const QString &file, const QByteArray &content, qint64 time = 0)
    {
        QDir().mkpath(QFileInfo(file).path());
        QFile out(file);
        QVERIFY(out.open(QIODevice::WriteOnly));
        out.write(content);
        out.close();
        m_clock += 10;
        setModified(file, time ? time : m_clock * kSecond + 123'456'789);
    }
    // The same song on both sides, already synchronised.
    void share(const QStringList &names)
    {
        for (const QString &name : names) {
            put(m_music + '/' + name, "old " + name.toUtf8());
        }
        compare();
        run();
    }
    void markEdited(const QString &path, qint64 when)
    {
        m_database->run("INSERT INTO tracks (path, size, mtime, edited) VALUES (?, 1, 1, ?) ON CONFLICT (path) DO UPDATE SET edited = excluded.edited", path, when);
    }
    void wait()
    {
        QTRY_VERIFY_WITH_TIMEOUT(!m_sync->isBusy(), 15000);
    }
    void compare()
    {
        m_sync->compare();
        wait();
        QCOMPARE(m_sync->message(), QString());
        QCOMPARE(m_sync->state(), PhoneSync::Ready);
    }
    void run(const QVariantMap &decisions = {})
    {
        m_sync->start(decisions);
        wait();
        if (m_sync->files() + m_sync->undecided() > 0) {
            qInfo() << "left:" << m_sync->groups();
        }
        QCOMPARE(m_sync->message(), QString("Done, the computer and the phone have the same music."));
        QVERIFY(!m_sync->hasFailed());
        QCOMPARE(m_sync->files() + m_sync->undecided(), 0);
        QVERIFY(!QDir(m_music + "/.puls-sync").exists());
        QVERIFY(!QDir(m_phone + "/.puls-sync").exists());
    }
    void makeSong(const QString &file, const QString &title)
    {
        QDir().mkpath(QFileInfo(file).path());
        QCOMPARE(QProcess::execute("ffmpeg", {"-v", "error", "-y", "-f", "lavfi", "-i", "sine=duration=1", "-metadata", "title=" + title, file}), 0);
    }
    // A program that is found instead of the real one.
    void replaceProgram(const QString &name, const QByteArray &script)
    {
        const QString folder = m_folder->filePath("programs");
        QDir().mkpath(folder);
        QFile program(folder + '/' + name);
        QVERIFY(program.open(QIODevice::WriteOnly));
        program.write("#!/bin/sh\n" + script);
        program.close();
        QVERIFY(program.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        qputenv("PATH", folder.toUtf8() + ':' + m_programs);
    }

private slots:
    void initTestCase() { m_programs = qgetenv("PATH"); }
    void init()
    {
        m_folder = std::make_unique<QTemporaryDir>();
        m_music = m_folder->filePath("computer/Hudba");
        m_phone = m_folder->filePath("phone/Music/Hudba");
        m_trash = m_folder->filePath("data/Trash");
        QDir().mkpath(m_music);
        QDir().mkpath(m_phone);
        QDir().mkpath(m_folder->filePath("data"));
        qputenv("PULS_HOME", m_folder->filePath("home").toUtf8());
        qputenv("PULS_PHONE", m_folder->filePath("phone").toUtf8());
        qputenv("XDG_DATA_HOME", m_folder->filePath("data").toUtf8());
        m_settings = std::make_unique<Settings>(nullptr);
        m_database = std::make_unique<Database>(":memory:");
        m_library = std::make_unique<Library>(*m_database);
        QSignalSpy finished(m_library.get(), &Library::scanFinished);
        m_library->setRoot(m_music);
        QVERIFY(finished.wait(10000));
        m_sync = std::make_unique<PhoneSync>(*m_database, *m_library, *m_settings, nullptr);
        m_sync->setActive(true);
        QTRY_VERIFY(m_sync->isReachable());
    }
    void cleanup()
    {
        m_sync.reset();
        m_library.reset();
        m_database.reset();
        m_settings.reset();
        qputenv("PATH", m_programs);
    }

    // --- comparing --------------------------------------------------------------------------

    void listing()
    {
        QByteArray output;
        for (const char *line :
             {"d 57 fuse.sshfs 0 4096 1700000000.0 ", "f 57 fuse.sshfs 7 12 1700000000.1234567890 A b/ž.mp3", "f 57 fuse.sshfs 0 0 1700000000.0 empty.mp3",
              "f 57 fuse.sshfs 0 5 1700000001 x\n.m4a", "f 57 fuse.sshfs 0 9 1.5 .hidden/a.mp3", "f 57 fuse.sshfs 0 9 1.5 a/.tempa_1.m4a", "f 57 fuse.sshfs 0 0 1.5 .empty.mp3",
              "f 57 fuse.sshfs 0 9 1.5 Desktop.INI", "f 57 fuse.sshfs 0 9 1.5 a.part", "f 57 fuse.sshfs 0 9 -3601.5000000000 a/... Steel.m4a", "d 57 fuse.sshfs 0 4096 1.5 a",
              "l 57 fuse.sshfs 0 9 1.5 link.mp3", "f 57 fuse.sshfs 0 9 1.5 bad \xff.mp3", "f 57 fuse.sshfs 0 9 1.5 a/.Song 1.mp3.aB3dE9", "d 57 fuse.sshfs 0 4096 1.5 .puls-sync",
              "f 57 fuse.sshfs 0 9 1.5 .puls-sync/x.mp3", "junk"}) {
            output += QByteArray(line) + '\0';
        }
        const FolderListing listing = parseListing(output);
        QCOMPARE(listing.device, 57);
        QCOMPARE(listing.fileSystem, QString("fuse.sshfs"));
        QCOMPARE(listing.leftovers, QStringList({"a/.Song 1.mp3.aB3dE9", ".puls-sync"}));
        QStringList names;
        for (auto file = listing.files.cbegin(); file != listing.files.cend(); ++file) {
            if (file->size > 0) {
                names.append(file.key());
            }
        }
        names.sort();
        QCOMPARE(names, QStringList({"A b/ž.mp3", "a/... Steel.m4a", "x\n.m4a"}));
        QCOMPARE(listing.files.size(), 5);
        QCOMPARE(listing.files["link.mp3"].size, FileState::kNoFile);
        QCOMPARE(listing.files["A b/ž.mp3"].size, 12);
        QCOMPARE(listing.files["A b/ž.mp3"].mtime, 1'700'000'000 * kSecond + 123'456'789);
        QCOMPARE(listing.files["A b/ž.mp3"].inode, 7ULL);
        QCOMPARE(listing.files["a/... Steel.m4a"].mtime, -3601 * kSecond + 500'000'000); // that is how `find` writes times before 1970
        QCOMPARE(listing.empty, QStringList({"empty.mp3"}));
        QCOMPARE(listing.files["x\n.m4a"].mtime, 1'700'000'001 * kSecond);

        QCOMPARE(unfinishedCopyOf("a/.Song 1.mp3.aB3dE9"), QString("a/Song 1.mp3"));
        QCOMPARE(unfinishedCopyOf("Song 1.mp3.aB3dE9"), QString());
        QCOMPARE(unfinishedCopyOf(".tempa_1.m4a"), QString());
        QCOMPARE(parseListing("").device, 0);
    }

    void firstTime()
    {
        const qint64 t = 1'700'000'000 * kSecond;
        const qint64 later = t + 100 * kSecond;
        const Listing computer{{"same", {5, t + 5}}, {"retimed", {5, t}}, {"newer here", {6, later}}, {"newer there", {6, t}}, {"other size", {6, t + 1}}, {"only here", {1, t}},
                               {"Case.mp3", {5, t}}, {"edited", {6, t}}, {"edited, same size", {5, t}}, {"edited, other time", {5, t}}};
        const Listing phone{{"same", {5, t}}, {"retimed", {5, t + 9'000 * kSecond}}, {"newer here", {5, t}}, {"newer there", {5, later}}, {"other size", {5, t}}, {"only there", {2, t}},
                            {"case.mp3", {5, t}}, {"edited", {5, t}}, {"edited, same size", {5, t}}, {"edited, other time", {5, t - 100 * kSecond}}};
        const Edits edits{{"edited", t / 1'000'000 + 5}, {"edited, same size", t / 1'000'000 + 5}, {"edited, other time", t / 1'000'000 + 5}};
        const SyncPlan plan = compareFolders(computer, phone, {}, edits);
        QCOMPARE(paths(plan.toPhone), QStringList({"only here"}));
        QCOMPARE(paths(plan.toComputer), QStringList({"only there"}));
        QCOMPARE(paths(plan.changedHere), QStringList({"edited", "edited, same size"}));
        QCOMPARE(paths(plan.different), QStringList({"edited, other time", "newer here", "newer there", "other size"}));
        QCOMPARE(plan.different[0].newer, 1);
        QCOMPARE(plan.different[1].newer, 1);
        QCOMPARE(plan.different[2].newer, -1);
        QCOMPARE(plan.different[3].newer, 0);
        QCOMPARE(plan.different[3].size, 6);
        QCOMPARE(plan.different[3].otherSize, 5);
        QStringList same = plan.same.keys();
        same.sort();
        QCOMPARE(same, QStringList({"Case.mp3", "retimed", "same"}));
        QCOMPARE(plan.same["Case.mp3"], QString("case.mp3"));
        QVERIFY(plan.changedThere.isEmpty() && plan.goneHere.isEmpty() && plan.goneThere.isEmpty() && plan.movedHere.isEmpty() && plan.movedThere.isEmpty());
        QVERIFY(plan.skipped.isEmpty());
        QVERIFY(plan.wantsTheSameAs(compareFolders(computer, phone, {}, edits)));
        QVERIFY(!plan.wantsTheSameAs(compareFolders(computer, phone, {}, {})));
    }

    void sinceTheLastTime()
    {
        const qint64 t = 1'700'000'000 * kSecond;
        const qint64 later = t + 100 * kSecond;
        const auto known = [t](qint64 size, qint64 here = 0, qint64 there = 0, qint64 edited = 0) { return SyncedState{size, t + here, t + there, edited}; };
        const Manifest manifest{{"same", known(5, 1, 9'000 * kSecond)}, {"changed here", known(5)}, {"changed there", known(5)}, {"both", known(5)}, {"edited", known(5, 0, 0, 41)},
                                {"edited long ago", known(5, 0, 0, 42)}, {"edited, changed there", known(5)}, {"changed here, touched there", known(5)}, {"gone here", known(5)},
                                {"gone there", known(6)}, {"gone here, changed there", known(5)}, {"changed here, gone there", known(5)}, {"old/moved.mp3", known(7, 11, 0)},
                                {"renamed.mp3", known(8, 12, 0)}, {"old/moved and edited.mp3", known(8, 13, 0)}, {"old/moved, other size.mp3", known(8, 14, 0)},
                                {"phone/a.mp3", known(9, 0, 13 * kSecond)}, {"script", known(5)}, {"nowhere", known(5)}, {"twice/a", known(3, 77, 0)}};
        const Listing computer{{"same", {5, t + 1}}, {"changed here", {5, later}}, {"changed there", {5, t}}, {"both", {6, t + 50 * kSecond}}, {"edited", {5, t}}, {"edited long ago", {5, t}},
                               {"edited, changed there", {5, t}}, {"changed here, touched there", {6, t}}, {"gone there", {6, t}}, {"changed here, gone there", {7, t}}, {"new/moved.mp3", {7, t + 11}},
                               {"another name.mp3", {8, t + 12}}, {"new/moved and edited.mp3", {8, t + 13}}, {"new/moved, other size.mp3", {9, t + 14}}, {"Phone/a.mp3", {9, t}},
                               {"script", {8, later}}, {"twice/b", {3, t + 77}}, {"twice/c", {3, t + 77}}};
        const Listing phone{{"same", {5, t + 9'000 * kSecond}}, {"changed here", {5, t}}, {"changed there", {7, later}}, {"both", {7, later}}, {"edited", {5, t}}, {"edited long ago", {5, t}},
                            {"edited, changed there", {6, later}}, {"changed here, touched there", {5, later}}, {"gone here", {5, t}}, {"gone here, changed there", {6, later}},
                            {"old/moved.mp3", {7, t}}, {"renamed.mp3", {8, t}}, {"old/moved and edited.mp3", {8, t}}, {"old/moved, other size.mp3", {8, t}}, {"phone/b.mp3", {9, t + 13 * kSecond}},
                            {"script", {8, later}}, {"twice/a", {3, t}}};
        const Edits edits{{"edited", 42}, {"edited long ago", 42}, {"edited, changed there", 42}, {"new/moved and edited.mp3", 42}};
        const SyncPlan plan = compareFolders(computer, phone, manifest, edits);
        QCOMPARE(paths(plan.toPhone), QStringList({"changed here, gone there", "twice/b", "twice/c"}));
        QCOMPARE(paths(plan.toComputer), QStringList({"gone here, changed there"}));
        QCOMPARE(paths(plan.changedHere), QStringList({"changed here", "edited", "new/moved and edited.mp3", "new/moved, other size.mp3"}));
        QCOMPARE(paths(plan.changedThere), QStringList({"changed there"}));
        QCOMPARE(paths(plan.different), QStringList({"both", "changed here, touched there", "edited, changed there"}));
        QCOMPARE(places(plan.movedHere), QStringList({"another name.mp3|renamed.mp3", "new/moved and edited.mp3|old/moved and edited.mp3", "new/moved, other size.mp3|old/moved, other size.mp3",
                                                      "new/moved.mp3|old/moved.mp3"}));
        QCOMPARE(places(plan.movedThere), QStringList({"Phone/a.mp3|phone/b.mp3"}));
        QCOMPARE(plan.movedThere[0].hereAsThere, QString("Phone/b.mp3"));
        QCOMPARE(paths(plan.goneHere), QStringList({"gone here", "twice/a"})); // two candidates are no certainty
        QCOMPARE(paths(plan.goneThere), QStringList({"gone there"}));
        QVERIFY(plan.same.contains("script")); // somebody else has already synchronised it
        QVERIFY(plan.same.contains("edited long ago"));

        for (auto state = manifest.cbegin(); state != manifest.cend(); ++state) {
            m_database->run("INSERT INTO synced (place, name, size, mtime, phone_mtime, edited) VALUES (?, ?, ?, ?, ?, ?)", kPlace, state.key(), state->size, state->mtime, state->phoneMtime,
                            state->edited);
        }
        storeManifest(*m_database, kPlace, plan, computer, phone, edits);
        const Manifest stored = loadManifest(*m_database, kPlace);
        QCOMPARE(stored.size(), manifest.size() - 1); // what differs waits for its decision, what is nowhere is forgotten
        QVERIFY(!stored.contains("nowhere"));
        QCOMPARE(stored["script"].size, 8);
        QCOMPARE(stored["both"], manifest["both"]);
        QCOMPARE(stored["edited"].edited, 41);
        QCOMPARE(loadManifest(*m_database, "another phone").size(), 0);
        QVERIFY(plan.wantsTheSameAs(compareFolders(computer, phone, stored, edits)));
    }

    // The phone does not tell upper case from lower case and systems write accents in two ways.
    void names()
    {
        const qint64 t = 1'700'000'000 * kSecond;
        const QString composed = QString::fromUtf8("P\xc5\x99\xc3\xad.mp3");
        const QString decomposed = composed.normalized(QString::NormalizationForm_D);
        QVERIFY(composed != decomposed);
        const Listing computer{{"Rock/" + composed, {5, t}}, {"Rock/Sub/a.mp3", {5, t}}, {"Twice.mp3", {5, t}}, {"twice.mp3", {5, t}}, {"link.mp3", {FileState::kNoFile, t}}, {"One", {5, t}},
                               {"Two/x.mp3", {5, t}}, {"Two/y/z.mp3", {5, t}}, {"clash", {5, t}}, {"Clash/a.mp3", {5, t}}};
        const Listing phone{{"rock/" + decomposed, {5, t}}, {"rock/new.mp3", {6, t}}, {"ROCK/SUB/new.mp3", {6, t}}, {"twice.mp3", {7, t}}, {"Link.mp3", {5, t}}, {"one/b.mp3", {5, t}},
                            {"two", {5, t}}, {"\xEF\xBF\xBD.mp3", {FileState::kUnreadableName, t}}};
        const SyncPlan plan = compareFolders(computer, phone, {}, {});
        QCOMPARE(plan.same.value("Rock/" + composed), "rock/" + decomposed);
        QCOMPARE(plan.toComputer.size(), 2);
        QCOMPARE(plan.toComputer[0].to, QString("Rock/Sub/new.mp3"));
        QCOMPARE(plan.toComputer[1].to, QString("Rock/new.mp3"));
        QCOMPARE(paths(plan.toPhone), QStringList({"Rock/Sub/a.mp3"}));
        QCOMPARE(skipped(plan), QStringList({"One", "Twice.mp3", "clash", "link.mp3", "twice.mp3", "two", "\xEF\xBF\xBD.mp3"}));
        QVERIFY(plan.different.isEmpty() && plan.changedHere.isEmpty() && plan.changedThere.isEmpty());

        const auto same = [](const char16_t *one, const char16_t *other) { return Files::nameKey(QString::fromUtf16(one)) == Files::nameKey(QString::fromUtf16(other)); };
        QVERIFY(same(u"Straße.mp3", u"STRASSE.mp3"));
        QVERIFY(same(u"\u2764\ufe0f.mp3", u"\u2764.mp3")); // a heart that asks to be drawn in colour
        QVERIFY(same(u"Su\u00adper.mp3", u"super.mp3"));
        QVERIFY(same(u"\ufb01n.mp3", u"FIN.mp3"));
        QVERIFY(same(u"\u0390.mp3", u"\u0399\u0308\u0301.mp3"));
        QVERIFY(!same(u"a.mp3", u"b.mp3"));
        QVERIFY(!same(u"ž.mp3", u"z.mp3"));
        QVERIFY(!same(u"\U0001f600.mp3", u"\U0001f601.mp3"));
    }

    // The phone compares names in its kernel, and this kernel can do the same in a folder in memory.
    // Every character there is has to be told from the others exactly as it is there.
    void namesAsTheKernelSeesThem()
    {
        const QByteArray disk = QFile::encodeName(m_folder->filePath("disk"));
        QCOMPARE(::mkdir(disk.constData(), 0700), 0);
        if (::mount("none", disk.constData(), "tmpfs", 0, "casefold") != 0) {
            QSKIP("only with the right to mount: unshare -Urm build/tst_sync namesAsTheKernelSeesThem");
        }
        const auto unmount = qScopeGuard([&disk] { ::umount(disk.constData()); });
        const QByteArray names = disk + "/names";
        QCOMPARE(::mkdir(names.constData(), 0700), 0);
        const int folder = ::open(names.constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        const auto close = qScopeGuard([folder] { ::close(folder); });
        int flags = 0;
        QCOMPARE(::ioctl(folder, FS_IOC_GETFLAGS, &flags), 0);
        flags |= FS_CASEFOLD_FL;
        QCOMPARE(::ioctl(folder, FS_IOC_SETFLAGS, &flags), 0);

        // The number of the file with that name, which may have been there under another spelling.
        const auto fileOf = [folder](const QString &name) -> quint64 {
            const int file = ::openat(folder, QFile::encodeName(name).constData(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
            struct stat info{};
            const bool ok = file >= 0 && ::fstat(file, &info) == 0;
            ::close(file);
            return ok ? info.st_ino : 0;
        };
        QHash<quint64, QString> byFile;
        QHash<QString, QString> byKey;
        QStringList wrong;
        int checked = 0;
        const auto check = [&](const QString &name) {
            const quint64 file = fileOf(name);
            const QString key = Files::nameKey(name);
            const QString there = byFile.contains(file) ? byFile[file] : *byFile.insert(file, name);
            const QString here = byKey.contains(key) ? byKey[key] : *byKey.insert(key, name);
            ++checked;
            if (file == 0 || there != here) {
                wrong.append(QString("%1 (%2): %3 / %4").arg(name, QString::fromLatin1(name.toUtf8().toHex(' ')), there, here));
            }
        };
        for (char32_t code = 1; code <= 0x10FFFF; ++code) {
            const bool isUsual = code != U'/' && QChar::category(code) != QChar::Other_NotAssigned && QChar::category(code) != QChar::Other_Surrogate
                && QChar::category(code) != QChar::Other_PrivateUse;
            if (isUsual && QChar::unicodeVersion(code) <= QChar::Unicode_12_1) { // what the kernel knows
                check("a" + QString::fromUcs4(&code, 1) + "b");
            }
        }
        for (const char16_t *name : {u"\u0061\u0301", u"\u00e1", u"\u1100\u1161\u11a8", u"\uac01", u"a\u0323\u0301", u"a\u0301\u0323", u"A\u0301\u0323", u"\u1e69", u"s\u0307\u0323",
                                     u"\u03a3\u03c2", u"\u03c3\u03c3", u"\u0130", u"i\u0307", u"i", u"I", u"\u0131", u"\u01c5", u"\u01c4", u"d\u017e", u"\u1fb3", u"\u03b1\u03b9",
                                     u"\u2764\ufe0f", u"\u2764", u"\U0001f468\u200d\U0001f3a4", u"\U0001f468\U0001f3a4", u"Stra\u00dfe", u"STRASSE", u"stra\u1e9ee", u"\ufb03", u"FFI"}) {
            check(QString::fromUtf16(name));
        }
        qInfo("%d names, %d files", checked, static_cast<int>(byFile.size()));
        QVERIFY(checked > 130'000);
        QVERIFY2(wrong.isEmpty(), qPrintable(QString("%1 wrong\n%2").arg(wrong.size()).arg(wrong.first(std::min<qsizetype>(wrong.size(), 40)).join('\n'))));
    }

    // Moved on one side and changed on the other, or both on the same one.
    void movedAndChanged()
    {
        const qint64 t = 1'700'000'000 * kSecond;
        const qint64 p = 1'600'000'000 * kSecond; // this phone gives files times of its own
        const auto known = [&](qint64 size) { return SyncedState{size, t + size * 100 * kSecond + 5, p + size * 100 * kSecond, 0}; };
        const auto mine = [&](qint64 size, qint64 written = 0) { return FileState{written ? written : size, known(size).mtime}; };
        const auto theirs = [&](qint64 size, qint64 written = 0) { return FileState{written ? written : size, known(size).phoneMtime}; };
        const Manifest manifest{{"a.mp3", known(1)}, {"c.mp3", known(2)}, {"e.mp3", known(3)}, {"f.mp3", known(4)}, {"g.mp3", known(5)}, {"i.mp3", known(6)}};
        Listing computer{{"a.mp3", mine(1)}, {"D/c.mp3", mine(2)}, {"e1.mp3", mine(3)}, {"f.mp3", mine(4)}, {"g.mp3", mine(5, 50)}, {"I/i.mp3", mine(6, 60)}, {"X/h.mp3", {70, t}}};
        Listing phone{{"B/a.mp3", theirs(1)}, {"c.mp3", {20, p}}, {"e2.mp3", {3, known(3).mtime / kSecond * kSecond}}, {"F/f.mp3", {4, t + 9'000 * kSecond}}, {"G/g.mp3", theirs(5, 51)},
                      {"i.mp3", theirs(6)}, {"Y/h.mp3", {70, p}}, {"Z/H.mp3", {71, t + kSecond}}};
        const Edits edits{{"a.mp3", 5}};
        const SyncPlan plan = compareFolders(computer, phone, manifest, edits);
        QCOMPARE(places(plan.movedThere), QStringList({"a.mp3|B/a.mp3", "f.mp3|F/f.mp3", "g.mp3|G/g.mp3"}));
        QCOMPARE(places(plan.movedHere), QStringList({"D/c.mp3|c.mp3", "I/i.mp3|i.mp3"}));
        QCOMPARE(paths(plan.changedHere), QStringList({"I/i.mp3", "a.mp3"}));
        QCOMPARE(plan.changedHere[1].to, QString("B/a.mp3"));
        QCOMPARE(paths(plan.changedThere), QStringList({"F/f.mp3", "c.mp3"}));
        QCOMPARE(plan.changedThere[1].to, QString("D/c.mp3"));
        QCOMPARE(paths(plan.different), QStringList({"g.mp3"}));
        QCOMPARE(plan.different[0].to, QString("G/g.mp3"));
        QCOMPARE(plan.different[0].otherSize, 51);
        // Nobody knows which of the two places is right, so none of these is copied. One of them has two
        // counterparts, so nobody can even be asked.
        QCOMPARE(places(plan.elsewhere), QStringList({"e1.mp3|e2.mp3"}));
        QCOMPARE(skipped(plan), QStringList({"X/h.mp3", "Y/h.mp3", "Z/H.mp3"}));
        QVERIFY(plan.toPhone.isEmpty() && plan.toComputer.isEmpty() && plan.goneHere.isEmpty() && plan.goneThere.isEmpty());

        // The whole collection is in a folder more in the phone.
        const SyncPlan nested = compareFolders({{"Rock/a.mp3", mine(1)}, {"b.mp3", mine(2)}}, {{"Hudba/Rock/a.mp3", {1, p}}, {"Hudba/b.mp3", {2, p}}}, {}, {});
        QVERIFY(nested.toPhone.isEmpty() && nested.toComputer.isEmpty());
        QCOMPARE(places(nested.elsewhere), QStringList({"Rock/a.mp3|Hudba/Rock/a.mp3", "b.mp3|Hudba/b.mp3"}));
        QVERIFY(nested.skipped.isEmpty());

        // A copy in another folder is a new file as long as its original is where it was.
        const SyncPlan copied = compareFolders({{"a.mp3", mine(1)}, {"Best/a.mp3", mine(1)}}, {{"a.mp3", theirs(1)}}, {{"a.mp3", known(1)}}, {});
        QCOMPARE(paths(copied.toPhone), QStringList({"Best/a.mp3"}));
        QVERIFY(copied.skipped.isEmpty() && copied.movedHere.isEmpty());

        // A song that was moved and edited at once is not found again, but its name is worth a hint.
        const SyncPlan edited = compareFolders({{"New/a.mp3", {9, t}}, {"cover.jpg", {5, t}}}, {{"a.mp3", theirs(1)}, {"A/cover.jpg", {6, p}}, {"B/cover.jpg", {7, p}}},
                                               {{"a.mp3", known(1)}}, {});
        QCOMPARE(paths(edited.toPhone), QStringList({"New/a.mp3", "cover.jpg"}));
        QCOMPARE(edited.toPhone[0].namesake, QString("a.mp3"));
        QCOMPARE(edited.toPhone[1].namesake, QString()); // there are more of them
        QCOMPARE(paths(edited.goneHere), QStringList({"a.mp3"}));
        QCOMPARE(edited.goneHere[0].namesake, QString("New/a.mp3"));

        BothSides sides{computer, phone};
        Edits moved = edits;
        applyMoves({.here = {{"a.mp3", "B/a.mp3"}}, .inPhone = {{"c.mp3", "D/c.mp3"}}}, sides, moved);
        QCOMPARE(sides.computer.value("B/a.mp3"), mine(1));
        QVERIFY(!sides.computer.contains("a.mp3"));
        QCOMPARE(sides.phone.value("D/c.mp3").size, 20);
        QCOMPARE(moved.value("B/a.mp3"), 5);
    }

    // --- synchronising ----------------------------------------------------------------------

    void bothWays()
    {
        put(m_music + "/Klid/here ž.mp3", "aaaa");
        put(m_music + "/#Selfie; $(x) 'q' \"d\".mp3", "bbb");
        put(m_music + "/ -v.mp3", "cc");
        put(m_music + "/.tempa_1.m4a", "x");
        put(m_music + "/desktop.ini", "x");
        put(m_phone + "/Rock/Sub/there.mp3", "dddd");
        put(m_phone + "/both.mp3", "same");
        put(m_music + "/both.mp3", "same");
        const qint64 here = modified(m_music + "/Klid/here ž.mp3");
        const qint64 there = modified(m_phone + "/Rock/Sub/there.mp3");
        const qint64 both = modified(m_music + "/both.mp3");

        compare();
        QCOMPARE(m_sync->files(), 4);
        QCOMPARE(m_sync->alike(), 1);
        QCOMPARE(files(m_phone).size(), 2); // comparing changes nothing
        QCOMPARE(m_sync->groups().size(), 2);
        QCOMPARE(m_settings->phone(), QString("test")); // no other one will be taken for it
        run();
        QCOMPARE(files(m_phone), QStringList({" -v.mp3", "#Selfie; $(x) 'q' \"d\".mp3", "Klid/here ž.mp3", "Rock/Sub/there.mp3", "both.mp3"}));
        QCOMPARE(files(m_music),
                 QStringList({" -v.mp3", "#Selfie; $(x) 'q' \"d\".mp3", ".tempa_1.m4a", "Klid/here ž.mp3", "Rock/Sub/there.mp3", "both.mp3", "desktop.ini"}));
        QCOMPARE(read(m_phone + "/Klid/here ž.mp3"), QByteArray("aaaa"));
        QCOMPARE(modified(m_phone + "/Klid/here ž.mp3"), here);
        QCOMPARE(modified(m_music + "/Klid/here ž.mp3"), here);
        QCOMPARE(modified(m_music + "/both.mp3"), both);
        QCOMPARE(modified(m_music + "/Rock/Sub/there.mp3"), there); // a new song keeps its time too
        QVERIFY(files(m_trash).isEmpty());
        compare();
        QCOMPARE(m_sync->files(), 0);
    }

    void newVersions()
    {
        share({"a.mp3", "b.mp3", "c.mp3", "Rock/'d' ž.mp3"});
        const qint64 before = modified(m_music + "/a.mp3");
        put(m_phone + "/a.mp3", "from the phone");
        put(m_music + "/b.mp3", "from the computer");
        put(m_music + "/Rock/'d' ž.mp3", "deep");
        // An edit that leaves both the time and the size as they were is known from the database.
        const qint64 c = modified(m_music + "/c.mp3");
        put(m_music + "/c.mp3", "new c.mp3", c);
        markEdited("c.mp3", 5);
        compare();
        QCOMPARE(paths(m_sync->plan().changedHere), QStringList({"Rock/'d' ž.mp3", "b.mp3", "c.mp3"}));
        QCOMPARE(paths(m_sync->plan().changedThere), QStringList({"a.mp3"}));
        QCOMPARE(m_sync->files(), 4);
        run();
        QCOMPARE(read(m_music + "/a.mp3"), QByteArray("from the phone"));
        QCOMPARE(modified(m_music + "/a.mp3"), before); // so it stays at its place in the list
        QCOMPARE(read(m_phone + "/b.mp3"), QByteArray("from the computer"));
        QCOMPARE(read(m_phone + "/c.mp3"), QByteArray("new c.mp3"));
        QCOMPARE(read(m_phone + "/Rock/'d' ž.mp3"), QByteArray("deep"));
        QCOMPARE(modified(m_music + "/c.mp3"), c);
        QCOMPARE(files(m_phone).size(), 4);
        // The version that has been replaced here can be taken back.
        QCOMPARE(files(m_trash), QStringList({"files/a.mp3", "info/a.mp3.trashinfo"}));
        QCOMPARE(read(m_trash + "/files/a.mp3"), QByteArray("old a.mp3"));
        compare();
        QCOMPARE(m_sync->files(), 0);

        markEdited("c.mp3", 6);
        compare();
        QCOMPARE(paths(m_sync->plan().changedHere), QStringList({"c.mp3"}));
    }

    void differentVersions_data()
    {
        QTest::addColumn<int>("choice");
        QTest::addColumn<QByteArray>("a"); // newer in the phone
        QTest::addColumn<QByteArray>("b"); // newer in the computer
        QTest::addColumn<QByteArray>("c"); // just as old
        QTest::newRow("leave alone") << int(PhoneSync::LeaveAlone) << QByteArray() << QByteArray() << QByteArray();
        QTest::newRow("newer") << int(PhoneSync::NewerIsRight) << QByteArray("phone a") << QByteArray("computer b") << QByteArray();
        QTest::newRow("computer") << int(PhoneSync::ComputerIsRight) << QByteArray("computer a") << QByteArray("computer b") << QByteArray("computer c");
        QTest::newRow("phone") << int(PhoneSync::PhoneIsRight) << QByteArray("phone a") << QByteArray("phone b") << QByteArray("phone c");
    }
    void differentVersions()
    {
        QFETCH(int, choice);
        QFETCH(QByteArray, a);
        QFETCH(QByteArray, b);
        QFETCH(QByteArray, c);
        const qint64 t = 1'700'000'000 * kSecond;
        put(m_music + "/A/a.mp3", "computer a", t);
        put(m_phone + "/A/a.mp3", "phone a", t + 100 * kSecond);
        put(m_music + "/b.mp3", "computer b", t + 100 * kSecond);
        put(m_phone + "/b.mp3", "phone b", t);
        put(m_music + "/c.mp3", "computer c", t);
        put(m_phone + "/c.mp3", "phone c", t);
        compare();
        QCOMPARE(m_sync->files(), 0);
        QCOMPARE(m_sync->undecided(), 3);
        QCOMPARE(m_sync->groups().constFirst().toMap()["kind"].toInt(), int(PhoneSync::Different));
        QCOMPARE(m_sync->outcome({})["files"].toInt(), 0);
        const QVariantMap outcome = m_sync->outcome(decide(PhoneSync::Different, PhoneSync::Choice(choice)));
        QCOMPARE(outcome["replacedInPhone"].toInt(), int(a.startsWith("computer")) + int(b.startsWith("computer")) + int(c.startsWith("computer")));
        m_sync->start(decide(PhoneSync::Different, PhoneSync::Choice(choice)));
        wait();
        QVERIFY(!m_sync->hasFailed());
        int left = 0;
        int trashed = 0;
        for (const auto &[name, wanted, time] : {std::tuple("A/a.mp3", a, t), std::tuple("b.mp3", b, t + 100 * kSecond), std::tuple("c.mp3", c, t)}) {
            const QString here = m_music + '/' + name;
            const QString there = m_phone + '/' + name;
            QCOMPARE(modified(here), time); // never changes
            if (wanted.isEmpty()) {
                ++left;
                QVERIFY(read(here).startsWith("computer"));
                QVERIFY(read(there).startsWith("phone"));
            } else {
                QCOMPARE(read(here), wanted);
                QCOMPARE(read(there), wanted);
                trashed += wanted.startsWith("phone") ? 1 : 0;
            }
        }
        QCOMPARE(m_sync->undecided(), left);
        QCOMPARE(m_sync->message(), left > 0 ? QString("Done. What was not decided stays as it was.") : QString("Done, the computer and the phone have the same music."));
        QCOMPARE(files(m_trash).size(), 2 * trashed);
        QCOMPARE(m_sync->alike(), 3 - left);
    }

    void nothingIsDeletedByItself()
    {
        share({"1.mp3", "2.mp3", "3.mp3"});
        QVERIFY(QFile::remove(m_music + "/1.mp3"));
        QVERIFY(QFile::remove(m_phone + "/2.mp3"));
        compare();
        QCOMPARE(paths(m_sync->plan().goneHere), QStringList({"1.mp3"}));
        QCOMPARE(paths(m_sync->plan().goneThere), QStringList({"2.mp3"}));
        run();
        QCOMPARE(files(m_music), QStringList({"1.mp3", "2.mp3", "3.mp3"}));
        QCOMPARE(files(m_phone), QStringList({"1.mp3", "2.mp3", "3.mp3"}));
    }

    void deletingOnRequest()
    {
        share({"1.mp3", "2.mp3", "3.mp3", "Rock/'4'.mp3"});
        QVERIFY(QFile::remove(m_music + "/1.mp3"));
        QVERIFY(QFile::remove(m_phone + "/2.mp3"));
        QVERIFY(QFile::remove(m_phone + "/Rock/'4'.mp3"));
        compare();
        run(decide(PhoneSync::GoneHere, PhoneSync::ComputerIsRight)); // only there
        QCOMPARE(files(m_music), QStringList({"2.mp3", "3.mp3", "Rock/'4'.mp3"}));
        QCOMPARE(files(m_phone), QStringList({"2.mp3", "3.mp3", "Rock/'4'.mp3"}));
        QVERIFY(files(m_trash).isEmpty());
        QCOMPARE(loadManifest(*m_database, "test\nMusic/Hudba\n" + m_music).size(), 3);

        QVERIFY(QFile::remove(m_phone + "/Rock/'4'.mp3"));
        compare();
        run(decide(PhoneSync::GoneThere, PhoneSync::PhoneIsRight)); // only here, and it can be taken back
        QCOMPARE(files(m_music), QStringList({"2.mp3", "3.mp3"}));
        QCOMPARE(files(m_phone), QStringList({"2.mp3", "3.mp3"}));
        QCOMPARE(files(m_trash + "/files"), QStringList({"'4'.mp3"}));
        QCOMPARE(loadManifest(*m_database, "test\nMusic/Hudba\n" + m_music).size(), 2);
    }

    // Songs that are only on one side need not be wanted on the other one.
    void deletingInsteadOfCopying()
    {
        share({"1.mp3"});
        put(m_music + "/New/a.mp3", "aaa");
        put(m_music + "/New/b.mp3", "bbbb");
        put(m_music + "/Alone/'e'.mp3", "eeeee");
        put(m_phone + "/Other/c.mp3", "cccccc");
        put(m_phone + "/Other/d.mp3", "ddddddd");
        put(m_phone + "/Lonely/'f'.mp3", "ffffffff");
        const qint64 b = modified(m_music + "/New/b.mp3");
        compare();
        QCOMPARE(paths(m_sync->plan().toPhone), QStringList({"Alone/'e'.mp3", "New/a.mp3", "New/b.mp3"}));
        QCOMPARE(paths(m_sync->plan().toComputer), QStringList({"Lonely/'f'.mp3", "Other/c.mp3", "Other/d.mp3"}));
        QCOMPARE(m_sync->outcome({}), QVariantMap({{"files", 6}, {"deletedHere", 0}, {"deletedInPhone", 0}, {"replacedInPhone", 0}}));

        // Everything but one song.
        QVariantMap decisions = decide(PhoneSync::ToPhone, PhoneSync::PhoneIsRight);
        decisions.insert(decide(PhoneSync::ToPhone, PhoneSync::ComputerIsRight, "New/b.mp3"));
        // Nothing but two songs.
        decisions.insert(decide(PhoneSync::ToComputer, PhoneSync::ComputerIsRight, "Other/c.mp3"));
        decisions.insert(decide(PhoneSync::ToComputer, PhoneSync::ComputerIsRight, "Lonely/'f'.mp3"));
        QCOMPARE(m_sync->outcome(decisions), QVariantMap({{"files", 6}, {"deletedHere", 2}, {"deletedInPhone", 2}, {"replacedInPhone", 0}}));
        run(decisions);
        const QStringList both{"1.mp3", "New/b.mp3", "Other/d.mp3"};
        QCOMPARE(files(m_music), both);
        QCOMPARE(files(m_phone), both);
        QCOMPARE(files(m_trash + "/files"), QStringList({"'e'.mp3", "a.mp3"}));
        QCOMPARE(modified(m_music + "/New/b.mp3"), b);
        QVERIFY(!QDir(m_phone + "/Lonely").exists());
        QVERIFY(QDir(m_music + "/Alone").exists()); // the song can still return from the trash
        QCOMPARE(loadManifest(*m_database, "test\nMusic/Hudba\n" + m_music).size(), 3);
        compare();
        QCOMPARE(m_sync->files(), 0);
    }

    void moves()
    {
        put(m_phone + "/A/3.mp3", "three");
        share({"A/1.mp3", "A/2.mp3", "A/4.mp3"});
        QDir().mkpath(m_music + "/B/C");
        QVERIFY(QFile::rename(m_music + "/A/1.mp3", m_music + "/B/C/1 'new'.mp3"));
        QDir().mkpath(m_phone + "/D");
        QVERIFY(QFile::rename(m_phone + "/A/3.mp3", m_phone + "/D/3.mp3"));
        const qint64 three = modified(m_music + "/A/3.mp3");
        // Edited, which does not show on the time, and then moved.
        put(m_music + "/B/4.mp3", "edited", modified(m_music + "/A/4.mp3"));
        QVERIFY(QFile::remove(m_music + "/A/4.mp3"));
        compare();
        QCOMPARE(places(m_sync->plan().movedHere), QStringList({"B/4.mp3|A/4.mp3", "B/C/1 'new'.mp3|A/1.mp3"}));
        QCOMPARE(places(m_sync->plan().movedThere), QStringList({"A/3.mp3|D/3.mp3"}));
        QCOMPARE(paths(m_sync->plan().changedHere), QStringList({"B/4.mp3"}));
        QCOMPARE(m_sync->files(), 4);
        run();
        const QStringList both{"A/2.mp3", "B/4.mp3", "B/C/1 'new'.mp3", "D/3.mp3"};
        QCOMPARE(files(m_music), both);
        QCOMPARE(files(m_phone), both);
        QCOMPARE(read(m_phone + "/B/4.mp3"), QByteArray("edited"));
        QCOMPARE(modified(m_music + "/D/3.mp3"), three);
        QVERIFY(files(m_trash).isEmpty());
        compare();
        QCOMPARE(m_sync->files(), 0);
    }

    void movesWithNewVersions()
    {
        share({"a.mp3", "c.mp3", "e.mp3"});
        const qint64 a = modified(m_music + "/a.mp3");
        const qint64 c = modified(m_music + "/c.mp3");
        QDir().mkpath(m_phone + "/B");
        QVERIFY(QFile::rename(m_phone + "/a.mp3", m_phone + "/B/a.mp3"));
        put(m_music + "/a.mp3", "new a.mp3", a);
        markEdited("a.mp3", 7);
        QDir().mkpath(m_music + "/D");
        QVERIFY(QFile::rename(m_music + "/c.mp3", m_music + "/D/c.mp3"));
        put(m_phone + "/c.mp3", "c from the phone");
        put(m_phone + "/D/c.mp3", ""); // unfinished downloads may not stand in the way
        put(m_music + "/B/a.mp3", "");
        compare();
        QCOMPARE(m_sync->files(), 4);
        run();
        const QStringList both{"B/a.mp3", "D/c.mp3", "e.mp3"};
        QCOMPARE(files(m_music), both);
        QCOMPARE(files(m_phone), both);
        QCOMPARE(read(m_phone + "/B/a.mp3"), QByteArray("new a.mp3"));
        QCOMPARE(read(m_music + "/D/c.mp3"), QByteArray("c from the phone"));
        QCOMPARE(modified(m_music + "/B/a.mp3"), a);
        QCOMPARE(modified(m_music + "/D/c.mp3"), c);
        QCOMPARE(files(m_trash + "/files"), QStringList({"a.mp3", "c.mp3"}));
        QCOMPARE(read(m_trash + "/files/a.mp3"), QByteArray());
        QCOMPARE(read(m_trash + "/files/c.mp3"), QByteArray("old c.mp3"));
        compare();
        QCOMPARE(m_sync->files(), 0);
        QCOMPARE(m_sync->alike(), 3);
    }

    // Moved and edited in the phone at once. The library has to follow both, although the size and the
    // time say that nothing but the place is new.
    void aMovedSongKeepsItsStatistics()
    {
        makeSong(m_music + "/a.mp3", "Version one");
        compare();
        run();
        QTRY_VERIFY(m_library->findByPath("a.mp3"));
        const qint64 id = m_library->findByPath("a.mp3")->id;
        m_library->addPlay(id, 1000, 3000, true);
        QVERIFY(QFile::remove(m_phone + "/a.mp3"));
        makeSong(m_phone + "/B/a.mp3", "Version two");
        setModified(m_phone + "/B/a.mp3", 1'800'000'000 * kSecond);
        compare();
        QCOMPARE(places(m_sync->plan().movedThere), QStringList({"a.mp3|B/a.mp3"}));
        QCOMPARE(paths(m_sync->plan().changedThere), QStringList({"B/a.mp3"}));
        run();
        const auto song = [this] { return m_library->findByPath("B/a.mp3"); };
        QTRY_VERIFY(song() && song()->title == "Version two");
        QCOMPARE(song()->id, id);
        QCOMPARE(song()->playCount, 1);
        QCOMPARE(m_library->count(), 1);
    }

    // Nobody knows who has moved these, so nothing happens until somebody says which side is right.
    void differentPlaces_data()
    {
        QTest::addColumn<QVariantMap>("decisions");
        QTest::addColumn<QStringList>("here");
        QTest::addColumn<QStringList>("there");
        const QStringList computer{"New/Deep/a.mp3", "New/b.mp3", "c 'new'.mp3", "stays.mp3"};
        const QStringList phone{"Old/Deep/a.mp3", "Old/b.mp3", "Old/c.mp3", "stays.mp3"};
        QTest::newRow("leave alone") << QVariantMap() << computer << phone;
        QTest::newRow("computer") << decide(PhoneSync::Elsewhere, PhoneSync::ComputerIsRight) << computer << computer;
        QTest::newRow("phone") << decide(PhoneSync::Elsewhere, PhoneSync::PhoneIsRight) << phone << phone;
        QTest::newRow("only one") << decide(PhoneSync::Elsewhere, PhoneSync::ComputerIsRight, "New/b.mp3") << computer
                                  << QStringList({"New/b.mp3", "Old/Deep/a.mp3", "Old/c.mp3", "stays.mp3"});
        QVariantMap mixed = decide(PhoneSync::Elsewhere, PhoneSync::PhoneIsRight);
        mixed.insert(decide(PhoneSync::Elsewhere, PhoneSync::ComputerIsRight, "New/b.mp3"));
        mixed.insert(decide(PhoneSync::Elsewhere, PhoneSync::LeaveAlone, "c 'new'.mp3"));
        QTest::newRow("each its own way") << mixed << QStringList({"New/b.mp3", "Old/Deep/a.mp3", "c 'new'.mp3", "stays.mp3"})
                                          << QStringList({"New/b.mp3", "Old/Deep/a.mp3", "Old/c.mp3", "stays.mp3"});
    }
    void differentPlaces()
    {
        QFETCH(QVariantMap, decisions);
        QFETCH(QStringList, here);
        QFETCH(QStringList, there);
        const auto timeOf = [](const QByteArray &song) { return (1'600'000'000 + 100 * song[0]) * kSecond + 7; };
        for (const auto &[mine, theirs] : {std::pair("New/Deep/a.mp3", "Old/Deep/a.mp3"), std::pair("New/b.mp3", "Old/b.mp3"), std::pair("c 'new'.mp3", "Old/c.mp3"),
                                           std::pair("stays.mp3", "stays.mp3")}) {
            const QByteArray song = QByteArray(theirs).split('/').constLast();
            put(m_music + '/' + mine, song, timeOf(song));
            put(m_phone + '/' + theirs, song, timeOf(song));
        }
        compare();
        QCOMPARE(m_sync->files(), 0);
        QCOMPARE(m_sync->undecided(), 3);
        QVERIFY(m_sync->plan().skipped.isEmpty());
        const QStringList songs = m_sync->groups().constFirst().toMap()["names"].toStringList();
        QCOMPARE(songs, QStringList({"a.mp3  ·  computer New/Deep, phone Old/Deep", "b.mp3  ·  computer New, phone Old", "computer c 'new'.mp3, phone Old/c.mp3"}));

        m_sync->start(decisions);
        wait();
        QVERIFY(!m_sync->hasFailed());
        QCOMPARE(files(m_music), here);
        QCOMPARE(files(m_phone), there);
        const int left = static_cast<int>(std::count_if(here.begin(), here.end(), [&there](const QString &name) { return !there.contains(name); }));
        QCOMPARE(m_sync->undecided(), left);
        QCOMPARE(m_sync->alike(), 4 - left);
        QCOMPARE(m_sync->message(), left > 0 ? QString("Done. What was not decided stays as it was.") : QString("Done, the computer and the phone have the same music."));
        QVERIFY(files(m_trash).isEmpty());
        for (const QString &name : here) {
            QCOMPARE(modified(m_music + '/' + name), timeOf(read(m_music + '/' + name)));
        }
        for (const QString &name : there) {
            QCOMPARE(modified(m_phone + '/' + name), timeOf(read(m_phone + '/' + name)));
        }
        // A folder that has lost its last song is gone, too.
        QCOMPARE(QDir(m_music + "/New").exists(), here.contains("New/b.mp3"));
        QCOMPARE(QDir(m_phone + "/Old").exists(), there.contains("Old/c.mp3"));
        QVERIFY(QDir(m_music).exists() && QDir(m_phone).exists());
        // From now on it is known that these belong together.
        if (left == 0) {
            QVERIFY(QFile::rename(m_phone + '/' + there.constLast(), m_phone + "/moved.mp3"));
            compare();
            QCOMPARE(places(m_sync->plan().movedThere), QStringList({"stays.mp3|moved.mp3"}));
        }
    }

    // Somebody has put songs into other folders and wants them back, or not.
    void movesTakenBack()
    {
        share({"A/1.mp3", "A/2.mp3", "A/3.mp3", "A/4.mp3", "A/5.mp3"});
        const qint64 one = modified(m_music + "/A/1.mp3");
        const qint64 two = modified(m_music + "/A/2.mp3");
        QDir().mkpath(m_music + "/B");
        QDir().mkpath(m_phone + "/C");
        QVERIFY(QFile::rename(m_music + "/A/1.mp3", m_music + "/B/1.mp3"));
        QVERIFY(QFile::rename(m_music + "/A/2.mp3", m_music + "/B/2.mp3"));
        QVERIFY(QFile::rename(m_phone + "/A/3.mp3", m_phone + "/C/3.mp3"));
        QVERIFY(QFile::rename(m_phone + "/A/4.mp3", m_phone + "/C/4.mp3"));
        // New versions have to find their songs wherever they end.
        put(m_phone + "/A/1.mp3", "one from the phone");
        put(m_phone + "/C/3.mp3", "three", modified(m_music + "/A/3.mp3"));
        put(m_music + "/A/4.mp3", "four from the computer", modified(m_music + "/A/4.mp3"));
        markEdited("A/4.mp3", 7);
        compare();
        QCOMPARE(places(m_sync->plan().movedHere), QStringList({"B/1.mp3|A/1.mp3", "B/2.mp3|A/2.mp3"}));
        QCOMPARE(places(m_sync->plan().movedThere), QStringList({"A/3.mp3|C/3.mp3", "A/4.mp3|C/4.mp3"}));
        QVariantMap decisions = decide(PhoneSync::MovedHere, PhoneSync::PhoneIsRight);
        decisions.insert(decide(PhoneSync::MovedThere, PhoneSync::ComputerIsRight));
        decisions.insert(decide(PhoneSync::MovedThere, PhoneSync::PhoneIsRight, "A/3.mp3"));
        run(decisions);
        const QStringList both{"A/1.mp3", "A/2.mp3", "A/4.mp3", "A/5.mp3", "C/3.mp3"};
        QCOMPARE(files(m_music), both);
        QCOMPARE(files(m_phone), both);
        for (const QString &folder : {m_music, m_phone}) {
            QCOMPARE(read(folder + "/A/1.mp3"), QByteArray("one from the phone"));
            QCOMPARE(read(folder + "/A/2.mp3"), QByteArray("old A/2.mp3"));
            QCOMPARE(read(folder + "/C/3.mp3"), QByteArray("three"));
            QCOMPARE(read(folder + "/A/4.mp3"), QByteArray("four from the computer"));
        }
        QCOMPARE(modified(m_music + "/A/1.mp3"), one);
        QCOMPARE(modified(m_music + "/A/2.mp3"), two);
        QVERIFY(!QDir(m_music + "/B").exists());
        QCOMPARE(m_sync->alike(), 5);
        compare();
        QCOMPARE(m_sync->files() + m_sync->undecided(), 0);
    }

    // The song is the same, but only its place has been decided about.
    void anotherPlaceAndAnotherVersion()
    {
        const qint64 t = 1'700'000'000 * kSecond;
        put(m_music + "/A/a.mp3", "a longer version", t);
        put(m_phone + "/B/a.mp3", "short", t);
        markEdited("A/a.mp3", 7);
        compare();
        QCOMPARE(places(m_sync->plan().elsewhere), QStringList({"A/a.mp3|B/a.mp3"}));
        QVERIFY(m_sync->plan().changedHere.isEmpty() && m_sync->plan().different.isEmpty());
        m_sync->start(decide(PhoneSync::Elsewhere, PhoneSync::ComputerIsRight));
        wait();
        QCOMPARE(m_sync->message(), QString("Done, but something is left. Please go through it below."));
        QCOMPARE(files(m_phone), QStringList({"A/a.mp3"}));
        QCOMPARE(read(m_phone + "/A/a.mp3"), QByteArray("short"));
        QCOMPARE(paths(m_sync->plan().changedHere), QStringList({"A/a.mp3"}));
        run();
        QCOMPARE(read(m_phone + "/A/a.mp3"), QByteArray("a longer version"));
    }

    // The folders of the phone are taken over by the computer. The library has to notice that these are
    // still the same songs.
    void aRearrangedSongKeepsItsStatistics()
    {
        makeSong(m_music + "/A/a.mp3", "One");
        QDir().mkpath(m_phone + "/B");
        QCOMPARE(QProcess::execute("cp", {"-p", m_music + "/A/a.mp3", m_phone + "/B/a.mp3"}), 0);
        QSignalSpy finished(m_library.get(), &Library::scanFinished);
        m_library->rescan();
        QVERIFY(finished.wait(10000));
        QTRY_VERIFY(m_library->findByPath("A/a.mp3"));
        const qint64 id = m_library->findByPath("A/a.mp3")->id;
        m_library->addPlay(id, 1000, 3000, true);
        compare();
        run(decide(PhoneSync::Elsewhere, PhoneSync::PhoneIsRight));
        QTRY_VERIFY(m_library->findByPath("B/a.mp3"));
        QCOMPARE(m_library->findByPath("B/a.mp3")->id, id);
        QCOMPARE(m_library->findByPath("B/a.mp3")->playCount, 1);
        QCOMPARE(m_library->count(), 1);
    }

    // The list of songs is sorted by time, so one that has to come back from the phone gets its own.
    void returningSongsKeepTheirTime()
    {
        share({"1.mp3", "2.mp3", "3.mp3"});
        const qint64 one = modified(m_music + "/1.mp3");
        const qint64 two = modified(m_music + "/2.mp3");
        // A phone that gives files times of its own.
        setModified(m_phone + "/1.mp3", 1'750'000'000 * kSecond);
        compare();
        run();
        QCOMPARE(modified(m_music + "/1.mp3"), one);
        QVERIFY(QFile::remove(m_music + "/1.mp3"));
        QVERIFY(QFile::remove(m_music + "/2.mp3"));
        put(m_phone + "/2.mp3", "a new version of two");
        compare();
        QCOMPARE(paths(m_sync->plan().goneHere), QStringList({"1.mp3"}));
        QCOMPARE(paths(m_sync->plan().toComputer), QStringList({"2.mp3"}));
        run();
        QCOMPARE(modified(m_music + "/1.mp3"), one);
        QCOMPARE(modified(m_music + "/2.mp3"), two);
        QCOMPARE(read(m_music + "/2.mp3"), QByteArray("a new version of two"));
    }

    // --- safety -----------------------------------------------------------------------------

    void putsFilesInTheirPlace()
    {
        const qint64 t = 1'700'000'000 * kSecond;
        const QString arrived = m_folder->filePath("arrived.mp3");
        const auto arrive = [&](const QByteArray &content) { put(arrived, content, t + 100 * kSecond); };
        const QString target = m_music + "/A/song.mp3";

        arrive("one");
        QCOMPARE(putInPlace(arrived, m_music, "A/song.mp3", {}), QString()); // a new one
        QCOMPARE(modified(target), t + 100 * kSecond);
        QVERIFY(!QFile::exists(arrived));

        setModified(target, t);
        const FileState known = *stateOf(target);
        QCOMPARE(known.size, 3);
        QCOMPARE(known.mtime, t);
        const FileState older{3, t - 1, known.inode};
        const FileState another{3, t, known.inode + 1};
        arrive("two");
        QVERIFY(!putInPlace(arrived, m_music, "A/song.mp3", {}).isEmpty()); // nobody expected it to be there
        QVERIFY(!putInPlace(arrived, m_music, "A/song.mp3", older).isEmpty());
        QVERIFY(!putInPlace(arrived, m_music, "A/song.mp3", another).isEmpty()); // its tags have just been edited
        QVERIFY(!putInPlace(arrived, m_music, "A/moved.mp3", known).isEmpty());
        QCOMPARE(files(m_music), QStringList({"A/song.mp3"}));
        QCOMPARE(read(target), QByteArray("one"));
        QCOMPARE(read(arrived), QByteArray("two"));

        // Without a way to the trash the old version stays.
        QVERIFY(QFile::setPermissions(m_music + "/A", QFile::ReadOwner | QFile::ExeOwner));
        QVERIFY(!putInPlace(arrived, m_music, "A/song.mp3", known).isEmpty());
        QVERIFY(QFile::setPermissions(m_music + "/A", QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        QCOMPARE(read(target), QByteArray("one"));
        QVERIFY(files(m_trash).isEmpty());

        arrive("two");
        QCOMPARE(putInPlace(arrived, m_music, "A/song.mp3", known), QString());
        QCOMPARE(read(target), QByteArray("two"));
        QCOMPARE(modified(target), t);
        QCOMPARE(read(m_trash + "/files/song.mp3"), QByteArray("one"));

        // The same content is no new version.
        const std::optional<FileState> before = stateOf(target);
        arrive("two");
        QCOMPARE(putInPlace(arrived, m_music, "A/song.mp3", before), QString());
        QVERIFY(stateOf(target) == before);

        // An empty file is what an unfinished download leaves behind.
        put(m_music + "/empty.mp3", "", t);
        arrive("three");
        QCOMPARE(putInPlace(arrived, m_music, "empty.mp3", {}, -t), QString());
        QCOMPARE(read(m_music + "/empty.mp3"), QByteArray("three"));
        QCOMPARE(modified(m_music + "/empty.mp3"), -t);

        // A link stays a link and what it leads to is not written through it.
        QVERIFY(QFile::link(target, m_music + "/link.mp3"));
        arrive("four");
        QVERIFY(!putInPlace(arrived, m_music, "link.mp3", before).isEmpty());
        QCOMPARE(read(target), QByteArray("two"));
        QVERIFY(QFileInfo(m_music + "/link.mp3").isSymLink());
    }

    // The list on the screen may be hours old.
    void aPlanThatIsNoLongerTrue()
    {
        share({"a.mp3", "b.mp3", "c.mp3"});
        QVERIFY(QFile::remove(m_phone + "/a.mp3"));
        compare();
        QCOMPARE(m_sync->files(), 1);
        QVERIFY(QFile::remove(m_phone + "/b.mp3"));
        m_sync->start(decide(PhoneSync::GoneThere, PhoneSync::PhoneIsRight)); // was only about a.mp3
        wait();
        QCOMPARE(m_sync->state(), PhoneSync::Ready);
        QVERIFY(m_sync->hasFailed());
        QVERIFY2(m_sync->message().startsWith("Something has changed"), qPrintable(m_sync->message()));
        QCOMPARE(files(m_music), QStringList({"a.mp3", "b.mp3", "c.mp3"}));
        QCOMPARE(m_sync->files(), 2);

        // A folder that cannot be written to is no success.
        QVERIFY(QFile::setPermissions(m_music, QFile::ReadOwner | QFile::ExeOwner));
        m_sync->start(decide(PhoneSync::GoneThere, PhoneSync::PhoneIsRight));
        wait();
        QVERIFY(QFile::setPermissions(m_music, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        QVERIFY(m_sync->hasFailed());
        QVERIFY2(m_sync->message().contains("to the trash"), qPrintable(m_sync->message()));
        QCOMPARE(m_sync->files(), 2);
        QVERIFY(files(m_trash).isEmpty());

        compare();
        run(decide(PhoneSync::GoneThere, PhoneSync::PhoneIsRight));
        QCOMPARE(files(m_music), QStringList({"c.mp3"}));
        QCOMPARE(files(m_trash + "/files"), QStringList({"a.mp3", "b.mp3"}));
    }

    void storagesOfThePhone()
    {
        const PhoneStorage own{"/storage/emulated/0", "Internal shared storage"};
        const PhoneStorage card{"/storage/1A2B-3C4D", "SD card"};
        QCOMPARE(storagesIn({{"/run/phone" + own.path, own.name}, {"/run/phone" + card.path, card.name}}, "/run/phone"), QList({own, card}));
        QCOMPARE(storagesIn({{"/run/phone" + card.path + '/', card.name}}, "/run/phone"), QList({card}));
        // What the computer makes up when the phone does not say it, and what it answers without a phone.
        const QList<PhoneStorage> usual{{own.path, {}}};
        QCOMPARE(storagesIn({{"/run/phone", "All files"}, {"/run/phone/DCIM/Camera", "Camera pictures"}}, "/run/phone"), usual);
        QCOMPARE(storagesIn({{"/run/phone/", "All files"}}, "/run/phone"), usual);
        QCOMPARE(storagesIn({{"/elsewhere/storage", "x"}}, "/run/phone"), usual);
        QCOMPARE(storagesIn({}, "/run/phone"), usual);
    }

    void memoryCard()
    {
        share({"a.mp3"});
        QCOMPARE(m_sync->storages().size(), 1);
        const QString card = m_folder->filePath("card");
        QDir().mkpath(card + "/Music/Hudba");
        qputenv("PULS_PHONE_CARD", card.toUtf8());
        const auto forgetTheCard = qScopeGuard([] { qunsetenv("PULS_PHONE_CARD"); });
        compare();
        QCOMPARE(m_sync->files(), 0); // nobody has asked for the card
        QCOMPARE(m_sync->storages().size(), 2);
        m_settings->setPhoneStorage(m_sync->storages().at(1).toMap().value("path").toString());
        QCOMPARE(m_sync->state(), PhoneSync::Idle);
        compare();
        QCOMPARE(paths(m_sync->plan().toPhone), QStringList({"a.mp3"})); // it is not taken for deleted
        run();
        QCOMPARE(files(card + "/Music/Hudba"), QStringList({"a.mp3"}));

        // When the card is out, nothing goes to the phone instead.
        put(m_music + "/b.mp3", "b");
        qunsetenv("PULS_PHONE_CARD");
        m_sync->compare();
        wait();
        QVERIFY(m_sync->hasFailed() && !m_sync->isFolderMissing());
        QCOMPARE(m_sync->storages().size(), 2); // and it can still be seen what is chosen
        QCOMPARE(files(m_phone), QStringList({"a.mp3"}));

        m_settings->setPhone("another"); // which has no such card
        QCOMPARE(m_settings->phoneStorage(), QString());
        m_settings->setPhone("test");
        compare();
        QCOMPARE(paths(m_sync->plan().toPhone), QStringList({"b.mp3"})); // the phone itself is remembered
        QVERIFY(m_sync->plan().goneThere.isEmpty());
    }

    void missingFolder()
    {
        QCOMPARE(m_sync->usualFolder(), QString("Music/Hudba")); // after the one in the computer
        QVERIFY(QDir(m_phone).removeRecursively());
        put(m_music + "/a.mp3", "a");
        m_sync->createFolder(); // only when it is known to be missing
        QCOMPARE(m_sync->state(), PhoneSync::Idle);
        m_sync->compare();
        wait();
        QVERIFY(m_sync->hasFailed() && m_sync->isFolderMissing());
        QVERIFY(!QDir(m_phone).exists()); // and nobody has asked for it yet
        m_sync->createFolder();
        wait();
        QVERIFY(!m_sync->hasFailed() && !m_sync->isFolderMissing());
        QCOMPARE(paths(m_sync->plan().toPhone), QStringList({"a.mp3"}));
        run();
        QCOMPARE(files(m_phone), QStringList({"a.mp3"}));

        const QString plain = m_folder->filePath("computer/music");
        QDir().mkpath(plain);
        m_library->setRoot(plain);
        QCOMPARE(m_sync->usualFolder(), QString("Music"));
    }

    void anotherPlaceStartsFromTheBeginning()
    {
        share({"a.mp3", "b.mp3"});
        QDir().mkpath(m_folder->filePath("phone/Music/Other"));
        compare();
        m_settings->setPhoneFolder("Music/Other");
        QCOMPARE(m_sync->state(), PhoneSync::Idle); // what was on the screen belongs to the other folder
        compare();
        QCOMPARE(paths(m_sync->plan().toPhone), QStringList({"a.mp3", "b.mp3"})); // nothing looks deleted
        QVERIFY(m_sync->plan().goneThere.isEmpty());
        m_settings->setPhoneFolder("Music/Hudba");
        QVERIFY(QFile::remove(m_phone + "/a.mp3"));
        compare();
        QCOMPARE(paths(m_sync->plan().goneThere), QStringList({"a.mp3"})); // and nothing is forgotten
    }

    // The phone goes away in the middle and an ordinary folder of this computer stays in its place.
    void aPhoneThatGoesAway()
    {
        QTemporaryDir other("/dev/shm/puls-test-XXXXXX");
        struct stat one{};
        struct stat two{};
        if (!other.isValid() || ::stat(other.path().toUtf8().constData(), &one) != 0 || ::stat(m_music.toUtf8().constData(), &two) != 0 || one.st_dev == two.st_dev) {
            QSKIP("needs two file systems");
        }
        share({"a.mp3", "b.mp3", "c.mp3"});
        // The phone is a folder on another file system and what stays after it is a folder here.
        QVERIFY(QProcess::execute("cp", {"-a", m_folder->filePath("phone") + "/.", other.path()}) == 0);
        const QString link = m_folder->filePath("mounted");
        const QString empty = m_folder->filePath("empty");
        QDir().mkpath(empty + "/Music/Hudba");
        QVERIFY(QFile::link(other.path(), link));
        qputenv("PULS_PHONE", link.toUtf8());
        m_sync->search();
        put(m_music + "/a.mp3", "new version");
        put(m_music + "/new.mp3", "new song");
        QVERIFY(QFile::remove(m_music + "/b.mp3"));
        compare();
        QCOMPARE(m_sync->files(), 3);
        replaceProgram("rsync", "ln -sfn '" + empty.toUtf8() + "' '" + link.toUtf8() + "'\nexit 12\n");
        m_sync->start(decide(PhoneSync::GoneHere, PhoneSync::ComputerIsRight));
        wait();
        QVERIFY(m_sync->hasFailed());
        QVERIFY2(m_sync->message().startsWith("The connection to the phone was lost"), qPrintable(m_sync->message()));
        QCOMPARE(files(empty), QStringList()); // nothing has been written where the phone used to be
        QCOMPARE(files(other.path() + "/Music/Hudba"), QStringList({"a.mp3", "b.mp3", "c.mp3"}));
        QCOMPARE(files(m_music), QStringList({"a.mp3", "c.mp3", "new.mp3"}));

        // It comes back and everything is still to be done.
        qputenv("PATH", m_programs);
        QCOMPARE(QProcess::execute("ln", {"-sfn", other.path(), link}), 0);
        compare();
        QCOMPARE(m_sync->files(), 3);
        QCOMPARE(paths(m_sync->plan().goneHere), QStringList({"b.mp3"}));
        QCOMPARE(paths(m_sync->plan().changedHere), QStringList({"a.mp3"}));
        QCOMPARE(paths(m_sync->plan().toPhone), QStringList({"new.mp3"}));
    }

    void anEditDuringTheWork()
    {
        share({"a.mp3"});
        put(m_music + "/a.mp3", "first edit", modified(m_music + "/a.mp3"));
        markEdited("a.mp3", 100);
        compare();
        connect(m_sync.get(), &PhoneSync::stateChanged, this, [this] {
            if (m_sync->state() == PhoneSync::Working) {
                markEdited("a.mp3", 200); // it is not known whether this one has gone with it
            }
        });
        m_sync->start();
        wait();
        QCOMPARE(m_sync->message(), QString("Done, but something is left. Please go through it below."));
        QCOMPARE(paths(m_sync->plan().changedHere), QStringList({"a.mp3"}));
        QCOMPARE(m_sync->undecided(), 0);
        m_sync->disconnect(this);
        run();
        QCOMPARE(read(m_phone + "/a.mp3"), QByteArray("first edit"));
    }

    // While the version from the phone is on its way, the user edits the tags here. That leaves the
    // size and the time as they were.
    void anEditThatWouldBeOverwritten()
    {
        share({"a.mp3"});
        const qint64 time = modified(m_music + "/a.mp3");
        put(m_phone + "/a.mp3", "from the phone");
        compare();
        connect(m_sync.get(), &PhoneSync::stateChanged, this, [&] {
            if (m_sync->state() == PhoneSync::Working) {
                put(m_music + "/.copy", "new a.mp3", time);
                QCOMPARE(::rename(QFile::encodeName(m_music + "/.copy").constData(), QFile::encodeName(m_music + "/a.mp3").constData()), 0);
                markEdited("a.mp3", 300);
            }
        });
        m_sync->start();
        wait();
        m_sync->disconnect(this);
        QVERIFY(m_sync->hasFailed());
        QVERIFY2(m_sync->message().contains("has changed in the computer"), qPrintable(m_sync->message()));
        QCOMPARE(read(m_music + "/a.mp3"), QByteArray("new a.mp3"));
        QVERIFY(files(m_trash).isEmpty());
        QCOMPARE(m_sync->undecided(), 1); // and now somebody has to choose
    }

    void aSongMovedDuringTheWork()
    {
        share({"a.mp3", "b.mp3"});
        const qint64 time = modified(m_music + "/a.mp3");
        put(m_phone + "/a.mp3", "from the phone");
        compare();
        connect(m_sync.get(), &PhoneSync::stateChanged, this, [&] {
            if (m_sync->state() == PhoneSync::Working) {
                QDir().mkpath(m_music + "/Elsewhere");
                QVERIFY(QFile::rename(m_music + "/a.mp3", m_music + "/Elsewhere/a.mp3"));
            }
        });
        m_sync->start();
        wait();
        m_sync->disconnect(this);
        QVERIFY(m_sync->hasFailed());
        QCOMPARE(files(m_music), QStringList({"Elsewhere/a.mp3", "b.mp3"}));
        run();
        QCOMPARE(files(m_music), QStringList({"Elsewhere/a.mp3", "b.mp3"}));
        QCOMPARE(files(m_phone), QStringList({"Elsewhere/a.mp3", "b.mp3"}));
        QCOMPARE(read(m_music + "/Elsewhere/a.mp3"), QByteArray("from the phone"));
        QCOMPARE(modified(m_music + "/Elsewhere/a.mp3"), time);
    }

    // Another program in the phone works with the same files.
    void changesInThePhoneDuringTheWork()
    {
        share({"a.mp3", "b.mp3", "c.mp3", "d.mp3"});
        put(m_music + "/a.mp3", "new version");
        put(m_music + "/new.mp3", "new song");
        put(m_music + "/empty.mp3", "in the way of nobody");
        put(m_phone + "/empty.mp3", "");
        QVERIFY(QFile::remove(m_music + "/b.mp3"));
        QVERIFY(QFile::remove(m_music + "/c.mp3"));
        compare();
        QCOMPARE(m_sync->files(), 5);
        connect(m_sync.get(), &PhoneSync::stateChanged, this, [&] {
            if (m_sync->state() == PhoneSync::Working) {
                put(m_phone + "/a.mp3", "theirs, a");
                put(m_phone + "/new.mp3", "theirs, new");
                put(m_phone + "/b.mp3", "theirs, b");
            }
        });
        m_sync->start(decide(PhoneSync::GoneHere, PhoneSync::ComputerIsRight));
        wait();
        m_sync->disconnect(this);
        QVERIFY(m_sync->hasFailed());
        QVERIFY2(m_sync->message().contains("has changed in the phone"), qPrintable(m_sync->message()));
        QCOMPARE(read(m_phone + "/a.mp3"), QByteArray("theirs, a"));
        QCOMPARE(read(m_phone + "/new.mp3"), QByteArray("theirs, new"));
        QCOMPARE(read(m_phone + "/b.mp3"), QByteArray("theirs, b"));
        QCOMPARE(read(m_phone + "/empty.mp3"), QByteArray("in the way of nobody"));
        QCOMPARE(files(m_phone), QStringList({"a.mp3", "b.mp3", "d.mp3", "empty.mp3", "new.mp3"})); // c.mp3 was to be deleted
        QCOMPARE(paths(m_sync->plan().different), QStringList({"a.mp3", "new.mp3"}));
        QCOMPARE(paths(m_sync->plan().toComputer), QStringList({"b.mp3"}));
    }

    void settingsChangeDuringTheWork()
    {
        share({"a.mp3"});
        put(m_music + "/b.mp3", "b");
        m_sync->compare();
        QVERIFY(m_sync->isBusy());
        m_settings->setPhoneFolder("Music/Other");
        QCOMPARE(m_sync->state(), PhoneSync::Idle);
        m_settings->setPhoneFolder("Music/Hudba");
        compare();
        connect(m_sync.get(), &PhoneSync::stateChanged, this, [&] {
            if (m_sync->state() == PhoneSync::Working) {
                m_settings->setPhoneFolder("Music/Other");
            }
        });
        m_sync->start();
        wait();
        m_sync->disconnect(this);
        QCOMPARE(m_sync->state(), PhoneSync::Idle); // the result belongs to a folder that nobody wants to see now
        QVERIFY(!m_sync->hasFailed());
        QCOMPARE(m_sync->files(), 0);
        QCOMPARE(files(m_phone), QStringList({"a.mp3", "b.mp3"}));
        QVERIFY(!QDir(m_folder->filePath("phone/Music/Other")).exists());
    }

    void aPhoneThatStopsAnswering()
    {
        share({"a.mp3", "b.mp3"});
        put(m_music + "/a.mp3", "from the computer");
        put(m_phone + "/b.mp3", "from the phone");
        compare();
        m_sync->setPatience(std::chrono::seconds(1));
        // Everything else works, only putting a.mp3 in its place takes for ever and cannot be stopped.
        replaceProgram("mv", "trap '' TERM\nsleep 60 &\nwait\nsleep 60\n");
        QElapsedTimer timer;
        timer.start();
        m_sync->start();
        wait();
        QVERIFY(timer.elapsed() < 8000);
        QCOMPARE(m_sync->state(), PhoneSync::Idle);
        QVERIFY(m_sync->hasFailed());
        QVERIFY2(m_sync->message().startsWith("The phone stopped responding"), qPrintable(m_sync->message()));
        QCOMPARE(read(m_phone + "/a.mp3"), QByteArray("old a.mp3"));

        // The same when it happens in the middle of copying and the user has lost patience first.
        replaceProgram("mv", "exec /usr/bin/mv \"$@\"\n");
        replaceProgram("rsync", "trap '' TERM\nsleep 60 &\nwait\nsleep 60\n");
        compare();
        m_sync->setPatience(std::chrono::seconds(2));
        timer.start();
        m_sync->start();
        QTRY_COMPARE(m_sync->state(), PhoneSync::Working);
        QTest::qWait(300);
        m_sync->stop();
        QVERIFY(m_sync->isStopping());
        wait();
        QVERIFY(timer.elapsed() < 8000);
        QCOMPARE(m_sync->state(), PhoneSync::Idle);

        // Or it does not even show what it has.
        replaceProgram("find", "sleep 60\n");
        m_sync->setPatience(std::chrono::seconds(1));
        m_sync->compare();
        wait();
        QVERIFY2(m_sync->message().startsWith("The phone does not respond"), qPrintable(m_sync->message()));
        QCOMPARE(m_sync->state(), PhoneSync::Idle);

        qputenv("PATH", m_programs);
        compare();
        QCOMPARE(m_sync->files(), 2);
        run();
        QCOMPARE(read(m_phone + "/a.mp3"), QByteArray("from the computer"));
        QCOMPARE(read(m_music + "/b.mp3"), QByteArray("from the phone"));
    }

    // What has arrived is known, even if the phone is gone before anybody could look at both sides.
    void aPhoneThatLeavesTooEarly()
    {
        share({"a.mp3", "b.mp3"});
        put(m_phone + "/a.mp3", "from the phone, longer");
        compare();
        QCOMPARE(paths(m_sync->plan().changedThere), QStringList({"a.mp3"}));
        connect(m_sync.get(), &PhoneSync::stateChanged, this, [&] {
            if (m_sync->state() == PhoneSync::Checking) {
                QVERIFY(QFile::rename(m_folder->filePath("phone"), m_folder->filePath("away")));
            }
        });
        m_sync->start();
        wait();
        m_sync->disconnect(this);
        QVERIFY(m_sync->hasFailed());
        QVERIFY2(m_sync->message().startsWith("The connection to the phone was lost"), qPrintable(m_sync->message())); // and not that a folder is missing
        QCOMPARE(read(m_music + "/a.mp3"), QByteArray("from the phone, longer"));
        QVERIFY(QFile::rename(m_folder->filePath("away"), m_folder->filePath("phone")));
        compare();
        QCOMPARE(m_sync->files() + m_sync->undecided(), 0);
    }

    // Not every phone lets a file be replaced in one step.
    void aPhoneThatRefusesToReplace()
    {
        share({"a.mp3", "Rock/b ž.mp3"});
        put(m_music + "/a.mp3", "new");
        put(m_music + "/Rock/b ž.mp3", "new");
        compare();
        replaceProgram("mv", "for last; do :; done\nif [ -e \"$last\" ]; then echo 'mv: Operation not permitted' >&2; exit 1; fi\nexec /usr/bin/mv \"$@\"\n");
        run();
        QCOMPARE(read(m_phone + "/a.mp3"), QByteArray("new"));
        QCOMPARE(read(m_phone + "/Rock/b ž.mp3"), QByteArray("new"));
    }

    void leftoversAreCleanedUp()
    {
        put(m_music + "/a.mp3", "a");
        put(m_phone + "/.a.mp3.Ab12Cd", "half of a");
        put(m_phone + "/.other.mp3.Ab12Cd", "not mine");
        put(m_phone + "/.puls-sync/b.mp3", "half");
        put(m_music + "/.puls-sync/c.mp3", "half");
        compare();
        QCOMPARE(m_sync->files(), 1);
        run();
        QCOMPARE(files(m_phone), QStringList({".other.mp3.Ab12Cd", "a.mp3"}));
        QCOMPARE(files(m_music), QStringList({"a.mp3"}));
    }

    // Neither the time nor the size says that there is something for the other phone, too.
    void aSecondPhone()
    {
        makeSong(m_music + "/a.mp3", "Version one");
        compare();
        run();
        QTRY_VERIFY(m_library->findByPath("a.mp3"));
        QDir().mkpath(m_folder->filePath("phone/Music/Second"));
        m_settings->setPhoneFolder("Music/Second");
        compare();
        run();

        m_settings->setPhoneFolder("Music/Hudba");
        const qint64 time = modified(m_music + "/a.mp3");
        makeSong(m_phone + "/a.mp3", "Version two");
        setModified(m_phone + "/a.mp3", 1'800'000'000 * kSecond);
        QCOMPARE(QFileInfo(m_phone + "/a.mp3").size(), QFileInfo(m_music + "/a.mp3").size());
        compare();
        run();
        QCOMPARE(modified(m_music + "/a.mp3"), time);
        compare();
        QCOMPARE(m_sync->files(), 0); // the first one knows it already

        m_settings->setPhoneFolder("Music/Second");
        compare();
        QCOMPARE(paths(m_sync->plan().changedHere), QStringList({"a.mp3"}));
        run();
        QCOMPARE(read(m_folder->filePath("phone/Music/Second/a.mp3")), read(m_phone + "/a.mp3"));
    }

    // The list would go on showing the old tags, because neither the time nor the size has changed.
    void aReplacedSongIsReadAgain()
    {
        const auto song = [this](const QString &file, const QString &title) { makeSong(file, title); };
        song(m_music + "/a.mp3", "Version one");
        compare();
        run();
        QTRY_VERIFY(m_library->findByPath("a.mp3"));
        QCOMPARE(m_library->findByPath("a.mp3")->title, QString("Version one"));
        song(m_phone + "/a.mp3", "Version two");
        setModified(m_phone + "/a.mp3", 1'800'000'000 * kSecond);
        QCOMPARE(QFileInfo(m_phone + "/a.mp3").size(), QFileInfo(m_music + "/a.mp3").size());
        compare();
        QCOMPARE(paths(m_sync->plan().changedThere), QStringList({"a.mp3"}));
        run();
        QTRY_COMPARE(m_library->findByPath("a.mp3")->title, QString("Version two"));
    }

    void problems()
    {
        m_settings->setPhoneFolder("Music/Elsewhere");
        m_sync->compare();
        wait();
        QVERIFY(m_sync->hasFailed());
        QVERIFY2(m_sync->message().contains("Music/Elsewhere"), qPrintable(m_sync->message()));
        m_settings->setPhoneFolder("../../outside");
        m_sync->compare();
        wait();
        QVERIFY(m_sync->hasFailed()); // and never out of the phone
        m_settings->setPhoneFolder("/Music/Hudba/");

        // A folder that cannot be read must not look like an empty one.
        put(m_phone + "/Locked/a.mp3", "a");
        QFile::setPermissions(m_phone + "/Locked", {});
        m_sync->compare();
        wait();
        QVERIFY(m_sync->hasFailed());
        QFile::setPermissions(m_phone + "/Locked", QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);

        // A file that cannot get there is mentioned and offered again; the others are not held up.
        put(m_music + "/b.mp3", "b");
        put(m_music + "/c.mp3", "c");
        compare();
        QFile::setPermissions(m_music + "/b.mp3", {});
        m_sync->start();
        wait();
        QVERIFY(m_sync->hasFailed());
        QCOMPARE(m_sync->state(), PhoneSync::Ready);
        QVERIFY2(m_sync->message().startsWith("Permission is missing"), qPrintable(m_sync->message()));
        QCOMPARE(paths(m_sync->plan().toPhone), QStringList({"b.mp3"}));
        QCOMPARE(m_sync->files(), 1);
        QCOMPARE(read(m_phone + "/c.mp3"), QByteArray("c"));
        QCOMPARE(read(m_music + "/Locked/a.mp3"), QByteArray("a"));
        QFile::setPermissions(m_music + "/b.mp3", QFile::ReadOwner | QFile::WriteOwner);
        compare();
        run();
        QCOMPARE(read(m_phone + "/b.mp3"), QByteArray("b"));

        // Without the database nobody knows what is new.
        m_database->run("DROP TABLE synced");
        m_sync->compare();
        wait();
        QVERIFY(m_sync->hasFailed());
        QCOMPARE(m_sync->state(), PhoneSync::Idle);

        qputenv("PULS_PHONE", "/nowhere");
        m_sync->search();
        QVERIFY(!m_sync->isReachable());
        m_sync->compare();
        QVERIFY(m_sync->hasFailed());
    }

    // rsync would delete the file to make room for the folder.
    void fileAgainstFolder()
    {
        put(m_phone + "/One", "a file in the phone");
        put(m_music + "/One/Deep/b.mp3", "b");
        put(m_music + "/Two", "a file in the computer");
        put(m_phone + "/two/c.mp3", "c");
        put(m_music + "/d.mp3", "d");
        put(m_music + "/target.mp3", "behind a link");
        QVERIFY(QFile::link("target.mp3", m_music + "/link.mp3"));
        compare();
        QCOMPARE(skipped(m_sync->plan()), QStringList({"One", "Two", "link.mp3"}));
        QCOMPARE(m_sync->files(), 2);
        QVariantMap decisions = decide(PhoneSync::GoneHere, PhoneSync::ComputerIsRight);
        decisions.insert(decide(PhoneSync::GoneThere, PhoneSync::PhoneIsRight));
        m_sync->start(decisions);
        wait();
        QVERIFY(!m_sync->hasFailed());
        QCOMPARE(m_sync->message(), QString("Done, except for the files left out."));
        QCOMPARE(m_sync->files(), 0);
        QCOMPARE(files(m_phone), QStringList({"One", "d.mp3", "target.mp3", "two/c.mp3"}));
        QCOMPARE(files(m_music), QStringList({"One/Deep/b.mp3", "Two", "d.mp3", "link.mp3", "target.mp3"}));
        QCOMPARE(read(m_phone + "/One"), QByteArray("a file in the phone"));
    }

    void stopping()
    {
        const QByteArray big(60'000'000, 'x');
        for (int i = 0; i < 4; ++i) {
            put(m_phone + QStringLiteral("/%1.mp3").arg(i), big);
        }
        put(m_music + "/0.mp3", "older", 1'600'000'000 * kSecond);
        compare();
        QCOMPARE(m_sync->undecided(), 1);
        QList<double> progress;
        connect(m_sync.get(), &PhoneSync::progressChanged, this, [&] { progress.append(m_sync->progress()); });
        m_sync->start(decide(PhoneSync::Different, PhoneSync::NewerIsRight));
        QTRY_VERIFY_WITH_TIMEOUT(m_sync->progress() > 0.0 || !m_sync->isBusy(), 10000);
        m_sync->stop();
        wait();
        QVERIFY(!QDir(m_music + "/.puls-sync").exists());
        for (const QString &name : files(m_music)) {
            const qint64 size = QFileInfo(m_music + '/' + name).size();
            QVERIFY(size == big.size() || (name == "0.mp3" && size == 5)); // whole files or none
        }
        QCOMPARE(files(m_phone).size(), 4);
        if (m_sync->files() + m_sync->undecided() > 0) {
            QCOMPARE(m_sync->message(), QString("Stopped. What was already copied stays."));
            run(decide(PhoneSync::Different, PhoneSync::NewerIsRight));
        }
        m_sync->disconnect(this);
        QCOMPARE(files(m_music).size(), 4);
        QVERIFY(std::any_of(progress.begin(), progress.end(), [](double value) { return value > 0.0 && value < 1.0; }));
        QCOMPARE(progress.constLast(), 1.0);
    }

    // Compares a real phone with a real folder, only on request (PULS_TEST_PHONE=<the music folder>).
    // It copies nothing.
    void realPhone()
    {
        const QString folder = qEnvironmentVariable("PULS_TEST_PHONE");
        if (folder.isEmpty()) {
            QSKIP("needs a phone nearby");
        }
        qunsetenv("PULS_PHONE");
        m_sync = std::make_unique<PhoneSync>(*m_database, *m_library, *m_settings, nullptr);
        QSignalSpy finished(m_library.get(), &Library::scanFinished);
        m_library->setRoot(folder);
        QVERIFY(finished.wait(60000));
        m_sync->setActive(true);
        QTRY_VERIFY_WITH_TIMEOUT(m_sync->isReachable(), 10000);
        m_sync->compare();
        QTRY_VERIFY_WITH_TIMEOUT(!m_sync->isBusy(), 90000);
        qInfo().noquote() << m_sync->phoneName() << m_sync->message() << m_sync->alike() << "alike";
        for (const QVariant &group : m_sync->groups()) {
            qInfo() << group;
        }
        QCOMPARE(m_sync->state(), PhoneSync::Ready);
    }

    // Listings of the real folders, only on request (PULS_TEST_LISTINGS=<a folder with `computer` and `phone`>).
    void realListings()
    {
        const QString folder = qEnvironmentVariable("PULS_TEST_LISTINGS");
        if (folder.isEmpty()) {
            QSKIP("needs listings of real folders");
        }
        const FolderListing computer = parseListing(read(folder + "/computer"));
        const FolderListing phone = parseListing(read(folder + "/phone"));
        const SyncPlan plan = compareFolders(computer.files, phone.files, {}, {});
        qInfo("%lld and %lld files: %lld alike, %lld to the phone, %lld to the computer, %lld different, %lld skipped", static_cast<long long>(computer.files.size()),
              static_cast<long long>(phone.files.size()), static_cast<long long>(plan.same.size()), static_cast<long long>(plan.toPhone.size()), static_cast<long long>(plan.toComputer.size()),
              static_cast<long long>(plan.different.size()), static_cast<long long>(plan.skipped.size()));
        storeManifest(*m_database, kPlace, plan, computer.files, phone.files, {});
        const SyncPlan again = compareFolders(computer.files, phone.files, loadManifest(*m_database, kPlace), {});
        QVERIFY(again.wantsTheSameAs(plan));
        QCOMPARE(again.same, plan.same);
    }
};

QTEST_GUILESS_MAIN(SyncTest)
#include "tst_sync.moc"
