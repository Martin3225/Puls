// Drives the real window with a mouse and a keyboard. Needs a compositor with OpenGL; see
// scripts/ui-test.sh, which provides one that nobody sees.
#include "core/tagio.h"
#include "language.h"
#include "launch.h"
#include "mpris.h"
#include "services.h"
#include "songlist.h"
#include "tagform.h"

#include <QBuffer>
#include <QClipboard>
#include <QDBusConnection>
#include <QDir>
#include <QDragEnterEvent>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMimeData>
#include <QMutex>
#include <QOpenGLContext>
#include <QPalette>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QRandomGenerator>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QWheelEvent>

#include <array>
#include <functional>
#include <random>
#include <vector>

using namespace Puls;

class UiTest : public QObject
{
    Q_OBJECT

private:
    std::unique_ptr<Services> m_services;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    QQuickWindow *m_window = nullptr;
    QStringList m_warnings;
    QElapsedTimer m_clock;
    static UiTest *s_self;

    static void collect(QtMsgType type, const QMessageLogContext &, const QString &message)
    {
        fprintf(stderr, "%s\n", qPrintable(message));
        const bool expected = message.contains("QQuickImage: Cannot open"); // a video that is gone has no preview
        if (!expected && type != QtDebugMsg && type != QtInfoMsg && (message.contains(".qml") || message.contains("QML") || message.contains("hader"))) {
            s_self->m_warnings.append(message);
        }
    }

    // The topmost visible item with that text. Buttons go first: their tool tips say the same.
    QQuickItem *find(const QString &name)
    {
        QQuickItem *button = find(name, {"tip"}, m_window->contentItem());
        return button ? button : find(name, {"text", "title", "name", "placeholderText"}, m_window->contentItem());
    }
    QQuickItem *find(const QString &name, const QByteArrayList &properties, QQuickItem *from)
    {
        if (!from->isVisible() || from->opacity() == 0.0) {
            return nullptr;
        }
        for (const QByteArray &property : properties) {
            if (from->property(property).toString() == name && from->width() > 0) {
                return from;
            }
        }
        const auto children = from->childItems();
        for (auto child = children.crbegin(); child != children.crend(); ++child) {
            if (QQuickItem *found = find(name, properties, *child)) {
                return found;
            }
        }
        return nullptr;
    }
    QPoint centre(const QQuickItem *item) const { return item->mapToScene({item->width() / 2, item->height() / 2}).toPoint(); }
    bool click(const QString &name, Qt::MouseButton button = Qt::LeftButton)
    {
        QQuickItem *item = nullptr;
        if (!QTest::qWaitFor([&] { return (item = find(name)) != nullptr; }, 3000)) {
            qWarning("nothing called \"%s\"", qPrintable(name));
            return false;
        }
        const QPoint place = centre(item);
        QTest::mouseMove(m_window, place);
        QTest::qWait(30);
        QTest::mouseClick(m_window, button, {}, place);
        QTest::qWait(60);
        return true;
    }
    // The switch itself, the line around it has the same name.
    bool toggle(const QString &name)
    {
        const QQuickItem *item = find(name, {"name"}, m_window->contentItem());
        if (item) {
            QTest::mouseClick(m_window, Qt::LeftButton, {}, centre(item));
            QTest::qWait(60);
        }
        return item != nullptr;
    }
    void play()
    {
        if (m_services->player.trackId() == 0) {
            m_services->player.playTracks({m_services->library.tracks().front().id}, 0);
        } else if (!m_services->player.isPlaying()) {
            m_services->player.toggle();
        }
        QTRY_VERIFY(m_services->player.isPlaying());
        QTest::qWait(100);
    }
    // Everything under an item that has a certain property.
    static QList<QQuickItem *> having(const char *property, QQuickItem *from)
    {
        QList<QQuickItem *> found;
        if (from->property(property).isValid()) {
            found.append(from);
        }
        for (QQuickItem *child : from->childItems()) {
            found += having(property, child);
        }
        return found;
    }
    // Which of the pictures on the screen does not belong to the song that plays; empty when all do.
    QString wrongPicture() const
    {
        const Artwork &artwork = m_services->artwork;
        const QList<QQuickItem *> covers = having("shownHeight", m_window->contentItem());
        const QList<QQuickItem *> backdrops = having("shownBackdrop", m_window->contentItem());
        if (covers.isEmpty() || backdrops.isEmpty()) {
            return "nothing found";
        }
        for (const QQuickItem *view : covers) {
            const auto *slot = view->property("shown").value<QQuickItem *>();
            if (slot->property("cover").toString() != artwork.cover()) {
                return "cover " + slot->property("cover").toString() + " instead of " + artwork.cover();
            }
        }
        for (const QQuickItem *backdrop : backdrops) {
            if (backdrop->property("shownBackdrop").toString() != artwork.backdrop()) {
                return "backdrop " + backdrop->property("shownBackdrop").toString() + " instead of " + artwork.backdrop();
            }
        }
        return {};
    }
    // The list of songs, folders or whatever fills the page.
    QQuickItem *list() const
    {
        for (QQuickItem *item : having("cacheBuffer", m_window->contentItem())) {
            if (item->isVisible()) {
                return item;
            }
        }
        return nullptr;
    }
    // The large one beside the list.
    QQuickItem *cover() const
    {
        for (QQuickItem *item : having("shownHeight", m_window->contentItem())) {
            if (item->isVisible() && item->opacity() > 0.0) {
                return item;
            }
        }
        return nullptr;
    }
    // What is marked by the keyboard on the page that can be seen.
    QList<QQuickItem *> marks() const
    {
        QList<QQuickItem *> found;
        for (QQuickItem *item : having("marked", m_window->contentItem())) {
            if (item->isVisible() && item->property("marked").typeId() == QMetaType::Bool && item->property("marked").toBool()) {
                found.append(item);
            }
        }
        return found;
    }
    QString markedName() const
    {
        const QList<QQuickItem *> found = marks();
        return found.size() == 1 ? found.front()->property(found.front()->property("title").isValid() ? "title" : "name").toString() : QString::number(found.size());
    }
    QString page() const
    {
        for (const QQuickItem *item : having("showWindowButtons", m_window->contentItem())) {
            return item->property("page").toString();
        }
        return {};
    }
    // The menu of the song under the right button.
    bool openMenu(const QQuickItem *item)
    {
        if (!item) {
            return false;
        }
        QTest::mouseClick(m_window, Qt::RightButton, {}, centre(item));
        const bool open = QTest::qWaitFor([this] { return find("Show the file in its folder") != nullptr; }, 3000);
        QTest::qWait(300);
        return open;
    }
    // What scrolls around an item.
    static QQuickItem *scrolled(QQuickItem *item)
    {
        while (item && !item->property("contentY").isValid()) {
            item = item->parentItem();
        }
        return item;
    }
    // What scrolls is not to be cut off below the tabs or below the header of its page, it fades out.
    // Gives the largest differences that scrolling makes in the first and in the last row of the edge.
    std::pair<int, int> edgeOf(QQuickItem *list)
    {
        double y = list->mapToScene({}).y();
        for (const QQuickItem *header : list->parentItem()->childItems()) {
            y += header->property("shown").toDouble();
        }
        const double top = list->property("contentY").toDouble();
        const auto rows = [&](double scrolled) {
            list->setProperty("contentY", top + scrolled);
            QTest::qWait(60);
            const QImage image = m_window->grabWindow().convertToFormat(QImage::Format_RGB32);
            const double ratio = image.devicePixelRatio();
            const QRect strip = QRectF((list->mapToScene({}).x() + 20) * ratio, std::ceil(y * ratio), (list->width() - 60) * ratio, 12 * ratio).toRect();
            return image.copy(strip);
        };
        const QImage before = rows(0);
        std::pair<int, int> most;
        for (int scrolled = 15; scrolled <= 120; scrolled += 15) {
            const QImage after = rows(scrolled);
            for (int x = 0; x < after.width(); ++x) {
                const auto difference = [&](int row) { return std::abs(qGray(after.pixel(x, row)) - qGray(before.pixel(x, row))); };
                most.first = std::max(most.first, difference(0));
                most.second = std::max(most.second, difference(after.height() - 1));
            }
        }
        list->setProperty("contentY", top);
        return most;
    }
    // In a low window a form scrolls, by the wheel as far as any other page.
    void scrollForm(const QString &inside)
    {
        const QSize before = m_window->size();
        m_window->resize(before.width(), 520);
        QTest::qWait(400);
        QQuickItem *form = scrolled(find(inside));
        QVERIFY(form);
        const double length = form->property("contentHeight").toDouble() - form->height();
        QVERIFY2(length > 60, qPrintable(QString::number(length)));
        turnWheel(-120, centre(form));
        QTRY_VERIFY(std::abs(form->property("contentY").toDouble() - std::min(length, 130.0)) < 1.0);
        turnWheel(1200, centre(form));
        QTRY_COMPARE(form->property("contentY").toDouble(), 0.0);
        m_window->resize(before);
        QTest::qWait(400);
    }
    // A mouse as Qt sees it on Wayland. With a phase it is the movement of fingers on a touchpad.
    void turnWheel(int angle, const QPointF &place = {400, 400}, Qt::ScrollPhase phase = Qt::NoScrollPhase)
    {
        static const QPointingDevice pointer("touchpad", 0, QInputDevice::DeviceType::TouchPad, QPointingDevice::PointerType::Finger,
                                             QInputDevice::Capability::Position | QInputDevice::Capability::Scroll | QInputDevice::Capability::PixelScroll, 1, 0);
        const auto source = phase == Qt::NoScrollPhase ? Qt::MouseEventNotSynthesized : Qt::MouseEventSynthesizedBySystem;
        QWheelEvent event(place, m_window->mapToGlobal(place), QPoint(0, angle / 8), QPoint(0, angle), Qt::NoButton, Qt::NoModifier, phase, false, source, &pointer);
        event.setTimestamp(m_clock.elapsed());
        QCoreApplication::sendEvent(m_window, &event);
    }
    static QString mouse()
    {
        return QCoreApplication::applicationDirPath() + "/mouse";
    }
    bool turnRealWheel(const QPoint &place, int angle, int times) { return useRealMouse(place, QString::number(angle), times); }
    bool clickReally(const QPoint &place, const QString &button) { return useRealMouse(place, button, 1); }
    bool pressReally(const QString &keys) { return useRealMouse({}, "keys:" + keys, 1); }
    bool useRealMouse(const QPoint &place, const QString &action, int times)
    {
        QProcess process;
        process.setProcessChannelMode(QProcess::ForwardedChannels);
        process.start(mouse(), {QString::number(place.x()), QString::number(place.y()), action, QString::number(times), "8"});
        return QTest::qWaitFor([&] { return process.state() == QProcess::NotRunning; }, 10000) && process.exitCode() == 0;
    }
    // What stands in the text box that has the keyboard.
    QString typed() const
    {
        const QQuickItem *box = m_window->activeFocusItem();
        return box ? box->property("text").toString() : QString();
    }
    void picture(const QString &name)
    {
        const QString folder = qEnvironmentVariable("PULS_PICTURES");
        if (!folder.isEmpty()) {
            QTest::qWait(700);
        }
        const QImage image = m_window->grabWindow().convertToFormat(QImage::Format_ARGB32_Premultiplied);
        if (!folder.isEmpty()) {
            QVERIFY(image.save(folder + u'/' + name + ".png"));
        }
        // The window has no frame of its own, so whatever fills it must leave the round corners free.
        const int right = image.width() - 1;
        const int bottom = image.height() - 1;
        for (const QPoint corner : {QPoint(0, 0), QPoint(right, 0), QPoint(0, bottom), QPoint(right, bottom)}) {
            QVERIFY2(qAlpha(image.pixel(corner)) == 0, qPrintable(QString("%1: %2, %3").arg(name).arg(corner.x()).arg(corner.y())));
        }
    }

    // Makes a film that every link leads to, without the internet, and gives two songs that have one.
    QList<qint64> offerFilm(const QTemporaryDir &offer, const QString &size, int rate)
    {
        m_services->videoStore.clear();
        const QString source = QString("testsrc=size=%1:rate=%2:duration=60").arg(size).arg(rate);
        if (QProcess::execute("ffmpeg", {"-v", "error", "-f", "lavfi", "-i", source, "-pix_fmt", "yuv420p", "-preset", "ultrafast", offer.filePath("film.mp4")}) != 0) {
            return {};
        }
        qputenv("PULS_YTDLP", QFINDTESTDATA("tests/fake-yt-dlp").toUtf8());
        qputenv("FAKE_VIDEOS", offer.path().toUtf8());
        QList<qint64> songs;
        for (const Track &track : m_services->library.tracks()) {
            if (!track.missing && !track.youtubeId.isEmpty() && track.duration > 60'000 && songs.size() < 2) {
                QFile file(offer.filePath(track.youtubeId + ".json"));
                if (file.open(QIODevice::WriteOnly) && file.write("{}") > 0) {
                    songs.append(track.id);
                    m_services->videoLinks.forget(track.youtubeId); // it led to the film of another test
                }
            }
        }
        return songs;
    }
    QList<QQuickItem *> films() const { return having("drift", m_window->contentItem()); }

