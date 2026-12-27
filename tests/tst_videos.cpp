// Saves videos with a stand-in for yt-dlp, without the internet.
#include "settings.h"
#include "videolinks.h"
#include "videostore.h"

#include <QDateTime>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace Puls;

class VideosTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_folder;
    QString m_offer;
    QString m_videos;
    std::unique_ptr<Settings> m_settings;
    std::unique_ptr<VideoLinks> m_links;
    std::unique_ptr<VideoStore> m_store;

    void offer(const QString &id, const QJsonObject &info = {})
    {
        QFile file(m_offer + '/' + id + ".json");
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QJsonDocument(info).toJson());
    }
    void open()
    {
        m_store.reset();
        m_links = std::make_unique<VideoLinks>(*m_settings, nullptr);
        m_store = std::make_unique<VideoStore>(*m_links, *m_settings, m_videos, nullptr);
    }
    // Puts a video there that only looks large, seen that many days ago.
    void put(const QString &name, qint64 size, int days)
    {
        QDir().mkpath(m_videos);
        QFile file(m_videos + '/' + name);
        QVERIFY(file.open(QIODevice::WriteOnly) && file.resize(size));
        QVERIFY(file.setFileTime(QDateTime::currentDateTime().addDays(-days), QFileDevice::FileModificationTime));
    }
    QStringList files() const { return QDir(m_videos).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot, QDir::Name); }
    // How many times yt-dlp was started with this argument.
    int calls(const QString &argument) const
    {
        QFile file(m_offer + "/calls.txt");
        int count = 0;
        if (file.open(QIODevice::ReadOnly)) {
            for (const QByteArray &line : file.readAll().split('\n')) {
                count += QJsonDocument::fromJson(line).array().contains(argument);
            }
        }
        return count;
    }

