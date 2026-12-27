#include "core/database.h"
#include "core/library.h"
#include "core/tagio.h"
#include "downloads.h"
#include "playlists.h"
#include "settings.h"
#include "ytdlp.h"

#include <QDateTime>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace Puls;

namespace
{

QByteArray run(const QString &program, const QStringList &arguments)
{
    QProcess process;
    process.start(program, arguments);
    process.waitForFinished(20000);
    return process.exitCode() == 0 ? process.readAllStandardOutput() : QByteArray("failed: ") + process.readAllStandardError();
}

QJsonObject video(const QString &id, const QString &title, const QString &channel, double seconds = 3.0)
{
    return {{"_type", "video"},
            {"id", id},
            {"title", title},
            {"channel", channel},
            {"duration", seconds},
            {"upload_date", "20240229"},
            {"description", "First line\nhttps://example.com/shop"},
            {"webpage_url", "https://www.youtube.com/watch?v=" + id}};
}

QJsonObject entry(const QString &id, const QString &title, const QString &channel, double seconds = 3.0)
{
    return {{"_type", "url"}, {"id", id}, {"url", "https://www.youtube.com/watch?v=" + id}, {"title", title}, {"channel", channel}, {"duration", seconds}};
}

} // namespace

class DownloadsTest : public QObject
{
    Q_OBJECT

    QTemporaryDir m_folder;
    QString m_videos = m_folder.filePath("videos");
    QString m_music = m_folder.filePath("music");
    std::unique_ptr<Settings> m_settings;
    std::unique_ptr<Database> m_database;
    std::unique_ptr<Library> m_library;
    std::unique_ptr<Downloads> m_downloads;
    std::unique_ptr<Playlists> m_playlists;

