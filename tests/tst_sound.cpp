#include "fakeaudio.h"

#include "core/player.h"
#include "settings.h"
#include "soundsettings.h"

#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <functional>
#include <numbers>

using namespace Puls;

namespace
{

using Stereo = std::vector<float>;

double decibels(double power)
{
    return 10.0 * std::log10(power);
}

Stereo tone(double frequency, double level, int frames)
{
    Stereo sound(static_cast<std::size_t>(frames) * 2);
    for (int i = 0; i < frames; ++i) {
        sound[2 * i] = sound[2 * i + 1] = static_cast<float>(level * std::sin(2.0 * std::numbers::pi * frequency * i / kSampleRate));
    }
    return sound;
}

// Noise with most of its power below or above a frequency, mostly in the middle as music is.
Stereo noise(double frequency, bool above, double level, int frames)
{
    std::mt19937 random(5);
    std::normal_distribution<double> dice;
    const double pole = std::exp(-2.0 * std::numbers::pi * frequency / kSampleRate);
    std::array<double, 2> low{};
    Stereo sound(static_cast<std::size_t>(frames) * 2);
    double power = 0.0;
    for (int i = 0; i < frames; ++i) {
        const double middle = dice(random);
        for (int side = 0; side < 2; ++side) {
            const double in = middle + 0.3 * dice(random);
            low[side] = in * (1.0 - pole) + low[side] * pole;
            const double out = above ? in - low[side] : low[side] + 0.02 * in;
            sound[2 * i + side] = static_cast<float>(out);
            power += out * out;
        }
    }
    const double gain = level / std::sqrt(power / (2.0 * frames));
    for (float &sample : sound) {
        sample = static_cast<float>(sample * gain);
    }
    return sound;
}

Stereo through(Effects &effects, Stereo sound, std::size_t block = 1024)
{
    for (std::size_t at = 0; at < sound.size() / 2; at += block) {
        effects.process(&sound[2 * at], static_cast<int>(std::min(block, sound.size() / 2 - at)));
    }
    return sound;
}

// K-weighted loudness from one second to another.
double loudness(const Stereo &sound, double from, double to)
{
    std::array<KWeighting, 2> filters;
    double power = 0.0;
    const auto first = static_cast<std::size_t>(from * kSampleRate);
    const auto last = std::min(static_cast<std::size_t>(to * kSampleRate), sound.size() / 2);
    for (std::size_t i = 0; i < last; ++i) {
        for (std::size_t side = 0; side < 2; ++side) {
            const double weighted = filters[side].process(sound[2 * i + side]);
            power += i >= first ? weighted * weighted : 0.0;
        }
    }
    return toLufs(power / static_cast<double>(last - first));
}

const SoundProfile &profile(const QString &id)
{
    return *std::find_if(builtInProfiles().begin(), builtInProfiles().end(), [&id](const SoundProfile &one) { return one.id == id; });
}

struct Silent final : EngineListener
{
    void playbackStarted(std::uint64_t, bool) override { }
    void playbackFailed(std::uint64_t, const std::string &) override { }
    void playbackHeard(std::uint64_t, double, bool) override { }
    void playbackEnded(std::uint64_t) override { }
    void outputLost() override { }
};

// An engine that plays one prepared sound.
struct Rig
{
    struct Prepared final : AudioSource
    {
        explicit Prepared(const Stereo &from)
            : sound(from)
        {
        }
        int read(float *out, int frames) override
        {
            const auto count = std::min(static_cast<std::size_t>(frames), sound.size() / 2 - at);
            std::copy_n(sound.data() + 2 * at, 2 * count, out);
            at += count;
            return static_cast<int>(count);
        }
        const Stereo &sound;
        std::size_t at = 0;
    };

    explicit Rig(Stereo from)
        : sound(std::move(from))
        , engine(std::make_unique<ManualOutput>(active), [this](const std::string &, double, std::string &) { return std::make_unique<Prepared>(sound); },
                 listener, Engine::Options{false})
    {
    }
    Stereo run(double seconds)
    {
        Stereo out;
        for (auto left = static_cast<std::int64_t>(seconds * kSampleRate); left > 0 && active; left -= 512) {
            engine.decodePending();
            out.resize(out.size() + 1024);
            engine.render(&out[out.size() - 1024], 512);
            engine.dispatch();
        }
        return out;
    }

