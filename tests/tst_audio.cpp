#include "fakeaudio.h"

#include "audio/ffmpegsource.h"

#include <QProcess>
#include <QTemporaryDir>
#include <QTest>

using namespace Puls;

namespace
{

struct Recorder final : EngineListener
{
    void playbackStarted(std::uint64_t playback, bool automatic) override { started.push_back({playback, automatic}); }
    void playbackFailed(std::uint64_t playback, const std::string &) override { failed.push_back(playback); }
    void playbackHeard(std::uint64_t playback, double seconds, bool last) override
    {
        heard[playback] += seconds;
        if (last) {
            over.push_back(playback);
        }
    }
    void playbackEnded(std::uint64_t playback) override { ended.push_back(playback); }
    void outputLost() override { ++lost; }

    std::vector<std::pair<std::uint64_t, bool>> started;
    std::vector<std::uint64_t> failed;
    std::vector<std::uint64_t> over;
    std::vector<std::uint64_t> ended;
    std::map<std::uint64_t, double> heard;
    int lost = 0;
};

struct Rig
{
    FakeLibrary library;
    Recorder recorder;
    bool active = false;
    Engine engine;
    std::vector<float> out;

    Rig()
        : engine(std::make_unique<ManualOutput>(active), library.factory(), recorder, Engine::Options{false})
    {
    }

    static Engine::Request request(std::uint64_t playback, int track, double start = 0.0)
    {
        return {playback, std::to_string(track), start, 1.0F};
    }

    // Renders in blocks of the given size, the way a sound card would ask for them.
    void run(std::int64_t frames, int block = 1024)
    {
        while (frames > 0) {
            engine.decodePending();
            const int count = static_cast<int>(std::min<std::int64_t>(frames, block));
            if (active) {
                const std::size_t at = out.size();
                out.resize(at + static_cast<std::size_t>(count) * kChannels);
                engine.render(&out[at], count);
            }
            engine.dispatch();
            frames -= count;
        }
    }

    float left(std::size_t frame) const { return out[2 * frame]; }
    float right(std::size_t frame) const { return out[2 * frame + 1]; }
    std::size_t frames() const { return out.size() / 2; }
};

} // namespace

class AudioTest : public QObject
{
    Q_OBJECT

private slots:
    void gaplessIsSampleExact_data()
    {
        QTest::addColumn<int>("block");
        for (const int block : {1, 7, 256, 1024, 2048, 5000}) {
            QTest::addRow("block %d", block) << block;
        }
    }
    void gaplessIsSampleExact()
    {
        QFETCH(int, block);
        Rig rig;
        rig.library.frames = {{1, 10007}, {2, 5001}, {3, 9999}};
        rig.engine.play(Rig::request(1, 1));
        rig.engine.setNext(Rig::request(2, 2));
        // Skip the click-free start fade, which only touches the first track.
        const int fade = kSampleRate / 200;
        bool armed = false;
        while (rig.frames() < 10007 + 5001 + 9999 + 500) {
            rig.run(block, block);
            if (!armed && rig.recorder.started.size() == 2) {
                armed = true;
                rig.engine.setNext(Rig::request(3, 3));
            }
        }
        std::size_t frame = 0;
        for (const auto &[track, length] : rig.library.frames) {
            for (std::int64_t i = 0; i < length; ++i, ++frame) {
                if (track == 1 && i < fade) {
                    continue;
                }
                if (trackOf(rig.left(frame)) != track || rig.right(frame) != static_cast<float>(i) * kFrameScale) {
                    QFAIL(qPrintable(QStringLiteral("track %1 frame %2 is wrong").arg(track).arg(i)));
                }
            }
        }
        for (; frame < rig.frames(); ++frame) {
            QCOMPARE(rig.left(frame), 0.0F);
        }
        const std::vector<std::pair<std::uint64_t, bool>> expected{{1, false}, {2, true}, {3, true}};
        QCOMPARE(rig.recorder.started, expected);
        QCOMPARE(rig.recorder.ended, std::vector<std::uint64_t>{3});
        QCOMPARE(rig.recorder.over, (std::vector<std::uint64_t>{1, 2, 3}));
        QCOMPARE(rig.engine.liveDecks(), std::size_t(0));
    }

