#include "visualizer.h"

#include "app.h"
#include "core/player.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace Puls
{
namespace
{

constexpr int kBlock = 480; // 10 ms of sound for the bass
constexpr int kLead = 480; // a picture reaches the eye about this much later than it is computed
constexpr double kLowest = 36.0;
constexpr double kHighest = 15000.0;

qint64 nowNs()
{
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

float approach(float from, float to, double seconds, double rise, double fall)
{
    return to + (from - to) * static_cast<float>(std::exp(-seconds / (to > from ? rise : fall)));
}

} // namespace

Visualizer::Visualizer(Player &player, const App &app, QObject *parent)
    : QObject(parent)
    , m_player(player)
    , m_app(app)
{
    // The settings of the user's desktop wallpaper, so that both move alike.
    BassPulse::BassParameters parameters;
    parameters.lowCutHz = 45.0F;
    parameters.highCutHz = 140.0F;
    parameters.attackSeconds = 0.007F;
    parameters.releaseSeconds = 0.130F;
    parameters.gateDb = -60.0F;
    parameters.gainDoublingSeconds = 3.5F;
    parameters.responseCurve = 0.62F;
    parameters.headroom = 0.30F;
    m_processor.configure(kSampleRate, 1);
    m_processor.setParameters(parameters);

    m_timer.setTimerType(Qt::PreciseTimer);
    connect(&m_timer, &QTimer::timeout, this, &Visualizer::advance);
    connect(&player, &Player::playingChanged, this, &Visualizer::refresh);
    connect(&app, &App::visibleChanged, this, &Visualizer::refresh);
    connect(this, &Visualizer::wantedChanged, this, &Visualizer::refresh);
}

void Visualizer::setWanted(bool wanted)
{
    if (m_wanted != wanted) {
        m_wanted = wanted;
        emit wantedChanged();
    }
}

void Visualizer::setDetailed(bool detailed)
{
    if (m_detailed != detailed) {
        m_detailed = detailed;
        emit wantedChanged();
    }
}

void Visualizer::refresh()
{
    const bool listening = (m_wanted || m_detailed) && m_player.isPlaying() && m_app.isVisible();
    if (listening != m_listening) {
        m_listening = listening;
        m_player.engine().tap().setEnabled(listening);
        m_position = 0;
    }
    const int interval = m_detailed ? 8 : 16;
    if (!listening && !m_timer.isActive()) {
        return;
    }
    if (!m_app.isVisible()) {
        // Nobody would see it fade out.
        m_bass = m_bassTarget = m_treble = 0.0;
        m_levels.fill(0.0F);
        m_timer.stop();
        emit updated();
        emit activeChanged();
        return;
    }
    if (!m_timer.isActive() || m_timer.interval() != interval) {
        const bool wasActive = m_timer.isActive();
        m_lastAdvance = nowNs();
        m_timer.start(interval);
        if (!wasActive) {
            emit activeChanged();
        }
    }
}

QMatrix4x4 Visualizer::packed(int part) const
{
    QMatrix4x4 matrix(Qt::Uninitialized);
    std::copy_n(m_levels.begin() + part * 16, 16, matrix.data());
    return matrix;
}

void Visualizer::advance()
{
    const qint64 now = nowNs();
    const double seconds = std::clamp(static_cast<double>(now - m_lastAdvance) / 1e9, 0.001, 0.1);
    m_lastAdvance = now;
    m_time += seconds;

    if (m_listening) {
        analyse(m_player.engine().audibleTapFrame(), seconds);
    } else {
        m_bassTarget = 0.0;
        m_treble *= std::exp(-seconds / 0.12);
        for (float &level : m_levels) {
            level *= static_cast<float>(std::exp(-seconds / 0.12));
        }
        if (m_bass < 0.002 && *std::max_element(m_levels.begin(), m_levels.end()) < 0.004F) {
            m_bass = m_treble = 0.0;
            m_levels.fill(0.0F);
            m_timer.stop();
            emit updated();
            emit activeChanged();
            return;
        }
    }
    m_bass = approach(static_cast<float>(m_bass), static_cast<float>(m_bassTarget), seconds, 0.006, m_listening ? 0.010 : 0.10);
    emit updated();
}

void Visualizer::analyse(std::uint64_t audible, double seconds)
{
    const AudioTap &tap = m_player.engine().tap();
    const std::uint64_t end = tap.end();

    // Bass: every block of sound counts, in order, because the filters remember the past.
    const std::uint64_t target = std::min(end, audible + kLead);
    if (target < m_position || target - m_position > AudioTap::kFrames / 2) {
        m_position = target - std::min<std::uint64_t>(target, kBlock);
    }
    m_block.resize(kBlock);
    for (; m_position + kBlock <= target; m_position += kBlock) {
        for (int i = 0; i < kBlock; ++i) {
            m_block[i] = tap.sample(m_position + i);
        }
        m_bassTarget = m_processor.processInterleaved(m_block.data(), m_block.size());
    }

    // Spectrum: centred on what is audible, as far as the sound of the near future is known.
    const auto size = static_cast<std::uint64_t>(m_fft.size());
    const std::uint64_t last = std::min(end, audible + kLead + size / 2);
    if (last < size) {
        return;
    }
    m_block.resize(size);
    for (std::uint64_t i = 0; i < size; ++i) {
        m_block[i] = tap.sample(last - size + i);
    }
    const float *magnitudes = m_fft.magnitudes(m_block.data());
    const double binWidth = static_cast<double>(kSampleRate) / static_cast<double>(size);
    std::array<double, kBands> decibels{};
    double loudest = -120.0;
    for (int band = 0; band < kBands; ++band) {
        const auto edge = [](double position) { return kLowest * std::pow(kHighest / kLowest, position / kBands); };
        const double from = edge(band) / binWidth;
        const double to = edge(band + 1) / binWidth;
        double magnitude = 0.0;
        if (to - from < 1.5) {
            const double middle = (from + to) / 2.0;
            const int bin = static_cast<int>(middle);
            const double part = middle - bin;
            magnitude = magnitudes[bin] * (1.0 - part) + magnitudes[bin + 1] * part;
        } else {
            for (int bin = static_cast<int>(std::ceil(from)); bin <= static_cast<int>(to); ++bin) {
                magnitude = std::max(magnitude, static_cast<double>(magnitudes[bin]));
            }
        }
        // Music gets quieter towards the high tones; without this only the left third would move.
        const double tilt = 3.6 * std::log2(edge(band + 0.5) / 1000.0);
        decibels[band] = 20.0 * std::log10(magnitude + 1e-7) + tilt;
        loudest = std::max(loudest, decibels[band]);
    }
    m_ceiling = std::max({m_ceiling - 2.5 * seconds, std::min(loudest, m_ceiling + 120.0 * seconds), -55.0});
    double treble = 0.0;
    for (int band = 0; band < kBands; ++band) {
        const double level = std::clamp((decibels[band] - (m_ceiling - 38.0)) / 38.0, 0.0, 1.0);
        const auto shaped = static_cast<float>(std::pow(level, 1.7));
        m_levels[band] = approach(m_levels[band], shaped, seconds, 0.014, 0.16);
        if (band >= 42) {
            treble += m_levels[band] / (kBands - 42);
        }
    }
    m_treble = treble;
}

} // namespace Puls
