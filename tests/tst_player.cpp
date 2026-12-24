#include "fakeaudio.h"

#include "core/player.h"

#include <QSignalSpy>
#include <QTest>

#include <map>
#include <set>

using namespace Puls;

namespace
{

struct Rig
{
    FakeLibrary library;
    PlayQueue queue;
    bool active = false;
    Player player;
    std::vector<int> audible; // songs in the order they were heard, consecutive samples merged
    std::vector<float> block;
    float level = 0.0F;
    int steady = 0;
    std::map<int, qint64> length; // milliseconds, where the file claims something else
    std::set<int> gone;

    Rig()
        : player(queue,
                 [this](qint64 track) -> std::optional<Player::Playable> {
                     const auto found = library.frames.find(static_cast<int>(track));
                     if (track >= 90 || gone.contains(static_cast<int>(track))) {
                         return std::nullopt; // the file is gone
                     }
                     const qint64 frames = found == library.frames.end() ? kSampleRate : found->second;
                     const auto claimed = length.find(static_cast<int>(track));
                     return Player::Playable{std::to_string(track), 1.0F,
                                             claimed == length.end() ? frames * 1000 / kSampleRate : claimed->second, QString::number(track)};
                 },
                 std::make_unique<ManualOutput>(active), library.factory(), Engine::Options{false})
    {
    }

    void run(std::int64_t frames, int size = 512)
    {
        block.resize(static_cast<std::size_t>(size) * 2);
        for (; frames > 0; frames -= size) {
            player.engine().decodePending();
            if (active) {
                player.engine().render(block.data(), size);
                for (int i = 0; i < size; ++i) {
                    // A song is identified by a level that stays the same; fades keep changing it.
                    steady = block[2 * i] == level ? steady + 1 : 0;
                    level = block[2 * i];
                    if (steady == 60 && level > 0.0F && (audible.empty() || audible.back() != trackOf(level))) {
                        audible.push_back(trackOf(level));
                    }
                }
            }
            player.engine().dispatch();
        }
    }

    QList<qint64> songs(int count, std::int64_t frames)
    {
        QList<qint64> list;
        for (int track = 1; track <= count; ++track) {
            library.frames[track] = frames + track * 37;
            list.append(track);
        }
        return list;
    }
    std::vector<int> range(int from, int to)
    {
        std::vector<int> expected(to - from + 1);
        std::iota(expected.begin(), expected.end(), from);
        return expected;
    }
};

} // namespace

class PlayerTest : public QObject
{
    Q_OBJECT

private slots:
    void everySongPlaysOnceInOrder_data()
    {
        QTest::addColumn<double>("crossfade");
        QTest::newRow("gapless") << 0.0;
        QTest::newRow("short fade") << 0.5;
        QTest::newRow("fade longer than the songs") << 12.0;
    }
    void everySongPlaysOnceInOrder()
    {
        QFETCH(double, crossfade);
        Rig rig;
        rig.player.setCrossfade(crossfade);
        QSignalSpy heard(&rig.player, &Player::heard);
        // Not more than 60: louder pairs would reach the limiter during a fade.
        rig.player.playTracks(rig.songs(60, 2 * kSampleRate), 0);
        rig.run(60LL * 3 * kSampleRate);
        QCOMPARE(rig.audible, rig.range(1, 60));
        QCOMPARE(heard.size(), 60);
        for (int i = 0; i < 60; ++i) {
            QCOMPARE(heard[i][0].toInt(), i + 1);
            QVERIFY(heard[i][3].toBool());
        }
        QVERIFY(!rig.player.isPlaying());
        QVERIFY(!rig.active);
        QCOMPARE(rig.queue.currentIndex(), 0); // ready to start over
    }

    void repeatModes()
    {
        Rig rig;
        QSignalSpy heard(&rig.player, &Player::heard);
        rig.queue.setRepeat(PlayQueue::Repeat::All);
        rig.player.playTracks(rig.songs(3, kSampleRate), 1);
        rig.run(7 * kSampleRate);
        QCOMPARE(std::vector(rig.audible.begin(), rig.audible.begin() + 6), (std::vector{2, 3, 1, 2, 3, 1}));
        rig.queue.setRepeat(PlayQueue::Repeat::One);
        rig.player.playRow(0);
        rig.run(6000); // the song that was cut off gets reported, too
        heard.clear();
        rig.audible.clear();
        rig.steady = 0;
        rig.run(4 * kSampleRate);
        QCOMPARE(rig.audible, std::vector{1});
        QCOMPARE(heard.size(), 4); // each repetition counts
        rig.player.next(); // a person pressing "next" still gets the next song
        rig.run(kSampleRate / 2);
        QCOMPARE(rig.player.trackId(), 2);
    }