    void crossfadeStartsExactlyInTime()
    {
        Rig rig;
        const std::int64_t length = 60 * kSampleRate + 123;
        rig.library.frames = {{10, length}, {20, length}};
        rig.engine.setCrossfade(5.0);
        rig.engine.play(Rig::request(1, 10));
        rig.engine.setNext(Rig::request(2, 20));
        rig.run(2 * length);

        const std::int64_t fade = 5 * kSampleRate;
        const std::int64_t begin = length - fade;
        QCOMPARE(rig.left(begin - 1), 10 * kTrackScale);
        for (const std::int64_t i : {std::int64_t(1), fade / 4, fade / 2, fade - 2}) {
            const float phase = static_cast<float>(i) / static_cast<float>(fade) * 1.5707963F;
            const float expected = 10 * kTrackScale * std::cos(phase) + 20 * kTrackScale * std::sin(phase);
            QVERIFY2(std::abs(rig.left(begin + i) - expected) < 1e-4F, qPrintable(QString::number(i)));
        }
        QCOMPARE(rig.left(length + 10), 20 * kTrackScale);
        // The second track continues where the fade left it, nothing is skipped or repeated.
        QCOMPARE(rig.right(length + 10), static_cast<float>(fade + 10) * kFrameScale);
        QCOMPARE(rig.recorder.started.size(), std::size_t(2));
        QCOMPARE(rig.recorder.ended, std::vector<std::uint64_t>{2});
    }

    void shortTracksDoNotFadeAway()
    {
        Rig rig;
        rig.library.frames = {{1, 2 * kSampleRate}, {2, 2 * kSampleRate}, {3, 100}};
        rig.engine.setCrossfade(10.0);
        rig.engine.play(Rig::request(1, 1));
        rig.engine.setNext(Rig::request(2, 2));
        rig.run(kSampleRate);
        QCOMPARE(rig.recorder.started.size(), std::size_t(1));
        QCOMPARE(trackOf(rig.left(rig.frames() - 1)), 1);
        rig.run(kSampleRate);
        QCOMPARE(rig.recorder.started.size(), std::size_t(2));
        rig.engine.setNext(Rig::request(3, 3));
        rig.run(4 * kSampleRate);
        QCOMPARE(rig.recorder.started.size(), std::size_t(3));
        QCOMPARE(rig.recorder.ended, std::vector<std::uint64_t>{3});
        QCOMPARE(rig.engine.liveDecks(), std::size_t(0));
        QVERIFY(!rig.active);
    }

    void silenceAroundTracksIsSkippedWhenFading()
    {
        struct Padded final : AudioSource
        {
            int read(float *out, int frames) override
            {
                const int count = static_cast<int>(std::min<std::int64_t>(frames, 40 * kSampleRate - position));
                for (int i = 0; i < count; ++i, ++position) {
                    const bool sound = position >= 3 * kSampleRate && position < 36 * kSampleRate;
                    out[2 * i] = out[2 * i + 1] = sound ? 0.5F : 0.0F;
                }
                return std::max(count, 0);
            }
            std::int64_t position = 0;
        };
        bool active = false;
        Recorder recorder;
        Engine engine(std::make_unique<ManualOutput>(active),
                      [](const std::string &, double, std::string &) { return std::make_unique<Padded>(); }, recorder,
                      Engine::Options{false});
        engine.setCrossfade(4.0);
        engine.play({1, "x", 0.0, 1.0F});
        engine.setNext({2, "x", 0.0, 1.0F});
        std::vector<float> block(2048);
        std::int64_t frame = 0;
        std::int64_t silent = 0;
        std::int64_t secondStarted = -1;
        while (recorder.ended.empty() && frame < 100 * kSampleRate) {
            engine.decodePending();
            engine.render(block.data(), 1024);
            engine.dispatch();
            for (int i = 0; i < 1024; ++i) {
                silent += block[2 * i] < 0.1F ? 1 : 0;
            }
            if (secondStarted < 0 && recorder.started.size() == 2) {
                secondStarted = frame;
            }
            frame += 1024;
        }
        // 33 s of sound per track: the fade begins 4 s before the sound ends, not the file.
        QVERIFY(std::abs(secondStarted - 29 * kSampleRate) < kSampleRate / 5);
        QVERIFY(silent < kSampleRate / 4);
    }