    // Draws for a while and prints how long the work on one picture took and how far apart they were.
    void measure(const char *what, int duration, const std::function<void()> &action)
    {
        QMutex mutex;
        std::vector<double> synced, drawn, graphics, gaps;
        QElapsedTimer clock;
        clock.start();
        qint64 started = 0;
        qint64 shown = 0;
        // Both extensions have the same functions under different names.
        using Generate = void (*)(int, unsigned *);
        using Begin = void (*)(unsigned, unsigned);
        using End = void (*)(unsigned);
        using Result = void (*)(unsigned, unsigned, quint64 *);
        constexpr unsigned kElapsed = 0x88BF;
        constexpr unsigned kResult = 0x8866;
        Begin begin = nullptr;
        End end = nullptr;
        Result result = nullptr;
        std::array<unsigned, 8> queries{};
        std::size_t frame = 0;
        bool measuring = false;
        QObject context;
        const auto direct = Qt::DirectConnection; // everything below runs on the drawing thread
        connect(m_window, &QQuickWindow::beforeSynchronizing, &context, [&] { started = clock.nsecsElapsed(); }, direct);
        connect(m_window, &QQuickWindow::afterSynchronizing, &context, [&] {
            const QMutexLocker lock(&mutex);
            synced.push_back(static_cast<double>(clock.nsecsElapsed() - started) / 1e6);
        }, direct);
        connect(m_window, &QQuickWindow::afterRendering, &context, [&] {
            const QMutexLocker lock(&mutex);
            drawn.push_back(static_cast<double>(clock.nsecsElapsed() - started) / 1e6);
        }, direct);
        connect(m_window, &QQuickWindow::frameSwapped, &context, [&] {
            const qint64 now = clock.nsecsElapsed();
            const QMutexLocker lock(&mutex);
            if (shown > 0) {
                gaps.push_back(static_cast<double>(now - shown) / 1e6);
            }
            shown = now;
        }, direct);
        // The commands reach the graphics card only at the very end of a frame. A video is drawn
        // before beforeRendering gets here, so this is where the drawing starts.
        connect(m_window, &QQuickWindow::beforeFrameBegin, &context, [&] {
            started = clock.nsecsElapsed();
            QOpenGLContext *gl = QOpenGLContext::currentContext();
            if (gl && !begin) {
                const auto find = [gl](const char *name) {
                    const auto function = gl->getProcAddress(name);
                    return function ? function : gl->getProcAddress(QByteArray(name) + "EXT");
                };
                begin = reinterpret_cast<Begin>(find("glBeginQuery"));
                end = reinterpret_cast<End>(find("glEndQuery"));
                result = reinterpret_cast<Result>(find("glGetQueryObjectui64v"));
                if (const auto generate = reinterpret_cast<Generate>(find("glGenQueries"))) {
                    generate(static_cast<int>(queries.size()), queries.data());
                }
            }
            if (begin && end && result) {
                const unsigned query = queries[frame % queries.size()];
                if (frame >= queries.size()) {
                    quint64 time = 0; // of the picture eight frames ago, certainly finished
                    result(query, kResult, &time);
                    const QMutexLocker lock(&mutex);
                    graphics.push_back(static_cast<double>(time) / 1e6);
                }
                begin(kElapsed, query);
                measuring = true;
            }
        }, direct);
        connect(m_window, &QQuickWindow::afterFrameEnd, &context, [&] {
            if (std::exchange(measuring, false)) {
                end(kElapsed);
                ++frame;
            }
        }, direct);
        QElapsedTimer whole;
        whole.start();
        while (whole.elapsed() < duration) {
            action();
            QTest::qWait(60);
        }
        disconnect(m_window, nullptr, &context, nullptr);
        QTest::qWait(100);
        const QMutexLocker lock(&mutex);
        const auto summary = [](std::vector<double> values) -> QString {
            if (values.empty()) {
                return "–";
            }
            std::sort(values.begin(), values.end());
            return QStringLiteral("%1 / %2 / %3").arg(values[values.size() / 2], 0, 'f', 2).arg(values[values.size() * 95 / 100], 0, 'f', 2).arg(values.back(), 0, 'f', 2);
        };
        fprintf(stderr, "BENCH %s: %zu frames in %d ms; median / 95 %% / worst in ms: preparing %s, drawing %s, graphics %s, between pictures %s\n", what, drawn.size(), duration,
                qPrintable(summary(synced)), qPrintable(summary(drawn)), qPrintable(summary(graphics)), qPrintable(summary(gaps)));
    }

    QStringList m_announced;
    QStringList m_drifts; // of the video, in milliseconds

    // What another program sees when it asks.
    static QByteArray busctl(const QStringList &arguments)
    {
        QProcess process;
        process.start("busctl", QStringList{"--user", "--json=short"} + arguments);
        const bool finished = QTest::qWaitFor([&process] { return process.state() == QProcess::NotRunning; }, 5000);
        return finished && process.exitCode() == 0 ? process.readAllStandardOutput() : "failed: " + process.readAllStandardError();
    }

public slots:
    void propertiesChanged(const QString &, const QVariantMap &values, const QStringList &) { m_announced += values.keys(); }
    void noteDrift() { m_drifts.append(QString::number(std::lround(sender()->property("drift").toDouble() * 1000))); }

private slots:
    void initTestCase()
    {
        s_self = this;
        m_clock.start();
        qInstallMessageHandler(collect);
        QVERIFY2(!qEnvironmentVariableIsEmpty("PULS_HOME") && qEnvironmentVariable("PULS_AUDIO_OUTPUT") == "null",
                 "this test must not touch the real profile or the speakers");
        m_services = std::make_unique<Services>();
        m_services->settings.setMusicFolder(qEnvironmentVariable("PULS_TEST_MUSIC"));
        m_engine = std::make_unique<QQmlApplicationEngine>();
        QVERIFY(openWindow(*m_engine));
        m_window = m_services->app.window();
        QVERIFY(QTest::qWaitForWindowExposed(m_window));
        QTRY_VERIFY_WITH_TIMEOUT(m_services->library.count() > 0 && !m_services->library.isScanning(), 20000);
        QTest::qWait(500);
        QVERIFY(m_services->app.isVisible());
    }
    void init() { m_warnings.clear(); }
    void cleanup()
    {
        QCOMPARE(m_warnings, QStringList());
    }
    void cleanupTestCase()
    {
        m_engine.reset();
        m_services.reset();
        qInstallMessageHandler(nullptr);
    }

    void playsWhatIsClicked()
    {
        picture("01-start");
        const Track *newest = nullptr;
        for (const Track &track : m_services->library.tracks()) {
            if (!track.missing && (!newest || track.mtime > newest->mtime)) {
                newest = &track;
            }
        }
        // Nothing has been chosen yet: everything plays from the top of the list.
        QTest::keyClick(m_window, Qt::Key_Space);
        QTRY_COMPARE(m_services->player.trackId(), newest->id);
        QVERIFY(m_services->player.isPlaying());
        const QString top = newest->shownTitle();
        const Track *other = m_services->library.track(m_services->queue.trackAt(1));
        QVERIFY(click(other->shownTitle()));
        QTRY_COMPARE(m_services->player.trackId(), other->id);
        QVERIFY(click(top));
        QTRY_COMPARE(m_services->player.trackId(), newest->id);
        QVERIFY(m_services->player.isPlaying());
        QTRY_VERIFY(m_services->player.position() > 0.3);
        QCOMPARE(m_services->queue.size(), m_services->library.count());
        picture("02-playing");
        QTest::keyClick(m_window, Qt::Key_Space);
        QTRY_VERIFY(!m_services->player.isPlaying());
        QTest::keyClick(m_window, Qt::Key_Space);
        QTRY_VERIFY(m_services->player.isPlaying());
        const qint64 next = m_services->queue.trackAt(1);
        QTest::keyClick(m_window, Qt::Key_Right, Qt::ControlModifier);
        QTRY_COMPARE(m_services->player.trackId(), next);
    }

    void picturesFollowTheSong()
    {
        // Skipping fast leaves pictures unfinished or already in the memory. The last song must win.
        QRandomGenerator random(7);
        for (int round = 0; round < 40; ++round) {
            QStringList steps;
            for (int skips = 1 + random.bounded(4); skips > 0; --skips) {
                const int row = random.bounded(4);
                const int pause = random.bounded(4) * 20;
                steps.append(QString("%1 (%2 ms)").arg(row).arg(pause));
                m_services->player.playRow(row);
                QTest::qWait(pause);
            }
            QVERIFY2(QTest::qWaitFor([this] { return wrongPicture().isEmpty(); }, 1500),
                     qPrintable(QString("round %1, %2: %3").arg(round).arg(steps.join(", "), wrongPicture())));
        }
    }

    void draggingAcrossASongChange()
    {
        play();
        QQuickItem *bar = nullptr;
        for (QQuickItem *item : having("subject", m_window->contentItem())) {
            if (item->isVisible() && item->property("subject").toLongLong() != 0) {
                bar = item;
            }
        }
        QVERIFY(bar);
        const auto at = [bar](double part) { return bar->mapToScene({bar->width() * part, bar->height() / 2}).toPoint(); };
        const double duration = m_services->player.duration();
        QTest::mousePress(m_window, Qt::LeftButton, {}, at(0.2));
        QTest::mouseMove(m_window, at(0.5));
        QTest::mouseRelease(m_window, Qt::LeftButton, {}, at(0.5));
        QTRY_VERIFY(std::abs(m_services->player.position() - duration * 0.5) < 2.0);
        // Another song begins while the knob is being held: it must start from its beginning.
        QTest::mousePress(m_window, Qt::LeftButton, {}, at(0.8));
        QTest::mouseMove(m_window, at(0.9));
        QVERIFY(bar->property("dragging").toBool());
        m_services->player.next();
        QTest::qWait(100);
        QVERIFY(!bar->property("dragging").toBool());
        QTest::mouseMove(m_window, at(0.85));
        QTest::mouseRelease(m_window, Qt::LeftButton, {}, at(0.85));
        QTest::qWait(300);
        QVERIFY(m_services->player.position() < m_services->player.duration() * 0.5); // silence at the beginning is skipped
    }

    // A wheel without a ratchet sends a stream of tiny turns. The list has to keep up with them, not
    // to wait until they stop, and the faster the wheel spins, the farther a turn goes.
    void freeWheel()
    {
        QTest::qWait(700);
        QQuickItem *view = list();
        QVERIFY(view);
        const auto place = [view] { return view->property("contentY").toDouble(); };
        const double top = place();
        double during = 0.0; // how far the list got while the wheel was still turning
        const auto spin = [&](int angle, int times) {
            for (int i = 0; i < times; ++i) {
                turnWheel(angle);
                QTest::qWait(4);
            }
            during = place() - top;
            QTest::qWait(700);
            return place() - top;
        };
        const double slow = spin(-15, 60); // 7.5 turns
        qInfo("moved by %.0f of %.0f while the wheel was turning", during, slow);
        QVERIFY(slow > 900);
        QVERIFY(during > 0.5 * slow);
        QCOMPARE(spin(60, 60), 0.0);
        // However fast it spins, a turn is always worth the same.
        const double fast = spin(-60, 15);
        QVERIFY2(std::abs(fast - slow) < 2.0, qPrintable(QString("%1 and %2").arg(slow).arg(fast)));
        QCOMPARE(spin(120, 60), 0.0);
    }

    void volumeWheel()
    {
        const Settings &settings = m_services->settings;
        m_services->settings.setVolume(0.5);
        const QQuickItem *button = find("Volume 50%");
        QVERIFY(button);
        const QPoint icon = centre(button);
        turnWheel(120, icon);
        QCOMPARE(settings.volume(), 0.55);
        QCOMPARE(m_services->player.volume(), 0.55);
        for (int i = 0; i < 7; ++i) {
            turnWheel(-15, icon);
        }
        QCOMPARE(settings.volume(), 0.55); // not a whole step yet
        turnWheel(-15, icon);
        QCOMPARE(settings.volume(), 0.5);
        turnWheel(-2400, icon);
        QCOMPARE(settings.volume(), 0.0);
        turnWheel(240, icon);
        QCOMPARE(settings.volume(), 0.1);
        // The slider that a click opens has the same icon in it.
        QTest::mouseClick(m_window, Qt::LeftButton, {}, icon);
        QTest::qWait(400);
        for (const int x : {-81, 0, 60}) {
            const double old = settings.volume();
            turnWheel(120, icon + QPoint(x, -53));
            QCOMPARE(settings.volume(), old + 0.05);
        }
        picture("61-volume");
        QTest::mouseClick(m_window, Qt::LeftButton, {}, icon);
        m_services->settings.setVolume(1.0);
    }

    void equalizer()
    {
        play();
        Settings &settings = m_services->settings;
        const SoundSettings &sound = m_services->sound;
        const auto named = [this](const char *name) { return find(QString::fromUtf8(name), {"name"}, m_window->contentItem()); };
        const auto press = [this](const QQuickItem *item) {
            QTest::mouseClick(m_window, Qt::LeftButton, {}, centre(item));
            QTest::qWait(150);
        };
        QVERIFY(!sound.isActive()); // nobody has asked for it yet
        QVERIFY(click("Equalizer and effects (E)"));
        QTest::qWait(300);
        QVERIFY(named("Equalizer"));
        QVERIFY(!named("62 Hz")->isEnabled());
        press(named("Equalizer"));
        QVERIFY(settings.equalizer());
        QVERIFY(click("Flat"));
        QTest::qWait(200);
        QVERIFY(click("BASS+ (Peace)"));
        QTest::qWait(300);
        QCOMPARE(sound.profile(), QString("peace-bass"));
        QVERIFY(sound.isActive() && !sound.isChanged());
        picture("70-equalizer");

        QQuickItem *slider = named("151 Hz");
        QVERIFY(slider);
        const QPoint middle = centre(slider);
        QTest::mousePress(m_window, Qt::LeftButton, {}, middle);
        QTest::mouseMove(m_window, middle - QPoint(0, 40));
        QCOMPARE(slider, named("151 Hz")); // still the same one, or the drag would end
        QTest::mouseMove(m_window, middle - QPoint(0, 400));
        QTest::mouseRelease(m_window, Qt::LeftButton, {}, middle - QPoint(0, 400));
        QCOMPARE(sound.gains()[1], sound.mostGain());
        turnWheel(-120, middle);
        QCOMPARE(sound.gains()[1], sound.mostGain() - 0.5);
        QVERIFY(sound.isChanged());
        QTest::qWait(100);
        picture("71-equalizer-changed");
        QVERIFY(click("Name of the profile"));
        for (const char letter : {'e', 'f', 'v'}) { // letters that are shortcuts elsewhere
            QTest::keyClick(m_window, letter);
        }
        QCOMPARE(typed(), QString("efv"));
        QVERIFY(click("Save the profile"));
        QVERIFY(sound.isOwn() && !sound.isChanged());
        QCOMPARE(sound.profileName(), QString("efv"));
        QVERIFY(click("Delete the profile"));
        QTest::qWait(300);
        QVERIFY(click("Delete"));
        QTest::qWait(300);
        QCOMPARE(sound.profile(), QString("flat"));

        press(named("Night listening"));
        QVERIFY(settings.night());
        const QSize before = m_window->size();
        m_window->resize(380, 520);
        QTest::qWait(500);
        picture("72-equalizer-narrow");
        m_window->resize(before);
        QTest::qWait(500);
        settings.setNight(false);
        settings.setEqualizer(false);
        QVERIFY(!sound.isActive());
        QTest::keyClick(m_window, Qt::Key_Escape);
        QTRY_VERIFY(!named("Night listening"));
        QTest::keyClick(m_window, Qt::Key_E);
        QTRY_VERIFY(named("Night listening"));
        QTest::keyClick(m_window, Qt::Key_Escape);
        QTRY_VERIFY(!named("Night listening"));
    }

