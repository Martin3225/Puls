#pragma once

#include "dsp/bassprocessor.h"
#include "dsp/fft.h"

#include <QMatrix4x4>
#include <QObject>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

#include <array>
#include <vector>

class QJSEngine;
class QQmlEngine;

namespace Puls
{

class App;
class Player;

// Turns what is audible right now into numbers for the shaders. Works only while somebody wants
// it, music plays and the window can be seen; otherwise there is no timer, no copying of sound
// and no drawing at all.
class Visualizer : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool wanted READ isWanted WRITE setWanted NOTIFY wantedChanged)
    Q_PROPERTY(bool detailed READ isDetailed WRITE setDetailed NOTIFY wantedChanged)
    Q_PROPERTY(bool active READ isActive NOTIFY activeChanged)
    Q_PROPERTY(double bass READ bass NOTIFY updated)
    Q_PROPERTY(double treble READ treble NOTIFY updated)
    Q_PROPERTY(double time READ time NOTIFY updated)
    // 64 levels from the lowest to the highest tones, packed for a shader's uniforms.
    Q_PROPERTY(QMatrix4x4 bands0 READ bands0 NOTIFY updated)
    Q_PROPERTY(QMatrix4x4 bands1 READ bands1 NOTIFY updated)
    Q_PROPERTY(QMatrix4x4 bands2 READ bands2 NOTIFY updated)
    Q_PROPERTY(QMatrix4x4 bands3 READ bands3 NOTIFY updated)

public:
    static constexpr int kBands = 64;

    Visualizer(Player &player, const App &app, QObject *parent);
    static Visualizer *create(QQmlEngine *, QJSEngine *);

    bool isWanted() const { return m_wanted; }
    void setWanted(bool wanted);
    // The full-screen picture is drawn twice as often as the small effects in the window.
    bool isDetailed() const { return m_detailed; }
    void setDetailed(bool detailed);
    bool isActive() const { return m_timer.isActive(); }

    double bass() const { return m_bass; }
    double treble() const { return m_treble; }
    double time() const { return m_time; }
    QMatrix4x4 bands0() const { return packed(0); }
    QMatrix4x4 bands1() const { return packed(1); }
    QMatrix4x4 bands2() const { return packed(2); }
    QMatrix4x4 bands3() const { return packed(3); }

signals:
    void wantedChanged();
    void activeChanged();
    void updated();

private:
    QMatrix4x4 packed(int part) const;
    void refresh();
    void advance();
    void analyse(std::uint64_t audible, double seconds);

    Player &m_player;
    const App &m_app;
    QTimer m_timer;
    bool m_wanted = false;
    bool m_detailed = false;
    bool m_listening = false;
    qint64 m_lastAdvance = 0;

    BassPulse::BassProcessor m_processor;
    std::uint64_t m_position = 0;
    double m_bassTarget = 0.0;
    double m_bass = 0.0;
    double m_treble = 0.0;
    double m_time = 0.0;

    Fft m_fft{4096};
    std::vector<float> m_block;
    double m_ceiling = -30.0; // decibels of the loudest band lately
    std::array<float, kBands> m_levels{};
};

} // namespace Puls