    void skippingReplacesTheTrack()
    {
        Rig rig;
        for (int track = 1; track <= 30; ++track) {
            rig.library.frames[track] = 100 * kSampleRate;
        }
        rig.engine.setCrossfade(6.0);
        rig.engine.play(Rig::request(1, 1));
        rig.engine.setNext(Rig::request(2, 2));
        rig.run(kSampleRate);
        // Somebody hammers the button.
        for (int track = 2; track <= 30; ++track) {
            rig.engine.play(Rig::request(100 + track, track));
            rig.run(500, 500);
        }
        rig.run(2 * kSampleRate);
        QCOMPARE(trackOf(rig.left(rig.frames() - 1)), 30);
        QCOMPARE(rig.recorder.started.back().first, std::uint64_t(130));
        QCOMPARE(rig.engine.liveDecks(), std::size_t(1));
        QCOMPARE(rig.recorder.over.size(), std::size_t(30)); // 29 replaced ones and the unused next
    }

    void seekKeepsThePlaybackAndTheNextTrack()
    {
        Rig rig;
        rig.library.frames = {{1, 200 * kSampleRate}, {2, 5 * kSampleRate}};
        rig.engine.play(Rig::request(1, 1));
        rig.engine.setNext(Rig::request(2, 2));
        rig.run(kSampleRate);
        rig.engine.seek(190.0);
        QVERIFY(std::abs(rig.engine.position() - 190.0) < 0.01);
        rig.run(kSampleRate);
        QVERIFY(std::abs(rig.engine.position() - 191.0) < 0.05);
        QCOMPARE(rig.recorder.started.size(), std::size_t(1)); // a seek is not a new playback
        QVERIFY(rig.recorder.over.empty());
        rig.run(20 * kSampleRate);
        QCOMPARE(rig.recorder.started.size(), std::size_t(2));
        QVERIFY(rig.recorder.started.back().second);
        QVERIFY(std::abs(rig.recorder.heard[1] - 11.0) < 0.1); // 1 s before and 10 s after the seek
    }

    void pauseReleasesTheDevice()
    {
        Rig rig;
        rig.library.frames = {{1, 100 * kSampleRate}, {2, 100 * kSampleRate}};
        rig.engine.play(Rig::request(1, 1));
        rig.engine.setNext(Rig::request(2, 2));
        rig.run(kSampleRate);
        rig.engine.pause();
        rig.run(kSampleRate);
        QVERIFY(!rig.active);
        const double paused = rig.engine.position();
        QVERIFY(paused < 1.2);

        // Moving around while paused must not wake the device either.
        rig.engine.seek(50.0);
        QCOMPARE(rig.engine.position(), 50.0);
        QVERIFY(!rig.active);
        QVERIFY(rig.recorder.over.empty()); // neither of them is over, both are still to be heard
        rig.engine.resume();
        QVERIFY(rig.active);
        rig.run(kSampleRate);
        QVERIFY(std::abs(rig.engine.position() - 51.0) < 0.05);
        rig.engine.seek(99.0);
        rig.run(3 * kSampleRate);
        QCOMPARE(trackOf(rig.left(rig.frames() - 1)), 2); // the next track survived all that
        const std::vector<std::pair<std::uint64_t, bool>> expected{{1, false}, {2, true}};
        QCOMPARE(rig.recorder.started, expected);
        QCOMPARE(rig.recorder.over, std::vector<std::uint64_t>{1});
        QVERIFY2(std::abs(rig.recorder.heard[1] - 3.1) < 0.1, qPrintable(QString::number(rig.recorder.heard[1]))); // with the fades
    }

    void aPausedAndMovedTrackIsReportedWhenDropped()
    {
        Rig rig;
        rig.library.frames = {{1, 100 * kSampleRate}, {2, 100 * kSampleRate}};
        rig.engine.play(Rig::request(1, 1));
        rig.run(5 * kSampleRate);
        rig.engine.pause();
        rig.run(kSampleRate);
        rig.engine.seek(50.0);
        QVERIFY(rig.recorder.over.empty());
        rig.engine.play(Rig::request(2, 2));
        rig.run(kSampleRate);
        QCOMPARE(rig.recorder.over, std::vector<std::uint64_t>{1});
        QVERIFY(std::abs(rig.recorder.heard[1] - 5.0) < 0.1);
    }