    // The icon alone is enough to turn the equalizer on and off and to go through the profiles.
    void equalizerByTheMouse()
    {
        play();
        Settings &settings = m_services->settings;
        SoundSettings &sound = m_services->sound;
        sound.choose("flat");
        const QQuickItem *button = find("Equalizer and effects (E)");
        QVERIFY(button);
        const QPoint icon = centre(button);
        turnWheel(-120, icon);
        QCOMPARE(sound.profile(), QString("flat")); // it is off, so nobody would hear the difference
        QTest::mouseClick(m_window, Qt::MiddleButton, {}, icon);
        QVERIFY(settings.equalizer());
        QVERIFY(find("Equalizer: Flat (E)"));
        turnWheel(-240, icon);
        QCOMPARE(sound.profile(), QString("peace-150-vocals"));
        QVERIFY(sound.isActive());
        QVERIFY(find("Equalizer: 150 Hz Vocals (Peace) (E)"));
        turnWheel(120, icon);
        QCOMPARE(sound.profile(), QString("peace-vocal-boost"));
        turnWheel(1200, icon);
        QCOMPARE(sound.profile(), QString("flat")); // the first one is the end
        turnWheel(-12000, icon);
        QCOMPARE(sound.profile(), QString("small-speakers"));
        QTest::mousePress(m_window, Qt::MiddleButton, {}, icon);
        turnWheel(120, icon); // a slip of the finger
        QTest::mouseRelease(m_window, Qt::MiddleButton, {}, icon);
        QCOMPARE(sound.profile(), QString("small-speakers"));
        QVERIFY(!settings.equalizer() && !sound.isActive());
        QTest::mouseClick(m_window, Qt::MiddleButton, {}, icon);
        QVERIFY(settings.equalizer());
        sound.setGain(0, 5.0);
        turnWheel(120, icon); // would lose what has not been saved
        QCOMPARE(sound.profile(), QString("small-speakers"));
        QCOMPARE(sound.gains()[0], 5.0);
        QVERIFY(find("Equalizer: Small speakers, not saved (E)"));
        QVERIFY(!find("Night listening")); // none of this has opened the dialog
        sound.choose("flat");
        settings.setEqualizer(false);
    }

    // The right button opens the menu of the song also on its cover, the left one still the stage.
    void menuOfTheCover()
    {
        play();
        QTest::mouseMove(m_window, QPoint(900, 100));
        QVERIFY(cover());
        const QPoint middle = centre(cover());
        QVERIFY(openMenu(cover()));
        QVERIFY(!find("Back (Esc)"));
        picture("52-menu-of-the-cover");
        QTest::keyClick(m_window, Qt::Key_Escape);
        QTRY_VERIFY(!find("Show the file in its folder"));
        QTest::mouseClick(m_window, Qt::LeftButton, {}, middle);
        QTRY_VERIFY(find("Back (Esc)"));
        QTest::qWait(400);
        QTest::keyClick(m_window, Qt::Key_Escape);
        QTRY_VERIFY(!find("Back (Esc)"));
        QTest::qWait(400);
    }

    // Fingers move the list by exactly as much as they move themselves.
    void touchpad()
    {
        QQuickItem *view = list();
        QVERIFY(view);
        QTest::qWait(700);
        const double from = view->property("contentY").toDouble();
        turnWheel(0, {400, 400}, Qt::ScrollBegin);
        for (int i = 0; i < 20; ++i) {
            turnWheel(-80, {400, 400}, Qt::ScrollUpdate);
            QTest::qWait(8);
        }
        const double moved = view->property("contentY").toDouble() - from;
        turnWheel(0, {400, 400}, Qt::ScrollEnd);
        qInfo("moved by %.0f", moved);
        QVERIFY(std::abs(moved - 200) < 25);
        QTest::qWait(700);
        turnWheel(2400);
        QTRY_COMPARE(view->property("contentY").toDouble(), from);
    }

    // The same through the compositor. Only this shows which kind of device Qt takes a mouse for.
    void realWheel()
    {
        if (!QFileInfo::exists(mouse())) {
            QSKIP("the mouse for this test was not built, libei is missing");
        }
        const bool grid = m_services->settings.grid();
        m_services->settings.setGrid(false); // rows make a longer list
        m_window->showFullScreen(); // so that a place in the window is the same place on the screen
        const auto back = qScopeGuard([&] {
            m_services->settings.setGrid(grid);
            m_window->showNormal();
            QTest::qWait(700);
        });
        QTest::qWait(700);
        QQuickItem *view = list();
        QVERIFY(view);
        const auto place = [view] { return view->property("contentY").toDouble(); };
        const double from = place();
        const double length = view->property("contentHeight").toDouble() - view->height();
        QVERIFY2(length > 1000, qPrintable(QString::number(length)));
        QVERIFY(turnRealWheel({400, 400}, -15, 60)); // 7.5 turns
        const double moved = place() - from;
        qInfo("moved by %.0f of %.0f while the wheel was turning", moved, length);
        QVERIFY(moved > 700);
        QVERIFY(turnRealWheel({400, 400}, 120, 30));
        QTRY_COMPARE(place(), from);

        m_services->settings.setVolume(1.0);
        const QQuickItem *button = find("Volume 100%");
        QVERIFY(button);
        QVERIFY(turnRealWheel(centre(button), -120, 4));
        QCOMPARE(m_services->settings.volume(), 0.8);
        QVERIFY(turnRealWheel(centre(button), 15, 32));
        QCOMPARE(m_services->settings.volume(), 1.0);

        play();
        SoundSettings &sound = m_services->sound;
        sound.choose("flat");
        const QPoint equalizer = centre(find("Equalizer and effects (E)"));
        QVERIFY(clickReally(equalizer, "middle"));
        QTRY_VERIFY(m_services->settings.equalizer());
        QVERIFY(turnRealWheel(equalizer, -120, 2));
        QCOMPARE(sound.profile(), QString("peace-150-vocals"));
        QVERIFY(clickReally(equalizer, "middle"));
        QTRY_VERIFY(!m_services->settings.equalizer());
        QVERIFY(m_services->settings.volume() < 1.0); // makes up for the preamp
        m_services->settings.setVolume(1.0);
        sound.choose("flat");
        QVERIFY(clickReally(centre(cover()), "right"));
        QTRY_VERIFY(find("Show the file in its folder"));
        QTest::keyClick(m_window, Qt::Key_Escape);
        QTRY_VERIFY(!find("Show the file in its folder"));
    }

    // The cover moves with the bass by fractions of a pixel, and its straight edges must do the same.
    void coverEdges()
    {
        const auto song = std::ranges::find_if(m_services->library.tracks(), [](const Track &track) { return !track.missing && track.path.endsWith(".m4a"); });
        QVERIFY(song != m_services->library.tracks().end());
        QImage white(544, 544, QImage::Format_RGB32);
        white.fill(Qt::white);
        QBuffer png;
        png.open(QIODevice::WriteOnly);
        QVERIFY(white.save(&png, "PNG"));
        TagChanges changes;
        changes.cover = png.data();
        const double id = static_cast<double>(song->id);
        const QFuture<QString> done = m_services->library.editTags(song->id, changes);
        QTRY_VERIFY_WITH_TIMEOUT(done.isFinished(), 10000);
        m_services->player.playTracks({static_cast<qint64>(id)}, 0);
        QTest::qWait(1200);
        m_services->player.pause();
        QTest::qWait(1500);
        QQuickItem *cover = nullptr;
        for (QQuickItem *item : having("shownHeight", m_window->contentItem())) {
            cover = item->isVisible() ? item : cover;
        }
        QVERIFY(cover);
        const double ratio = m_window->effectiveDevicePixelRatio();
        const double width = cover->property("shownWidth").toDouble() * ratio;
        QVERIFY(std::abs(width - cover->property("shownHeight").toDouble() * ratio) < 1.0);
        const QPointF middle = cover->mapToScene({cover->width() / 2, cover->height() / 2}) * ratio;
        double least = 1e9;
        double most = -1e9;
        for (int step = 0; step <= 40; ++step) {
            cover->setProperty("pulse", step / 40.0);
            const QImage image = m_window->grabWindow();
            const double half = width / 2 * (1 + 0.035 * step / 40.0);
            const int y = static_cast<int>(middle.y());
            // How many pixels are white, the ones at the edge by their share of it.
            double lit = 0.0;
            const int outside = static_cast<int>(middle.x() - half) - 6;
            const double dark = qGray(image.pixel(outside + 3, y));
            for (int x = outside + 3; x < static_cast<int>(middle.x()); ++x) {
                lit += std::clamp((qGray(image.pixel(x, y)) - dark) / (255.0 - dark), 0.0, 1.0);
            }
            const double seen = static_cast<int>(middle.x()) - lit;
            const double wanted = middle.x() - half;
            least = std::min(least, seen - wanted);
            most = std::max(most, seen - wanted);
        }
        play();
        qInfo("the edge is between %.2f and %.2f pixels from its place", least, most);
        QVERIFY(most - least < 0.35);
    }

    void searchAndList()
    {
        play();
        const Track *track = m_services->library.track(m_services->player.trackId());
        QTest::keyClick(m_window, Qt::Key_F, Qt::ControlModifier);
        for (const QChar letter : foldText(track->shownTitle()).left(6)) {
            QTest::keyClick(m_window, letter.toLatin1());
        }
        QTest::qWait(100);
        QVERIFY(m_services->player.isPlaying()); // a space in the search field is just a space
        picture("03-search");
        QTest::keyClick(m_window, Qt::Key_A, Qt::ControlModifier);
        for (const char letter : QByteArray("v f/ ")) {
            QTest::keyClick(m_window, letter);
        }
        const double before = m_services->player.position();
        QTest::keyClick(m_window, Qt::Key_Left);
        QTest::keyClick(m_window, 'x');
        QTest::qWait(300);
        QCOMPARE(typed(), QString("v f/x "));
        QVERIFY(m_services->player.isPlaying());
        QVERIFY(m_services->player.position() - before < 2.0);
        QVERIFY(!find("Back (Esc)"));
        QTest::keyClick(m_window, Qt::Key_Escape);
        QVERIFY(click("View and sorting"));
        QTest::qWait(200);
        picture("04-view-menu");
        QVERIFY(click("List"));
        QTRY_VERIFY(!m_services->settings.grid());
        picture("04-list");
        QVERIFY(click("View and sorting"));
        QVERIFY(click("Covers"));
        QTRY_VERIFY(m_services->settings.grid());
    }

    // The arrows and Tab choose among the songs while the keyboard stays in the box.
    void searchByKeyboard()
    {
        play();
        QVERIFY(click("Songs"));
        const auto page = [this] {
            for (QQuickItem *item : having("marked", m_window->contentItem())) {
                if (item->isVisible() && item->property("songs").isValid()) {
                    return item;
                }
            }
            return static_cast<QQuickItem *>(nullptr);
        };
        const auto press = [this](Qt::Key key, int times = 1) {
            for (int i = 0; i < times; ++i) {
                QTest::keyClick(m_window, key, key == Qt::Key_Backtab ? Qt::ShiftModifier : Qt::NoModifier);
            }
        };
        for (const bool grid : {true, false}) {
            m_services->settings.setGrid(grid);
            QTest::qWait(300);
            QTest::keyClick(m_window, Qt::Key_F, Qt::ControlModifier);
            QTest::keyClick(m_window, 'a');
            QTest::qWait(300);
            QQuickItem *view = page();
            QVERIFY(view);
            const auto *songs = view->property("songs").value<SongList *>();
            const auto row = [&] { return songs->rowOf(view->property("marked").toDouble()); };
            const int columns = grid ? list()->property("columns").toInt() : 1;
            const int last = static_cast<int>(songs->tracks().size()) - 1;
            QVERIFY(last > 3 * columns);
            QCOMPARE(row(), -1);
            press(Qt::Key_Up);
            QCOMPARE(row(), -1);
            press(Qt::Key_Down);
            QCOMPARE(row(), 0);
            press(Qt::Key_Down);
            QCOMPARE(row(), columns);
            press(Qt::Key_Tab);
            QCOMPARE(row(), columns + 1);
            press(Qt::Key_Backtab, 2);
            QCOMPARE(row(), columns - 1);
            picture(grid ? "20-search-keys-covers" : "20-search-keys-list");
            if (grid) {
                press(Qt::Key_Left);
                QCOMPARE(row(), columns - 2);
                press(Qt::Key_Right);
                QCOMPARE(row(), columns - 1);
            }
            press(Qt::Key_Down, last + 5);
            QVERIFY(row() / columns == last / columns);
            press(Qt::Key_Tab, columns);
            QCOMPARE(row(), last);
            QTest::qWait(900);
            // The song that is marked can be seen whole and the box did not leave.
            const auto inSight = [&] {
                const double height = grid ? list()->property("cellHeight").toDouble() : 62.0;
                const double top = row() / columns * height + list()->property("originY").toDouble() - list()->property("contentY").toDouble();
                return top >= view->property("covered").toDouble() - 1.0 && top + height <= list()->height() + 1.0;
            };
            QVERIFY(inSight());
            QCOMPARE(typed(), QString("a"));
            picture(grid ? "20-search-keys-covers-end" : "20-search-keys-list-end");
            press(Qt::Key_Return);
            QTRY_COMPARE(m_services->player.trackId(), songs->tracks().at(last));
            press(Qt::Key_Up, last + 5);
            QCOMPARE(row(), -1);
            press(Qt::Key_Down);
            QTest::qWait(900);
            QVERIFY(inSight());
            QTest::keyClick(m_window, 'r'); // another search begins anew
            QCOMPARE(typed(), QString("ar"));
            QCOMPARE(row(), -1);
            press(Qt::Key_Left); // in the text again
            QTest::keyClick(m_window, 'x');
            QCOMPARE(typed(), QString("axr"));
            press(Qt::Key_Escape);
            // Without a text it goes through all the songs.
            QTest::keyClick(m_window, Qt::Key_F, Qt::ControlModifier);
            press(Qt::Key_Down, 12);
            QTest::qWait(900);
            QVERIFY(inSight());
            QVERIFY(find(QString("Search %1 songs").arg(m_services->library.count())));
            press(Qt::Key_Escape);
            QCOMPARE(row(), -1);
        }
        m_services->settings.setGrid(true);
        QTest::qWait(300);
    }

    // Enter in the box for searching takes the first of what was found, nothing has to be chosen.
    void enterAfterSearching()
    {
        play();
        QVERIFY(click("Songs"));
        QTest::keyClick(m_window, Qt::Key_F, Qt::ControlModifier);
        QTest::keyClick(m_window, 'a');
        QTest::qWait(300);
        const SongList *songs = nullptr;
        for (const QQuickItem *item : having("marked", m_window->contentItem())) {
            if (item->isVisible() && item->property("songs").isValid()) {
                songs = item->property("songs").value<SongList *>();
            }
        }
        QVERIFY(songs);
        QVERIFY(songs->tracks().size() > 1);
        const std::pair<Qt::Key, Qt::KeyboardModifier> enters[]{{Qt::Key_Return, Qt::NoModifier}, {Qt::Key_Enter, Qt::KeypadModifier}};
        for (const auto &[key, modifier] : enters) {
            m_services->player.playTracks({songs->tracks().back()}, 0);
            QTRY_COMPARE(m_services->player.trackId(), songs->tracks().back());
            QTest::keyClick(m_window, key, modifier);
            QTRY_COMPARE(m_services->player.trackId(), songs->tracks().front());
        }
        QTest::keyClick(m_window, Qt::Key_Escape);
        // Folders and artists open the first one the same way.
        for (const QString name : {"Folders", "Artists"}) {
            QVERIFY(click(name));
            QTest::keyClick(m_window, Qt::Key_F, Qt::ControlModifier);
            QTest::keyClick(m_window, 'a');
            QTest::qWait(300);
            QTest::keyClick(m_window, Qt::Key_Return);
            QTRY_VERIFY(find("Back"));
            QVERIFY(click("Back"));
            QTest::keyClick(m_window, Qt::Key_F, Qt::ControlModifier);
            QTest::keyClick(m_window, Qt::Key_Escape);
            QTest::qWait(300);
        }
        QVERIFY(click("Songs"));
    }

