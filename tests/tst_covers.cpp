#include "covers.h"

#include <QElapsedTimer>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QTemporaryDir>
#include <QTest>

#include <atomic>
#include <memory>

using namespace Puls;

namespace
{

// Not a raw string, moc would not find the class below it.
constexpr char kPage[] = "import QtQuick\n"
                         "Item {\n"
                         "    id: root\n"
                         "    property int round: 0\n"
                         "    Repeater {\n"
                         "        model: 150\n"
                         "        Image {\n"
                         "            required property int index\n"
                         "            asynchronous: true\n"
                         "            cache: false\n"
                         "            source: 'image://cover/' + index + '/' + root.round + '/blur'\n"
                         "        }\n"
                         "    }\n"
                         "}\n";

} // namespace

class CoversTest : public QObject
{
    Q_OBJECT

public:
    static void initMain() { qputenv("QT_QPA_PLATFORM", "offscreen"); }

private slots:
    // Qt Quick deletes a picture the moment it hears that it is finished. So that has to be said in the
    // thread the picture belongs to; the one that painted it would still be speaking of what is gone.
    void finishedIsSaidWhereThePictureLives()
    {
        const QTemporaryDir folder;
        CoverStore store(folder.path());
        CoverProvider provider(store);
        const std::unique_ptr<QQuickImageResponse> response(provider.requestImageResponse("0/none/blur", {}));
        QThread *thread = nullptr;
        connect(response.get(), &QQuickImageResponse::finished, response.get(), [&] { thread = QThread::currentThread(); }, Qt::DirectConnection);
        QTRY_COMPARE(thread, response->thread());
        const std::unique_ptr<QQuickTextureFactory> picture(response->textureFactory());
        QCOMPARE(picture->textureSize(), QSize(64, 36));
    }

    // Qt Quick keeps the provider when it goes in the middle of painting, so the store has to wait itself.
    void theStoreWaitsForItsPainters()
    {
        const QTemporaryDir folder;
        std::atomic<bool> started = false;
        std::atomic<bool> done = false;
        {
            CoverStore store(folder.path());
            store.paint(QRunnable::create([&] {
                started = true;
                QThread::msleep(50);
                done = true;
            }));
            QTRY_VERIFY(started);
        }
        QVERIFY(done);
    }

    // Fast scrolling: most pictures are not wanted any more before they are painted.
    void wantedAndCancelledAtOnce()
    {
        const QTemporaryDir folder;
        CoverStore store(folder.path());
        QQmlEngine engine;
        engine.addImageProvider("cover", new CoverProvider(store));
        QQmlComponent component(&engine);
        component.setData(kPage, QUrl());
        const std::unique_ptr<QObject> page(component.create());
        QVERIFY2(page, qPrintable(component.errorString()));
        const int seconds = qEnvironmentVariableIntValue("PULS_ABUSE_SECONDS");
        QElapsedTimer timer;
        timer.start();
        int round = 0;
        while (timer.elapsed() < (seconds > 0 ? seconds : 2) * 1000) {
            page->setProperty("round", ++round);
            QTest::qWait(round % 4);
        }
        qInfo("%d rounds", round);
    }
};

QTEST_MAIN(CoversTest)
#include "tst_covers.moc"