    void theVolumeIsRightFromTheFirstSample()
    {
        Rig rig;
        rig.library.frames = {{50, 30 * kSampleRate}, {60, 30 * kSampleRate}};
        const auto loudest = [&rig](std::size_t from) {
            float most = 0.0F;
            for (std::size_t frame = from; frame < rig.frames(); ++frame) {
                most = std::max(most, rig.left(frame));
            }
            return most;
        };
        rig.engine.setVolume(0.1F);
        rig.engine.play(Rig::request(1, 50));
        rig.run(kSampleRate);
        QVERIFY2(loudest(0) < 0.0501F, qPrintable(QString::number(loudest(0))));
        // Turned down while paused, then another track.
        rig.engine.pause();
        rig.run(kSampleRate);
        rig.engine.setVolume(0.01F);
        std::size_t from = rig.frames();
        rig.engine.play(Rig::request(2, 60));
        rig.run(kSampleRate);
        QVERIFY2(loudest(from) < 0.00601F, qPrintable(QString::number(loudest(from))));
        // Turned off while paused, then the same track goes on.
        rig.engine.pause();
        rig.run(kSampleRate);
        rig.engine.setVolume(0.0F);
        from = rig.frames();
        rig.engine.resume();
        rig.run(kSampleRate);
        QCOMPARE(loudest(from), 0.0F);
        // While something can be heard, the volume glides.
        rig.engine.setVolume(1.0F);
        from = rig.frames();
        rig.run(kSampleRate);
        QVERIFY(rig.left(from) < 0.01F);
        QCOMPARE(rig.left(rig.frames() - 1), 0.6F);
    }

    void seekingNearTheEndKeepsTheEndingAudible()
    {
        Rig rig;
        rig.library.frames = {{10, 60 * kSampleRate}, {20, 60 * kSampleRate}};
        rig.engine.setCrossfade(4.0);
        rig.engine.play(Rig::request(1, 10));
        rig.engine.setNext(Rig::request(2, 20));
        rig.run(kSampleRate);
        // Three seconds are left, so the crossfade begins right away and at full strength.
        rig.engine.seek(57.0);
        const std::size_t from = rig.frames();
        rig.run(4 * kSampleRate);
        for (const double time : {0.1, 1.0, 2.0, 2.9}) {
            const auto phase = static_cast<float>(time / 3.0 * M_PI / 2.0);
            const float expected = 10 * kTrackScale * std::cos(phase) + 20 * kTrackScale * std::sin(phase);
            const float level = rig.left(from + static_cast<std::size_t>(time * kSampleRate));
            QVERIFY2(std::abs(level - expected) < 1e-3F, qPrintable(QString("%1 s: %2 instead of %3").arg(time).arg(level).arg(expected)));
        }
    }

    void anUnreadableTrackIsReported()
    {
        Rig rig;
        rig.library.frames = {{1, 3 * kSampleRate}, {3, 3 * kSampleRate}};
        rig.engine.play(Rig::request(1, 1));
        rig.engine.setNext(Rig::request(2, 2)); // does not exist
        rig.run(kSampleRate);
        QCOMPARE(rig.recorder.failed, std::vector<std::uint64_t>{2});
        rig.engine.setNext(Rig::request(3, 3));
        rig.run(3 * kSampleRate);
        QCOMPARE(rig.recorder.started.back().first, std::uint64_t(3));
        rig.engine.play(Rig::request(4, 4)); // does not exist either
        rig.run(kSampleRate);
        QCOMPARE(rig.recorder.failed, (std::vector<std::uint64_t>{2, 4}));
    }

    void aFailedSeekLeavesTheTrackPlaying()
    {
        Rig rig;
        rig.library.frames = {{1, 100 * kSampleRate}, {2, 100 * kSampleRate}};
        rig.engine.play(Rig::request(1, 1));
        rig.engine.setNext(Rig::request(2, 2));
        rig.run(kSampleRate);
        rig.library.frames.erase(1); // deleted while it plays; it is open, so it can go on
        rig.engine.seek(80.0);
        rig.run(kSampleRate);
        QVERIFY(rig.recorder.failed.empty());
        QVERIFY(std::abs(rig.engine.position() - 2.0) < 0.05);
        QCOMPARE(trackOf(rig.left(rig.frames() - 1)), 1);
        rig.engine.seek(70.0); // and again
        rig.run(98 * kSampleRate);
        QVERIFY(std::abs(rig.engine.position() - 100.0) < 0.05 || rig.engine.currentPlayback() == 2);
        rig.run(2 * kSampleRate);
        const std::vector<std::pair<std::uint64_t, bool>> expected{{1, false}, {2, true}};
        QCOMPARE(rig.recorder.started, expected);
        QCOMPARE(trackOf(rig.left(rig.frames() - 1)), 2);
        QVERIFY(std::abs(rig.recorder.heard[1] - 100.0) < 0.1);
    }