    void offer(const QString &id, const QJsonObject &info)
    {
        QFile file(m_videos + '/' + id + ".json");
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QJsonDocument(info).toJson());
    }
    void offer(const QJsonObject &info) { offer(info.value("id").toString(), info); }
    void offerList(const QString &id, const QString &title, const QJsonArray &entries)
    {
        offer(id, {{"_type", "playlist"}, {"id", id}, {"title", title}, {"channel", "Somebody"}, {"entries", entries}});
    }
    QVariant at(int row, Downloads::Role role) const { return m_downloads->data(m_downloads->index(row), role); }
    int state(int row) const { return at(row, Downloads::StateRole).toInt(); }
    int number(int row) const { return at(row, Downloads::NumberRole).toInt(); }
    QVariant followed(int row, Playlists::Role role) const { return m_playlists->data(m_playlists->index(row), role); }
    QString followedDetail(int row) const { return followed(row, Playlists::DetailRole).toString(); }
    void deleteSong(const QString &path)
    {
        QVERIFY(QFile::remove(m_music + '/' + path));
        QTRY_VERIFY_WITH_TIMEOUT(!m_library->findByPath(path) && !m_library->isScanning(), 10000);
    }
    // Looks at all of them and waits until the songs are here, too.
    void checkPlaylists()
    {
        m_playlists->checkAll();
        QTRY_VERIFY_WITH_TIMEOUT(!m_playlists->isChecking() && m_downloads->pending() == 0, 10000);
        QTRY_VERIFY_WITH_TIMEOUT(!m_library->isScanning(), 10000);
    }
    QStringList files() const
    {
        QStringList files;
        QDirIterator iterator(m_music, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
        while (iterator.hasNext()) {
            files.append(QDir(m_music).relativeFilePath(iterator.next()));
        }
        files.sort();
        return files;
    }
    static int leftovers()
    {
        return static_cast<int>(QDir(qEnvironmentVariable("PULS_HOME") + "/cache/downloads").entryList(QDir::AllEntries | QDir::NoDotAndDotDot).size());
    }
    void putSong(const QString &path, const TagChanges &tags)
    {
        const QString file = m_music + '/' + path;
        QDir().mkpath(QFileInfo(file).path());
        QVERIFY(QFile::copy(m_videos + "/song.m4a", file));
        QCOMPARE(writeTags(file, tags), QString());
        QSignalSpy finished(m_library.get(), &Library::scanFinished);
        m_library->rescan();
        QVERIFY(finished.wait(10000));
    }

private slots:
    void initTestCase()
    {
        qputenv("PULS_HOME", m_folder.filePath("home").toUtf8());
        qputenv("PULS_YTDLP", QFINDTESTDATA("tests/fake-yt-dlp").toUtf8());
        qputenv("FAKE_VIDEOS", m_videos.toUtf8());
        qputenv("PULS_PREVIEWS", ("file://" + m_videos + "/pictures").toUtf8());
        QDir().mkpath(m_videos);
        QCOMPARE(run("ffmpeg", {"-v", "error", "-f", "lavfi", "-i", "sine=f=440:d=3", "-ac", "2", m_videos + "/song.m4a"}), QByteArray());
    }
    void init()
    {
        QDir().mkpath(m_music);
        m_settings = std::make_unique<Settings>(nullptr);
        m_settings->setDownloadFolder({});
        m_settings->setSplitPlaylists(true);
        m_database = std::make_unique<Database>(":memory:");
        m_library = std::make_unique<Library>(*m_database);
        QSignalSpy finished(m_library.get(), &Library::scanFinished);
        m_library->setRoot(m_music);
        QVERIFY(finished.wait(10000));
        m_downloads = std::make_unique<Downloads>(*m_library, *m_settings, nullptr);
        m_playlists = std::make_unique<Playlists>(*m_database, *m_library, *m_downloads, *m_settings, nullptr);
    }
    void cleanup()
    {
        m_playlists.reset();
        m_downloads.reset();
        m_library.reset();
        m_database.reset();
        m_settings.reset();
        QVERIFY(QDir(m_music).removeRecursively());
        QTRY_COMPARE(leftovers(), 0);
    }

    void links()
    {
        QCOMPARE(Downloads::linksIn("nothing here, not even a.b/c"), QStringList());
        QCOMPARE(Downloads::linksIn("look (https://youtu.be/abcdefghijk?si=x), and www.youtube.com/watch?v=abcdefghij2."),
                 QStringList({"https://youtu.be/abcdefghijk?si=x", "https://www.youtube.com/watch?v=abcdefghij2"}));
        QCOMPARE(Downloads::linksIn("https://soundcloud.com/a/b\nhttps://soundcloud.com/a/b\nmusic.youtube.com/watch?v=abcdefghijk&list=RDAMVM1"),
                 QStringList({"https://soundcloud.com/a/b", "https://music.youtube.com/watch?v=abcdefghijk&list=RDAMVM1"}));
        QCOMPARE(Downloads::linksIn("https://notyoutube.com.evil.example/x"), QStringList({"https://notyoutube.com.evil.example/x"}));
    }

    void names()
    {
        QCOMPARE(Downloads::safeName("AC/DC: \"Back\" <in> Black? | *", 100), QString("AC_DC_ _Back_ _in_ Black_ _ _"));
        QCOMPARE(Downloads::safeName("...hidden...", 100), QString("hidden"));
        QCOMPARE(Downloads::safeName("..", 100), QString("_"));
        QCOMPARE(Downloads::safeName("../../etc/passwd", 100), QString("_.._etc_passwd"));
        const QString smiles = QString::fromUtf8("😀").repeated(100);
        const QString shortened = Downloads::safeName(smiles, 50);
        QCOMPARE(shortened.toUtf8().size(), 48);
        QVERIFY(shortened.isValidUtf16());
        // The way the user's other downloads are called.
        QCOMPARE(Downloads::fileNameFor(video("x", "Skip the Use - Nameless World", "Skip the Use")), QString("Skip the Use - Nameless World [(Skip the Use)]"));
        QCOMPARE(Downloads::fileNameFor(video("x", "The Night King", "Ramin Djawadi - Topic")), QString("The Night King [(Ramin Djawadi)]"));
    }

    void tags()
    {
        TagChanges tags = Downloads::tagsFor(video("abcdefghijk", "Skip The Use - Nameless World (Clip officiel)", "SkipTheUseVEVO"));
        QCOMPARE(tags.title, QString("Nameless World"));
        QCOMPARE(tags.artist, QString("Skip The Use"));
        QCOMPARE(tags.album, QString("SkipTheUseVEVO"));
        QCOMPARE(tags.year, QString("20240229"));
        QCOMPARE(tags.comment, QString("https://www.youtube.com/watch?v=abcdefghijk"));
        QCOMPARE(tags.description, QString("First line\nhttps://example.com/shop"));

        tags = Downloads::tagsFor(video("abcdefghijk", "Halo Theme Song Original", "Katlan Youssef"));
        QCOMPARE(tags.title, QString("Halo Theme Song Original"));
        QCOMPARE(tags.artist, QString("Katlan Youssef"));

        // What tells versions apart stays.
        QCOMPARE(Downloads::tagsFor(video("x", "A – B (Live at Wembley) [Official Music Video] (4K)", "C")).title, QString("B (Live at Wembley)"));
        QCOMPARE(Downloads::tagsFor(video("x", "A - B (Video Game Remix)", "C")).title, QString("B (Video Game Remix)"));
        QCOMPARE(Downloads::tagsFor(video("x", "(Official Video)", "C")).title, QString("(Official Video)"));

        QJsonObject music = video("abcdefghijk", "The Night King", "Ramin Djawadi - Topic");
        music.insert("track", "The Night King");
        music.insert("artists", QJsonArray{"Ramin Djawadi", "Somebody Else"});
        music.insert("album", "Game of Thrones: Season 8");
        music.insert("release_date", "20190519");
        tags = Downloads::tagsFor(music);
        QCOMPARE(tags.title, QString("The Night King"));
        QCOMPARE(tags.artist, QString("Ramin Djawadi, Somebody Else"));
        QCOMPARE(tags.album, QString("Game of Thrones: Season 8"));
        QCOMPARE(tags.year, QString("20190519"));
    }

    void oneSong()
    {
        // A wide picture and only an old preview with bars: the bars go, the rest stays whole.
        QImage preview(480, 360, QImage::Format_RGB32);
        preview.fill(Qt::black);
        for (int y = 45; y < 315; ++y) {
            for (int x = 0; x < 480; ++x) {
                preview.setPixel(x, y, qRgb(200, 80, 40));
            }
        }
        QDir().mkpath(m_videos + "/pictures/onesong0001");
        QVERIFY(preview.save(m_videos + "/pictures/onesong0001/hqdefault.jpg", "JPG", 95));
        offer(video("onesong0001", "Alan Walker - Faded (Official Video)", "Alan Walker"));
        putSong("Klid/other.m4a", {.title = "Other"});
        const QDateTime other = QFileInfo(m_music + "/Klid/other.m4a").lastModified();
        const QDateTime before = QDateTime::currentDateTime();

        QCOMPARE(m_downloads->add("https://youtu.be/onesong0001?si=tracking"), 1);
        QCOMPARE(m_downloads->rowCount(), 1);
        QCOMPARE(m_downloads->pending(), 1);
        QTRY_COMPARE_WITH_TIMEOUT(state(0), int(Downloads::Done), 10000);
        QCOMPARE(files(), QStringList({"Alan Walker - Faded (Official Video) [(Alan Walker)].m4a", "Klid/other.m4a"}));
        QTRY_VERIFY(at(0, Downloads::TrackRole).toDouble() > 0);

        const Track *track = m_library->track(at(0, Downloads::TrackRole).toLongLong());
        QCOMPARE(track->title, QString("Faded"));
        QCOMPARE(track->artist, QString("Alan Walker"));
        QCOMPARE(track->year, 2024);
        QCOMPARE(track->youtubeId, QString("onesong0001"));
        const QString file = m_library->absolutePath(*track);
        QVERIFY(QFileInfo(file).lastModified() >= before.addSecs(-1)); // new songs belong to the top
        const QImage cover = QImage::fromData(readCover(file));
        QCOMPARE(cover.size(), QSize(480, 270));
        QCOMPARE(QFileInfo(m_music + "/Klid/other.m4a").lastModified(), other);
        // YouTube was asked once.
        QFile calls(m_videos + "/calls.txt");
        QVERIFY(calls.open(QIODevice::ReadOnly));
        QVERIFY(calls.readAll().trimmed().split('\n').last().contains("--load-info-json"));

        // The same link in another form.
        QCOMPARE(m_downloads->add("https://music.youtube.com/watch?v=onesong0001&list=PLx"), 1);
        QCOMPARE(state(0), int(Downloads::Known));
        QCOMPARE(m_downloads->pending(), 0);
        QCOMPARE(files().size(), 2);
        m_downloads->accept(number(0));
        QTRY_COMPARE_WITH_TIMEOUT(state(0), int(Downloads::Done), 10000);
        QVERIFY(files().contains("Alan Walker - Faded (Official Video) [(Alan Walker)] (2).m4a"));

        m_downloads->clearFinished();
        QCOMPARE(m_downloads->rowCount(), 0);
    }

    void sameSongElsewhere()
    {
        putSong("Alan/old.m4a", {.title = "Faded", .artist = "Alan Walker"});
        offer(video("another0001", "Alan Walker - Faded [Official Audio]", "NCS", 5.0));
        offer(video("another0002", "Alan Walker - Faded (Restrung)", "NCS"));
        offer(video("another0003", "Alan Walker - Faded", "NCS", 9.0));
        QCOMPARE(m_downloads->add("https://youtu.be/another0001 https://youtu.be/another0002 https://youtu.be/another0003"), 3);
        QTRY_COMPARE_WITH_TIMEOUT(m_downloads->pending(), 0, 10000);
        QCOMPARE(state(0), int(Downloads::Known)); // the same words and nearly the same length
        QVERIFY2(at(0, Downloads::DetailRole).toString().contains("in the folder Alan"), qPrintable(at(0, Downloads::DetailRole).toString()));
        QCOMPARE(state(1), int(Downloads::Done)); // another version
        QCOMPARE(state(2), int(Downloads::Done)); // much longer
    }

    void playlist()
    {
        putSong("have.m4a", {.title = "Something", .comment = "https://www.youtube.com/watch?v=list0000001"});
        putSong("similar.m4a", {.title = "Vance Joy - Riptide"});
        QJsonArray entries{entry("list0000001", "Have it", "A"), entry("list0000002", "New one", "B - Topic"),
                           entry("list0000003", "[Private video]", {}),
                           entry("list0000004", "Vance Joy - 'Riptide' Official Video", "Vance Joy"),
                           entry("list0000005", "New two", "C"), entry("list0000002", "New one", "B - Topic")};
        entries[3] = entry("list0000004", "Vance Joy - 'Riptide' (Official Video)", "Vance Joy");
        offerList("PLsmall", "My: list", entries);
        offer(video("list0000002", "New one", "B - Topic"));
        offer(video("list0000005", "New two", "C"));
        m_settings->setDownloadFolder("Mix");
        QCOMPARE(m_downloads->add("https://www.youtube.com/playlist?list=PLsmall"), 1);
        QTRY_COMPARE_WITH_TIMEOUT(m_downloads->rowCount(), 4, 10000);
        QVERIFY(at(0, Downloads::IsListRole).toBool());
        QCOMPARE(at(0, Downloads::TitleRole).toString(), QString("My: list"));
        QTRY_COMPARE_WITH_TIMEOUT(state(0), int(Downloads::Done), 10000);
        QCOMPARE(files(), QStringList({"Mix/My_ list/New one [(B)].m4a", "Mix/My_ list/New two [(C)].m4a", "have.m4a", "similar.m4a"}));
        QCOMPARE(state(1), int(Downloads::Done));
        QCOMPARE(state(2), int(Downloads::Known));
        QCOMPARE(state(3), int(Downloads::Done));
        QTRY_VERIFY(m_library->findByYoutubeId("list0000005") && m_library->findByYoutubeId("list0000002"));

        // Once more: nothing to do.
        m_downloads->clearFinished();
        QCOMPARE(m_downloads->add("https://www.youtube.com/playlist?list=PLsmall"), 1);
        QTRY_COMPARE_WITH_TIMEOUT(state(0), int(Downloads::Done), 10000);
        QCOMPARE(files().size(), 4);
        QCOMPARE(m_downloads->pending(), 0);
    }

    void longPlaylistAsks()
    {
        QJsonArray entries;
        for (int i = 0; i < 60; ++i) {
            const QString id = QStringLiteral("long%1").arg(i, 7, 10, QLatin1Char('0'));
            entries.append(entry(id, QStringLiteral("Song number %1").arg(i), "A"));
            offer(video(id, QStringLiteral("Song number %1").arg(i), "A"));
        }
        offerList("PLlong", "Long", entries);
        QCOMPARE(m_downloads->add("https://www.youtube.com/playlist?list=PLlong"), 1);
        QTRY_COMPARE_WITH_TIMEOUT(m_downloads->rowCount(), 61, 10000);
        QCOMPARE(state(0), int(Downloads::Asking));
        QCOMPARE(m_downloads->pending(), 0);
        QTest::qWait(150);
        QCOMPARE(files(), QStringList());
        m_downloads->accept(number(0));
        QTRY_VERIFY_WITH_TIMEOUT(files().size() >= 2, 10000);
        m_downloads->cancel(number(0));
        QCOMPARE(state(0), int(Downloads::Cancelled));
        QTRY_COMPARE_WITH_TIMEOUT(m_downloads->pending(), 0, 10000); // what was being saved is allowed to finish
        const qsizetype done = files().size();
        QTest::qWait(300);
        QCOMPARE(files().size(), done);
        QVERIFY(done < 20);
    }

    void aVideoFromAPlaylist()
    {
        offer(video("fromlist001", "Only this one", "A"));
        offerList("PLoffered", "Offered", {entry("fromlist001", "Only this one", "A"), entry("fromlist002", "And this", "A")});
        offer(video("fromlist002", "And this", "A"));
        m_downloads->add("https://www.youtube.com/watch?v=fromlist001&list=PLoffered&index=1");
        QCOMPARE(at(0, Downloads::ListLinkRole).toString(), QString("https://www.youtube.com/playlist?list=PLoffered"));
        QTRY_COMPARE_WITH_TIMEOUT(state(0), int(Downloads::Done), 10000);
        QCOMPARE(files().size(), 1);
        QTRY_VERIFY(m_library->findByYoutubeId("fromlist001"));
        m_downloads->addList(number(0));
        QTRY_COMPARE_WITH_TIMEOUT(files().size(), 2, 10000);
        QTRY_COMPARE_WITH_TIMEOUT(state(0), int(Downloads::Done), 10000);

        // An endless mix is not offered.
        m_downloads->add("https://www.youtube.com/watch?v=fromlist009&list=RDfromlist009&start_radio=1");
        QCOMPARE(at(0, Downloads::ListLinkRole).toString(), QString());
    }

    void theSameSongTwice()
    {
        QJsonObject song = video("twicesong01", "Twice", "A");
        song.insert("wait", 1);
        offer(song);
        // One video written in four ways.
        QCOMPARE(m_downloads->add("https://youtu.be/twicesong01 https://www.youtube.com/watch?v=twicesong01&t=5 https://music.youtube.com/watch?v=twicesong01 "
                                  "https://www.youtube.com/shorts/twicesong01"), 4);
        QCOMPARE(m_downloads->rowCount(), 1);
        m_downloads->add("https://youtu.be/twicesong01"); // while it is being downloaded
        QCOMPARE(m_downloads->rowCount(), 1);
        bool asked = false;
        connect(m_downloads.get(), &Downloads::message, this, [&] {
            if (!asked) {
                asked = true;
                m_downloads->add("https://youtu.be/twicesong01"); // it is saved, but the library has not seen it yet
            }
        });
        QTRY_VERIFY_WITH_TIMEOUT(asked, 10000);
        QCOMPARE(m_downloads->rowCount(), 2);
        QCOMPARE(state(0), int(Downloads::Known));
        QCOMPARE(state(1), int(Downloads::Done));
        QCOMPARE(files().size(), 1);
        QTest::qWait(200);
        QCOMPARE(files().size(), 1);
    }

    // When the second video of a song is ready, the first one is not in the library yet.
    void twoVideosOfOneSong()
    {
        offer(video("official001", "Alan Walker - Faded (Official Video)", "NCS"));
        offer(video("lyrics00001", "Faded (Lyrics)", "Alan Walker - Topic"));
        offer(video("sideways001", "Alan Walker - Faded (Restrung)", "NCS"));
        m_downloads->add("https://youtu.be/official001 https://youtu.be/lyrics00001 https://youtu.be/sideways001");
        QTRY_COMPARE_WITH_TIMEOUT(m_downloads->pending(), 0, 10000);
        QCOMPARE(state(2), int(Downloads::Done));
        QCOMPARE(QSet<int>({state(0), state(1)}), QSet<int>({Downloads::Done, Downloads::Known}));
        QCOMPARE(files().size(), 2);
        const int known = state(0) == Downloads::Known ? 0 : 1;
        QVERIFY(at(known, Downloads::DetailRole).toString().startsWith("You probably have it already: “"));
        m_downloads->accept(number(known)); // unless both of them are wanted
        QTRY_COMPARE_WITH_TIMEOUT(state(known), int(Downloads::Done), 10000);
        QCOMPARE(files().size(), 3);
    }

    void tryingAgainAfterwards()
    {
        // It did not work at first, then the song came from somewhere else.
        offer("laterson001", {{"error", "[youtube] laterson001: Something went wrong"}});
        m_downloads->add("https://youtu.be/laterson001");
        QTRY_COMPARE_WITH_TIMEOUT(state(0), int(Downloads::Failed), 10000);
        offer(video("laterson001", "Later", "A"));
        putSong("Rock/later.m4a", {.title = "Whatever", .comment = "https://www.youtube.com/watch?v=laterson001"});
        m_downloads->retry(number(0));
        QTRY_COMPARE_WITH_TIMEOUT(state(0), int(Downloads::Known), 10000);
        QCOMPARE(at(0, Downloads::DetailRole).toString(), QString("You already have it in the folder Rock"));
        QCOMPARE(files().size(), 1);

        // Or two rows are after the same video at the same time.
        offer("laterson002", {{"error", "[youtube] laterson002: Something went wrong"}});
        m_downloads->add("https://youtu.be/laterson002");
        QTRY_COMPARE_WITH_TIMEOUT(state(0), int(Downloads::Failed), 10000);
        QJsonObject slow = video("laterson002", "Later two", "A");
        slow.insert("wait", 1);
        offer(slow);
        const int first = number(0);
        m_downloads->add("https://youtu.be/laterson002");
        QCOMPARE(m_downloads->rowCount(), 3);
        m_downloads->retry(first);
        QTRY_COMPARE_WITH_TIMEOUT(m_downloads->pending(), 0, 10000);
        QCOMPARE(state(0), int(Downloads::Done));
        QCOMPARE(state(1), int(Downloads::Known));
        QCOMPARE(files().size(), 2);
    }

    // At the start nobody knows yet what is in the library.
    void waitsForTheLibrary()
    {
        putSong("have.m4a", {.title = "Whatever", .comment = "https://www.youtube.com/watch?v=earlysong01"});
        offer(video("earlysong01", "Early", "A"));
        offer(video("earlysong02", "Early two", "A"));
        Database database(":memory:");
        Library library(database);
        Downloads downloads(library, *m_settings, nullptr);
        library.setRoot(m_music);
        QVERIFY(library.isScanning());
        QCOMPARE(downloads.add("https://youtu.be/earlysong01 https://youtu.be/earlysong02"), 2);
        QTRY_COMPARE_WITH_TIMEOUT(downloads.pending(), 0, 10000);
        QCOMPARE(downloads.data(downloads.index(0), Downloads::StateRole).toInt(), int(Downloads::Known));
        QCOMPARE(downloads.data(downloads.index(1), Downloads::StateRole).toInt(), int(Downloads::Done));
        QCOMPARE(files().size(), 2);
    }

    void libraryThatGoesAway()
    {
        QJsonObject slow = video("awaysong001", "Away", "A");
        slow.insert("wait", 1);
        offer(slow);
        putSong("have.m4a", {.title = "Whatever"});
        m_settings->setDownloadFolder("Mix");
        m_downloads->add("https://youtu.be/awaysong001");
        QTRY_VERIFY_WITH_TIMEOUT(at(0, Downloads::ProgressRole).toDouble() > 0.9, 10000);
        QVERIFY(QDir().rename(m_music, m_music + "-away"));
        QTRY_COMPARE_WITH_TIMEOUT(state(0), int(Downloads::Failed), 10000);
        QCOMPARE(at(0, Downloads::DetailRole).toString(), QString("The music folder is not available now."));
        QVERIFY(!QDir(m_music).exists()); // nothing may be put where the disk used to be
        QTRY_VERIFY(!m_library->isAvailable());
        m_downloads->retry(number(0));
        QTest::qWait(200);
        QCOMPARE(state(0), int(Downloads::Waiting));
        QVERIFY(QDir().rename(m_music + "-away", m_music));
        QTRY_COMPARE_WITH_TIMEOUT(state(0), int(Downloads::Done), 15000); // goes on by itself
        QCOMPARE(files(), QStringList({"Mix/Away [(A)].m4a", "have.m4a"}));
    }

    // On a phone these would be the same names.
    void namesThatDifferOnlyInCase()
    {
        putSong("mix/song [(a)].m4a", {.title = "Something else"});
        offer(video("casesong001", "SONG", "A"));
        m_settings->setDownloadFolder("MIX");
        m_downloads->add("https://youtu.be/casesong001");
        QTRY_COMPARE_WITH_TIMEOUT(state(0), int(Downloads::Done), 10000);
        QCOMPARE(files(), QStringList({"mix/SONG [(A)] (2).m4a", "mix/song [(a)].m4a"}));
        QTRY_VERIFY(at(0, Downloads::TrackRole).toDouble() > 0);
    }

    void cancelAndTryAgain()
    {
        QJsonObject slow = video("slowsong001", "Slow", "A");
        slow.insert("wait", 30);
        offer(slow);
        m_downloads->add("https://youtu.be/slowsong001");
        QTRY_VERIFY_WITH_TIMEOUT(at(0, Downloads::ProgressRole).toDouble() > 0.9, 10000);
        QVERIFY(at(0, Downloads::DetailRole).toString().startsWith("Downloading"));
        m_downloads->cancel(number(0));
        QCOMPARE(state(0), int(Downloads::Cancelled));
        QCOMPARE(leftovers(), 0);
        QCOMPARE(files(), QStringList());
        slow.remove("wait");
        offer(slow);
        m_downloads->retry(number(0));
        QTRY_COMPARE_WITH_TIMEOUT(state(0), int(Downloads::Done), 10000);

        // Closing the player in the middle leaves nothing behind either.
        slow = video("slowsong002", "Slow two", "A");
        slow.insert("wait", 30);
        offer(slow);
        m_downloads->add("https://youtu.be/slowsong002");
        QTRY_VERIFY_WITH_TIMEOUT(at(0, Downloads::ProgressRole).toDouble() > 0.9, 10000);
        QElapsedTimer timer;
        timer.start();
        m_playlists.reset();
        m_downloads.reset();
        QVERIFY(timer.elapsed() < 1000);
        QCOMPARE(files().size(), 1);
    }

    void installCommand()
    {
        const QByteArray path = qgetenv("PATH");
        const auto commandWith = [](const QString &manager) {
            QTemporaryDir programs;
            QFile program(programs.filePath(manager));
            const bool made = program.open(QFile::WriteOnly) && program.setPermissions(QFile::ReadOwner | QFile::ExeOwner);
            qputenv("PATH", programs.path().toUtf8());
            return made ? YtDlp::installCommand() : QString();
        };
        const QStringList commands{commandWith("pacman"), commandWith("dnf"), commandWith("zypper"), commandWith("apt"), commandWith("something")};
        qputenv("PATH", path);
        QVERIFY(commands[0].startsWith("sudo pacman "));
        QVERIFY(commands[1].startsWith("sudo dnf "));
        QVERIFY(commands[2].startsWith("sudo zypper "));
        QVERIFY(commands[3].startsWith("sudo apt "));
        QVERIFY(commands[4].startsWith("mkdir "));
    }

    void denoOutsideOfPath()
    {
        const QByteArray home = qgetenv("HOME"), path = qgetenv("PATH"), ytDlp = qgetenv("PULS_YTDLP");
        QTemporaryDir person;
        const QString folder = person.filePath(".local/bin/");
        QVERIFY(QDir().mkpath(folder));
        for (const QString &name : {folder + "deno", folder + "echo"}) {
            QFile program(name);
            QVERIFY(program.open(QFile::WriteOnly) && program.write("#!/bin/sh\necho \"$@\"\n") > 0);
            QVERIFY(program.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        }
        qputenv("HOME", person.path().toUtf8());
        qputenv("PATH", "/nowhere");
        qputenv("PULS_YTDLP", (folder + "echo").toUtf8());
        QProcess process;
        YtDlp::start(process, {"link"});
        const bool finished = process.waitForFinished(10000);
        qputenv("HOME", home);
        qputenv("PATH", path);
        qputenv("PULS_YTDLP", ytDlp);
        QVERIFY(finished);
        QVERIFY(process.readAllStandardOutput().trimmed().endsWith(("--js-runtimes deno:" + folder + "deno link").toUtf8()));
    }

    void failures()
    {
        QSignalSpy messages(m_downloads.get(), &Downloads::message);
        QCOMPARE(m_downloads->add("no link at all"), 0);
        offer("private0001", {{"error", "[youtube] private0001: Private video. Sign in if you've been granted access to this video"}});
        m_downloads->add("https://youtu.be/private0001 https://youtu.be/missing0001");
        QTRY_COMPARE_WITH_TIMEOUT(m_downloads->pending(), 0, 10000);
        QCOMPARE(state(0), int(Downloads::Failed));
        QCOMPARE(at(0, Downloads::DetailRole).toString(), QString("The video is private."));
        QCOMPARE(at(1, Downloads::DetailRole).toString(), QString("The video is no longer on YouTube."));
        QCOMPARE(files(), QStringList());

        const QByteArray program = qgetenv("PULS_YTDLP");
        qputenv("PULS_YTDLP", "/nowhere/yt-dlp");
        m_downloads->add("https://youtu.be/missing0002");
        qputenv("PULS_YTDLP", program);
        QCOMPARE(messages.last().first().toString(), YtDlp::missing());
        QCOMPARE(m_downloads->rowCount(), 2);
        QVERIFY(YtDlp::explain("ERROR: [x] y: something\nnever seen").contains("something"));
        QVERIFY(!YtDlp::explain({}).isEmpty());

        // Only what is sure never to work may be given up for good.
        QVERIFY(YtDlp::isFinal("ERROR: [youtube] x: Private video. Sign in if you've been granted access"));
        QVERIFY(YtDlp::isFinal("ERROR: [youtube] x: Video unavailable. The uploader has not made this video available in your country"));
        QVERIFY(!YtDlp::isFinal("ERROR: [youtube] x: Video unavailable. This content isn't available, try again later."));
        QVERIFY(YtDlp::isFinal("ERROR: [youtube] x: Video unavailable. It was removed following a copyright removal request by a third party"));
        QVERIFY(!YtDlp::isFinal("ERROR: [youtube] x: Video unavailable"));
        QVERIFY(!YtDlp::isFinal("ERROR: HTTP Error 503: Service Unavailable"));
        QVERIFY(!YtDlp::isFinal("ERROR: something never seen"));
        QVERIFY(!YtDlp::isFinal({}));
    }

    void followingAPlaylist()
    {
        putSong("a.m4a", {.title = "Not from the playlist"});
        putSong("have.m4a", {.title = "Something", .comment = "https://www.youtube.com/watch?v=follow00001"});
        for (const char *id : {"follow00001", "follow00002", "follow00003", "follow00004"}) {
            offer(video(id, QString("Song ") + id, "A"));
        }
        const auto song = [](const QString &id) { return entry(id, "Song " + id, "A"); };
        QJsonObject live = song("follow00009");
        live.insert("live_status", "is_live");
        live.insert("duration", QJsonValue::Null);
        offerList("PLfollowed", "Drive: 2024", {song("follow00001"), song("follow00002"), live});

        QSignalSpy messages(m_downloads.get(), &Downloads::message);
        QCOMPARE(m_playlists->add("https://music.youtube.com/playlist?list=PLfollowed&si=tracking", {}, true), QString());
        QCOMPARE(m_playlists->count(), 1);
        QVERIFY(followed(0, Playlists::BusyRole).toBool());
        QTRY_VERIFY_WITH_TIMEOUT(!m_playlists->isChecking(), 10000);
        QCOMPARE(followed(0, Playlists::NameRole).toString(), QString("Drive: 2024"));
        QCOMPARE(followed(0, Playlists::FolderRole).toString(), QString("Drive_ 2024"));
        QVERIFY2(followedDetail(0).startsWith("Drive_ 2024  ·  checked today at ") && followedDetail(0).endsWith("  ·  new songs: 1"), qPrintable(followedDetail(0)));
        QTRY_COMPARE_WITH_TIMEOUT(state(0), int(Downloads::Done), 10000);
        const QString second = "Drive_ 2024/Song follow00002 [(A)].m4a";
        QCOMPARE(files(), QStringList({second, "a.m4a", "have.m4a"}));
        QCOMPARE(messages.count(), 1);
        QTRY_VERIFY(m_library->findByYoutubeId("follow00002"));

        // Nothing new: not even a row or a message.
        m_downloads->clearFinished();
        checkPlaylists();
        QCOMPARE(m_downloads->count(), 0);
        QCOMPARE(messages.count(), 1);
        QVERIFY(followedDetail(0).endsWith("  ·  nothing new"));

        // The user deletes two songs, somebody adds one. The deleted ones stay deleted.
        deleteSong(second);
        deleteSong("have.m4a");
        offerList("PLfollowed", "Renamed", {song("follow00001"), song("follow00002"), song("follow00003")});
        checkPlaylists();
        QCOMPARE(files(), QStringList({"Drive_ 2024/Song follow00003 [(A)].m4a", "a.m4a"})); // where the others are
        QCOMPARE(followed(0, Playlists::NameRole).toString(), QString("Renamed"));

        // The same after a restart, now into another folder.
        m_playlists->setFolder(0, "Elsewhere");
        m_playlists = std::make_unique<Playlists>(*m_database, *m_library, *m_downloads, *m_settings, nullptr);
        QCOMPARE(m_playlists->count(), 1);
        QVERIFY(followedDetail(0).startsWith("Elsewhere  ·  checked today at "));
        offerList("PLfollowed", "Renamed", {song("follow00004"), song("follow00001"), song("follow00002"), song("follow00003")});
        checkPlaylists();
        QCOMPARE(files(), QStringList({"Drive_ 2024/Song follow00003 [(A)].m4a", "Elsewhere/Song follow00004 [(A)].m4a", "a.m4a"}));

        // Its songs can be had again when somebody asks for them.
        m_downloads->add("https://youtu.be/follow00002");
        QTRY_VERIFY_WITH_TIMEOUT(files().contains("Song follow00002 [(A)].m4a"), 10000);

        m_playlists->remove(0);
        QCOMPARE(m_playlists->count(), 0);
        QCOMPARE(files().size(), 4);
        QCOMPARE(Playlists(*m_database, *m_library, *m_downloads, *m_settings, nullptr).count(), 0);
        Statement left = m_database->prepare("SELECT COUNT(*) FROM followed_songs");
        QVERIFY(left.step());
        QCOMPARE(left.integer(0), 0);
    }

    void whatCannotBeFollowed()
    {
        QVERIFY(!m_playlists->add("nothing", {}, true).isEmpty());
        QCOMPARE(m_playlists->add("https://youtu.be/dQw4w9WgXcQ", {}, true), QString("This link leads to a single video, not to a playlist"));
        const QString endless = m_playlists->add("https://www.youtube.com/watch?v=dQw4w9WgXcQ&list=RDdQw4w9WgXcQ", {}, true);
        QVERIFY(endless.startsWith("Endless mixes"));
        QCOMPARE(m_playlists->add("https://www.youtube.com/playlist?list=WL", {}, true), endless);
        QCOMPARE(m_playlists->count(), 0);

        offer("PLprivate", {{"error", "[youtube:tab] PLprivate: YouTube said: The playlist does not exist."}});
        QCOMPARE(m_playlists->add("https://www.youtube.com/watch?v=dQw4w9WgXcQ&list=PLprivate", {}, true), QString());
        QCOMPARE(m_playlists->add("https://www.youtube.com/playlist?list=PLprivate", {}, true), QString("This playlist is here already"));
        offer("some-song", {{"_type", "video"}, {"title", "Some song"}});
        QCOMPARE(m_playlists->add("https://example.com/some-song", "Mix", false), QString());
        QTRY_VERIFY_WITH_TIMEOUT(!m_playlists->isChecking(), 10000);
        QVERIFY(followed(0, Playlists::FailedRole).toBool());
        QCOMPARE(followedDetail(0), QString("The playlist does not exist or is private."));
        QCOMPARE(followedDetail(1), QString("This link does not lead to a playlist"));
        QCOMPARE(m_downloads->count(), 0);

        // It works as soon as the playlist is public.
        offerList("PLprivate", "Now public", {});
        m_playlists->check(0);
        QTRY_VERIFY_WITH_TIMEOUT(!m_playlists->isChecking(), 10000);
        QVERIFY(!followed(0, Playlists::FailedRole).toBool());
        QCOMPARE(followed(0, Playlists::NameRole).toString(), QString("Now public"));

        // Taken away in the middle of a look.
        QJsonObject slow{{"_type", "playlist"}, {"title", "Slow"}, {"entries", QJsonArray()}, {"wait_info", 30}};
        offer("PLslow", slow);
        QCOMPARE(m_playlists->add("https://www.youtube.com/playlist?list=PLslow", {}, true), QString());
        QTRY_COMPARE(followedDetail(2), QString("Checking what is new…"));
        m_playlists->check(1);
        QCOMPARE(followedDetail(1), QString("Waiting"));
        m_playlists->remove(2);
        QTRY_VERIFY_WITH_TIMEOUT(!m_playlists->isChecking(), 5000); // the others go on

        const QByteArray program = qgetenv("PULS_YTDLP");
        qputenv("PULS_YTDLP", "/nowhere/yt-dlp");
        m_playlists->check(0);
        qputenv("PULS_YTDLP", program);
        QCOMPARE(followedDetail(0), YtDlp::missing());
        QVERIFY(!m_playlists->isChecking());
    }

    void followingALongPlaylist()
    {
        QJsonArray entries;
        for (int i = 0; i < 55; ++i) {
            const QString id = QStringLiteral("big%1").arg(i, 8, 10, QLatin1Char('0'));
            entries.append(entry(id, QStringLiteral("Song number %1").arg(i), "A"));
            offer(video(id, QStringLiteral("Song number %1").arg(i), "A"));
        }
        offerList("PLbig", "Big", entries);
        QCOMPARE(m_playlists->add("https://www.youtube.com/playlist?list=PLbig", "Mix", false), QString());
        QTRY_COMPARE_WITH_TIMEOUT(m_downloads->rowCount(), 56, 10000);
        QCOMPARE(state(0), int(Downloads::Asking));
        QVERIFY(followedDetail(0).endsWith("new songs: 55"));

        // Asked twice is not asked better.
        checkPlaylists();
        QCOMPARE(m_downloads->rowCount(), 56);
        QVERIFY(followedDetail(0).endsWith("new songs: 55"));

        // The player ends in the middle. The next time it goes on without asking again.
        m_downloads->accept(number(0));
        QTRY_VERIFY_WITH_TIMEOUT(files().size() >= 2, 10000);
        m_playlists.reset();
        m_downloads.reset();
        QTRY_VERIFY_WITH_TIMEOUT(!m_library->isScanning(), 10000);
        const qsizetype before = files().size();
        QVERIFY(before < 20);
        m_downloads = std::make_unique<Downloads>(*m_library, *m_settings, nullptr);
        m_playlists = std::make_unique<Playlists>(*m_database, *m_library, *m_downloads, *m_settings, nullptr);
        m_playlists->checkAll();
        QTRY_VERIFY_WITH_TIMEOUT(files().size() > before, 10000);
        QCOMPARE(state(0), int(Downloads::Loading));
        m_downloads->cancel(number(0));
        QTRY_COMPARE_WITH_TIMEOUT(m_downloads->pending(), 0, 10000);
    }

    // What failed for good is left alone the next time, the rest is tried again.
    void followedSongsThatFail()
    {
        putSong("similar.m4a", {.title = "Vance Joy - Riptide"});
        offerList("PLfailing", "Failing", {entry("failing0001", "Private", "A"), entry("failing0002", "Unlucky", "A"),
                                           entry("failing0003", "Vance Joy - Riptide (Official Video)", "Vance Joy")});
        offer("failing0001", {{"error", "[youtube] failing0001: Private video. Sign in if you've been granted access to this video"}});
        offer("failing0002", {{"error", "[youtube] failing0002: Unable to download API page: timed out"}});
        QCOMPARE(m_playlists->add("https://www.youtube.com/playlist?list=PLfailing", {}, false), QString());
        QTRY_COMPARE_WITH_TIMEOUT(m_downloads->rowCount(), 4, 10000);
        QTRY_COMPARE_WITH_TIMEOUT(state(0), int(Downloads::Failed), 10000);
        QCOMPARE(state(3), int(Downloads::Known)); // offered once, somebody may want it anyway
        m_downloads->clearFinished();
        offer(video("failing0001", "Private", "A"));
        offer(video("failing0002", "Unlucky", "A"));
        checkPlaylists();
        QCOMPARE(m_downloads->rowCount(), 2);
        QCOMPARE(files(), QStringList({"Unlucky [(A)].m4a", "similar.m4a"}));
    }

    void realDownload()
    {
        if (qEnvironmentVariableIsEmpty("PULS_TEST_NETWORK")) {
            QSKIP("asks YouTube, so only on request (PULS_TEST_NETWORK=1)");
        }
        const QByteArray program = qgetenv("PULS_YTDLP");
        const QByteArray previews = qgetenv("PULS_PREVIEWS");
        qunsetenv("PULS_YTDLP");
        qunsetenv("PULS_PREVIEWS");
        const auto restore = qScopeGuard([&] {
            qputenv("PULS_YTDLP", program);
            qputenv("PULS_PREVIEWS", previews);
        });
        m_downloads->add("https://www.youtube.com/watch?v=jNQXAC9IVRw"); // 19 seconds, the first video there ever was
        QTRY_VERIFY_WITH_TIMEOUT(m_downloads->pending() == 0, 90000);
        QVERIFY2(state(0) == int(Downloads::Done), qPrintable(at(0, Downloads::DetailRole).toString()));
        QCOMPARE(files(), QStringList({"Me at the zoo [(jawed)].m4a"}));
        const QString file = m_music + '/' + files().front();
        qInfo().noquote() << run("ffprobe", {"-v", "error", "-show_entries", "stream=codec_name,profile,bit_rate,width,height:format=duration:format_tags", file});
        QTRY_VERIFY(m_library->findByYoutubeId("jNQXAC9IVRw"));
        const Track *track = m_library->findByYoutubeId("jNQXAC9IVRw");
        QCOMPARE(track->title, QString("Me at the zoo"));
        QCOMPARE(track->artist, QString("jawed"));
        const QImage cover = QImage::fromData(readCover(file));
        qInfo("cover: %d × %d", cover.width(), cover.height());
        QVERIFY(!cover.isNull());
        QVERIFY(std::abs(QFileInfo(file).lastModified().secsTo(QDateTime::currentDateTime())) < 90);
        const QString keep = qEnvironmentVariable("PULS_TEST_KEEP");
        if (!keep.isEmpty()) {
            QFile::remove(keep);
            QVERIFY(QFile::copy(file, keep));
        }
        QCOMPARE(m_downloads->add("https://youtu.be/jNQXAC9IVRw"), 1);
        QTRY_COMPARE(state(0), int(Downloads::Known));
    }

    void realPlaylist()
    {
        if (qEnvironmentVariableIsEmpty("PULS_TEST_NETWORK")) {
            QSKIP("asks YouTube, so only on request (PULS_TEST_NETWORK=1)");
        }
        const QByteArray program = qgetenv("PULS_YTDLP");
        const QByteArray previews = qgetenv("PULS_PREVIEWS");
        qunsetenv("PULS_YTDLP");
        qunsetenv("PULS_PREVIEWS");
        const auto restore = qScopeGuard([&] {
            qputenv("PULS_YTDLP", program);
            qputenv("PULS_PREVIEWS", previews);
        });
        const auto finish = [&] {
            m_downloads->add("https://www.youtube.com/playlist?list=PL6IaIsEjSbf96XFRuNccS_RuEXwNdsoEu"); // four videos, 25 minutes
            QTRY_VERIFY_WITH_TIMEOUT(state(0) >= int(Downloads::Done), 150000);
            qInfo().noquote() << at(0, Downloads::TitleRole).toString() << "|" << at(0, Downloads::DetailRole).toString();
            QCOMPARE(state(0), int(Downloads::Done));
        };
        finish();
        const QStringList first = files();
        qInfo().noquote() << first.join('\n');
        QCOMPARE(first.size(), 4);
        QTRY_COMPARE(m_library->count(), 4);
        for (const Track &track : m_library->tracks()) {
            QVERIFY(!track.youtubeId.isEmpty());
            QVERIFY(track.hasCover);
            QVERIFY(track.duration > 100'000);
        }
        m_downloads->clearFinished();
        finish();
        QCOMPARE(at(0, Downloads::DetailRole).toString(), QString("Everything is already in the library"));
        QCOMPARE(files(), first);
    }

    void unwritableFolder()
    {
        offer(video("nowrite0001", "Song", "A"));
        QDir().mkpath(m_music + "/locked");
        QFile::setPermissions(m_music + "/locked", QFile::ReadOwner | QFile::ExeOwner);
        m_settings->setDownloadFolder("locked");
        m_downloads->add("https://youtu.be/nowrite0001");
        QTRY_COMPARE_WITH_TIMEOUT(state(0), int(Downloads::Failed), 10000);
        QVERIFY(at(0, Downloads::DetailRole).toString().startsWith("The song cannot be saved"));
        QFile::setPermissions(m_music + "/locked", QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        QCOMPARE(files(), QStringList());
    }
};

QTEST_GUILESS_MAIN(DownloadsTest)
#include "tst_downloads.moc"