    Stereo sound;
    bool active = false;
    Silent listener;
    Engine engine;
};

} // namespace

class SoundTest : public QObject
{
    Q_OBJECT

    QTemporaryDir m_folder;

    // What the window would see after a start of the program.
    struct Program
    {
        bool active = false;
        PlayQueue queue;
        Player player{queue, [](qint64) { return std::nullopt; }, std::make_unique<ManualOutput>(active),
                      [](const std::string &, double, std::string &) { return nullptr; }, Engine::Options{false}};
        Settings settings{nullptr};
        SoundSettings sound{settings, player, nullptr};
    };

private slots:
    void initTestCase() { qputenv("PULS_HOME", m_folder.filePath("home").toUtf8()); }
    void init() { QFile::remove(Paths::config() + "/puls.conf"); }

    void bandsDoWhatTheCurveSays()
    {
        for (const SoundProfile &one : builtInProfiles()) {
            for (const double frequency : {40.0, 150.0, 1000.0, 5000.0, 12000.0}) {
                Equalizer equalizer(one.bands);
                Stereo sound = tone(frequency, 0.1, kSampleRate);
                equalizer.process(sound.data(), kSampleRate);
                double power = 0.0;
                for (int i = kSampleRate / 2; i < kSampleRate; ++i) { // it has settled by then
                    power += sound[2 * i] * sound[2 * i];
                }
                const double gain = decibels(power / (kSampleRate / 2.0) / (0.1 * 0.1 / 2.0));
                QVERIFY2(std::abs(gain - gainAt(one.bands, frequency)) < 0.05,
                         qPrintable(QString("%1 at %2 Hz: %3").arg(one.id).arg(frequency).arg(gain)));
            }
        }
        // Slider for slider what is written in the files of Peace.
        QVERIFY(std::abs(Bell({166, 9, 1.41}).powerAt(166) - std::pow(10.0, 0.9)) < 1e-6);
        QCOMPARE(profile("peace-150-vocals").bands[3], (Band{166, 9, 1.41}));
        QCOMPARE(profile("peace-vocal-boost").bands[5], (Band{577, 4, 1.64}));
        QCOMPARE(profile("peace-bass").bands[0], (Band{60, 8.96, 0.51}));
    }

    void preampIsTheTopOfTheCurve()
    {
        for (const SoundProfile &one : builtInProfiles()) {
            double top = 0.0;
            for (double frequency = 20.0; frequency < 20000.0; frequency *= 1.003) {
                top = std::max(top, gainAt(one.bands, frequency));
            }
            QVERIFY2(std::abs(top + preampFor(one.bands)) < 0.05, qPrintable(one.id));
        }
        QCOMPARE(preampFor({}), 0.0);
        QCOMPARE(preampFor({{1000, -6, 1.41}}), 0.0); // nothing is raised
        QVERIFY(preampFor({{1000, 6, 1.41}, {1400, 6, 1.41}}) < -7.0); // together they are more than each of them
    }

    // Loud and quiet passages alike: the equalizer and one number, which never moves while it plays.
    void nothingMovesWhileItPlays()
    {
        Stereo music = noise(120, false, 0.12, 12 * kSampleRate);
        for (std::size_t i = music.size() / 3; i < 2 * music.size() / 3; ++i) {
            music[i] *= 0.05F;
        }
        const Bands bands = profile("peace-bass").bands;
        Effects effects;
        effects.set(Sound{bands});
        const Stereo changed = through(effects, music);
        Equalizer equalizer(bands);
        equalizer.process(music.data(), static_cast<int>(music.size() / 2));
        const double preamp = std::pow(10.0, preampFor(bands) / 20.0);
        double furthest = 0.0;
        for (std::size_t i = kSampleRate; i < music.size(); ++i) { // half a second for the change
            furthest = std::max(furthest, std::abs(changed[i] - music[i] * preamp));
        }
        QVERIFY2(furthest < 1.0e-4, qPrintable(QString::number(furthest)));
    }