    void whatIsOnScreenIsWhatPlays()
    {
        Rig rig;
        rig.queue.setShuffled(true);
        rig.player.playTracks(rig.songs(40, kSampleRate / 2), 20);
        QCOMPARE(rig.queue.currentIndex(), 0);
        QCOMPARE(rig.player.trackId(), 21);
        std::vector<int> shown;
        for (int row = 0; row < rig.queue.size(); ++row) {
            shown.push_back(static_cast<int>(rig.queue.trackAt(row)));
        }
        QVERIFY(shown != rig.range(1, 40));
        rig.run(25 * kSampleRate);
        QCOMPARE(rig.audible, shown);

        rig.player.playRow(5);
        const qint64 playing = rig.player.trackId();
        rig.queue.setShuffled(false);
        QCOMPARE(rig.queue.trackAt(rig.queue.currentIndex()), playing);
        QCOMPARE(rig.queue.currentIndex(), static_cast<int>(playing) - 1);
        rig.audible.clear();
        rig.run(2 * kSampleRate);
        QCOMPARE(rig.audible[1], playing == 40 ? 1 : static_cast<int>(playing) + 1);
    }

    void queueEditsTakeEffectImmediately()
    {
        Rig rig;
        rig.player.playTracks(rig.songs(9, kSampleRate), 0);
        rig.run(kSampleRate / 4);
        rig.queue.insertNext({7});
        rig.queue.insertNext({8});
        rig.queue.removeAt(3); // song 2
        rig.queue.move(3, 5); // song 3 behind 4 and 5
        rig.queue.append({1});
        rig.run(12 * kSampleRate);
        QCOMPARE(rig.audible, (std::vector{1, 8, 7, 4, 5, 3, 6, 7, 8, 9, 1}));
    }

    void openedSongsPlayAtOnceAndTheQueueGoesOn()
    {
        Rig rig;
        rig.player.playTracks(rig.songs(9, kSampleRate), 1);
        rig.run(kSampleRate / 4);
        rig.player.playNow({8, 9});
        QCOMPARE(rig.player.trackId(), 8);
        rig.run(kSampleRate / 4);
        rig.player.playNow({});
        QCOMPARE(rig.player.trackId(), 8);
        rig.run(9 * kSampleRate);
        QCOMPARE(rig.audible, (std::vector{2, 8, 9, 3, 4, 5, 6, 7, 8, 9}));
        // Nothing in the queue yet, or nothing playing.
        Rig empty;
        empty.songs(3, kSampleRate);
        empty.player.playNow({3});
        QVERIFY(empty.player.isPlaying());
        QCOMPARE(empty.queue.size(), 1);
        empty.player.pause();
        empty.player.playNow({1, 2});
        QVERIFY(empty.player.isPlaying());
        QCOMPARE(empty.player.trackId(), 1);
    }

    void removingThePlayingSongLetsItFinish()
    {
        Rig rig;
        rig.player.playTracks(rig.songs(5, kSampleRate), 1);
        rig.run(kSampleRate / 4);
        rig.queue.removeAt(1);
        QCOMPARE(rig.queue.currentIndex(), -1);
        rig.run(4 * kSampleRate);
        QCOMPARE(rig.audible, (std::vector{2, 3, 4, 5}));
    }

    void unplayableSongsAreSkipped()
    {
        Rig rig;
        rig.songs(4, kSampleRate);
        QSignalSpy problems(&rig.player, &Player::problem);
        rig.player.playTracks({95, 1, 50, 96, 2, 51, 52, 97, 3}, 0); // 50 to 52 do not decode, 90+ are missing
        rig.run(6 * kSampleRate);
        QCOMPARE(rig.audible, (std::vector{1, 2, 3}));
        QCOMPARE(problems.size(), 3);
        rig.player.playTracks({50, 95, 51}, 0);
        rig.run(kSampleRate);
        QVERIFY(!rig.player.isPlaying());
        QCOMPARE(rig.player.trackId(), 0);
        rig.queue.setRepeat(PlayQueue::Repeat::All); // must not spin forever
        rig.player.playTracks({50, 95, 51}, 1);
        rig.run(kSampleRate);
        QVERIFY(!rig.player.isPlaying());
    }