    void tabsByKeyboard()
    {
        play();
        QVERIFY(click("Songs"));
        const auto tab = [this](bool back) { QTest::keyClick(m_window, back ? Qt::Key_Backtab : Qt::Key_Tab, back ? Qt::ControlModifier | Qt::ShiftModifier : Qt::ControlModifier); };
        const QStringList pages{"songs", "folders", "artists", "mixes", "statistics", "queue", "downloads", "phone", "settings"};
        for (qsizetype i = 0; i < pages.size(); ++i) {
            QCOMPARE(page(), pages[i]);
            QCOMPARE(marks().size(), 0); // walking through the pages marks nothing
            tab(false);
            QTest::qWait(80);
        }
        QCOMPARE(page(), QString("songs"));
        tab(true);
        QCOMPARE(page(), QString("settings"));
        for (int i = 0; i < pages.size(); ++i) {
            QTest::keyClick(m_window, static_cast<Qt::Key>(Qt::Key_1 + i), Qt::ControlModifier);
            QCOMPARE(page(), pages[i]);
        }
        QTest::keyClick(m_window, Qt::Key_Plus, Qt::ControlModifier); // the first key of the Czech row
        QCOMPARE(page(), QString("songs"));
        // A box that is out of sight does not take the letters.
        QTest::keyClick(m_window, Qt::Key_F, Qt::ControlModifier);
        QTest::keyClick(m_window, 'a');
        tab(false);
        const bool shuffled = m_services->queue.isShuffled();
        QTest::keyClick(m_window, 's');
        QCOMPARE(m_services->queue.isShuffled(), !shuffled);
        QTest::keyClick(m_window, 's');
        QCOMPARE(m_services->queue.isShuffled(), shuffled);
        tab(true);
        QTest::keyClick(m_window, Qt::Key_Escape);
        // In a narrow window the player lies over the list.
        const QSize before = m_window->size();
        m_window->resize(500, before.height());
        QTest::qWait(400);
        m_window->setProperty("playerOpen", true);
        QTest::keyClick(m_window, Qt::Key_Escape);
        QCOMPARE(m_window->property("playerOpen").toBool(), false);
        m_window->setProperty("playerOpen", true);
        QTest::keyClick(m_window, Qt::Key_2, Qt::ControlModifier);
        QCOMPARE(m_window->property("playerOpen").toBool(), false);
        QCOMPARE(page(), QString("folders"));
        m_window->resize(before);
        QTest::qWait(400);
        QVERIFY(click("Songs"));
    }

    // Through KWin, so with the keys of whatever layout the desktop has.
    void realKeys()
    {
        if (!QFileInfo::exists(mouse())) {
            QSKIP("built without libei");
        }
        QVERIFY(click("Songs"));
        const QStringList pages{"songs", "folders", "artists", "mixes", "statistics", "queue", "downloads", "phone", "settings"};
        for (int i = static_cast<int>(pages.size()) - 1; i >= 0; --i) {
            QVERIFY(pressReally(QString("29+%1").arg(2 + i))); // Ctrl and the row of numbers
            QTRY_COMPARE(page(), pages[i]);
        }
        QVERIFY(pressReally("29+42+15"));
        QTRY_COMPARE(page(), QString("settings"));
        QVERIFY(pressReally("29+15"));
        QTRY_COMPARE(page(), QString("songs"));
        QVERIFY(pressReally("108"));
        QTRY_COMPARE(marks().size(), 1);
        const QString first = markedName();
        QVERIFY(pressReally("15"));
        QTRY_VERIFY(marks().size() == 1 && markedName() != first);
        QVERIFY(pressReally("42+15"));
        QTRY_COMPARE(markedName(), first);
        QVERIFY(pressReally("127"));
        QTRY_VERIFY(find("Show the file in its folder"));
        QVERIFY(pressReally("1"));
        QTRY_VERIFY(!find("Show the file in its folder"));
        QCOMPARE(markedName(), first);
        QVERIFY(pressReally("1"));
        QTRY_COMPARE(marks().size(), 0);
    }