    void effectsKeepTheLoudness_data()
    {
        QTest::addColumn<Sound>("sound");
        QTest::newRow("wide") << Sound{{}, 2.0};
        QTest::newRow("mono") << Sound{{}, 0.0};
        QTest::newRow("room") << Sound{{}, 1.0, 1.0};
        QTest::newRow("headphones") << Sound{{}, 1.0, 0.0, true};
        QTest::newRow("all together") << Sound{{}, 1.5, 0.5, true};
    }
    void effectsKeepTheLoudness()
    {
        QFETCH(Sound, sound);
        for (const auto &[frequency, above] : {std::pair(120.0, false), std::pair(700.0, false), std::pair(3000.0, true)}) {
            const Stereo music = noise(frequency, above, 0.12, 8 * kSampleRate);
            Effects effects;
            effects.set(sound);
            const double difference = loudness(through(effects, music), 2, 8) - loudness(music, 2, 8);
            QVERIFY2(std::abs(difference) < 2.0, QByteArray::number(frequency) + ": " + QByteArray::number(difference));
        }
    }

    // Off means that not a bit is different.
    void offIsOff()
    {
        const Stereo music = noise(120, false, 0.12, 2 * kSampleRate);
        Effects effects;
        QCOMPARE(through(effects, music), music);
        QVERIFY(!effects.isActive());
        effects.set(Sound{profile("peace-bass").bands});
        QVERIFY(through(effects, music) != music);
        effects.set(Sound{});
        through(effects, Stereo(kSampleRate)); // half a second for the change
        QVERIFY(!effects.isActive());
        QCOMPARE(through(effects, music), music);
        // A flat equalizer is no work either.
        Effects flat;
        flat.set(Sound{profile("flat").bands});
        QCOMPARE(through(flat, music), music);
    }

    void nothingClicks_data()
    {
        QTest::addColumn<std::function<void(Effects &, int)>>("change");
        QTest::newRow("switching") << std::function([](Effects &effects, int step) {
            effects.set(step % 20 < 10 ? Sound{profile("peace-bass").bands} : Sound{});
        });
        QTest::newRow("moving a slider") << std::function([](Effects &effects, int step) {
            Bands bands = profile("flat").bands;
            bands[1].gain = 12.0 * std::sin(step * 0.1);
            effects.set(Sound{bands});
        });
        QTest::newRow("other frequencies") << std::function([](Effects &effects, int step) {
            effects.set(Sound{profile(step % 20 < 10 ? "deep-bass" : "peace-150-vocals").bands});
        });
        QTest::newRow("effects") << std::function([](Effects &effects, int step) {
            effects.set(Sound{{}, step % 20 < 10 ? 0.0 : 2.0, step % 30 < 15 ? 0.0 : 1.0, step % 14 < 7, step % 10 < 5});
        });
    }
    void nothingClicks()
    {
        QFETCH(std::function<void(Effects &, int)>, change);
        constexpr double kFrequency = 70.0;
        constexpr double kLevel = 0.1;
        Stereo sound = tone(kFrequency, kLevel, 10 * kSampleRate);
        Effects effects;
        constexpr int kStep = kSampleRate / 60; // as often as the screen lets somebody move a slider
        for (int step = 0; step < 600; ++step) {
            change(effects, step);
            effects.process(&sound[2 * step * kStep], kStep);
        }
        // A click is a corner in the wave. The tone itself, even four times as strong, bends far less.
        double sharpest = 0.0;
        for (std::size_t i = 2; i < sound.size() / 2; ++i) {
            sharpest = std::max(sharpest, std::abs(static_cast<double>(sound[2 * i]) - 2.0 * sound[2 * i - 2] + sound[2 * i - 4]));
        }
        QVERIFY2(sharpest < 0.02 * kLevel, qPrintable(QString::number(sharpest / kLevel)));
    }