    void aMovedFileIsFoundAgain()
    {
        Rig rig;
        rig.library.frames = {{1, 80 * kSampleRate}, {2, 80 * kSampleRate}};
        rig.engine.play(Rig::request(1, 1));
        rig.engine.setNext(Rig::request(2, 2));
        rig.run(kSampleRate);
        rig.library.frames = {{11, 80 * kSampleRate}, {12, 80 * kSampleRate}};
        rig.engine.setPath(1, "11");
        rig.engine.setPath(2, "12");
        rig.engine.seek(50.0);
        rig.run(kSampleRate);
        QCOMPARE(trackOf(rig.left(rig.frames() - 1)), 11);
        QVERIFY(std::abs(rig.engine.position() - 51.0) < 0.05);
        // The same while nothing but the wish is left of both.
        rig.engine.pause();
        rig.run(kSampleRate);
        rig.engine.seek(78.0);
        rig.library.frames = {{21, 80 * kSampleRate}, {22, 80 * kSampleRate}};
        rig.engine.setPath(1, "21");
        rig.engine.setPath(2, "22");
        rig.engine.resume();
        rig.run(kSampleRate);
        QCOMPARE(trackOf(rig.left(rig.frames() - 1)), 21);
        rig.run(2 * kSampleRate);
        QCOMPARE(trackOf(rig.left(rig.frames() - 1)), 22);
        QVERIFY(rig.recorder.failed.empty());
    }

    void withoutADeviceItAsksForHelp()
    {
        struct Dead final : Output
        {
            bool setActive(bool active) override { return !active; }
        };
        FakeLibrary library;
        library.frames = {{1, 100 * kSampleRate}};
        Recorder recorder;
        Engine engine(std::make_unique<Dead>(), library.factory(), recorder, Engine::Options{false});
        engine.play(Rig::request(1, 1));
        QCOMPARE(recorder.lost, 1);
        engine.pause();
        engine.resume();
        QCOMPARE(recorder.lost, 2);
        QVERIFY(!engine.reviveOutput());
        QCOMPARE(recorder.lost, 2); // whoever revives it knows
    }

    void aFileWithoutSoundIsReported()
    {
        Rig rig;
        rig.library.frames = {{1, 0}, {2, 3 * kSampleRate}, {3, 0}};
        rig.engine.play(Rig::request(1, 1));
        rig.run(kSampleRate);
        QCOMPARE(rig.recorder.failed, std::vector<std::uint64_t>{1});
        QVERIFY(rig.recorder.started.empty());
        rig.engine.play(Rig::request(2, 2));
        rig.engine.setNext(Rig::request(3, 3));
        rig.run(kSampleRate);
        QCOMPARE(rig.recorder.failed, (std::vector<std::uint64_t>{1, 3}));
        // Moving behind the real end is no fault of the file.
        rig.engine.seek(20.0);
        rig.run(kSampleRate);
        QCOMPARE(rig.recorder.failed.size(), std::size_t(2));
        QCOMPARE(rig.recorder.ended, std::vector<std::uint64_t>{2});
    }