private slots:
    void init()
    {
        m_folder = std::make_unique<QTemporaryDir>();
        m_offer = m_folder->filePath("offer");
        m_videos = m_folder->filePath("100%3 videos"); // nothing in the name of the folder may matter
        QDir().mkpath(m_offer);
        QFile film(m_offer + "/film.mp4");
        QVERIFY(film.open(QIODevice::WriteOnly) && film.write("the picture") > 0);
        qputenv("PULS_HOME", m_folder->filePath("home").toUtf8());
        qputenv("PULS_YTDLP", QFINDTESTDATA("tests/fake-yt-dlp").toUtf8());
        qputenv("FAKE_VIDEOS", m_offer.toUtf8());
        m_settings = std::make_unique<Settings>(nullptr);
        open();
    }
    void cleanup()
    {
        m_store.reset();
        m_links.reset();
        m_settings.reset();
        m_folder.reset();
    }

    void saving()
    {
        offer("-first_0001");
        offer("second00002");
        QCOMPARE(m_store->find("-first_0001"), QString());
        m_store->keep({"-first_0001", "second00002", "-first_0001", ""});
        QTRY_COMPARE_WITH_TIMEOUT(m_store->count(), 2, 10000);
        QCOMPARE(files(), QStringList({"-first_0001.1080.mp4", "second00002.1080.mp4"})); // and nothing unfinished
        QCOMPARE(m_store->find("-first_0001"), m_videos + "/-first_0001.1080.mp4");
        QCOMPARE(m_store->size(), 22.0);
        QCOMPARE(calls("--print"), 2); // YouTube is asked once for each
        QCOMPARE(calls("--load-info-json"), 2);

        // What is here is not saved again, not even after the next start.
        m_store->keep({"-first_0001"});
        open();
        QCOMPARE(m_store->count(), 2);
        m_store->keep({"second00002"});
        QTest::qWait(300);
        QCOMPARE(calls("--load-info-json"), 2);
    }

    void quality()
    {
        offer("quality0001");
        m_store->keep({"quality0001"});
        QTRY_COMPARE_WITH_TIMEOUT(m_store->count(), 1, 10000);

        m_settings->setVideoHeight(720); // the better one stays
        m_store->keep({"quality0001"});
        QTest::qWait(300);
        QCOMPARE(files(), QStringList({"quality0001.1080.mp4"}));
        QCOMPARE(calls("--print"), 1);

        m_settings->setVideoHeight(2160); // the old one plays until the better one is here
        QVERIFY(!m_store->find("quality0001").isEmpty());
        m_store->keep({"quality0001"});
        QTRY_COMPARE_WITH_TIMEOUT(files(), QStringList({"quality0001.2160.mp4"}), 10000);
        QCOMPARE(m_store->count(), 1);
        QCOMPARE(m_store->find("quality0001"), m_videos + "/quality0001.2160.mp4");
    }

    void space()
    {
        constexpr qint64 kGigabyte = 1'000'000'000;
        put("longago0001.1080.mp4", 4 * kGigabyte, 30);
        put("lastweek002.1080.webm", 4 * kGigabyte, 7);
        put("yesterday03.1080.mp4", 4 * kGigabyte, 1);
        put("notes.txt", 5, 100); // not ours
        m_settings->setVideoSpace(50);
        open();
        QCOMPARE(m_store->count(), 3);
        m_settings->setVideoSpace(10);
        QTest::qWait(100);
        QCOMPARE(m_store->count(), 3); // choosing a limit alone deletes nothing
        m_store->markSeen("longago0001");
        open(); // it is remembered
        offer("thenew00004");
        m_store->keep({"thenew00004"});
        QTRY_VERIFY_WITH_TIMEOUT(!m_store->find("thenew00004").isEmpty(), 10000);
        QCOMPARE(files(), QStringList({"longago0001.1080.mp4", "notes.txt", "thenew00004.1080.mp4", "yesterday03.1080.mp4"}));

        put("another0005.1080.mp4", 40 * kGigabyte, 300);
        m_settings->setVideoSpace(-1);
        open();
        offer("thenew00006");
        m_store->keep({"thenew00006"});
        QTRY_COMPARE_WITH_TIMEOUT(m_store->count(), 5, 10000);

        m_settings->setVideoSpace(0); // nothing new, but what is here still plays
        offer("thenew00007");
        m_store->keep({"thenew00007"});
        QTest::qWait(300);
        QCOMPARE(m_store->count(), 5);
        QVERIFY(!m_store->find("another0005").isEmpty());

        m_store->clear();
        QCOMPARE(m_store->count(), 0);
        QCOMPARE(m_store->size(), 0.0);
        QCOMPARE(files(), QStringList({"notes.txt"}));
    }

    void trouble()
    {
        offer("gone0000001", {{"error", "[youtube] gone0000001: Video unavailable. This video has been removed by the uploader"}});
        offer("limited0002", {{"error", "[youtube] limited0002: HTTP Error 429: Too Many Requests"}});
        offer("working0003");
        QTest::ignoreMessage(QtWarningMsg, "yt-dlp: [youtube] gone0000001: Video unavailable. This video has been removed by the uploader");
        QTest::ignoreMessage(QtWarningMsg, "yt-dlp: [youtube] limited0002: HTTP Error 429: Too Many Requests");
        m_store->keep({"gone0000001", "limited0002", "working0003"});
        QTRY_COMPARE_WITH_TIMEOUT(m_store->count(), 1, 10000);
        QVERIFY(m_links->find("gone0000001")->final);
        QVERIFY(!m_links->find("limited0002")->final);

        QVERIFY(QFile::remove(m_store->find("working0003"))); // by hand
        QCOMPARE(m_store->find("working0003"), QString());
        QCOMPARE(m_store->count(), 0);

        // The program ends in the middle.
        offer("slow0000004", {{"wait", 30}});
        m_store->keep({"slow0000004"});
        QTRY_COMPARE_WITH_TIMEOUT(calls("--load-info-json"), 2, 10000);
        QCOMPARE(files(), QStringList({".unfinished"}));
        open();
        QCOMPARE(files(), QStringList());
        QCOMPARE(m_store->count(), 0);
    }

    void realVideo()
    {
        if (qEnvironmentVariableIsEmpty("PULS_TEST_NETWORK")) {
            QSKIP("asks YouTube, so only on request (PULS_TEST_NETWORK=1)");
        }
        qunsetenv("PULS_YTDLP");
        m_store->keep({"jNQXAC9IVRw"}); // 19 seconds, the first video there ever was
        QTRY_COMPARE_WITH_TIMEOUT(m_store->count(), 1, 60000);
        const QString file = m_store->find("jNQXAC9IVRw");
        qInfo("%s, %.0f bytes", qPrintable(QFileInfo(file).fileName()), m_store->size());
        QProcess probe;
        probe.start("ffprobe", {"-v", "error", "-show_entries", "stream=codec_type", "-of", "csv=p=0", file});
        QVERIFY(probe.waitForFinished(10000));
        QCOMPARE(probe.readAllStandardOutput().trimmed(), QByteArray("video")); // without the sound
    }

    // Somebody who skips asks for the address of another video. What is to be saved must not get lost.
    void inTheWay()
    {
        offer("saveme00001");
        offer("skipped0002");
        QSignalSpy answered(m_links.get(), &VideoLinks::answered);
        m_store->keep({"saveme00001"});
        m_links->request("skipped0002", true);
        QTRY_COMPARE_WITH_TIMEOUT(m_store->count(), 1, 10000);
        QCOMPARE(answered.constFirst().constFirst().toString(), QString("skipped0002"));
        QVERIFY(!m_store->find("saveme00001").isEmpty());
        m_settings->setVideoHeight(480);
        QCOMPARE(m_links->find("skipped0002"), nullptr); // found for another quality
    }
};

QTEST_GUILESS_MAIN(VideosTest)
#include "tst_videos.moc"