    void nightEvensOutPassages()
    {
        Stereo music = noise(700, false, 0.12, 40 * kSampleRate);
        for (std::size_t i = music.size() / 2; i < music.size(); ++i) {
            music[i] *= 0.1F; // 20 dB
        }
        Effects effects;
        effects.set(Sound{{}, 1.0, 0.0, false, true});
        const Stereo changed = through(effects, music);
        const double before = loudness(music, 5, 20) - loudness(music, 25, 40);
        const double after = loudness(changed, 5, 20) - loudness(changed, 25, 40);
        QVERIFY2(before > 19.0 && after < 12.0 && after > 6.0, qPrintable(QString("%1 to %2").arg(before).arg(after)));
    }

    void neverAboveFullScale()
    {
        Rig rig(noise(120, false, 0.4, 8 * kSampleRate));
        rig.engine.setSound(Sound{{}, 1.5});
        rig.engine.play({1, "x", 0.0, 1.0F});
        const auto highest = [](const Stereo &sound) {
            return std::abs(*std::max_element(sound.begin(), sound.end(), [](float a, float b) { return std::abs(a) < std::abs(b); }));
        };
        QVERIFY(highest(rig.sound) > 1.2F);
        const float loud = highest(rig.run(4));
        QVERIFY2(loud <= 1.0F && loud > 0.95F, qPrintable(QString::number(loud)));
        // Turned down there is room, and nothing has to be held back.
        rig.engine.setVolume(0.2F);
        rig.run(1);
        const Stereo quiet = rig.run(2);
        QVERIFY(highest(quiet) < 0.9F);
    }

    void echoFadesAwayAtTheEnd()
    {
        for (const bool room : {false, true}) {
            Rig rig(noise(700, false, 0.12, 2 * kSampleRate));
            rig.engine.setSound(room ? Sound{{}, 1.0, 1.0} : Sound{});
            rig.engine.play({1, "x", 0.0, 1.0F});
            const Stereo heard = rig.run(20);
            QVERIFY(!rig.active);
            const double tail = static_cast<double>(heard.size()) / 2 / kSampleRate - 2.0;
            QVERIFY2(room ? tail > 1.0 && tail < 6.0 : tail < 0.6, qPrintable(QString::number(tail)));
            QVERIFY(std::abs(heard.back()) < 2.0e-4F);
        }
    }

    // --- what the window works with ---

    void offUntilWanted()
    {
        Program program;
        QVERIFY(!program.settings.equalizer());
        QVERIFY(!program.sound.isActive());
        QCOMPARE(program.sound.profile(), QString("flat"));
        program.sound.choose("peace-bass");
        QVERIFY(!program.sound.isActive());
        program.settings.setEqualizer(true);
        QVERIFY(program.sound.isActive());
        program.settings.setEqualizer(false);
        QVERIFY(!program.sound.isActive());
        program.settings.setHeadphones(true);
        QVERIFY(program.sound.isActive());
    }

    // Without its preamp the music would suddenly be loud, so the volume makes up for it.
    void switchingKeepsTheLoudness()
    {
        // As much in every octave, about like music.
        Stereo music = noise(60, false, 0.05, 6 * kSampleRate);
        for (const double frequency : {300.0, 1500.0}) {
            const Stereo more = noise(frequency, false, 0.05, 6 * kSampleRate);
            std::transform(music.begin(), music.end(), more.begin(), music.begin(), std::plus());
        }
        Program program;
        Settings &settings = program.settings;
        for (const SoundProfile &one : builtInProfiles()) {
            program.sound.choose(one.id);
            settings.setVolume(0.5);
            settings.setEqualizer(true);
            const double with = settings.volume();
            QVERIFY(with >= 0.5 - 1e-9);
            Effects effects;
            effects.set(Sound{one.bands});
            const double equalized = loudness(through(effects, music), 1, 6) + 20.0 * std::log10(Player::factorOf(with));
            settings.setEqualizer(false);
            QCOMPARE(settings.volume(), 0.5); // there and back
            const double plain = loudness(music, 1, 6) + 20.0 * std::log10(Player::factorOf(0.5));
            QVERIFY2(std::abs(equalized - plain) < 1.5, qPrintable(QString("%1: %2").arg(one.id).arg(equalized - plain)));
        }
        // There is nothing above the full volume, and silence stays silence.
        program.sound.choose("peace-bass");
        settings.setVolume(1.0);
        settings.setEqualizer(true);
        QCOMPARE(settings.volume(), 1.0);
        settings.setEqualizer(false);
        const double lower = settings.volume();
        QVERIFY(lower < 0.95 && lower > 0.5);
        settings.setEqualizer(true);
        settings.setEqualizer(false);
        QCOMPARE(settings.volume(), lower);
        settings.setVolume(0.0);
        settings.setEqualizer(true);
        QCOMPARE(settings.volume(), 0.0);
    }