    void lengthsThatAreWrongDoNoHarm()
    {
        Rig rig;
        rig.library.frames = {{1, 20 * kSampleRate}, {2, 20 * kSampleRate}, {3, 400 * kSampleRate}};
        rig.length = {{1, 5000}, {3, 0}}; // one file claims less than there is, one says nothing
        QSignalSpy heard(&rig.player, &Player::heard);
        rig.player.playTracks({1, 2, 3}, 0);
        rig.run(8 * kSampleRate);
        rig.player.seek(13.0); // five seconds forward, past what the file admits
        rig.run(kSampleRate / 2);
        QVERIFY(rig.player.position() > 7.9);
        rig.player.seek(3.0);
        rig.run(kSampleRate / 2);
        QVERIFY(std::abs(rig.player.position() - 3.5) < 0.1);
        rig.player.playRow(2);
        QCOMPARE(rig.player.duration(), 0.0);
        rig.run(10 * kSampleRate);
        rig.player.seek(60.0);
        rig.run(kSampleRate);
        QVERIFY(std::abs(rig.player.position() - 61.0) < 0.1);
        rig.player.playRow(1);
        rig.run(kSampleRate);
        QCOMPARE(heard.size(), 2);
        QCOMPARE(heard[1][0].toInt(), 3);
        QVERIFY(!heard[1][3].toBool()); // eleven seconds of who knows how many
        rig.player.playRow(2);
        rig.run(kSampleRate);
        rig.player.playRow(1);
        rig.run(kSampleRate);
        for (const QList<QVariant> &listen : heard) {
            QVERIFY(listen[0].toInt() != 3 || listen[2].toInt() > 3000); // a second is not a listen
        }
    }

    void missingSongsGetAnotherChance()
    {
        Rig rig;
        rig.player.playTracks(rig.songs(4, kSampleRate), 0);
        rig.run(kSampleRate / 4);
        QCOMPARE(rig.queue.nextTrack(), 2);
        QSignalSpy next(&rig.queue, &PlayQueue::nextTrackChanged);
        QSignalSpy problems(&rig.player, &Player::problem);
        rig.gone = {2, 3, 4}; // the disk went away
        rig.queue.insertNext({3});
        QCOMPARE(rig.queue.nextTrack(), 0); // and so has everything that could follow
        QVERIFY(!next.isEmpty());
        rig.gone.clear();
        rig.player.refreshFiles();
        QCOMPARE(rig.queue.nextTrack(), 3);
        rig.run(5 * kSampleRate);
        QCOMPARE(rig.audible, (std::vector{1, 3, 2, 3, 4}));
        QVERIFY(problems.isEmpty());
        // A file that cannot be decoded is announced once, however often the library changes.
        rig.player.playTracks({1, 50, 2}, 0);
        rig.run(kSampleRate / 4);
        for (int i = 0; i < 3; ++i) {
            rig.player.refreshFiles();
            rig.run(2048);
        }
        QCOMPARE(problems.size(), 1);
        QCOMPARE(rig.queue.nextTrack(), 2);
    }

    void whoeverPausesStaysPaused()
    {
        Rig rig;
        const auto transition = [&rig](const auto &meanwhile) {
            rig.player.playTracks(rig.songs(4, kSampleRate), 0);
            rig.run(kSampleRate - 2000);
            rig.player.engine().decodePending();
            std::vector<float> block(2 * 4000);
            rig.player.engine().render(block.data(), 4000); // the second song has begun, nobody knows yet
            rig.player.pause();
            meanwhile();
            rig.run(kSampleRate);
        };
        transition([] {});
        QVERIFY(!rig.player.isPlaying());
        QCOMPARE(rig.player.trackId(), 2);
        transition([&rig] { rig.queue.removeAt(1); });
        QVERIFY(!rig.player.isPlaying());
        QVERIFY(!rig.active);
        QCOMPARE(rig.player.trackId(), 3);
        QCOMPARE(rig.queue.currentIndex(), 1);
        QCOMPARE(rig.player.position(), 0.0);
        rig.player.play();
        rig.run(kSampleRate / 2);
        QCOMPARE(trackOf(rig.level), 3);
    }