    void aSilentTrackLastsAsLongAsItShould()
    {
        struct Silence final : AudioSource
        {
            int read(float *out, int frames) override
            {
                const int count = std::min(frames, left);
                std::fill_n(out, 2 * count, 0.0F);
                left -= count;
                return count;
            }
            int left = 5 * kSampleRate;
        };
        bool active = false;
        Recorder recorder;
        Engine engine(std::make_unique<ManualOutput>(active),
                      [](const std::string &, double, std::string &) { return std::make_unique<Silence>(); }, recorder, Engine::Options{false});
        engine.setCrossfade(1.0); // the kind of transition that skips silence
        engine.play({1, "x", 0.0, 1.0F});
        engine.setNext({2, "x", 0.0, 1.0F});
        std::vector<float> block(2048);
        const auto run = [&](int seconds) {
            for (int i = 0; i < seconds * kSampleRate / 1024; ++i) {
                engine.decodePending();
                engine.render(block.data(), 1024);
                engine.dispatch();
            }
        };
        run(3);
        QVERIFY(std::abs(engine.position() - 3.0) < 0.05);
        QCOMPARE(recorder.started.size(), std::size_t(1));
        run(2);
        QCOMPARE(recorder.started.size(), std::size_t(2));
        run(6);
        QCOMPARE(recorder.ended, std::vector<std::uint64_t>{2});
        QVERIFY(recorder.failed.empty());
    }

    // Commands that reach the mixer a moment after it has moved on by itself. This is the
    // situation in which a player can end up repeating a song or showing the wrong one.
    void lateCommandsCannotConfuseTheOrder()
    {
        for (int late = 0; late < 3; ++late) {
            Rig rig;
            rig.library.frames = {{1, 4800}, {2, 30 * kSampleRate}, {3, 30 * kSampleRate}};
            rig.engine.play(Rig::request(1, 1));
            rig.engine.setNext(Rig::request(2, 2));
            rig.engine.decodePending();
            std::vector<float> block(2 * 6000);
            rig.engine.render(block.data(), 6000); // track 2 is already audible, nobody knows yet
            QCOMPARE(trackOf(block[2 * 5999]), 2);
            if (late == 0) { // replace the follow-up of track 1
                rig.engine.setNext(Rig::request(3, 3));
                rig.run(25 * kSampleRate);
                QCOMPARE(trackOf(rig.left(rig.frames() - 1)), 2);
                QCOMPARE(rig.recorder.started.back().first, std::uint64_t(2));
                QCOMPARE(rig.engine.currentPlayback(), std::uint64_t(2));
            } else if (late == 1) { // seek within track 1
                rig.engine.seek(0.01);
                rig.run(2 * kSampleRate);
                QCOMPARE(trackOf(rig.left(rig.frames() - 1)), 2);
                QCOMPARE(rig.engine.currentPlayback(), std::uint64_t(2));
                QCOMPARE(rig.recorder.started.back().first, std::uint64_t(2));
            } else { // pick another track
                rig.engine.play(Rig::request(3, 3));
                rig.run(2 * kSampleRate);
                QCOMPARE(trackOf(rig.left(rig.frames() - 1)), 3);
                QCOMPARE(rig.engine.currentPlayback(), std::uint64_t(3));
                QCOMPARE(rig.recorder.started.back().first, std::uint64_t(3));
            }
        }
    }

    void pausingAtTheVeryEndKeepsTheOrder()
    {
        Rig rig;
        rig.library.frames = {{1, 4800}, {2, 30 * kSampleRate}};
        rig.engine.play(Rig::request(1, 1));
        rig.engine.setNext(Rig::request(2, 2));
        rig.engine.decodePending();
        std::vector<float> block(2 * 6000);
        rig.engine.render(block.data(), 6000); // already in track 2, nobody knows yet
        rig.engine.pause();
        rig.engine.seek(0.05);
        rig.run(kSampleRate);
        QCOMPARE(rig.engine.currentPlayback(), std::uint64_t(1));
        rig.engine.resume();
        rig.run(kSampleRate);
        const std::vector<std::pair<std::uint64_t, bool>> expected{{1, false}, {2, true}};
        QCOMPARE(rig.recorder.started, expected);
        QCOMPARE(trackOf(rig.left(rig.frames() - 1)), 2);
    }

    void aStarvedTrackIsLetGo()
    {
        Rig rig;
        rig.library.frames = {{1, 100 * kSampleRate}};
        rig.engine.play(Rig::request(1, 1));
        rig.engine.decodePending(1); // the disk is slow, only the very beginning is there
        std::vector<float> block(2 * 2048);
        rig.engine.render(block.data(), 2048);
        rig.engine.dispatch();
        QCOMPARE(rig.recorder.started.size(), std::size_t(1));
        rig.engine.stop();
        for (int i = 0; i < 40; ++i) {
            rig.engine.render(block.data(), 2048);
            rig.engine.dispatch();
        }
        QCOMPARE(rig.engine.liveDecks(), std::size_t(0));
        QVERIFY(!rig.active);
    }