    // Everything a list offers without the mouse. Nothing is marked before the first of these keys.
    void listsByKeyboard()
    {
        play();
        PlayQueue &queue = m_services->queue;
        const auto press = [this](Qt::Key key, Qt::KeyboardModifiers modifiers = {}) {
            QTest::keyClick(m_window, key, modifiers);
            QTest::qWait(40);
        };
        QVERIFY(click("Songs"));
        turnWheel(12000);
        QTest::qWait(600);
        QCOMPARE(marks().size(), 0);
        const double before = m_services->player.position();
        press(Qt::Key_Right);
        QVERIFY(m_services->player.position() - before > 3.0); // still moves in the song
        press(Qt::Key_Down);
        const QString first = markedName();
        press(Qt::Key_Right);
        QCOMPARE(marks().size(), 1);
        QVERIFY(markedName() != first);
        press(Qt::Key_End);
        QTest::qWait(700);
        const QString last = markedName();
        QCOMPARE(marks().size(), 1); // so it is where it can be seen
        press(Qt::Key_PageUp);
        QVERIFY(markedName() != last);
        press(Qt::Key_Home);
        QTest::qWait(700);
        QCOMPARE(markedName(), first);

        // The song that is marked.
        const qint64 song = static_cast<qint64>(marks().front()->property("trackId").toDouble());
        const bool favorite = m_services->library.track(song)->favorite;
        press(Qt::Key_D, Qt::ControlModifier);
        QCOMPARE(m_services->library.track(song)->favorite, !favorite);
        press(Qt::Key_D, Qt::ControlModifier);
        QCOMPARE(m_services->library.track(song)->favorite, favorite);
        press(Qt::Key_Return, Qt::ControlModifier);
        QCOMPARE(queue.trackAt(queue.currentIndex() + 1), song);
        press(Qt::Key_F10, Qt::ShiftModifier);
        QTRY_VERIFY(find("Show the file in its folder"));
        QTest::qWait(200);
        for (int i = 0; i < 5; ++i) {
            press(Qt::Key_Down);
        }
        const int rating = m_services->library.track(song)->rating;
        press(rating < 5 ? Qt::Key_Right : Qt::Key_Left);
        QCOMPARE(m_services->library.track(song)->rating, rating < 5 ? rating + 1 : rating - 1);
        picture("21-menu-by-keys");
        press(rating < 5 ? Qt::Key_Left : Qt::Key_Right);
        QCOMPARE(m_services->library.track(song)->rating, rating);
        press(Qt::Key_Escape);
        QTRY_VERIFY(!find("Show the file in its folder"));
        press(Qt::Key_Return);
        QTRY_COMPARE(m_services->player.trackId(), song);

        // The mark goes away with Escape, the wheel, a click and the page.
        press(Qt::Key_Escape);
        QCOMPARE(marks().size(), 0);
        press(Qt::Key_Down);
        QCOMPARE(marks().size(), 1);
        turnWheel(-120);
        QCOMPARE(marks().size(), 0);
        press(Qt::Key_Down);
        QTest::mouseClick(m_window, Qt::LeftButton, {}, QPoint(600, 30)); // beside the tabs
        QCOMPARE(marks().size(), 0);
        press(Qt::Key_Down);
        QCOMPARE(marks().size(), 1);
        press(Qt::Key_Tab, Qt::ControlModifier);
        press(Qt::Key_Backtab, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(marks().size(), 0);

        // The song that plays, wherever one is.
        press(Qt::Key_9, Qt::ControlModifier);
        press(Qt::Key_L, Qt::ControlModifier);
        QTRY_COMPARE(page(), QString("songs"));
        QTRY_COMPARE(marks().size(), 1);
        QCOMPARE(static_cast<qint64>(marks().front()->property("trackId").toDouble()), m_services->player.trackId());

        // Folders, artists and mixes open and close again, and the mark waits there.
        for (const Qt::Key number : {Qt::Key_2, Qt::Key_3, Qt::Key_4}) {
            press(number, Qt::ControlModifier);
            QTest::qWait(300);
            QCOMPARE(marks().size(), 0);
            press(Qt::Key_Down);
            const QString beside = markedName();
            press(Qt::Key_Right);
            QTest::qWait(300);
            const QString name = markedName();
            QCOMPARE(marks().size(), 1);
            QVERIFY(name != beside);
            picture("22-marked-" + page());
            press(Qt::Key_Return);
            QTRY_VERIFY(find("Back"));
            QCOMPARE(marks().size(), 0);
            press(Qt::Key_Down);
            QCOMPARE(marks().size(), 1);
            press(Qt::Key_Escape);
            QCOMPARE(marks().size(), 0);
            press(Qt::Key_Escape);
            QTRY_VERIFY(!find("Back"));
            QCOMPARE(markedName(), name);
            press(Qt::Key_End);
            QTest::qWait(500);
            QCOMPARE(marks().size(), 1);
            for (int i = 0; i < 30; ++i) {
                press(Qt::Key_Up);
            }
            QCOMPARE(marks().size(), 0); // above the first line
        }

        // The queue.
        press(Qt::Key_6, Qt::ControlModifier);
        QTest::qWait(300);
        QVERIFY(queue.size() > 4);
        QCOMPARE(marks().size(), 0);
        press(Qt::Key_Down);
        const int row = marks().front()->property("index").toInt();
        QCOMPARE(row, queue.currentIndex()); // begins at what plays
        press(Qt::Key_Down);
        const int count = queue.size();
        const qint64 moved = queue.trackAt(row + 1);
        const qint64 other = queue.trackAt(row + 2);
        press(Qt::Key_Down, Qt::AltModifier);
        QCOMPARE(queue.trackAt(row + 2), moved);
        press(Qt::Key_Up, Qt::AltModifier);
        QCOMPARE(queue.trackAt(row + 1), moved);
        QTest::qWait(300);
        picture("22-marked-queue");
        press(Qt::Key_Delete);
        QCOMPARE(queue.size(), count - 1);
        QCOMPARE(queue.trackAt(row + 1), other);
        QTRY_COMPARE(marks().size(), 1);
        press(Qt::Key_Escape);
        press(Qt::Key_Delete);
        QCOMPARE(queue.size(), count - 1); // nothing is marked, nothing is removed

        const PlayQueue::Repeat repeat = queue.repeat();
        for (int i = 0; i < 3; ++i) {
            press(Qt::Key_R);
            QCOMPARE(queue.repeat() == repeat, i == 2);
        }

        for (const Qt::Key key : {Qt::Key_F1, Qt::Key_Question}) {
            press(key);
            QTRY_VERIFY(find("Moving around"));
            QTest::qWait(250);
            picture("23-shortcuts");
            const QString shown = page();
            press(Qt::Key_1, Qt::ControlModifier);
            QCOMPARE(page(), shown); // nothing happens behind it
            press(key == Qt::Key_F1 ? Qt::Key_F1 : Qt::Key_Escape);
            QTRY_VERIFY(!find("Moving around"));
        }
        QVERIFY(click("Songs"));
    }

    // The box for searching is there only when somebody asks for it.
    void searchOnRequest()
    {
        const auto box = [this](const QString &name) {
            const QQuickItem *item = find(name);
            return item ? item->mapToScene({0, 0}).y() : -1.0;
        };
        const auto top = [&] { return box(QString("Search %1 songs").arg(m_services->library.count())); };
        QVERIFY(click("Songs"));
        QQuickItem *view = list();
        QVERIFY(view);
        const auto place = [view] { return view->property("contentY").toDouble() - view->property("originY").toDouble(); };
        turnWheel(2400);
        QTest::qWait(700);
        QCOMPARE(top(), -1.0);
        QVERIFY(place() > -10.0); // the songs begin right under the tabs
        picture("18-no-search");
        for (const int angle : {-480, 240, 240}) {
            turnWheel(angle);
            QTest::qWait(500);
            QCOMPARE(top(), -1.0);
        }
        // At the beginning of the list the songs make room for it.
        QTest::keyClick(m_window, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(top() >= 56 && place() < -50.0);
        QTest::qWait(300);
        picture("19-search");
        QTest::keyClick(m_window, 'a');
        QCOMPARE(typed(), QString("a"));
        turnWheel(-480);
        QTest::qWait(800);
        QCOMPARE(typed(), QString("a")); // what limits the list stays in sight
        QTest::keyClick(m_window, Qt::Key_Escape);
        QTest::qWait(400);
        QCOMPARE(top(), -1.0);
        QCOMPARE(typed(), QString());
        QVERIFY(place() > -10.0);
        // Over the middle of the list it lies on the songs, which do not move.
        turnWheel(-480);
        QTest::qWait(700);
        const double before = place();
        QTest::keyClick(m_window, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(top() >= 56);
        QCOMPARE(place(), before);
        QTest::qWait(700);
        turnWheel(-240);
        QTRY_COMPARE(top(), -1.0); // empty, so it is in the way
        turnWheel(240);
        QTest::qWait(500);
        QCOMPARE(top(), -1.0);
        turnWheel(2400);
        // A mix keeps its heading, which comes back as one scrolls up; the box is below it.
        QVERIFY(click("Mixes"));
        QVERIFY(click("Completely random"));
        QTRY_VERIFY(box("Back") >= 56);
        QTest::qWait(400);
        const double heading = box("Back");
        QCOMPARE(box("Search"), -1.0);
        turnWheel(-480);
        QTRY_COMPARE(box("Back"), -1.0);
        turnWheel(120);
        QTRY_COMPARE(box("Back"), heading);
        QTest::keyClick(m_window, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(box("Search") > heading + 30);
        QTest::qWait(300);
        picture("19-search-mix");
        QTest::keyClick(m_window, Qt::Key_Escape);
        QTRY_COMPARE(box("Search"), -1.0);
        QVERIFY(click("Back"));
        // Folders have a box of their own.
        QVERIFY(click("Folders"));
        QTest::qWait(300);
        QCOMPARE(box("Search folders"), -1.0);
        QTest::keyClick(m_window, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(box("Search folders") >= 56);
        QVERIFY(click("Songs"));
        QVERIFY(click("Folders"));
        QTest::qWait(300);
        QCOMPARE(box("Search folders"), -1.0); // left empty, so it is closed
        QVERIFY(click("Songs"));
    }

    // The queue opens where the music is, every time, and a button leads back to it.
    void queueKeepsToTheSong()
    {
        QList<qint64> tracks;
        for (const Track &track : m_services->library.tracks()) {
            tracks.append(track.id);
        }
        QVERIFY(tracks.size() > 25);
        m_services->player.playTracks(tracks, 2);
        const Track *following = m_services->library.track(m_services->queue.nextTrack());
        QVERIFY(following);
        QVERIFY(click("Next: " + following->shownTitle())); // leads to the queue
        const auto place = [this] { // of the current row, below the top of the list
            const QQuickItem *view = list();
            return view->property("originY").toDouble() + m_services->queue.currentIndex() * 62 - view->property("contentY").toDouble();
        };
        const auto inSight = [&] { return place() > 50 && place() < 300; };
        QTRY_VERIFY(inSight());
        QTest::mouseMove(m_window, QPoint(900, 100));
        m_services->player.next();
        QTest::qWait(700);
        QVERIFY(inSight());
        QVERIFY(click("Songs"));
        m_services->player.playRow(20);
        QVERIFY(click("Queue"));
        QTRY_VERIFY(inSight());
        picture("07-queue-later");
        QTest::mouseMove(m_window, QPoint(300, 400));
        turnWheel(1200);
        QTRY_VERIFY(place() > list()->height());
        m_services->player.next(); // somebody is looking at something else
        QTest::qWait(500);
        QVERIFY(!inSight());
        picture("07-queue-button");
        QVERIFY(click("Go to the song that is playing"));
        QTRY_VERIFY(inSight());
        QVERIFY(click("Songs"));
        QTest::qWait(300);
        QTest::mouseMove(m_window, QPoint(300, 400));
        list()->setProperty("contentY", list()->property("contentHeight").toDouble() - list()->height());
        const Track *first = m_services->library.track(SongList::everything(m_services->settings.sort(), m_services->settings.ascending()).constFirst());
        m_services->player.playTracks({first->id}, 0);
        QVERIFY(click("Go to the song that is playing"));
        QTRY_VERIFY(list()->property("contentY").toDouble() < 1.0);
    }

    // The picture of the video stands where the cover was, and the stage shows the same one.
    void videoInsteadOfTheCover()
    {
        QTemporaryDir offer;
        const QList<qint64> songs = offerFilm(offer, "640x360", 30);
        QCOMPARE(songs.size(), 2);
        m_services->player.playTracks(songs, 0);
        QTest::qWait(300);
        QVERIFY(openMenu(cover()));
        QVERIFY(click("Play the video"));
        QTRY_COMPARE(films().size(), 1);
        QQuickItem *film = films().constFirst();
        QTRY_VERIFY2_WITH_TIMEOUT(film->property("ready").toBool(), qPrintable(film->property("error").toString()), 15000);
        QTest::qWait(500);
        QVERIFY(!find("Back (Esc)")); // no other view
        const double left = film->mapToScene({0, 0}).x();
        QVERIFY(left > m_window->width() / 2.0);
        const double small = film->width();
        picture("60-video-in-place");
        const QPoint middle = centre(film);
        QTest::mouseClick(m_window, Qt::LeftButton, {}, middle);
        QTRY_VERIFY(find("Back (Esc)"));
        QTest::qWait(500);
        QCOMPARE(films(), QList{film}); // still the same, nothing has been loaded again
        QVERIFY(film->property("ready").toBool());
        QVERIFY(film->width() > small * 1.5);
        picture("61-video-stage");
        QTest::keyClick(m_window, Qt::Key_Escape);
        QTRY_COMPARE(film->width(), small);
        QTest::qWait(500);
        QCOMPARE(films(), QList{film});
        m_services->player.next();
        QTRY_VERIFY(!film->property("ready").toBool());
        QTRY_VERIFY_WITH_TIMEOUT(film->property("ready").toBool(), 15000);
        m_window->resize(420, 760); // the page with the player is closed, nobody sees the video
        QTRY_VERIFY(!film->isVisible());
        const auto paused = [film] {
            QVariant value;
            QMetaObject::invokeMethod(film, "getProperty", Q_RETURN_ARG(QVariant, value), Q_ARG(QString, "pause"));
            return value.toBool();
        };
        QTRY_VERIFY(paused());
        picture("62-video-narrow");
        // For the menu that is no video to turn off: it shows the page with it.
        for (QObject *menu : m_window->findChildren<QObject *>()) {
            if (menu->property("videoOn").isValid()) {
                QVERIFY(!menu->property("videoOn").toBool());
                QMetaObject::invokeMethod(menu, "videoRequested", Q_ARG(double, static_cast<double>(m_services->player.trackId())));
            }
        }
        QTRY_VERIFY(film->isVisible() && !paused());
        QCOMPARE(films(), QList{film});
        m_window->resize(1180, 740);
        m_window->setProperty("playerOpen", false);
        QTRY_VERIFY(!paused());
        QTest::qWait(500);
        QVERIFY(openMenu(film));
        QVERIFY(click("Turn off the video"));
        QTRY_VERIFY(films().isEmpty());
        QTest::qWait(500);
        QVERIFY(wrongPicture().isEmpty());
        qunsetenv("PULS_YTDLP");
    }

    // The disk with the music is away. The page says so until it is back.
    void missingMusic()
    {
        Library &library = m_services->library;
        const QString music = library.root();
        library.setRoot("/nowhere");
        QTRY_VERIFY(!library.isAvailable() && !library.isScanning());
        QTRY_VERIFY(find("The music folder is not available now."));
        picture("17-no-music");
        library.setRoot(music);
        QTRY_VERIFY(library.isAvailable() && !library.isScanning());
        QTRY_VERIFY(!find("The music folder is not available now."));
    }

    void pages()
    {
        for (const auto &[name, file] : {std::pair("Folders", "05-folders"), std::pair("Artists", "06-artists"),
                                         std::pair("Queue", "07-queue"), std::pair("Settings", "08-settings")}) {
            QVERIFY(click(QString::fromUtf8(name)));
            QTest::qWait(300);
            picture(file);
        }
        QQuickItem *scroll = scrolled(find("Keyboard shortcuts"));
        QVERIFY(scroll);
        scroll->setProperty("contentY", scroll->property("contentHeight").toDouble() - scroll->height());
        QTest::qWait(300);
        picture("08-settings-end");
        scroll->setProperty("contentY", 0);
    }

    void editor()
    {
        const Track before = *m_services->library.track(m_services->player.trackId());
        QTest::keyClick(m_window, Qt::Key_E, Qt::ControlModifier);
        QTest::qWait(400);
        picture("09-editor");
        scrollForm("Metadata");
        QTest::keyClick(m_window, Qt::Key_A, Qt::ControlModifier);
        for (const char letter : QByteArray("Changed title")) {
            QTest::keyClick(m_window, letter);
        }
        // Pasting a link here belongs to the text, it does not download anything.
        QGuiApplication::clipboard()->setText("https://youtu.be/AAAAAAAAAAA");
        QTest::keyClick(m_window, Qt::Key_V, Qt::ControlModifier);
        QCOMPARE(typed(), QString("Changed titlehttps://youtu.be/AAAAAAAAAAA"));
        QCOMPARE(m_services->downloads.pending(), 0);
        QTest::keyClick(m_window, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(typed(), QString("Changed title"));
        QVERIFY(click("Save"));
        QTRY_COMPARE_WITH_TIMEOUT(m_services->library.track(before.id)->title, QString("Changed title"), 5000);
        QCOMPARE(m_services->library.track(before.id)->mtime, before.mtime);
        QTest::qWait(400);
    }

    // The preview belongs to the video, whichever field of the file its link is in.
    void previewWithoutComment()
    {
        const std::vector<Track> &tracks = m_services->library.tracks();
        const auto song = std::find_if(tracks.begin(), tracks.end(), [](const Track &track) { return !track.missing && !track.youtubeId.isEmpty(); });
        QVERIFY(song != tracks.end());
        QTemporaryDir previews;
        QVERIFY(QDir().mkpath(previews.filePath(song->youtubeId)));
        QImage red(480, 360, QImage::Format_RGB32);
        red.fill(Qt::red);
        QVERIFY(red.save(previews.filePath(song->youtubeId + "/hqdefault.jpg")));
        qputenv("PULS_PREVIEWS", ("file://" + previews.path()).toUtf8());
        TagForm form;
        form.setTrack(static_cast<double>(song->id));
        form.removeCover();
        QCOMPARE(form.cover(), QString());
        form.fetchCover("no link here");
        QTRY_VERIFY(form.cover().startsWith("data:image/jpeg"));
        qunsetenv("PULS_PREVIEWS");
    }

    void menuAndLink()
    {
        QVERIFY(openMenu(cover()));
        picture("10-menu");
        m_services->settings.setColours(1);
        QTest::qWait(200);
        picture("10-menu-light");
        m_services->settings.setColours(2);
        QTest::keyClick(m_window, Qt::Key_Escape);
        QTest::qWait(300);
    }

    void musicFromOutside()
    {
        play();
        QTemporaryDir folder;
        const Track &known = m_services->library.tracks().front();
        const QString file = folder.filePath("Cizí 100% #1.") + known.path.section(u'.', -1);
        QVERIFY(QFile::copy(m_services->library.absolutePath(known), file));
        const int songs = m_services->queue.count();
        const qint64 next = m_services->queue.nextTrack();
        const auto drop = [this](const QList<QUrl> &urls) {
            QMimeData data;
            data.setUrls(urls);
            // Other programs offer to move a file, too; then they may delete theirs.
            // Whole numbers for the Qt that knows no others.
            using Point = std::conditional_t<std::is_constructible_v<QDragEnterEvent, QPointF, Qt::DropActions, const QMimeData *, Qt::MouseButtons, Qt::KeyboardModifiers>, QPointF, QPoint>;
            const Point place(300, 300);
            QDragEnterEvent enter(place, Qt::MoveAction | Qt::CopyAction, &data, Qt::LeftButton, {});
            QCoreApplication::sendEvent(m_window, &enter);
            QVERIFY(enter.isAccepted());
            QCOMPARE(enter.dropAction(), Qt::CopyAction);
            QDragMoveEvent move(place + Point(5, 5), Qt::MoveAction | Qt::CopyAction, &data, Qt::LeftButton, {});
            QCoreApplication::sendEvent(m_window, &move);
            QVERIFY(move.isAccepted());
            QCOMPARE(move.dropAction(), Qt::CopyAction);
            picture("45-drop");
            QDropEvent dropped(place, Qt::MoveAction | Qt::CopyAction, &data, Qt::LeftButton, {});
            QCoreApplication::sendEvent(m_window, &dropped);
            QVERIFY(dropped.isAccepted());
            QCOMPARE(dropped.dropAction(), Qt::CopyAction);
        };
        drop({QUrl::fromLocalFile(file)});
        QTRY_VERIFY(m_services->player.trackId() < 0);
        QVERIFY(m_services->player.isPlaying());
        QCOMPARE(m_services->queue.count(), songs + 1);
        QCOMPARE(m_services->queue.nextTrack(), next);
        QTRY_VERIFY(m_services->player.position() > 0.2);
        QVERIFY(openMenu(cover()));
        QVERIFY(!find("Add to favourites") && !find("Remove from favourites"));
        picture("46-guest-menu");
        QTest::keyClick(m_window, Qt::Key_Escape);
        QTest::qWait(300);

        // A song of the library stays a song of the library.
        drop({QUrl::fromLocalFile(m_services->library.absolutePath(known))});
        QTRY_COMPARE(m_services->player.trackId(), known.id);
        QVERIFY(openMenu(cover()));
        QVERIFY(find("Add to favourites") || find("Remove from favourites"));
        QTest::keyClick(m_window, Qt::Key_Escape);
        QTest::qWait(300);

        QSignalSpy toast(&m_services->app, &App::toast);
        drop({QUrl::fromLocalFile(folder.path() + "/nic.txt")});
        QTRY_COMPARE(toast.size(), 1);
        QCOMPARE(m_services->player.trackId(), known.id);
        QSignalSpy links(&m_services->app, &App::linksOpened);
        drop({QUrl("smb://server/song.mp3")});
        QCOMPARE(links.size(), 1);
        QCOMPARE(toast.size(), 2);
    }

    void stillBackdrop()
    {
        play();
        m_services->player.seek(m_services->player.duration() * 0.4);
        QTRY_VERIFY_WITH_TIMEOUT(m_services->visualizer.bass() > 0.05, 5000);
        QVERIFY(click("Settings"));
        QTest::qWait(1000); // the backdrop of the last song is gone by then
        const auto toggle = [this] { return find("Still background", {"name"}, m_window->contentItem()); };
        QVERIFY(toggle());
        QQuickItem *page = scrolled(toggle());
        QVERIFY(page);
        page->setProperty("contentY", toggle()->mapToItem(page, QPointF()).y() - 200);
        // How many colours a place with nothing but the backdrop goes through.
        const auto colours = [this] {
            QSet<QRgb> seen;
            for (int i = 0; i < 20; ++i) {
                QTest::qWait(30);
                const QImage image = m_window->grabWindow();
                seen.insert(image.pixel(6, image.height() / 2));
            }
            return seen.size();
        };
        const auto strongest = [this] {
            double pulse = 0.0;
            for (int i = 0; i < 60; ++i) {
                QTest::qWait(16);
                for (const QQuickItem *cover : having("shownHeight", m_window->contentItem())) {
                    pulse = std::max(pulse, cover->property("pulse").toDouble());
                }
            }
            return pulse;
        };
        QVERIFY(m_services->settings.stillBackdrop()); // unless somebody wants it otherwise
        QCOMPARE(colours(), 1);
        QVERIFY(strongest() > 0.05); // the cover goes on
        picture("62-still-backdrop");
        QTest::mouseClick(m_window, Qt::LeftButton, {}, centre(toggle()));
        QVERIFY(!m_services->settings.stillBackdrop());
        QVERIFY(colours() > 1);
        QTest::mouseClick(m_window, Qt::LeftButton, {}, centre(toggle()));
        QVERIFY(m_services->settings.stillBackdrop());
        QTest::qWait(100);
        QCOMPARE(colours(), 1);
        page->setProperty("contentY", 0);
    }

    // Songs without a cover have the colour of the system, or one of their own when that is wanted.
    void coloursWithoutACover()
    {
        QTemporaryDir folder;
        QList<QUrl> songs;
        for (const char *name : {"one.wav", "two.wav"}) {
            const QString file = folder.filePath(name);
            QCOMPARE(QProcess::execute("ffmpeg", {"-v", "error", "-f", "lavfi", "-i", "sine=frequency=110:duration=60", file}), 0);
            songs.append(QUrl::fromLocalFile(file));
        }
        const QPalette before = QGuiApplication::palette();
        const auto setSystem = [&before](const QColor &colour) {
            QPalette palette = before;
            palette.setColor(QPalette::Accent, colour);
            QGuiApplication::setPalette(palette);
        };
        const Artwork &artwork = m_services->artwork;
        const auto hue = [&artwork] { return artwork.accent().hsvHue(); };
        const auto playFile = [this, &artwork](const QUrl &song) {
            const qint64 last = m_services->player.trackId();
            m_services->app.open({song});
            return QTest::qWaitFor([&] { return m_services->player.trackId() != last && artwork.cover().isEmpty(); }, 5000);
        };

        setSystem(QColor(0, 144, 20));
        QVERIFY(playFile(songs[0]));
        QVERIFY(std::abs(hue() - 128) <= 1);
        const QString green = artwork.backdrop();
        QTRY_COMPARE(wrongPicture(), QString());
        QTest::qWait(1000);
        picture("63-system-colour");
        QVERIFY(playFile(songs[1]));
        QCOMPARE(artwork.backdrop(), green);
        QVERIFY(std::abs(hue() - 128) <= 1);
        // It changes with the system, even to a grey one.
        setSystem(QColor(200, 30, 30));
        QTRY_VERIFY(hue() <= 1 || hue() >= 359);
        QVERIFY(artwork.backdrop() != green);
        setSystem(QColor(128, 128, 128));
        QTRY_VERIFY(artwork.accent().hsvSaturationF() < 0.2);

        QVERIFY(click("Settings"));
        QTest::qWait(500);
        const auto toggle = [this] { return find("Random colours without a cover", {"name"}, m_window->contentItem()); };
        QVERIFY(toggle());
        QQuickItem *page = scrolled(toggle());
        QVERIFY(page);
        page->setProperty("contentY", toggle()->mapToItem(page, QPointF()).y() - 200);
        QTest::qWait(100);
        QTest::mouseClick(m_window, Qt::LeftButton, {}, centre(toggle()));
        QVERIFY(m_services->settings.randomColours());
        QTRY_VERIFY(artwork.accent().hsvSaturationF() > 0.25);
        picture("64-random-colours");
        const QString own = artwork.backdrop();
        QVERIFY(playFile(songs[0]));
        QVERIFY(artwork.backdrop() != own);
        QTRY_COMPARE(wrongPicture(), QString());
        QTest::mouseClick(m_window, Qt::LeftButton, {}, centre(toggle()));
        QVERIFY(!m_services->settings.randomColours());
        QTRY_VERIFY(artwork.accent().hsvSaturationF() < 0.2);
        page->setProperty("contentY", 0);

        // Covers do not care about the system.
        const auto &tracks = m_services->library.tracks();
        const auto covered = std::find_if(tracks.begin(), tracks.end(), [](const Track &track) { return track.hasCover && !track.missing; });
        if (covered != tracks.end()) {
            m_services->player.playTracks({covered->id}, 0);
            QTRY_VERIFY(!artwork.cover().isEmpty());
            QTest::qWait(500);
            const QString backdrop = artwork.backdrop();
            const QColor accent = artwork.accent();
            setSystem(QColor(0, 144, 20));
            QTest::qWait(200);
            QCOMPARE(artwork.backdrop(), backdrop);
            QCOMPARE(artwork.accent(), accent);
        }
        QGuiApplication::setPalette(before);
        QVERIFY(click("Songs"));
    }

    void stage()
    {
        play();
        m_services->player.seek(m_services->player.duration() * 0.4);
        QTRY_VERIFY(m_services->visualizer.isActive());
        QTRY_VERIFY_WITH_TIMEOUT(m_services->visualizer.bass() > 0.05, 5000);
        QTest::keyClick(m_window, Qt::Key_F);
        QTest::qWait(1500);
        picture("13-aura");
        m_services->settings.setStageStyle(1);
        QTest::qWait(1500);
        picture("14-hole");
        QTest::keyClick(m_window, Qt::Key_Space);
        QTRY_VERIFY_WITH_TIMEOUT(!m_services->visualizer.isActive(), 3000); // nothing moves while paused
        QTest::keyClick(m_window, Qt::Key_Space);
        // Back by the arrow, also from the whole screen.
        for (const bool whole : {false, true}) {
            if (whole) {
                QTest::keyClick(m_window, Qt::Key_F);
                QTest::keyClick(m_window, Qt::Key_F11);
                QTRY_COMPARE(m_window->visibility(), QWindow::FullScreen);
                QTest::qWait(500);
            }
            QTest::mouseMove(m_window, {300, 300});
            QTest::qWait(400);
            if (!whole) {
                picture("15-stage-back");
            }
            const QQuickItem *arrow = find("Back (Esc)");
            QVERIFY(arrow);
            QVERIFY(centre(arrow).x() < 60 && centre(arrow).y() < 60);
            QVERIFY(click("Back (Esc)"));
            QTRY_VERIFY(!find("Back (Esc)"));
            QTRY_VERIFY(m_window->visibility() != QWindow::FullScreen);
        }
        QTest::qWait(400);
    }

    // What has been watched for a while plays from the disk the next time, and so does the next song.
    void savedVideo()
    {
        QTemporaryDir offer;
        const QList<qint64> songs = offerFilm(offer, "640x360", 30);
        QCOMPARE(songs.size(), 2);
        VideoStore &store = m_services->videoStore;
        const auto videoOf = [this](qint64 song) { return m_services->library.track(song)->youtubeId; };
        const auto calls = [&offer] {
            QFile file(offer.filePath("calls.txt"));
            return file.open(QIODevice::ReadOnly) ? static_cast<int>(file.readAll().count("--print")) : 0;
        };
        m_services->player.playTracks(songs, 0);
        QTest::keyClick(m_window, Qt::Key_V);
        QTRY_COMPARE(films().size(), 1);
        QQuickItem *film = films().constFirst();
        const auto playing = [film] {
            QVariant value;
            QMetaObject::invokeMethod(film, "getProperty", Q_RETURN_ARG(QVariant, value), Q_ARG(QString, "path"));
            return value.toString();
        };
        QTRY_VERIFY2_WITH_TIMEOUT(film->property("ready").toBool(), qPrintable(film->property("error").toString()), 15000);
        QCOMPARE(playing(), offer.filePath("film.mp4"));
        QTest::qWait(5000);
        QCOMPARE(store.count(), 0); // too early
        QTRY_COMPARE_WITH_TIMEOUT(store.count(), 2, 25000);
        QCOMPARE(playing(), offer.filePath("film.mp4")); // undisturbed

        QElapsedTimer timer;
        timer.start();
        m_services->player.next();
        QTRY_COMPARE(playing(), store.find(videoOf(songs[1])));
        QTRY_VERIFY(film->property("ready").toBool());
        qInfo("from the disk after %lld ms", timer.elapsed());
        QTRY_VERIFY_WITH_TIMEOUT(std::abs(film->property("drift").toDouble()) < 0.1, 10000);
        m_services->player.seek(40.0);
        QTRY_VERIFY_WITH_TIMEOUT(std::abs(film->property("drift").toDouble()) < 0.1, 10000);
        QCOMPARE(calls(), 2);

        // A damaged file goes away and the video comes from the network again.
        QFile damaged(store.find(videoOf(songs[0])));
        QVERIFY(damaged.open(QIODevice::WriteOnly) && damaged.write("nothing to see") > 0);
        damaged.close();
        m_services->player.playTracks(songs, 0);
        QTRY_COMPARE_WITH_TIMEOUT(playing(), offer.filePath("film.mp4"), 15000);
        QTRY_VERIFY_WITH_TIMEOUT(film->property("ready").toBool(), 15000);
        QCOMPARE(store.count(), 1);

        QVERIFY(click("Settings"));
        QTRY_VERIFY(find("Space for saved videos"));
        QQuickItem *page = scrolled(find("Space for saved videos"));
        page->setProperty("contentY", find("Highest video quality")->mapToItem(page, {0, 0}).y() + page->property("contentY").toDouble() - 80);
        QTest::qWait(400);
        QTRY_VERIFY(find("1 video  ·  " + App::size(store.size())));
        picture("63-saved-videos");
        QVERIFY(click("Delete all"));
        QTRY_VERIFY(find("Delete the saved videos?"));
        QTest::qWait(300);
        picture("64-delete-videos");
        QVERIFY(click("Delete"));
        QTRY_COMPARE(store.count(), 0);
        QTRY_VERIFY(!find("Saved videos"));
        QVERIFY(film->property("ready").toBool());

        // An error that may pass: Puls tries again by itself.
        const QString file = offer.filePath(videoOf(songs[1]) + ".json");
        QFile answer(file);
        QVERIFY(answer.open(QIODevice::WriteOnly) && answer.write("{\"error\": \"HTTP Error 429: Too Many Requests\"}") > 0);
        answer.close();
        m_services->videoLinks.forget(videoOf(songs[1]));
        m_services->player.next();
        QTRY_COMPARE_WITH_TIMEOUT(film->property("error").toString(), QString("The video did not load. Puls will try again in a moment."), 10000);
        QVERIFY(answer.open(QIODevice::WriteOnly) && answer.write("{}") > 0);
        answer.close();
        QTRY_VERIFY_WITH_TIMEOUT(film->property("ready").toBool(), 20000);
        QCOMPARE(film->property("error").toString(), QString());
        QTest::keyClick(m_window, Qt::Key_V);
        QTRY_VERIFY(films().isEmpty());
        QVERIFY(click("Songs"));
        qunsetenv("PULS_YTDLP");
        QTest::qWait(400);
    }

    void realVideo()
    {
        if (qEnvironmentVariableIsEmpty("PULS_TEST_NETWORK")) {
            QSKIP("asks YouTube, so only on request (PULS_TEST_NETWORK=1)");
        }
        const Track *song = nullptr;
        for (const Track &track : m_services->library.tracks()) {
            if (!track.youtubeId.isEmpty() && !track.missing && track.duration > 120'000) {
                song = &track;
                break;
            }
        }
        QVERIFY(song);
        qInfo("playing %s", qPrintable(song->path));
        m_services->player.playTracks({song->id}, 0);
        QTRY_VERIFY(m_services->player.isPlaying());
        QTest::keyClick(m_window, Qt::Key_V);
        QQuickItem *video = nullptr;
        const auto search = [&](auto &&self, QQuickItem *from) -> void {
            if (from->inherits("Puls::VideoItem")) {
                video = from;
            }
            for (QQuickItem *child : from->childItems()) {
                self(self, child);
            }
        };
        QTRY_VERIFY_WITH_TIMEOUT((search(search, m_window->contentItem()), video), 5000);
        QElapsedTimer timer;
        timer.start();
        QTRY_VERIFY_WITH_TIMEOUT(video->property("ready").toBool() || !video->property("error").toString().isEmpty(), 40000);
        QCOMPARE(video->property("error").toString(), QString());
        QVariant decoder;
        QMetaObject::invokeMethod(video, "getProperty", Q_RETURN_ARG(QVariant, decoder), Q_ARG(QString, "hwdec-current"));
        qInfo("the picture came after %lld ms, decoded by %s", timer.elapsed(), qPrintable(decoder.toString()));
        connect(video, SIGNAL(driftChanged()), this, SLOT(noteDrift()));
        const auto watch = [&](const char *when) {
            m_drifts.clear();
            QTest::qWait(6000);
            qInfo("%s: %s", when, qPrintable(m_drifts.join(' ')));
            double worst = 0.0;
            for (int i = 0; i < 12; ++i) {
                QTest::qWait(250);
                worst = std::max(worst, std::abs(video->property("drift").toDouble()));
            }
            qInfo("%s: at most %.0f ms apart", when, worst * 1000);
            QVERIFY(worst < 0.1);
        };
        QVERIFY(!find("Back (Esc)")); // in place of the cover
        QTest::mouseClick(m_window, Qt::LeftButton, {}, centre(video));
        QTRY_VERIFY(find("Back (Esc)"));
        watch("at the start");
        picture("15-video");
        m_services->player.seek(80.0);
        watch("after a jump");
        picture("16-video-jump");
        QTest::keyClick(m_window, Qt::Key_Space);
        QTest::qWait(1000);
        const double paused = video->property("drift").toDouble();
        QTest::qWait(1500);
        QVERIFY(std::abs(video->property("drift").toDouble() - paused) < 0.02);
        QTest::keyClick(m_window, Qt::Key_Space);
        QTest::keyClick(m_window, Qt::Key_Escape);
        QTest::qWait(500);
        QTest::keyClick(m_window, Qt::Key_V);
        QTest::qWait(500);
    }

    void softEdges()
    {
        m_window->resize(1180, 520);
        for (const auto &[name, inside, file] : {std::tuple("Mixes", "New mix by rules", "70-edge-mixes"), std::tuple("Settings", "Keyboard shortcuts", "71-edge-settings")}) {
            QVERIFY(click(QString::fromUtf8(name)));
            QTest::qWait(1200); // until the backdrop of the last song is gone
            QQuickItem *page = scrolled(find(QString::fromUtf8(inside)));
            QVERIFY(page);
            const auto [first, last] = edgeOf(page);
            QVERIFY2(first <= 8 && last > 20, qPrintable(QString("%1: %2, %3").arg(name).arg(first).arg(last)));
            page->setProperty("contentY", 60);
            picture(file);
            page->setProperty("contentY", 0);
        }
        m_window->resize(1180, 740);
        QVERIFY(click("Songs"));
    }

    void mixes()
    {
        play();
        QVERIFY(click("Mixes"));
        QTest::qWait(600);
        picture("20-mixes");
        turnWheel(-2400); // down to the button
        QTest::qWait(700);
        QVERIFY(click("New mix by rules"));
        QTest::qWait(400);
        scrollForm("Name of the mix");
        picture("63-mix-editor");
        QTest::keyClick(m_window, Qt::Key_Escape);
        QTest::qWait(400);
        turnWheel(2400);
        QTest::qWait(700);
        QVERIFY(click("Completely random"));
        QTest::qWait(300);
        picture("21-mix");
        QVERIFY(click("Play"));
        QTRY_COMPARE(m_services->queue.size(), m_services->library.count());
        QVERIFY(click("Back"));
        const QString key = m_services->mixes.save({}, "Večer", {{"order", 0}, {"energyTo", 0.36}});
        QTest::qWait(300);
        QCOMPARE(m_services->mixes.nameOf(key), QString("Večer"));
        m_services->mixes.remove(key);
        QCOMPARE(m_services->mixes.nameOf(key), QString());
        m_services->mixes.playSimilar(static_cast<double>(m_services->player.trackId()));
        QVERIFY(m_services->queue.size() > 1 && m_services->player.isPlaying());
        QVERIFY(click("Songs"));
    }

    void measuringByItself()
    {
        Library &library = m_services->library;
        QTRY_COMPARE_WITH_TIMEOUT(library.analysisTotal(), 0, 20000); // a song that plays is measured, too
        QVERIFY(library.unanalysed() > 4);
        QVERIFY(click("Settings"));
        QTest::qWait(300);
        QVERIFY(find("Measure all"));
        QVERIFY(toggle("Measure songs automatically"));
        QVERIFY(m_services->settings.autoAnalysis());
        QVERIFY(library.analysisTotal() > 4);
        QTest::qWait(300);
        QVERIFY(!find("Measure all") && !find("Stop"));
        picture("47-measuring");
        QVERIFY(click("Mixes"));
        QTest::qWait(300);
        QVERIFY(!find("Stop"));
        QVERIFY(click("Settings"));
        QVERIFY(toggle("Measure songs automatically"));
        QVERIFY(library.analysisTotal() - library.analysed() <= 2); // what has been begun
        QTRY_COMPARE_WITH_TIMEOUT(library.analysisTotal(), 0, 20000);
        QVERIFY(find("Measure all"));

        // A song that appears in the folder is measured without anybody asking.
        m_services->settings.setAutoAnalysis(true);
        library.cancelAnalysis();
        QTRY_COMPARE_WITH_TIMEOUT(library.analysisTotal(), 0, 20000);
        const Track &some = library.tracks().front();
        const QString added = "Added just now." + some.path.section('.', -1);
        QVERIFY(QFile::copy(library.absolutePath(some), library.root() + '/' + added));
        QTRY_VERIFY_WITH_TIMEOUT(library.findByPath(added) && library.findByPath(added)->analysis > 0, 20000);
        m_services->settings.setAutoAnalysis(false);
        QVERIFY(QFile::remove(library.root() + '/' + added));
        QTRY_VERIFY_WITH_TIMEOUT(!library.findByPath(added), 10000);
        QTRY_COMPARE_WITH_TIMEOUT(library.analysisTotal(), 0, 20000);
        QVERIFY(click("Songs"));
    }

    void statistics()
    {
        // A year of made-up listening: mostly evenings, a few songs much more often than others.
        std::mt19937 random(7);
        QList<qint64> songs;
        for (const Track &track : m_services->library.tracks()) {
            songs.append(track.id);
        }
        for (int i = 0; i < 1100; ++i) {
            const int song = std::min(static_cast<int>(songs.size()) - 1, static_cast<int>(std::exponential_distribution<double>(0.13)(random)));
            const int hour = std::clamp(static_cast<int>(std::normal_distribution<double>(19.0, 3.4)(random)), 0, 23);
            const QDate day = QDate::currentDate().addDays(-static_cast<int>(random() % 355));
            m_services->library.addPlay(songs[song], QDateTime(day, QTime(hour, static_cast<int>(random() % 60))).toMSecsSinceEpoch(),
                                        m_services->library.track(songs[song])->duration, true);
        }
        play();
        QVERIFY(click("Statistics"));
        QTest::qWait(300);
        picture("22-month");
        QVERIFY(click("Year"));
        QTest::qWait(300);
        picture("23-year");
        QTest::mouseMove(m_window, QPoint(300, 560));
        QTest::qWait(200);
        picture("24-chart");
    }

    void recap()
    {
        play();
        QVERIFY(click("Play"));
        for (int card = 0; card < 8; ++card) {
            QTest::qWait(1500);
            picture(QStringLiteral("3%1-recap").arg(card));
            QTest::keyClick(m_window, Qt::Key_Right);
        }
        QVERIFY(click("Save a picture"));
        const QString poster = qEnvironmentVariable("PULS_HOME") + "/pictures/Puls " + QString::number(QDate::currentDate().year()) + ".png";
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(poster), 5000);
        QCOMPARE(QImage(poster).size(), QSize(1080, 1350));
        if (!qEnvironmentVariableIsEmpty("PULS_PICTURES")) {
            QFile::remove(qEnvironmentVariable("PULS_PICTURES") + "/39-poster.png");
            QFile::copy(poster, qEnvironmentVariable("PULS_PICTURES") + "/39-poster.png");
        }
        QTest::keyClick(m_window, Qt::Key_Escape);
        QTest::qWait(500);
        QVERIFY(click("Songs"));
    }

    void downloads()
    {
        QTemporaryDir offer;
        qputenv("PULS_YTDLP", QFINDTESTDATA("tests/fake-yt-dlp").toUtf8());
        qputenv("FAKE_VIDEOS", offer.path().toUtf8());
        qputenv("PULS_PREVIEWS", ("file://" + offer.path()).toUtf8());
        const auto write = [&offer](const QString &id, const QJsonObject &info) {
            QFile file(offer.filePath(id + ".json"));
            return file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(info).toJson()) > 0;
        };
        const auto video = [&](const QString &id, const QString &title, const QString &channel, double wait) -> QJsonObject {
            QImage picture(480, 360, QImage::Format_RGB32);
            picture.fill(QColor::fromHsv(static_cast<int>(qHash(id) % 360), 140, 170));
            const QJsonObject info{{"_type", "video"}, {"id", id}, {"title", title}, {"channel", channel}, {"duration", 200}, {"wait", wait},
                                   {"url", youtubeLink(id)}, {"webpage_url", youtubeLink(id)}, {"upload_date", "20260101"}};
            const bool ok = QDir().mkpath(offer.filePath(id)) && picture.save(offer.filePath(id + "/hqdefault.jpg")) && write(id, info);
            return ok ? info : QJsonObject();
        };
        for (const Track &track : m_services->library.tracks()) {
            if (track.path.endsWith(".m4a")) {
                QVERIFY(QFile::copy(m_services->library.absolutePath(track), offer.filePath("song.m4a")));
                break;
            }
        }
        QJsonArray entries{video("uitest00001", "First of the list", "Somebody", 0), video("uitest00002", "Second one, which takes a while", "Somebody", 20),
                           video("uitest00003", "Third", "Somebody Else", 0)};
        QVERIFY(!entries.contains(QJsonObject()));
        QVERIFY(write("PLuitest", {{"_type", "playlist"}, {"title", "Testovací playlist"}, {"channel", "Somebody"}, {"entries", entries}}));
        video("uitest00009", "A single song", "Channel", 0);

        QGuiApplication::clipboard()->setText("https://youtu.be/uitest00009");
        QTest::keyClick(m_window, Qt::Key_V, Qt::ControlModifier);
        QTRY_COMPARE(m_services->downloads.count(), 1);
        m_services->downloads.add("https://youtu.be/uitestgone1 https://www.youtube.com/playlist?list=PLuitest " + m_services->library.tracks().front().link);
        QTRY_VERIFY_WITH_TIMEOUT(m_services->downloads.pending() == 1, 10000);
        QTest::qWait(300);
        picture("40-downloads");
        m_window->resize(1180, 520);
        QTest::qWait(1200);
        QQuickItem *list = scrolled(find("Second one, which takes a while"));
        QVERIFY(list);
        const auto [first, last] = edgeOf(list);
        QVERIFY2(first <= 8 && last > 20, qPrintable(QString("%1, %2").arg(first).arg(last)));
        list->setProperty("contentY", list->property("contentY").toDouble() + 30);
        picture("72-edge-downloads");
        m_window->resize(1180, 740);
        QTRY_VERIFY_WITH_TIMEOUT(m_services->library.findByYoutubeId("uitest00009"), 5000);
        m_services->downloads.cancel(m_services->downloads.data(m_services->downloads.index(1), Downloads::NumberRole).toInt());
        QTRY_COMPARE_WITH_TIMEOUT(m_services->downloads.pending(), 0, 10000);
        m_services->downloads.clearFinished();
        QCOMPARE(m_services->downloads.count(), 0);
        QTest::qWait(200);
        picture("41-downloads-empty");
        QVERIFY(click("Songs"));
        qunsetenv("PULS_YTDLP");
        qunsetenv("PULS_PREVIEWS");
    }

    void playlists()
    {
        QTemporaryDir offer;
        qputenv("PULS_YTDLP", QFINDTESTDATA("tests/fake-yt-dlp").toUtf8());
        qputenv("FAKE_VIDEOS", offer.path().toUtf8());
        qputenv("PULS_PREVIEWS", ("file://" + offer.path()).toUtf8());
        const auto restore = qScopeGuard([] {
            qunsetenv("PULS_YTDLP");
            qunsetenv("PULS_PREVIEWS");
        });
        const auto write = [&offer](const QString &id, const QJsonObject &info) {
            QFile file(offer.filePath(id + ".json"));
            return file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(info).toJson()) > 0;
        };
        for (const Track &track : m_services->library.tracks()) {
            if (!track.missing && track.path.endsWith(".m4a")) {
                QVERIFY(QFile::copy(m_services->library.absolutePath(track), offer.filePath("song.m4a")));
                break;
            }
        }
        const QString id = "uifollow001";
        const QJsonObject song{{"_type", "video"}, {"id", id}, {"title", "Added on YouTube"}, {"channel", "Somebody"}, {"duration", 200},
                               {"url", youtubeLink(id)}, {"webpage_url", youtubeLink(id)}, {"upload_date", "20260101"}};
        QVERIFY(write(id, song));
        QVERIFY(write("PLuifollow", {{"_type", "playlist"}, {"title", "Na cestu"}, {"entries", QJsonArray{song}}}));

        Playlists &playlists = m_services->playlists;
        QGuiApplication::clipboard()->setText("something else");
        QVERIFY(click("Downloads"));
        QTest::qWait(300);
        picture("42-playlists-none");
        QVERIFY(click("Add"));
        QTest::qWait(300);
        QCOMPARE(typed(), QString());
        QTest::keyClick(m_window, 'x');
        QTest::keyClick(m_window, Qt::Key_Return);
        QTest::qWait(100);
        QVERIFY(find("This is not a link"));
        picture("43-playlist-dialog");
        QTest::keyClick(m_window, Qt::Key_Escape);
        QTRY_VERIFY(!find("Sync a playlist"));
        QCOMPARE(playlists.count(), 0);

        // A link that has been copied is there already, and pasting it goes nowhere else.
        const QString link = "https://www.youtube.com/playlist?list=PLuifollow";
        QGuiApplication::clipboard()->setText(link + "&si=abc");
        QVERIFY(click("Add"));
        QTRY_COMPARE(typed(), link);
        QTest::keyClick(m_window, Qt::Key_A, Qt::ControlModifier);
        QTest::keyClick(m_window, Qt::Key_V, Qt::ControlModifier);
        QCOMPARE(typed(), link + "&si=abc");
        QCOMPARE(m_services->downloads.count(), 0);
        QTest::qWait(300);
        QVERIFY(click("Add"));
        QCOMPARE(playlists.count(), 1);
        QTRY_VERIFY_WITH_TIMEOUT(m_services->library.findByPath("Na cestu/Added on YouTube [(Somebody)].m4a"), 10000);
        QTRY_VERIFY(!find("Sync a playlist"));
        QVERIFY(find("Na cestu"));
        QVERIFY(playlists.add("https://www.youtube.com/playlist?list=PLuigone", "Klid", false).isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(!playlists.isChecking(), 10000);
        QVERIFY(!m_services->settings.syncAtStart());
        QVERIFY(toggle("Download new songs at every start"));
        QVERIFY(m_services->settings.syncAtStart());
        QTest::qWait(200);
        // All of it is to be seen, also after the card has grown.
        QQuickItem *list = scrolled(find("Na cestu"));
        QVERIFY(list);
        QCOMPARE(list->property("contentY").toDouble(), list->property("originY").toDouble() - list->property("topMargin").toDouble());
        picture("44-playlists");
        const QSize before = m_window->size();
        m_window->resize(420, 740);
        QTest::qWait(500);
        picture("45-playlists-narrow");
        m_window->resize(before);
        QTest::qWait(300);

        QVERIFY(click("Folder for new songs"));
        QTest::qWait(300);
        picture("46-playlist-folder");
        QVERIFY(click("Main folder"));
        QTRY_COMPARE(playlists.data(playlists.index(1), Playlists::FolderRole).toString(), QString());
        QVERIFY(click("Stop syncing"));
        QTRY_COMPARE(playlists.count(), 1);
        playlists.remove(0);
        m_services->settings.setSyncAtStart(false);
        m_services->downloads.clearFinished();
        QCOMPARE(m_services->downloads.count(), 0);
        QVERIFY(QDir(m_services->library.root() + "/Na cestu").removeRecursively());
        QTRY_VERIFY_WITH_TIMEOUT(!m_services->library.findByYoutubeId(id), 10000);
        QTRY_VERIFY(!m_services->library.isScanning());
        QVERIFY(click("Songs"));
    }

    void phone()
    {
        QTemporaryDir phone;
        QVERIFY(QDir().mkpath(phone.filePath("Music/Hudba/Z telefonu")));
        for (const Track &track : m_services->library.tracks()) {
            if (track.path.endsWith(".m4a")) {
                QVERIFY(QFile::copy(m_services->library.absolutePath(track), phone.filePath("Music/Hudba/Z telefonu/Nová písnička.m4a")));
                break;
            }
        }
        qputenv("PULS_PHONE", phone.path().toUtf8());
        m_services->settings.setPhoneFolder("Music/Hudba");
        QVERIFY(click("Phone"));
        QTRY_VERIFY(m_services->phoneSync.isReachable());
        QVERIFY(click("Compare"));
        QTRY_COMPARE_WITH_TIMEOUT(m_services->phoneSync.state(), PhoneSync::Ready, 10000);
        QCOMPARE(m_services->phoneSync.groups().size(), 2);
        QVERIFY(click("Only in the computer"));
        picture("50-phone");
        QVERIFY(click("Synchronise"));
        QTRY_VERIFY_WITH_TIMEOUT(!m_services->phoneSync.isBusy(), 60000);
        QVERIFY2(!m_services->phoneSync.hasFailed(), qPrintable(m_services->phoneSync.message()));
        QCOMPARE(m_services->phoneSync.files(), 0);
        QTRY_VERIFY(m_services->library.findByPath("Z telefonu/Nová písnička.m4a"));

        QVERIFY(QFile::remove(m_services->library.root() + "/Z telefonu/Nová písnička.m4a"));
        QVERIFY(click("Compare again"));
        QTRY_COMPARE_WITH_TIMEOUT(m_services->phoneSync.state(), PhoneSync::Ready, 10000);
        QVERIFY(click("Delete from the phone too"));
        picture("51-phone-gone");
        QVERIFY(click("Synchronise"));
        QTest::qWait(300);
        picture("52-phone-question");
        QVERIFY(QFile::exists(phone.filePath("Music/Hudba/Z telefonu/Nová písnička.m4a")));
        QVERIFY(click("Delete and synchronise"));
        QTRY_VERIFY_WITH_TIMEOUT(!QFile::exists(phone.filePath("Music/Hudba/Z telefonu/Nová písnička.m4a")), 10000);
        QTRY_VERIFY_WITH_TIMEOUT(!m_services->phoneSync.isBusy(), 10000);
        picture("53-phone-done");

        // Three songs are edited here and two of them in the phone as well.
        QStringList edited;
        for (const Track &track : std::vector<Track>(m_services->library.tracks())) {
            if (!track.missing && edited.size() < 3) {
                TagChanges changes;
                changes.genre = "Upraveno";
                const QFuture<QString> done = m_services->library.editTags(track.id, changes);
                QTRY_VERIFY_WITH_TIMEOUT(done.isFinished(), 10000);
                QCOMPARE(done.result(), QString());
                edited.append(track.path);
            }
        }
        const auto change = [&phone](const QString &path) {
            QFile file(phone.filePath("Music/Hudba/") + path);
            return file.open(QIODevice::Append) && file.write("changed") == 7;
        };
        QVERIFY(change(edited[0]) && change(edited[1]));
        QVERIFY(change("Dvakrát.mp3") && change("dvakrát.mp3"));
        QVERIFY(click("Compare again"));
        QTRY_COMPARE_WITH_TIMEOUT(m_services->phoneSync.state(), PhoneSync::Ready, 10000);
        QCOMPARE(m_services->phoneSync.undecided(), 2);
        QCOMPARE(m_services->phoneSync.files(), 1);
        QCOMPARE(m_services->phoneSync.groups().size(), 3);
        m_window->resize(420, 900);
        QTest::qWait(500);
        QVERIFY(click("Different versions"));
        picture("54-phone-versions-narrow");
        m_window->resize(1180, 740);
        QTest::qWait(500);
        QVERIFY(click("Leave both as they are"));
        QTest::qWait(300);
        picture("55-phone-versions");
        QVERIFY(click("Use the one from the computer"));
        QTest::qWait(300);
        QVERIFY(click("Synchronise"));
        QTest::qWait(300);
        picture("56-phone-replace");
        QVERIFY(m_services->phoneSync.state() == PhoneSync::Ready);
        QVERIFY(click("Replace and synchronise"));
        QTRY_COMPARE_WITH_TIMEOUT(m_services->phoneSync.undecided(), 0, 20000);
        QTRY_VERIFY_WITH_TIMEOUT(!m_services->phoneSync.isBusy(), 10000);
        QCOMPARE(m_services->phoneSync.message(), QString("Done, except for the files left out."));
        for (const QString &path : std::as_const(edited)) {
            QCOMPARE(QFileInfo(phone.filePath("Music/Hudba/") + path).size(), QFileInfo(m_services->library.root() + '/' + path).size());
        }

        // Songs in other folders and songs that only one side has. The computer is right, but one song
        // may stay.
        const QString there = phone.filePath("Music/Hudba/");
        const QString here = m_services->library.root() + '/';
        const auto put = [](const QString &path, const QByteArray &content) {
            QFile file(path);
            return QDir().mkpath(QFileInfo(path).path()) && file.open(QIODevice::WriteOnly) && file.write(content) == content.size();
        };
        for (const QString &name : {QString("První.mp3"), QString("Druhá s delším jménem, které se na úzké okno nevejde.mp3")}) {
            QVERIFY(put(here + "Klidné/Večer/" + name, name.toUtf8()) && put(there + "Různé/" + name, name.toUtf8()));
        }
        QVERIFY(put(there + "Různé/Stará jedna.mp3", "1") && put(there + "Různé/Stará druhá.mp3", "22") && put(there + "Různé/Nechat.mp3", "333"));
        QVERIFY(click("Compare again"));
        QTRY_COMPARE_WITH_TIMEOUT(m_services->phoneSync.state(), PhoneSync::Ready, 10000);
        QCOMPARE(m_services->phoneSync.undecided(), 2);
        QCOMPARE(m_services->phoneSync.files(), 3);
        QVERIFY(click("As in the computer"));
        QVERIFY(click("Delete from the phone"));
        QVERIFY(click("Only in the phone"));
        QTest::qWait(300);
        QVERIFY(click("Různé/Nechat.mp3"));
        QVERIFY(click("In different places"));
        picture("57-phone-arrangement");
        m_window->resize(420, 900);
        QTest::qWait(500);
        picture("58-phone-arrangement-narrow");
        m_window->resize(1180, 740);
        QTest::qWait(500);
        QVERIFY(click("Synchronise"));
        QTest::qWait(300);
        picture("59-phone-delete");
        QVERIFY(QFile::exists(there + "Různé/Stará jedna.mp3"));
        QVERIFY(click("Delete and synchronise"));
        QTRY_COMPARE_WITH_TIMEOUT(m_services->phoneSync.undecided(), 0, 20000);
        QTRY_VERIFY_WITH_TIMEOUT(!m_services->phoneSync.isBusy(), 10000);
        QCOMPARE(m_services->phoneSync.message(), QString("Done, except for the files left out."));
        QVERIFY(QFile::exists(there + "Klidné/Večer/První.mp3") && !QFile::exists(there + "Různé/První.mp3"));
        QVERIFY(QFile::exists(there + "Různé/Nechat.mp3") && !QFile::exists(there + "Různé/Stará jedna.mp3"));
        QVERIFY(QFile::exists(here + "Různé/Nechat.mp3") && !QFile::exists(here + "Různé/Stará jedna.mp3"));
        QVERIFY(click("Songs"));
        qunsetenv("PULS_PHONE");
    }

    void otherPrograms()
    {
        Mpris mpris(*m_services);
        const QString service = "org.mpris.MediaPlayer2.puls";
        const QString path = "/org/mpris/MediaPlayer2";
        const QString interface = "org.mpris.MediaPlayer2.Player";
        QDBusConnection listener = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "listener");
        QVERIFY(listener.connect(service, path, "org.freedesktop.DBus.Properties", "PropertiesChanged", this, SLOT(propertiesChanged(QString, QVariantMap, QStringList))));
        const auto ask = [&](const QString &method) { return busctl({"call", service, path, interface, method}); };
        const auto read = [&](const QString &property) {
            return QJsonDocument::fromJson(busctl({"get-property", service, path, interface, property})).object().value("data");
        };

        play();
        QCOMPARE(read("PlaybackStatus").toString(), QString("Playing"));
        const Track *track = m_services->library.track(m_services->player.trackId());
        QTRY_VERIFY(read("Metadata").toObject().contains("mpris:artUrl") || !track->hasCover);
        const QJsonObject metadata = read("Metadata").toObject();
        QCOMPARE(metadata["xesam:title"].toObject()["data"].toString(), track->shownTitle());
        QCOMPARE(metadata["xesam:artist"].toObject()["data"].toArray().at(0).toString(), track->shownArtist());
        QCOMPARE(metadata["mpris:length"].toObject()["data"].toDouble(), track->duration * 1000.0);
        if (track->hasCover) {
            QVERIFY(QFile::exists(QUrl(metadata["mpris:artUrl"].toObject()["data"].toString()).toLocalFile()));
        }
        QVERIFY(std::abs(read("Position").toDouble() / 1e6 - m_services->player.position()) < 1.0);

        m_services->player.playTracks({m_services->library.tracks()[0].id, m_services->library.tracks()[1].id}, 0);
        QTRY_VERIFY(m_services->player.isPlaying());
        QTest::qWait(300);
        m_announced.clear();
        QVERIFY(!ask("Next").startsWith("failed"));
        QTRY_COMPARE(m_services->player.trackId(), m_services->library.tracks()[1].id);
        QTRY_VERIFY(m_announced.contains("Metadata"));
        QCOMPARE(m_announced.count("Metadata"), 1); // once and complete
        QVERIFY(!read("CanGoNext").toBool());
        ask("PlayPause");
        QTRY_VERIFY(!m_services->player.isPlaying());
        QTRY_VERIFY(m_announced.contains("PlaybackStatus"));
        QCOMPARE(read("PlaybackStatus").toString(), QString("Paused"));
        ask("Play");
        QTRY_VERIFY(m_services->player.isPlaying());
        busctl({"call", service, path, interface, "SetPosition", "ox", Mpris::trackPath(m_services->player.trackId()).path(), "30000000"});
        QTRY_VERIFY(std::abs(m_services->player.position() - 30.0) < 2.0);
        busctl({"call", service, path, interface, "SetPosition", "ox", "/org/puls/track/999999", "90000000"}); // for a song before
        QTest::qWait(200);
        QVERIFY(m_services->player.position() < 40.0);
        busctl({"set-property", service, path, interface, "LoopStatus", "s", "Track"});
        QCOMPARE(m_services->queue.repeat(), PlayQueue::Repeat::One);
        busctl({"set-property", service, path, interface, "LoopStatus", "s", "None"});
        QCOMPARE(m_services->queue.repeat(), PlayQueue::Repeat::Off);
        QCOMPARE(QJsonDocument::fromJson(busctl({"get-property", service, path, "org.mpris.MediaPlayer2", "Identity"})).object().value("data").toString(), QString("Puls"));
        QDBusConnection::disconnectFromBus("listener");
    }

    // Nobody can see on a hidden screen whether it is smooth, but the work behind every picture
    // can be measured: a screen with 240 Hz leaves 4.2 ms for it.
    void smoothness()
    {
        if (qEnvironmentVariableIsEmpty("PULS_BENCH")) {
            QSKIP("a measurement, only on request (PULS_BENCH=1)");
        }
        const QSize before = m_window->size();
        m_services->settings.setStillBackdrop(false); // the most work there can be
        m_window->resize(2048, 1152); // 2560 × 1440 at 125 %
        QTest::qWait(500);
        play();
        const auto wheel = [this] {
            turnWheel(-120, {500, 600});
        };
        QVERIFY(click("Songs"));
        measure("songs, still", 3000, [] { });
        measure("songs, scrolling", 4000, wheel);
        QQuickItem *view = list();
        view->setProperty("contentY", 0);
        QTest::qWait(300);
        int most = 0;
        measure("songs, free wheel", 2500, [&] {
            const double from = view->property("contentY").toDouble();
            for (int i = 0; i < 12; ++i) {
                turnWheel(-60);
                QTest::qWait(4);
            }
            most = std::max(most, static_cast<int>(view->property("contentY").toDouble() - from));
        });
        qInfo("at most %d in one step, now at %.0f of %.0f", most, view->property("contentY").toDouble(), view->property("contentHeight").toDouble());
        QVERIFY(click("Statistics"));
        measure("statistics, scrolling", 2000, wheel);
        QVERIFY(click("Songs"));
        QTest::keyClick(m_window, Qt::Key_F);
        m_services->settings.setStageStyle(0);
        QTest::qWait(700);
        measure("vizualizace kolem obalu", 3000, [] { });
        m_services->settings.setStageStyle(1);
        QTest::qWait(700);
        measure("black hole", 3000, [] { });
        m_services->settings.setStageStyle(0);
        QTest::keyClick(m_window, Qt::Key_Escape);
        QTest::qWait(400);
        m_services->player.pause();
        QTest::qWait(1500);
        measure("pozastaveno", 2000, [] { });
        m_services->settings.setStillBackdrop(true);
        m_window->resize(before);
        QTest::qWait(300);
    }

    // The video has its own pace, the list beside it has that of the screen.
    void smoothnessWithVideo()
    {
        if (qEnvironmentVariableIsEmpty("PULS_BENCH")) {
            QSKIP("a measurement, only on request (PULS_BENCH=1)");
        }
        const QSize before = m_window->size();
        m_window->resize(2048, 1152);
        QTemporaryDir offer;
        const QList<qint64> songs = offerFilm(offer, "1920x1080", 25);
        QCOMPARE(songs.size(), 2);
        m_services->player.playTracks(songs, 0);
        QVERIFY(click("Songs"));
        const auto wheel = [this] {
            turnWheel(-120, {500, 600});
        };
        measure("songs with a cover, scrolling", 4000, wheel);
        QTest::keyClick(m_window, Qt::Key_V);
        QTRY_COMPARE(films().size(), 1);
        QTRY_VERIFY_WITH_TIMEOUT(films().constFirst()->property("ready").toBool(), 15000);
        QTest::qWait(1500);
        QVariant decoder;
        QMetaObject::invokeMethod(films().constFirst(), "getProperty", Q_RETURN_ARG(QVariant, decoder), Q_ARG(QString, "hwdec-current"));
        qInfo("decoded by %s", qPrintable(decoder.toString()));
        measure("songs with a video, still", 3000, [] { });
        measure("songs with a video, scrolling", 4000, wheel);
        qInfo("%.0f ms apart from the sound", films().constFirst()->property("drift").toDouble() * 1000);
        QTest::keyClick(m_window, Qt::Key_V);
        QTRY_VERIFY(films().isEmpty());
        m_window->resize(before);
        QTest::qWait(300);
        qunsetenv("PULS_YTDLP");
    }

    void narrowWindow()
    {
        m_window->resize(420, 760);
        QTest::qWait(500);
        picture("11-narrow");
        // The tabs and the buttons of the window must not lie over each other.
        QQuickItem *last = find("Settings");
        QQuickItem *close = find("Close");
        QVERIFY(last && close);
        const auto left = [](QQuickItem *item) { return item->mapToScene({0, 0}).x(); };
        QVERIFY2(left(last) + last->width() <= left(close), qPrintable(QString("%1 + %2, %3").arg(left(last)).arg(last->width()).arg(left(close))));
        // A wide control must not squeeze its name into a column of letters.
        QVERIFY(click("Settings"));
        QTest::qWait(500);
        for (const char *name : {"Highest video quality", "Space for saved videos", "Language"}) {
            QQuickItem *label = find(name, {"text"}, m_window->contentItem());
            QVERIFY(label);
            QCOMPARE(label->property("lineCount").toInt(), 1);
        }
        m_window->resize(1180, 740);
        QTest::qWait(500);
    }

    void lightLook()
    {
        QVERIFY(click("Settings"));
        m_services->settings.setColours(1);
        QTest::qWait(100);
        const auto colourOf = [this](const QString &text) {
            QQuickItem *label = find(text, {"text"}, m_window->contentItem());
            while (label && !label->inherits("QQuickText")) {
                label = find(text, {"text"}, label->childItems().value(0));
            }
            return label ? label->property("color").value<QColor>() : QColor();
        };
        QVERIFY(colourOf("Light").lightnessF() > 0.9); // on the accent colour
        QVERIFY(colourOf("Dark").lightnessF() < 0.3);
        picture("12-light");
        m_services->settings.setColours(2);
    }
};

UiTest *UiTest::s_self = nullptr;

int main(int argc, char **argv)
{
    prepareApplication();
    QGuiApplication application(argc, argv);
    setlocale(LC_NUMERIC, "C");
    chooseLanguage(QStringLiteral("en"));
    UiTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_ui.moc"