    // The volume moves only when somebody switches, not when the program starts.
    void startLeavesTheVolume()
    {
        {
            Program program;
            program.sound.choose("peace-bass");
            program.settings.setEqualizer(true);
            program.settings.setVolume(0.7);
        }
        Program program;
        QVERIFY(program.sound.isActive());
        QCOMPARE(program.settings.volume(), 0.7);
    }

    void ownProfiles()
    {
        const auto names = [](const Program &program) {
            QStringList list;
            for (const QVariant &one : program.sound.profiles()) {
                list.append(one.toMap().value("text").toString());
            }
            return list;
        };
        {
            Program program;
            QSignalSpy sliders(&program.sound, &SoundSettings::frequenciesChanged);
            program.sound.choose("rock");
            QCOMPARE(sliders.size(), 0); // the same sliders, only elsewhere
            program.sound.setGain(0, 40.0);
            program.sound.setGain(99, 1.0);
            QCOMPARE(program.sound.gains().constFirst(), kMaxBandGain);
            QVERIFY(program.sound.isChanged());
            program.sound.revert();
            QVERIFY(!program.sound.isChanged());
            program.sound.setGain(3, -7.5);
            QVERIFY(!program.sound.save("   "));
            QVERIFY(program.sound.save("  Můj \"rock\", hlasitý "));
            QVERIFY(program.sound.isOwn() && !program.sound.isChanged());
            program.sound.choose("peace-bass");
            QCOMPARE(sliders.size(), 1);
            QVERIFY(program.sound.save("Basy"));
            program.sound.setGain(1, 3.0);
        }
        {
            // The next start: the own profiles, the chosen one and what has been moved in it.
            Program program;
            QCOMPARE(names(program).first(2), (QStringList{"Basy", "Můj \"rock\", hlasitý"}));
            QCOMPARE(program.sound.profileName(), QString("Basy"));
            QVERIFY(program.sound.isChanged());
            QCOMPARE(program.sound.gains()[1], 3.0);
            QVERIFY(program.sound.save("Basy")); // replaces it
            QCOMPARE(names(program).count("Basy"), 1);
            QVERIFY(!program.sound.isChanged());
            program.sound.remove("rock"); // is not the user's
            QVERIFY(names(program).contains("Rock"));
            program.sound.remove(program.sound.profile());
            QCOMPARE(program.sound.profile(), QString("flat"));
            program.sound.choose("own:Můj \"rock\", hlasitý");
            QCOMPARE(program.sound.gains()[3], -7.5);
        }
        {
            Program program;
            QCOMPARE(names(program).size(), builtInProfiles().size() + 1);
            QCOMPARE(program.sound.gains()[3], -7.5);
        }
    }

    void damagedSettings()
    {
        {
            Settings settings(nullptr);
            settings.setEqualizer(true);
            settings.setEqualizerProfile("own:gone");
            settings.setEqualizerGains({"1", "x"});
            settings.setEqualizerProfiles(R"([{"name":"a"},{"name":"b","bands":[[0,1,1]]},{"name":"c","bands":[[100,5,1]]},7])");
        }
        Program program;
        QCOMPARE(program.sound.profile(), QString("flat"));
        QCOMPARE(program.sound.profiles().size(), builtInProfiles().size() + 1);
        program.sound.choose("own:c");
        QCOMPARE(program.sound.curve().size(), 1);
        QVERIFY(program.sound.isActive());
    }
};

QTEST_GUILESS_MAIN(SoundTest)
#include "tst_sound.moc"