    // Commands may come much faster than the sound card asks for sound, and none of them gets lost.
    void commandsOutrunTheSound()
    {
        Rig rig;
        rig.library.frames = {{1, 60 * kSampleRate}, {2, 60 * kSampleRate}};
        rig.engine.play(Rig::request(1, 1));
        for (std::uint64_t playback = 2; playback < 602; ++playback) {
            rig.engine.setNext(Rig::request(playback, 1));
        }
        rig.engine.play(Rig::request(602, 2));
        rig.run(kSampleRate);
        QCOMPARE(rig.engine.currentPlayback(), std::uint64_t(602));
        QCOMPARE(rig.engine.liveDecks(), std::size_t(1));
        QCOMPARE(rig.recorder.started.back().first, std::uint64_t(602));
    }

    // The same rig on real threads, with the control side doing random things. Run under the
    // thread sanitizer it also proves the lock-free parts.
    void randomAbuseOnRealThreads()
    {
        FakeLibrary library;
        for (int track = 1; track <= 20; ++track) {
            library.frames[track] = 500 + track * 7919;
        }
        library.frames[7] = 25 * kSampleRate;
        bool active = false;
        Recorder recorder;
        Engine engine(std::make_unique<ManualOutput>(active), library.factory(), recorder);
        std::atomic<bool> quit{false};
        std::thread audio([&] {
            std::vector<float> block(2 * 2048);
            while (!quit) {
                engine.render(block.data(), 2048);
                std::this_thread::yield();
            }
        });
        std::mt19937 random(7);
        std::uint64_t playback = 0;
        const auto pick = [&] { return static_cast<int>(random() % 21) + 1; }; // 21 does not exist
        const int steps = qEnvironmentVariableIntValue("PULS_ABUSE_STEPS") > 0 ? qEnvironmentVariableIntValue("PULS_ABUSE_STEPS") : 4000;
        const std::size_t enough = static_cast<std::size_t>(steps) / 40;
        // On a busy computer the other threads get less done, so it may take longer.
        for (int step = 0; step < steps || (recorder.started.size() <= enough && step < 20 * steps); ++step) {
            switch (random() % 9) {
            case 0:
            case 1:
                engine.play(Rig::request(++playback, pick()));
                break;
            case 2:
            case 3:
            case 4:
                engine.setNext(Rig::request(++playback, pick()));
                break;
            case 5:
                engine.seek(static_cast<double>(random() % 100) / 25.0);
                break;
            case 6:
                engine.pause();
                break;
            case 7:
                engine.resume();
                break;
            case 8:
                engine.setCrossfade(static_cast<double>(random() % 3));
                break;
            }
            engine.dispatch();
            if (step % 16 == 0) {
                std::this_thread::sleep_for(std::chrono::microseconds(random() % 400));
            }
        }
        engine.stop();
        for (int i = 0; i < 2000 && engine.liveDecks() > 0; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            engine.dispatch();
        }
        quit = true;
        audio.join();
        QCOMPARE(engine.liveDecks(), std::size_t(0));
        // Every playback starts at most once, whatever happened around it.
        std::map<std::uint64_t, int> starts;
        for (const auto &[id, automatic] : recorder.started) {
            QCOMPARE(++starts[id], 1);
        }
        // And the listener hears about its end exactly once.
        std::map<std::uint64_t, int> ends;
        for (const std::uint64_t id : recorder.over) {
            QCOMPARE(++ends[id], 1);
        }
        for (const auto &[id, count] : starts) {
            QVERIFY2(ends.contains(id), qPrintable(QString("playback %1 never ended").arg(id)));
        }
        QVERIFY2(recorder.started.size() > enough, qPrintable(QString::number(recorder.started.size())));
    }