    void listeningTimeIsMeasuredNotGuessed()
    {
        Rig rig;
        rig.library.frames = {{1, 100 * kSampleRate}, {2, 100 * kSampleRate}};
        QSignalSpy heard(&rig.player, &Player::heard);
        rig.player.playTracks({1, 2}, 0);
        rig.run(20 * kSampleRate);
        rig.player.seek(90.0); // skipping ahead is not listening
        rig.run(5 * kSampleRate);
        rig.player.pause();
        rig.run(30 * kSampleRate);
        rig.player.play();
        rig.run(2 * kSampleRate);
        rig.player.next();
        rig.run(kSampleRate);
        QCOMPARE(heard.size(), 1);
        QVERIFY(std::abs(heard[0][2].toInt() - 27'000) < 600);
        QVERIFY(!heard[0][3].toBool());
        rig.run(60 * kSampleRate);
        rig.player.finish(); // quitting in the middle of a song
        QCOMPARE(heard.size(), 2);
        QVERIFY(std::abs(heard[1][2].toInt() - 61'000) < 600);
        QVERIFY(heard[1][3].toBool());
    }

    void movingWhilePausedKeepsTheOrder()
    {
        for (const double crossfade : {0.0, 0.3}) {
            Rig rig;
            rig.player.setCrossfade(crossfade);
            QSignalSpy heard(&rig.player, &Player::heard);
            rig.player.playTracks(rig.songs(4, 2 * kSampleRate), 0);
            rig.run(kSampleRate);
            rig.player.pause();
            rig.run(kSampleRate / 2);
            rig.player.seek(1.5);
            rig.player.seek(0.5);
            rig.player.play();
            rig.run(2 * kSampleRate);
            QCOMPARE(trackOf(rig.level), 2);
            QCOMPARE(rig.player.trackId(), 2);
            QCOMPARE(rig.queue.currentIndex(), 1);
            QCOMPARE(heard.size(), 1);
            rig.run(6 * kSampleRate);
            QCOMPARE(rig.audible, rig.range(1, 4));
            QCOMPARE(heard.size(), 4);
            QVERIFY(!rig.player.isPlaying());
        }
    }

    void aListenBeforeAJumpIsRemembered()
    {
        Rig rig;
        rig.library.frames = {{1, 100 * kSampleRate}, {2, 100 * kSampleRate}};
        QSignalSpy heard(&rig.player, &Player::heard);
        rig.player.playTracks({1, 2}, 0);
        rig.run(60 * kSampleRate);
        rig.player.pause();
        rig.run(kSampleRate);
        rig.player.seek(10.0); // paused and moved, but then something else
        rig.player.playRow(1);
        rig.run(kSampleRate);
        QCOMPARE(heard.size(), 1);
        QCOMPARE(heard[0][0].toInt(), 1);
        QVERIFY(std::abs(heard[0][2].toInt() - 60'000) < 600);
    }

    void aSavedSessionComesBackPaused()
    {
        QVariantMap state;
        {
            Rig rig;
            rig.queue.setShuffled(true);
            rig.player.playTracks(rig.songs(30, 10 * kSampleRate), 3);
            rig.player.next();
            state = rig.queue.save();
        }
        Rig rig;
        rig.songs(30, 10 * kSampleRate);
        rig.queue.restore(state);
        rig.player.cueCurrent(4.0);
        QCOMPARE(rig.queue.currentIndex(), 1);
        QVERIFY(rig.queue.isShuffled());
        QCOMPARE(rig.player.position(), 4.0);
        QVERIFY(!rig.active); // no sound device needed just to show it
        rig.player.play();
        rig.run(kSampleRate);
        QVERIFY(std::abs(rig.player.position() - 5.0) < 0.05);
        const int second = rig.audible.back();
        rig.run(8 * kSampleRate);
        QVERIFY(rig.audible.back() != second);
        QCOMPARE(rig.audible.back(), static_cast<int>(rig.queue.trackAt(2)));
    }

    // Weeks of use in a few seconds: random clicks between and during transitions. Whatever
    // happens, the song that starts by itself must be the one the queue announced, and the
    // highlighted row must be the one that is audible.
    void randomUse_data()
    {
        QTest::addColumn<int>("seed");
        for (int seed = 1; seed <= 24; ++seed) {
            QTest::addRow("seed %d", seed) << seed;
        }
    }
    void randomUse()
    {
        QFETCH(int, seed);
        std::mt19937 random(seed);
        const auto dice = [&random](int sides) { return static_cast<int>(random() % sides); };
        Rig rig;
        QList<qint64> songs = rig.songs(60, 6000);
        for (auto &[track, frames] : rig.library.frames) {
            frames = 3000 + dice(40000);
        }
        rig.player.playTracks(songs, 0);
        int transitions = 0;
        for (int step = 0; step < 3000; ++step) {
            switch (dice(26)) {
            case 0: rig.player.next(); break;
            case 1: rig.player.previous(); break;
            case 2: rig.player.pause(); break;
            case 3:
            case 4: rig.player.play(); break;
            case 5: rig.player.seek(dice(100) / 100.0); break;
            case 6: rig.queue.setShuffled(!rig.queue.isShuffled()); break;
            case 7: rig.queue.setRepeat(static_cast<PlayQueue::Repeat>(dice(3))); break;
            case 8: rig.queue.insertNext({dice(60) + 1, dice(60) + 1}); break;
            case 9: rig.queue.append({dice(60) + 1}); break;
            case 10: rig.queue.removeAt(dice(std::max(1, rig.queue.size()))); break;
            case 11: rig.queue.move(dice(std::max(1, rig.queue.size())), dice(std::max(1, rig.queue.size()))); break;
            case 12: rig.player.playRow(dice(std::max(1, rig.queue.size()))); break;
            case 13: rig.player.setCrossfade(dice(3) * 0.1); break;
            default: break;
            }
            if (rig.queue.size() < 5) {
                rig.player.playTracks(songs, dice(60));
            }

            const PlayQueue::Entry *following = rig.queue.following(true);
            const quint64 announced = following ? following->id : 0;
            const quint64 before = rig.queue.current() ? rig.queue.current()->id : 0;
            const int rowBefore = rig.queue.currentIndex();
            QSignalSpy changes(&rig.player, &Player::trackChanged);
            rig.run(1024, 1024);
            if (changes.size() == 1 && rig.player.isPlaying() && announced != 0) {
                ++transitions;
                QVERIFY(rig.queue.current());
                QCOMPARE(rig.queue.current()->id, announced);
                if (rig.queue.repeat() != PlayQueue::Repeat::One && rig.queue.size() > 1 && before != 0) {
                    QVERIFY2(rig.queue.currentIndex() != rowBefore, "the same song started again");
                }
            }
            if (rig.queue.current() && rig.player.isPlaying()) {
                QCOMPARE(rig.queue.current()->track, rig.player.trackId());
            }
            // What can be heard is what is highlighted, always and not only after a click.
            // (From 0.61 up it is the limiter that holds two loud songs at one level. And a song that
            // has just taken over may have done so with the very last sample.)
            if (changes.isEmpty() && rig.player.isPlaying() && rig.active && rig.steady > 60 && rig.level > 0.0F && rig.level < 0.61F) {
                QCOMPARE(trackOf(rig.level), static_cast<int>(rig.player.trackId()));
            }
            // Once the fades have settled the audible song is the highlighted one.
            if (step % 25 == 0) {
                const int row = dice(rig.queue.size());
                const int track = static_cast<int>(rig.queue.trackAt(row));
                const std::int64_t usual = std::exchange(rig.library.frames[track], 60000);
                rig.player.playRow(row);
                rig.run(14336, 1024);
                QCOMPARE(rig.player.trackId(), track);
                QVERIFY(rig.steady > 60);
                QCOMPARE(trackOf(rig.level), track);
                rig.library.frames[track] = usual;
            }
        }
        QVERIFY2(transitions > 40, qPrintable(QString::number(transitions)));
        rig.player.stop();
        rig.run(2 * kSampleRate);
        QCOMPARE(rig.player.engine().liveDecks(), std::size_t(0));
        QVERIFY(!rig.active);
    }
};

QTEST_GUILESS_MAIN(PlayerTest)
#include "tst_player.moc"
