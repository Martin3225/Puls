#pragma once

#include "dsp/effects.h"
#include "soundprofiles.h"

#include <QObject>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QQmlEngine;

namespace Puls
{

class Player;
class Settings;

// The equalizer and the effects as the interface sees them: which profile is chosen, what has been
// changed in it and the user's own ones. Everything is kept in the settings and handed to the player.
class SoundSettings : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QVariantList profiles READ profiles NOTIFY profilesChanged) // [{text, value}]
    Q_PROPERTY(QString profile READ profile WRITE choose NOTIFY profileChanged)
    Q_PROPERTY(QString profileName READ profileName NOTIFY profileChanged)
    Q_PROPERTY(bool own READ isOwn NOTIFY profileChanged) // made by the user
    Q_PROPERTY(bool changed READ isChanged NOTIFY gainsChanged) // against what the profile says
    Q_PROPERTY(QList<double> frequencies READ frequencies NOTIFY frequenciesChanged)
    Q_PROPERTY(QList<double> gains READ gains NOTIFY gainsChanged)
    // Decibels the bands add together, `kCurveSteps` points from every slider to the next one.
    Q_PROPERTY(QList<double> curve READ curve NOTIFY gainsChanged)
    Q_PROPERTY(double mostGain READ mostGain CONSTANT)
    Q_PROPERTY(double preamp READ preamp NOTIFY gainsChanged) // decibels, never more than zero
    // Whether anything at all is done with the sound.
    Q_PROPERTY(bool active READ isActive NOTIFY soundChanged)

public:
    static constexpr int kCurveSteps = 8;

    SoundSettings(Settings &settings, Player &player, QObject *parent);
    static SoundSettings *create(QQmlEngine *, QJSEngine *);

    QVariantList profiles() const;
    QString profile() const { return m_profile.id; }
    QString profileName() const { return m_profile.name; }
    bool isOwn() const;
    bool isChanged() const { return m_bands != m_profile.bands; }
    QList<double> frequencies() const;
    QList<double> gains() const;
    QList<double> curve() const;
    double mostGain() const { return kMaxBandGain; }
    double preamp() const { return preampFor(m_bands); }
    bool isActive() const { return m_sound != Sound{}; }

    Q_INVOKABLE void choose(const QString &id);
    Q_INVOKABLE void setGain(int band, double decibels);
    // Back to what the profile says.
    Q_INVOKABLE void revert();
    // Keeps the sliders under a name. An own profile of that name is replaced.
    Q_INVOKABLE bool save(const QString &name);
    Q_INVOKABLE void remove(const QString &id);

signals:
    void profilesChanged();
    void profileChanged();
    void frequenciesChanged();
    void gainsChanged();
    void soundChanged();

private:
    const SoundProfile *find(const QString &id) const;
    void loadOwn();
    void storeOwn();
    void use(const SoundProfile &profile, const Bands &bands);
    void setBands(const Bands &bands);
    void switchOver();
    void apply();

    Settings &m_settings;
    Player &m_player;
    QList<SoundProfile> m_own;
    SoundProfile m_profile;
    Bands m_bands;
    Sound m_sound;
};

} // namespace Puls