    void realFilesDecodeWithoutGaps_data()
    {
        QTest::addColumn<QString>("suffix");
        QTest::addColumn<QStringList>("codec");
        QTest::addColumn<int>("rate");
        QTest::addColumn<double>("tolerance");
        QTest::newRow("wav 48k") << "wav" << QStringList{"-c:a", "pcm_f32le"} << 48000 << 1e-6;
        QTest::newRow("flac 44.1k") << "flac" << QStringList{"-c:a", "flac"} << 44100 << 0.01;
        // Before FFmpeg 9.1 its encoder put noise in the place of a tone that has just begun, unless told not to.
        QTest::newRow("aac in m4a") << "m4a" << QStringList{"-c:a", "aac", "-b:a", "256k", "-aac_pns", "0"} << 44100 << 0.06;
        QTest::newRow("mp3") << "mp3" << QStringList{"-c:a", "libmp3lame", "-b:a", "320k"} << 44100 << 0.06;
    }
    // One continuous tone cut into two files has to come out as one continuous tone.
    void realFilesDecodeWithoutGaps()
    {
        QFETCH(QString, suffix);
        QFETCH(QStringList, codec);
        QFETCH(int, rate);
        QFETCH(double, tolerance);
        QTemporaryDir folder;
        const QString tone = QStringLiteral("aevalsrc=0.5*sin(2*PI*441*(t+%1))|0.5*sin(2*PI*441*(t+%1)):s=%2:d=2");
        QStringList files;
        for (int part = 0; part < 2; ++part) {
            files << folder.filePath(QStringLiteral("%1.%2").arg(part).arg(suffix));
            QStringList arguments{"-v", "error", "-f", "lavfi", "-i", tone.arg(part * 2).arg(rate)};
            QCOMPARE(QProcess::execute("ffmpeg", arguments + codec + QStringList{files.last()}), 0);
        }
        std::vector<float> joined;
        for (const QString &file : files) {
            std::string error;
            const auto source = FfmpegSource::open(file.toStdString(), 0.0, error);
            QVERIFY2(source, error.c_str());
            std::vector<float> block(2 * 1000);
            while (const int count = source->read(block.data(), 1000)) {
                joined.insert(joined.end(), block.begin(), block.begin() + 2 * count);
            }
        }
        QVERIFY2(std::abs(static_cast<int>(joined.size() / 2) - 4 * kSampleRate) <= 4,
                 qPrintable(QString::number(joined.size() / 2)));
        double worst = 0.0;
        for (int frame = 2 * kSampleRate - 2000; frame < 2 * kSampleRate + 2000; ++frame) {
            const double expected = 0.5 * std::sin(2.0 * M_PI * 441.0 * frame / kSampleRate);
            worst = std::max(worst, std::abs(joined[2 * frame] - expected));
        }
        QVERIFY2(worst <= tolerance, qPrintable(QStringLiteral("error %1 around the join").arg(worst)));

        // A seek lands on the exact sample.
        std::string error;
        const auto source = FfmpegSource::open(files[0].toStdString(), 1.0, error);
        std::vector<float> block(2 * 2000);
        QCOMPARE(source->read(block.data(), 2000), 2000);
        double seekError = 0.0;
        for (int i = 200; i < 2000; ++i) {
            const double expected = 0.5 * std::sin(2.0 * M_PI * 441.0 * (kSampleRate + i) / kSampleRate);
            seekError = std::max(seekError, std::abs(block[2 * i] - expected));
        }
        QVERIFY2(seekError <= tolerance, qPrintable(QStringLiteral("error %1 after a seek").arg(seekError)));
    }

    void impossibleSamplesAreLeftOut()
    {
        QTemporaryDir folder;
        const QString file = folder.filePath("damaged.wav");
        const QString channel = "if(eq(n,1000),1/0,if(eq(n,2000),0/0,if(eq(n,3000),1e30,0.25)))";
        const QString sound = QString("aevalsrc='%1|%1':s=48000:d=1").arg(channel);
        QCOMPARE(QProcess::execute("ffmpeg", {"-v", "error", "-f", "lavfi", "-i", sound, "-c:a", "pcm_f32le", file}), 0);
        std::string error;
        const auto source = FfmpegSource::open(file.toStdString(), 0.0, error);
        QVERIFY2(source, error.c_str());
        std::vector<float> block(2 * 4000);
        QCOMPARE(source->read(block.data(), 4000), 4000);
        int odd = 0;
        for (const float sample : block) {
            QVERIFY(std::isfinite(sample) && std::abs(sample) <= 8.0F);
            odd += std::abs(sample - 0.25F) > 0.01F ? 1 : 0;
        }
        QCOMPARE(odd, 6); // three frames in both channels
    }
};

QTEST_GUILESS_MAIN(AudioTest)
#include "tst_audio.moc"
