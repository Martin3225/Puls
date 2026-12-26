#include "core/database.h"
#include "core/library.h"
#include "core/playqueue.h"
#include "core/tagio.h"

#include <QBuffer>
#include <QDateTime>
#include <QDirIterator>
#include <QMimeDatabase>
#include <QProcess>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <array>
#include <csignal>
#include <thread>

#include <fcntl.h>
#include <sys/inotify.h>
#include <sys/mount.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace Puls;
using namespace Qt::StringLiterals;

namespace
{

QByteArray run(const QString &program, const QStringList &arguments)
{
    QProcess process;
    process.start(program, arguments);
    process.waitForFinished(20000);
    return process.exitCode() == 0 ? process.readAllStandardOutput() : QByteArray("failed: ") + process.readAllStandardError();
}

void makeSong(const QString &file, const QStringList &extra = {}, double seconds = 3.0, double volume = 0.5)
{
    const QStringList arguments = QStringList{"-v", "error", "-y", "-f", "lavfi", "-i",
                                              QStringLiteral("sine=f=440:d=%1,volume=%2dB").arg(seconds).arg(20 * std::log10(volume * 8)),
                                              "-ac", "2"}
        + extra + QStringList{file};
    QCOMPARE(run("ffmpeg", arguments), QByteArray());
}

// Checksum of the sound alone, without tags or pictures.
QByteArray soundOf(const QString &file)
{
    return run("ffmpeg", {"-v", "error", "-i", file, "-map", "0:a:0", "-c", "copy", "-f", "md5", "-"});
}

timespec modified(const QString &file)
{
    struct stat info{};
    ::stat(QFile::encodeName(file).constData(), &info);
    return info.st_mtim;
}

void setModified(const QString &file, qint64 seconds, long nanoseconds)
{
    const timespec times[2] = {{seconds, 0}, {seconds, nanoseconds}};
    ::utimensat(AT_FDCWD, QFile::encodeName(file).constData(), times, 0);
}

QString edit(Library &library, qint64 id, const TagChanges &changes)
{
    const QFuture<QString> result = library.editTags(id, changes);
    return QTest::qWaitFor([&result] { return result.isFinished(); }, 10000) ? result.result() : QString("timeout");
}

struct Fixture
{
    QTemporaryDir folder;
    QString root = folder.filePath("music");
    std::unique_ptr<Database> database;
    std::unique_ptr<Library> library;

    Fixture()
    {
        QDir().mkpath(root + "/Klid");
        open();
    }
    void open()
    {
        library.reset();
        database.reset();
        database = std::make_unique<Database>(folder.filePath("puls.db"));
        library = std::make_unique<Library>(*database);
    }
    void scan()
    {
        QSignalSpy finished(library.get(), &Library::scanFinished);
        if (library->root().isEmpty()) {
            library->setRoot(root);
        } else {
            library->rescan();
        }
        QVERIFY(finished.wait(10000));
    }
    const Track *byPath(const QString &path) const
    {
        for (const Track &track : library->tracks()) {
            if (track.path == path) {
                return &track;
            }
        }
        return nullptr;
    }
};

} // namespace

class LibraryTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QLocale::setDefault(QLocale::English); // the C locale of a build server cannot count in names
    }

    void linksAreRecognised()
    {
        QCOMPARE(youtubeIdIn("https://www.youtube.com/watch?v=dQw4w9WgXcQ"), QString("dQw4w9WgXcQ"));
        QCOMPARE(youtubeIdIn("https://music.youtube.com/watch?list=RD1&v=dQw4w9WgXcQ&t=3"), QString("dQw4w9WgXcQ"));
        const QString list = "https://www.youtube.com/playlist?list=PLabc-1";
        QCOMPARE(youtubeListIn("https://www.youtube.com/playlist?list=PLabc-1&si=tracking"), list);
        QCOMPARE(youtubeListIn("https://music.youtube.com/watch?v=dQw4w9WgXcQ&list=PLabc-1&index=3"), list);
        QCOMPARE(youtubeListIn("https://youtu.be/dQw4w9WgXcQ?list=PLabc-1"), list);
        QCOMPARE(youtubeListIn("https://youtu.be/dQw4w9WgXcQ"), QString());
        QCOMPARE(youtubeListIn("https://www.youtube.com/watch?v=dQw4w9WgXcQ&list=RDdQw4w9WgXcQ"), QString());
        QCOMPARE(youtubeListIn("https://www.youtube.com/playlist?list=WL"), QString());
        QCOMPARE(youtubeListIn("https://example.com/playlist?list=PLabc-1"), QString());
        QCOMPARE(youtubeIdIn("viz youtu.be/dQw4w9WgXcQ?si=abc"), QString("dQw4w9WgXcQ"));
        QCOMPARE(youtubeIdIn("https://youtube.com/shorts/dQw4w9WgXcQ"), QString("dQw4w9WgXcQ"));
        QCOMPARE(youtubeIdIn("https://i1.ytimg.com/vi/dQw4w9WgXcQ/mqdefault.jpg"), QString("dQw4w9WgXcQ"));
        QCOMPARE(youtubeIdIn("https://www.youtube.com/playlist?list=PLabcdefghijk"), QString());
        QCOMPARE(youtubeIdIn("https://youtu.be/dQw4w9WgXcQQQ"), QString());
        QCOMPARE(linkIn("Zdroj: https://soundcloud.com/a/b konec"), QString("https://soundcloud.com/a/b"));
        QCOMPARE(foldText("Žluťoučký KŮŇ – (Live!)"), QString("zlutoucky kun live"));
        QCOMPARE(bareTitle("Avicii - Levels (Official Video) [4K]"), QString("Avicii - Levels"));
        QCOMPARE(bareTitle("Avicii - The Nights(MP3_160K)_1"), QString("Avicii - The Nights_1"));
        QCOMPARE(bareTitle("Zombie (Live in Paris)"), QString("Zombie (Live in Paris)"));
    }

    void openedFiles()
    {
        Fixture fixture;
        makeSong(fixture.root + "/Klid/a.mp3", {"-metadata", "title=Doma"});
        fixture.scan();
        const qint64 home = fixture.byPath("Klid/a.mp3")->id;
        const QString outside = fixture.folder.filePath("jinde");
        QVERIFY(QDir().mkpath(outside + "/CD 2"));
        QVERIFY(QDir().mkpath(outside + "/CD 10"));
        const QString guest = outside + "/100% #1 host.mp3";
        QVERIFY(QFile::copy(fixture.root + "/Klid/a.mp3", guest));
        for (const QString name : {"CD 10/1.mp3", "CD 2/10.mp3", "CD 2/9.mp3"}) {
            QVERIFY(QFile::copy(guest, outside + u'/' + name));
        }
        QFile text(outside + "/obal.txt");
        QVERIFY(text.open(QIODevice::WriteOnly));
        text.write("no music");
        text.close();
        QVERIFY(QFile::copy(text.fileName(), outside + "/lies.mp3"));
        QVERIFY(QFile::link(fixture.root, outside + "/odkaz"));

        Library &library = *fixture.library;
        const auto open = [&library](const QStringList &files) {
            const QFuture<QList<qint64>> result = library.open(files);
            return QTest::qWaitFor([&result] { return result.isFinished(); }, 10000) ? result.result() : QList<qint64>{0};
        };
        // A song of the library is itself, whichever way leads to it.
        QCOMPARE(open({fixture.root + "/Klid/a.mp3", outside + "/odkaz/Klid/../Klid/a.mp3"}), (QList<qint64>{home, home}));
        QVERIFY(library.guests().empty());
        QCOMPARE(open({text.fileName(), outside + "/lies.mp3", outside + "/nothing.mp3"}), QList<qint64>());

        QCOMPARE(open({guest}), QList<qint64>{-1});
        QCOMPARE(open({outside}), (QList<qint64>{-1, -2, -3, -4})); // numbers in names count as numbers
        QCOMPARE(library.track(-1)->title, QString("Doma"));
        QCOMPARE(library.absolutePath(*library.track(-1)), guest);
        QCOMPARE(library.track(-2)->path, outside + "/CD 2/9.mp3");
        QCOMPARE(library.track(-3)->path, outside + "/CD 2/10.mp3");
        QCOMPARE(library.track(-4)->path, outside + "/CD 10/1.mp3");
        QVERIFY(!library.track(-5));

        // It leaves no trace in the library, and its file can be edited like any other.
        QStringList trouble;
        fixture.database->onTrouble = [&trouble](const QString &reason) { trouble.append(reason); };
        library.addPlay(-1, 1000, 3000, true);
        library.setFavorite(-1, true);
        setModified(guest, 1'500'000'000, 123'456'789);
        const timespec before = modified(guest);
        TagChanges changes;
        changes.title = "Host";
        QCOMPARE(edit(library, -1, changes), QString());
        QCOMPARE(library.track(-1)->title, QString("Host"));
        QCOMPARE(modified(guest).tv_sec, before.tv_sec);
        QCOMPARE(modified(guest).tv_nsec, before.tv_nsec);
        library.analyse(-1);
        QTRY_VERIFY_WITH_TIMEOUT(library.track(-1)->analysis > 0, 10000);
        QCOMPARE(library.count(), 1);
        QCOMPARE(library.tracks().size(), std::size_t(1));
        Statement plays = fixture.database->prepare("SELECT (SELECT COUNT(*) FROM plays) + (SELECT COUNT(*) FROM tracks)");
        QVERIFY(plays.step());
        QCOMPARE(plays.integer(0), 1);
        QCOMPARE(trouble, QStringList());

        // Even without the music folder.
        QVERIFY(QDir().rename(fixture.root, fixture.root + "-away"));
        fixture.scan();
        QVERIFY(!library.isAvailable());
        QVERIFY(library.isThere(*library.track(-1)));
        QVERIFY(!library.isThere(*library.track(home)));
    }

    // What the menu entry promises to the desktop.
    void everyPromisedTypeOpens()
    {
        QFile entry(QFINDTESTDATA("data/puls.desktop.in"));
        QVERIFY(entry.open(QIODevice::ReadOnly));
        static const QRegularExpression line("^MimeType=(.*)$", QRegularExpression::MultilineOption);
        const QStringList promised = line.match(entry.readAll()).captured(1).split(u';', Qt::SkipEmptyParts);
        QVERIFY(promised.size() > 5);
        Fixture fixture;
        const QMimeDatabase types;
        QSet<QString> tried;
        const QList<std::pair<QString, QStringList>> kinds{
            {"mp3", {}}, {"m4a", {}}, {"m4b", {"-c:a", "aac", "-f", "ipod"}}, {"aac", {}}, {"flac", {}}, {"ogg", {"-c:a", "libvorbis"}}, {"opus", {}},
            {"oga", {"-c:a", "flac"}}, {"wav", {}}, {"wv", {}}, {"aiff", {}}, {"mka", {}}};
        for (const auto &[suffix, options] : kinds) {
            const QString file = fixture.folder.filePath("a." + suffix);
            makeSong(file, options);
            const QMimeType type = types.mimeTypeForFile(file);
            const QStringList names = QStringList{type.name()} + type.aliases() + type.allAncestors();
            QVERIFY2(std::any_of(names.begin(), names.end(), [&](const QString &name) { return promised.contains(name); }), qPrintable(suffix + ": " + type.name()));
            tried.unite(QSet<QString>(names.begin(), names.end()));
            const QFuture<QList<qint64>> result = fixture.library->open({file});
            QVERIFY(QTest::qWaitFor([&result] { return result.isFinished(); }, 10000));
            QVERIFY2(result.result().size() == 1, qPrintable(suffix));
            const int length = fixture.library->guests().back().duration;
            QVERIFY2(std::abs(length - 3000) < 150, qPrintable(QString("%1: %2 ms").arg(suffix).arg(length)));
        }
        for (const QString &type : promised) {
            if (const QMimeType known = types.mimeTypeForName(type); known.isValid()) { // not every system has all the names
                QVERIFY2(tried.contains(known.name()), qPrintable(type));
            }
        }
    }

    void tagsAndSearch()
    {
        Fixture fixture;
        makeSong(fixture.root + "/Klid/a.m4a",
                 {"-metadata", "title=Příliš žluťoučký", "-metadata", "artist=Kůň", "-metadata",
                  "comment=https://www.youtube.com/watch?v=dQw4w9WgXcQ", "-metadata", "description=Další: https://youtu.be/AAAAAAAAAAA"});
        makeSong(fixture.root + "/b.mp3", {"-metadata", "title=Avicii - Levels", "-metadata",
                                           "description=Další: https://youtu.be/AAAAAAAAAAA"});
        QFile unfinished(fixture.root + "/.tempa_x.m4a");
        QVERIFY(unfinished.open(QIODevice::WriteOnly));
        // A dot hides a file, three of them are a title.
        QVERIFY(QFile::copy(fixture.root + "/b.mp3", fixture.root + "/.hidden.mp3"));
        QVERIFY(QDir(fixture.root).mkpath(".Trash-1000/files"));
        QVERIFY(QFile::copy(fixture.root + "/b.mp3", fixture.root + "/.Trash-1000/files/b.mp3"));
        makeSong(fixture.root + "/Klid/... Steel.m4a", {"-metadata", "title=... Steel"});
        QFile broken(fixture.root + "/broken.m4a");
        QVERIFY(broken.open(QIODevice::WriteOnly));
        broken.write("nothing to hear here");
        broken.close();
        fixture.scan();
        QCOMPARE(fixture.library->count(), 3);
        QVERIFY(fixture.byPath("Klid/... Steel.m4a"));
        const Track *a = fixture.byPath("Klid/a.m4a");
        QVERIFY(a);
        QCOMPARE(a->title, QString("Příliš žluťoučký"));
        QCOMPARE(a->youtubeId, QString("dQw4w9WgXcQ"));
        QCOMPARE(a->folder(), QString("Klid"));
        QVERIFY(std::abs(a->duration - 3000) < 60);
        QVERIFY(a->searchText.contains("zlutoucky"));
        const Track *b = fixture.byPath("b.mp3");
        QVERIFY(b);
        QCOMPARE(b->youtubeId, QString()); // a link in a description is not the source
        QCOMPARE(b->shownArtist(), QString("Avicii"));
        QVERIFY(b->artist.isEmpty());
    }

    void editingKeepsTheTimeAndTheSound_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<QStringList>("codec");
        QTest::newRow("m4a") << "x.m4a" << QStringList{"-c:a", "aac"};
        QTest::newRow("mp3 v2.3") << "x.mp3" << QStringList{"-c:a", "libmp3lame", "-id3v2_version", "3"};
        QTest::newRow("mp3 v2.4") << "y.mp3" << QStringList{"-c:a", "libmp3lame", "-id3v2_version", "4"};
        QTest::newRow("flac") << "x.flac" << QStringList{"-c:a", "flac"};
        QTest::newRow("opus") << "x.opus" << QStringList{"-c:a", "libopus"};
    }
    void editingKeepsTheTimeAndTheSound()
    {
        QFETCH(QString, name);
        QFETCH(QStringList, codec);
        Fixture fixture;
        const QString file = fixture.root + u'/' + name;
        makeSong(file, codec + QStringList{"-metadata", "title=Old", "-metadata", "genre=Rock"});
        QFile::setPermissions(file, QFile::permissions(file) | QFile::ExeOwner | QFile::WriteOther);
        const auto permissions = QFile::permissions(file);
        setModified(file, 1'600'000'000, 123'456'789);
        setModified(fixture.root, 1'500'000'000, 42);
        fixture.scan();
        const qint64 id = fixture.byPath(name)->id;
        const QByteArray sound = soundOf(file);
        QVERIFY(sound.startsWith("MD5="));

        QByteArray cover;
        QBuffer buffer(&cover);
        buffer.open(QIODevice::WriteOnly);
        QCOMPARE(run("ffmpeg", {"-v", "error", "-f", "lavfi", "-i", "color=red:s=1280x720", "-frames:v", "1",
                                fixture.folder.filePath("cover.jpg")}),
                 QByteArray());
        QFile picture(fixture.folder.filePath("cover.jpg"));
        QVERIFY(picture.open(QIODevice::ReadOnly));
        cover = picture.readAll();

        TagChanges changes;
        changes.title = "Nový název ěščř";
        changes.artist = "Interpret";
        changes.comment = "https://www.youtube.com/watch?v=dQw4w9WgXcQ";
        changes.cover = cover;
        QCOMPARE(edit(*fixture.library, id, changes), QString());

        QCOMPARE(modified(file).tv_sec, 1'600'000'000);
        QCOMPARE(modified(file).tv_nsec, 123'456'789);
        QCOMPARE(modified(fixture.root).tv_sec, 1'500'000'000);
        QCOMPARE(QFile::permissions(file), permissions);
        QCOMPARE(soundOf(file), sound);
        QCOMPARE(readCover(file), cover);
        QCOMPARE(QDir(fixture.root).entryList(QDir::Files | QDir::Hidden).size(), 1); // nothing left behind

        // What another program sees, and what a fresh start of ours reads back.
        const QByteArray seen = run("ffprobe", {"-v", "error", "-show_entries", "format_tags:stream_tags", "-of", "default=nk=0", file});
        QVERIFY(seen.contains(QString("Nový název ěščř").toUtf8()));
        QVERIFY(seen.toLower().contains("rock"));
        fixture.open();
        fixture.scan();
        const Track *track = fixture.library->track(id);
        QCOMPARE(track->title, QString("Nový název ěščř"));
        QCOMPARE(track->artist, QString("Interpret"));
        QCOMPARE(track->youtubeId, QString("dQw4w9WgXcQ"));
        QVERIFY(track->hasCover);

        changes = {};
        changes.artist = "";
        changes.cover = QByteArray();
        QCOMPARE(edit(*fixture.library, id, changes), QString());
        QVERIFY(readCover(file).isEmpty());
        QCOMPARE(fixture.library->track(id)->artist, QString());
        QCOMPARE(fixture.library->track(id)->title, QString("Nový název ěščř"));
        QCOMPARE(modified(file).tv_nsec, 123'456'789);
    }

    void aFailedEditChangesNothing()
    {
        Fixture fixture;
        const QString file = fixture.root + "/x.m4a";
        makeSong(file);
        fixture.scan();
        const QByteArray before = run("md5sum", {file});
        QFile::setPermissions(fixture.root, QFile::ReadOwner | QFile::ExeOwner); // no new files allowed
        TagChanges changes;
        changes.title = "Nope";
        QVERIFY(!edit(*fixture.library, fixture.byPath("x.m4a")->id, changes).isEmpty());
        QFile::setPermissions(fixture.root, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        QCOMPARE(run("md5sum", {file}), before);
        QCOMPARE(fixture.byPath("x.m4a")->title, QString());
        // The phone has nothing to learn about either.
        Statement row = fixture.database->prepare("SELECT size, edited FROM tracks");
        QVERIFY(row.step());
        QCOMPARE(row.integer(0), QFileInfo(file).size());
        QCOMPARE(row.integer(1), 0);
    }

    // The program ends after the file has been written and before the library knows.
    void anInterruptedEditIsNoticed()
    {
        Fixture fixture;
        makeSong(fixture.root + "/x.mp3", {"-metadata", "title=One", "-metadata", "comment=" + QString(3000, 'x')});
        fixture.scan();
        const qint64 id = fixture.byPath("x.mp3")->id;
        TagChanges changes;
        changes.title = "Two";
        changes.comment = "";
        QCOMPARE(edit(*fixture.library, id, changes), QString()); // leaves room for later changes
        changes = {};
        changes.title = "Three";
        const qint64 size = QFileInfo(fixture.root + "/x.mp3").size();
        fixture.library->editTags(id, changes);
        fixture.open();
        QCOMPARE(QFileInfo(fixture.root + "/x.mp3").size(), size); // so nothing shows on the file
        QCOMPARE(fixture.library->track(id)->title, QString("Two"));
        fixture.scan();
        QCOMPARE(fixture.library->track(id)->title, QString("Three"));
    }

    void editsAreCounted()
    {
        Fixture fixture;
        makeSong(fixture.root + "/x.m4a");
        fixture.scan();
        const auto edited = [&fixture] {
            Statement row = fixture.database->prepare("SELECT edited FROM tracks");
            return row.step() ? row.integer(0) : -1;
        };
        const qint64 before = QDateTime::currentMSecsSinceEpoch();
        const qint64 id = fixture.byPath("x.m4a")->id;
        // Two at once: both get into the file, one after the other.
        TagChanges title;
        title.title = "Title";
        TagChanges artist;
        artist.artist = "Artist";
        const QFuture<QString> one = fixture.library->editTags(id, title);
        const qint64 first = edited();
        const QFuture<QString> two = fixture.library->editTags(id, artist);
        QVERIFY(first >= before);
        QVERIFY(edited() > first);
        QTRY_VERIFY(one.isFinished() && two.isFinished());
        QCOMPARE(one.result() + two.result(), QString());
        QVERIFY(edited() > first + 2); // and each once more when it was done
        QCOMPARE(fixture.library->track(id)->title, QString("Title"));
        QCOMPARE(fixture.library->track(id)->artist, QString("Artist"));
    }

    // A song that the synchronisation has replaced keeps the time and may be just as long.
    void replacedSongsAreReadAgain()
    {
        Fixture fixture;
        const QString file = fixture.root + "/x.mp3";
        makeSong(file, {"-metadata", "title=Version one"});
        setModified(file, 1'600'000'000, 7);
        fixture.scan();
        QFile song(file);
        QVERIFY(song.open(QIODevice::ReadWrite));
        const QByteArray content = song.readAll().replace("V\0e\0r\0s\0i\0o\0n\0 \0o\0n\0e\0"_ba, "V\0e\0r\0s\0i\0o\0n\0 \0t\0w\0o\0"_ba).replace("Version one", "Version two");
        song.seek(0);
        song.write(content);
        song.close();
        setModified(file, 1'600'000'000, 7);
        fixture.scan();
        QCOMPARE(fixture.byPath("x.mp3")->title, QString("Version one")); // nothing shows
        const auto refresh = [&fixture](qint64 version) {
            QSignalSpy finished(fixture.library.get(), &Library::scanFinished);
            fixture.library->refresh({{"x.mp3", version}});
            const bool isFinished = finished.wait(10000);
            Statement row = fixture.database->prepare("SELECT edited FROM tracks");
            return isFinished && row.step() ? row.integer(0) : -1;
        };
        QCOMPARE(refresh(0), 0); // nothing new for other phones
        QCOMPARE(fixture.byPath("x.mp3")->title, QString("Version two"));
        QCOMPARE(refresh(5000), 5000);
        QCOMPARE(refresh(4000), 5001);
    }

    // An empty folder usually means that its disk is missing, unless the user has just picked it.
    void anEmptyFolderCanBeChosen()
    {
        Fixture fixture;
        makeSong(fixture.root + "/a.mp3");
        fixture.scan();
        QCOMPARE(fixture.library->trouble(), QString());
        QVERIFY(QFile::rename(fixture.root + "/a.mp3", fixture.folder.filePath("a.mp3")));
        fixture.scan();
        QVERIFY(!fixture.library->isAvailable());
        QVERIFY(fixture.library->trouble().contains("is empty"));
        QSignalSpy finished(fixture.library.get(), &Library::scanFinished);
        fixture.library->choose(fixture.root);
        QVERIFY(finished.wait(10000));
        QVERIFY(fixture.library->isAvailable());
        QCOMPARE(fixture.library->trouble(), QString());
        QCOMPARE(fixture.library->count(), 0);
        fixture.scan();
        QVERIFY(fixture.library->isAvailable()); // there is nothing that could be missing now
        QVERIFY(QFile::rename(fixture.folder.filePath("a.mp3"), fixture.root + "/a.mp3"));
        fixture.scan();
        QCOMPARE(fixture.library->count(), 1);
        QVERIFY(QFile::remove(fixture.root + "/a.mp3"));
        fixture.scan();
        QVERIFY(!fixture.library->isAvailable()); // it was allowed once, not for ever

        QVERIFY(QDir().mkpath(fixture.root + " new"));
        finished.clear();
        fixture.library->choose(fixture.root + " new");
        QVERIFY(finished.wait(10000));
        QVERIFY(fixture.library->isAvailable());
        fixture.library->choose(fixture.folder.filePath("nowhere"));
        QVERIFY(finished.wait(10000));
        QVERIFY(!fixture.library->isAvailable());
        QVERIFY(fixture.library->trouble().contains("is not available"));
    }

    // While the tags are being written, another program replaces the song with one that is just as long
    // and just as old.
    void aSongReplacedMeanwhileStays()
    {
        Fixture fixture;
        const QString file = fixture.root + "/x.mp3";
        const QString other = fixture.folder.filePath("other.mp3");
        makeSong(file, {"-metadata", "title=Version one"}, 60.0);
        makeSong(other, {"-metadata", "title=Version two"}, 60.0);
        QCOMPARE(QFileInfo(file).size(), QFileInfo(other).size());
        setModified(file, 1'600'000'000, 7);
        setModified(other, 1'600'000'000, 7);
        const int watch = ::inotify_init1(IN_CLOEXEC);
        QVERIFY(::inotify_add_watch(watch, QFile::encodeName(fixture.root).constData(), IN_CREATE) >= 0);
        std::thread program([&] {
            std::array<char, 4096> event{};
            if (::read(watch, event.data(), event.size()) > 0) { // the copy that gets the new tags
                ::rename(QFile::encodeName(other).constData(), QFile::encodeName(file).constData());
            }
        });
        TagChanges changes;
        changes.title = "Mine";
        const QString error = writeTags(file, changes);
        program.join();
        ::close(watch);
        QVERIFY2(error.startsWith("Another program has changed the file"), qPrintable(error));
        QCOMPARE(run("ffprobe", {"-v", "error", "-show_entries", "format_tags=title", "-of", "csv=p=0", file}).trimmed(), QByteArray("Version two"));
        QCOMPARE(QDir(fixture.root).entryList(QDir::Files | QDir::Hidden), QStringList({"x.mp3"}));
    }

    void aFullDatabaseIsNoReasonToEnd()
    {
        Fixture fixture;
        makeSong(fixture.root + "/one.mp3");
        fixture.scan();
        const qint64 one = fixture.byPath("one.mp3")->id;
        QStringList troubles;
        fixture.database->onTrouble = [&troubles](const QString &reason) { troubles.append(reason); };
        fixture.database->script("PRAGMA max_page_count=1"); // means: not a page more than now
        for (int i = 0; i < 5000; ++i) {
            fixture.library->addPlay(one, 1000 + i, 3000, true);
        }
        QCOMPARE(troubles, QStringList{"the disk is full"}); // once is enough
        makeSong(fixture.root + "/two.mp3", {"-metadata", "title=" + QString(9000, 'x')});
        fixture.scan();
        QVERIFY(fixture.library->track(one));
        TagChanges changes;
        changes.title = "New";
        edit(*fixture.library, one, changes); // may work or not
        fixture.database->script("PRAGMA max_page_count=1000000");
        fixture.scan();
        QCOMPARE(fixture.library->count(), 2);
        QCOMPARE(fixture.byPath("two.mp3")->title.size(), 9000);
        QCOMPARE(edit(*fixture.library, one, changes), QString());

        // Something else than a database is said, not crashed on.
        QFile junk(fixture.folder.filePath("junk.db"));
        QVERIFY(junk.open(QIODevice::WriteOnly));
        junk.write(QByteArray(5000, 'x'));
        junk.close();
        QVERIFY_THROWS_EXCEPTION(DatabaseError, Database(fixture.folder.filePath("junk.db")));
    }

    // Copies of real songs, only on request (PULS_TEST_SONGS=<a folder with copies>).
    void realSongs()
    {
        const QString folder = qEnvironmentVariable("PULS_TEST_SONGS");
        if (folder.isEmpty()) {
            QSKIP("needs copies of real songs");
        }
        int songs = 0;
        QStringList refused;
        QDirIterator iterator(folder, QDir::Files, QDirIterator::Subdirectories);
        while (iterator.hasNext()) {
            const QString file = iterator.next();
            Track before;
            if (!readTags(file, before)) {
                continue;
            }
            ++songs;
            const QByteArray sound = soundOf(file);
            const timespec time = modified(file);
            TagChanges changes;
            changes.title = "Nový název ěščř 😀";
            changes.comment = "https://www.youtube.com/watch?v=dQw4w9WgXcQ";
            changes.cover = "\xff\xd8\xff" + QByteArray(200'000, 'x');
            if (const QString error = writeTags(file, changes); !error.isEmpty()) {
                refused.append(file + ": " + error);
                continue;
            }
            Track after;
            QVERIFY(readTags(file, after));
            QCOMPARE(after.title, *changes.title);
            QCOMPARE(after.artist, before.artist);
            QCOMPARE(after.album, before.album);
            QCOMPARE(after.duration, before.duration);
            QCOMPARE(readCover(file), *changes.cover);
            QCOMPARE(modified(file).tv_sec, time.tv_sec);
            QCOMPARE(modified(file).tv_nsec, time.tv_nsec);
            QCOMPARE(soundOf(file), sound);
        }
        qInfo("%d songs", songs);
        QCOMPARE(refused, QStringList());
    }

    // The disk gets full in the middle of an edit. TagLib does not tell when it cannot write.
    void aFullDiskLeavesTheSongAlone_data()
    {
        QTest::addColumn<QString>("name");
        for (const char *name : {"x.m4a", "x.mp3", "x.flac", "x.opus"}) {
            QTest::newRow(name) << QString(name);
        }
    }
    void aFullDiskLeavesTheSongAlone()
    {
        QFETCH(QString, name);
        Fixture fixture;
        const QString file = fixture.root + u'/' + name;
        makeSong(file, {"-metadata", "title=Old"}, 20.0);
        const QByteArray before = run("md5sum", {file});
        TagChanges changes;
        changes.title = "New";
        changes.cover = "\xff\xd8\xff" + QByteArray(300'000, 'x');

        std::signal(SIGXFSZ, SIG_IGN);
        rlimit usual{};
        QCOMPARE(::getrlimit(RLIMIT_FSIZE, &usual), 0);
        rlimit tight = usual;
        tight.rlim_cur = static_cast<rlim_t>(QFileInfo(file).size() + 100'000); // enough for a copy, not for the picture
        QCOMPARE(::setrlimit(RLIMIT_FSIZE, &tight), 0);
        const QString error = writeTags(file, changes);
        QCOMPARE(::setrlimit(RLIMIT_FSIZE, &usual), 0);
        QVERIFY(!error.isEmpty());
        QCOMPARE(run("md5sum", {file}), before);
        QCOMPARE(QDir(fixture.root).entryList(QDir::Files | QDir::Hidden).size(), 1);
        QCOMPARE(writeTags(file, changes), QString()); // and with enough room it works
    }

    void aWrongSuffixDoesNoHarm()
    {
        Fixture fixture;
        const QString file = fixture.root + "/x.mp3";
        makeSong(fixture.root + "/x.m4a", {"-metadata", "title=Old"});
        QVERIFY(QFile::rename(fixture.root + "/x.m4a", file));
        fixture.scan();
        QVERIFY(fixture.byPath("x.mp3"));
        QVERIFY2(std::abs(fixture.byPath("x.mp3")->duration - 3000) < 60, qPrintable(QString::number(fixture.byPath("x.mp3")->duration)));
        const QByteArray sound = soundOf(file);
        QVERIFY(sound.startsWith("MD5="));
        TagChanges changes;
        changes.title = "New";
        edit(*fixture.library, fixture.byPath("x.mp3")->id, changes); // may be refused, but never break the song
        QCOMPARE(soundOf(file), sound);
    }

    void linkedSongsStayLinked()
    {
        Fixture fixture;
        const QString real = fixture.folder.filePath("elsewhere.m4a");
        const QString link = fixture.root + "/x.m4a";
        makeSong(real, {"-metadata", "title=Old"});
        setModified(real, 1'600'000'000, 5);
        QVERIFY(QFile::link(real, link));
        fixture.scan();
        QVERIFY(fixture.byPath("x.m4a"));
        TagChanges changes;
        changes.title = "New";
        QCOMPARE(edit(*fixture.library, fixture.byPath("x.m4a")->id, changes), QString());
        QVERIFY(QFileInfo(link).isSymLink());
        QCOMPARE(modified(real).tv_sec, 1'600'000'000);
        Track track;
        QVERIFY(readTags(real, track));
        QCOMPARE(track.title, QString("New"));
    }

    void statisticsSurviveMovesAndMissingDisks()
    {
        Fixture fixture;
        makeSong(fixture.root + "/one.m4a", {"-metadata", "title=One"});
        makeSong(fixture.root + "/two.mp3", {"-metadata", "title=Two"}, 2.0);
        fixture.scan();
        const qint64 one = fixture.byPath("one.m4a")->id;
        fixture.library->addPlay(one, 1000, 3000, true);
        fixture.library->setRating(one, 4);
        fixture.library->setMoods(one, {"Klid", "Na cestu"});

        QVERIFY(QFile::rename(fixture.root + "/one.m4a", fixture.root + "/Klid/renamed.m4a"));
        fixture.scan();
        QCOMPARE(fixture.library->track(one)->path, QString("Klid/renamed.m4a"));
        QCOMPARE(fixture.library->track(one)->playCount, 1);
        QCOMPARE(fixture.library->count(), 2);

        // The disk is not mounted: nothing may be forgotten.
        QVERIFY(QDir().rename(fixture.root, fixture.root + ".away"));
        fixture.scan();
        QVERIFY(!fixture.library->isAvailable());
        QCOMPARE(fixture.library->count(), 2);
        QVERIFY(QDir().mkpath(fixture.root)); // an empty mount point
        fixture.scan();
        QVERIFY(!fixture.library->isAvailable());
        QCOMPARE(fixture.library->count(), 2);
        QVERIFY(QDir().rmdir(fixture.root));
        QVERIFY(QDir().rename(fixture.root + ".away", fixture.root));
        fixture.scan();
        QVERIFY(fixture.library->isAvailable());

        // A deleted song disappears from the list but not from the history.
        QVERIFY(QFile::rename(fixture.root + "/Klid/renamed.m4a", fixture.folder.filePath("kept.m4a")));
        fixture.scan();
        QCOMPARE(fixture.library->count(), 1);
        fixture.open();
        fixture.scan();
        QVERIFY(fixture.library->track(one)->missing);
        QCOMPARE(fixture.library->track(one)->rating, 4);
        QVERIFY(QFile::rename(fixture.folder.filePath("kept.m4a"), fixture.root + "/back.m4a"));
        fixture.scan();
        QCOMPARE(fixture.library->count(), 2);
    }

    // Nothing but the age tells several copies of one song from each other.
    void copiesAreNotMixedUp()
    {
        Fixture fixture;
        makeSong(fixture.root + "/0.mp3", {"-metadata", "title=Song"});
        for (int i = 0; i < 8; ++i) {
            const QString file = fixture.root + QStringLiteral("/%1.mp3").arg(i);
            QVERIFY(i == 0 || QFile::copy(fixture.root + "/0.mp3", file));
            setModified(file, 1'600'000'000 + i, 0);
        }
        fixture.scan();
        for (int i = 0; i < 8; ++i) {
            fixture.library->addPlay(fixture.byPath(QStringLiteral("%1.mp3").arg(i))->id, 1000 + i, 3000, true);
        }
        for (int i = 0; i < 8; ++i) {
            QVERIFY(QFile::rename(fixture.root + QStringLiteral("/%1.mp3").arg(i), fixture.root + QStringLiteral("/Klid/%1.mp3").arg(7 - i)));
        }
        fixture.scan();
        QCOMPARE(fixture.library->count(), 8);
        for (int i = 0; i < 8; ++i) {
            QCOMPARE(fixture.byPath(QStringLiteral("Klid/%1.mp3").arg(7 - i))->lastPlayed, 1000 + i);
        }
    }

    void theDiskComesLater()
    {
        // Something else is mounted where the music was, and then it is gone again. Nobody asks for a
        // scan, the kernel's list of mounts has to be enough.
        Fixture fixture;
        makeSong(fixture.root + "/one.mp3");
        fixture.scan();
        QVERIFY(fixture.library->isAvailable());
        const QByteArray root = QFile::encodeName(fixture.root);
        if (::mount("none", root.constData(), "tmpfs", 0, nullptr) != 0) {
            QSKIP("only with the right to mount: unshare -Urm build/tst_library theDiskComesLater");
        }
        QTRY_VERIFY_WITH_TIMEOUT(!fixture.library->isAvailable(), 8000);
        QCOMPARE(fixture.library->count(), 1); // known, although it cannot be reached
        QCOMPARE(::umount(root.constData()), 0);
        QTRY_VERIFY_WITH_TIMEOUT(fixture.library->isAvailable(), 8000);
        QCOMPARE(fixture.library->count(), 1);
    }

    void newFilesAreNoticed()
    {
        Fixture fixture;
        makeSong(fixture.root + "/one.mp3");
        fixture.scan();
        QSignalSpy finished(fixture.library.get(), &Library::scanFinished);
        makeSong(fixture.root + "/Klid/new.mp3");
        QVERIFY(finished.wait(8000));
        QCOMPARE(fixture.library->count(), 2);
    }

    void theMusicComesBack()
    {
        Fixture fixture;
        makeSong(fixture.root + "/one.m4a");
        fixture.scan();
        Library &library = *fixture.library;
        QVERIFY(library.isAvailable());
        QCOMPARE(library.count(), 1);
        // As if the disk had been taken away and later returned with one more song.
        QVERIFY(QDir().rename(fixture.root, fixture.root + " elsewhere"));
        QTRY_VERIFY_WITH_TIMEOUT(!library.isAvailable(), 8000);
        QCOMPARE(library.count(), 1); // nothing is written off
        makeSong(fixture.root + " elsewhere/two.m4a");
        QVERIFY(QDir().rename(fixture.root + " elsewhere", fixture.root));
        QTRY_VERIFY_WITH_TIMEOUT(library.isAvailable() && library.count() == 2, 8000);
        makeSong(fixture.root + "/Klid/three.m4a"); // and it is being watched again
        QTRY_COMPARE_WITH_TIMEOUT(library.count(), 3, 8000);
    }

    void aQueueSurvivesMissingSongs()
    {
        Fixture fixture;
        for (const char *name : {"a", "b", "c", "d"}) {
            makeSong(fixture.root + u'/' + name + ".m4a", {}, 1.0);
        }
        fixture.scan();
        QList<qint64> songs;
        for (const char *name : {"a.m4a", "b.m4a", "c.m4a", "d.m4a"}) {
            songs.append(fixture.byPath(name)->id);
        }
        PlayQueue queue(fixture.library.get());
        queue.assign(songs, 1);
        const QVariantMap second = queue.save();
        queue.assign(songs, 3);
        const QVariantMap last = queue.save();
        QVERIFY(queue.restore(second));
        QCOMPARE(queue.current()->track, songs[1]);
        QVERIFY(QFile::remove(fixture.root + "/b.m4a"));
        QVERIFY(QFile::remove(fixture.root + "/d.m4a"));
        fixture.scan();
        QVERIFY(!queue.restore(second));
        QCOMPARE(queue.size(), 2);
        QCOMPARE(queue.current()->track, songs[2]); // what came after it
        QVERIFY(!queue.restore(last));
        QCOMPARE(queue.current()->track, songs[0]); // nothing did, so from the start
    }

    void loudnessMatchesFfmpeg()
    {
        Fixture fixture;
        makeSong(fixture.root + "/loud.m4a", {}, 12.0, 0.7);
        makeSong(fixture.root + "/quiet.m4a", {}, 12.0, 0.05);
        fixture.scan();
        fixture.library->analyseEverything();
        QTRY_VERIFY_WITH_TIMEOUT(fixture.byPath("loud.m4a")->analysis && fixture.byPath("quiet.m4a")->analysis, 10000);
        for (const QString name : {"loud.m4a", "quiet.m4a"}) {
            QProcess process;
            process.setProcessChannelMode(QProcess::MergedChannels);
            process.start("ffmpeg", {"-hide_banner", "-nostats", "-i", fixture.root + u'/' + name, "-af", "ebur128", "-f", "null", "-"});
            process.waitForFinished();
            const QString output = process.readAll();
            static const QRegularExpression integrated("I:\\s+(-?[\\d.]+) LUFS");
            double expected = 0.0;
            for (const auto &match : integrated.globalMatch(output)) {
                expected = match.captured(1).toDouble(); // the last one is the summary
            }
            QVERIFY2(std::abs(fixture.byPath(name)->loudness - expected) < 0.2,
                     qPrintable(QString("%1 vs %2").arg(fixture.byPath(name)->loudness).arg(expected)));
        }
        const double loud = Library::levellingGain(*fixture.byPath("loud.m4a"));
        const double quiet = Library::levellingGain(*fixture.byPath("quiet.m4a"));
        QVERIFY(loud < 1.0);
        QVERIFY(quiet > 1.0);
        QVERIFY(quiet * fixture.byPath("quiet.m4a")->peak <= 1.0);
    }

    // The statistics of those who have used an older version stay where they are.
    void databaseOfAnOlderVersion()
    {
        QTemporaryDir folder;
        const QString file = folder.filePath("puls.db");
        {
            Database database(file);
            database.script("DROP TABLE followed_songs; DROP TABLE followed; PRAGMA user_version=1;"
                            "INSERT INTO tracks (id, path, size, mtime) VALUES (7, 'a.m4a', 1, 1);"
                            "INSERT INTO plays (track, started, heard, complete) VALUES (7, 1, 1, 1);");
        }
        for (int start = 0; start < 2; ++start) {
            Database database(file);
            Statement query = database.prepare("SELECT (SELECT COUNT(*) FROM plays WHERE track = 7), (SELECT COUNT(*) FROM followed)");
            QVERIFY(query.step());
            QCOMPARE(query.integer(0), 1);
            QCOMPARE(query.integer(1), 0);
        }
    }

    // What cannot be read is not measured again and again, but a song whose disk is gone waits for it.
    void measuringWhatIsNotThere()
    {
        Fixture fixture;
        makeSong(fixture.root + "/a.m4a");
        makeSong(fixture.root + "/b.m4a");
        fixture.scan();
        QVERIFY(QFile::rename(fixture.root + "/a.m4a", fixture.folder.filePath("a.m4a")));
        QSignalSpy measured(fixture.library.get(), &Library::trackAnalysed);
        fixture.library->analyseEverything();
        QCOMPARE(fixture.library->analysisTotal(), 2);
        QTRY_COMPARE_WITH_TIMEOUT(fixture.library->analysisTotal(), 0, 10000);
        QCOMPARE(measured.count(), 1);
        QCOMPARE(fixture.library->unanalysed(), 1);

        QVERIFY(QFile::rename(fixture.folder.filePath("a.m4a"), fixture.root + "/a.m4a"));
        QFile broken(fixture.root + "/b.m4a");
        QVERIFY(broken.open(QIODevice::ReadWrite) && broken.resize(200));
        broken.close();
        fixture.library->analyseEverything();
        QTRY_COMPARE_WITH_TIMEOUT(fixture.library->unanalysed(), 0, 10000);

        // The whole folder away: there is nothing to measure at all.
        makeSong(fixture.root + "/c.m4a", {}, 5.0);
        fixture.scan();
        QCOMPARE(fixture.library->unanalysed(), 1);
        QVERIFY(QDir().rename(fixture.root, fixture.root + "-away"));
        QTRY_VERIFY_WITH_TIMEOUT(!fixture.library->isAvailable(), 8000);
        fixture.library->analyseEverything();
        QCOMPARE(fixture.library->analysisTotal(), 0);
    }
};

QTEST_GUILESS_MAIN(LibraryTest)
#include "tst_library.moc"
