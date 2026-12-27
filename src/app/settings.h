#pragma once

#include "core/paths.h"

#include <QObject>
#include <QSettings>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QQmlEngine;

namespace Puls
{

// Adds a stored setting `name` with a getter, a setter and a change signal.
#define PULS_SETTING(type, name, setter, fallback)                                                                               \
public:                                                                                                                          \
    Q_PROPERTY(type name READ name WRITE setter NOTIFY name##Changed)                                                            \
    type name() const                                                                                                            \
    {                                                                                                                            \
        return m_##name;                                                                                                         \
    }                                                                                                                            \
    void setter(const type &value)                                                                                               \
    {                                                                                                                            \
        if (m_##name != value) {                                                                                                 \
            m_##name = value;                                                                                                    \
            m_store.setValue(QStringLiteral(#name), QVariant::fromValue(value));                                                 \
            Q_EMIT name##Changed();                                                                                              \
        }                                                                                                                        \
    }                                                                                                                            \
    Q_SIGNAL void name##Changed();                                                                                               \
                                                                                                                                 \
private:                                                                                                                         \
    type m_##name = m_store.value(QStringLiteral(#name), QVariant::fromValue(type(fallback))).template value<type>();

class Settings : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    QSettings m_store{Paths::config() + QStringLiteral("/puls.conf"), QSettings::IniFormat};

    PULS_SETTING(QString, musicFolder, setMusicFolder, QString())
    PULS_SETTING(QString, downloadFolder, setDownloadFolder, QString()) // inside the music folder
    PULS_SETTING(double, volume, setVolume, 1.0)
    PULS_SETTING(double, crossfade, setCrossfade, 4.0)
    PULS_SETTING(bool, levelling, setLevelling, true)
    PULS_SETTING(bool, autoAnalysis, setAutoAnalysis, false) // songs are measured as soon as they appear
    PULS_SETTING(bool, equalizer, setEqualizer, false)
    PULS_SETTING(QString, equalizerProfile, setEqualizerProfile, QString())
    PULS_SETTING(QStringList, equalizerGains, setEqualizerGains, QStringList()) // only when they differ from the profile
    PULS_SETTING(QString, equalizerProfiles, setEqualizerProfiles, QString()) // the user's own ones as JSON
    PULS_SETTING(double, stereoWidth, setStereoWidth, 1.0)
    PULS_SETTING(double, room, setRoom, 0.0)
    PULS_SETTING(bool, headphones, setHeadphones, false)
    PULS_SETTING(bool, night, setNight, false)
    PULS_SETTING(bool, grid, setGrid, true)
    PULS_SETTING(int, sort, setSort, 0)
    PULS_SETTING(bool, ascending, setAscending, false)
    PULS_SETTING(QString, language, setLanguage, QString()) // nothing for the language of the system, see chooseLanguage
    PULS_SETTING(int, colours, setColours, 0) // 0 as the system, 1 light, 2 dark
    PULS_SETTING(bool, pulse, setPulse, true)
    PULS_SETTING(bool, stillBackdrop, setStillBackdrop, true) // only the cover pulses
    PULS_SETTING(bool, randomColours, setRandomColours, false) // of songs without a cover, instead of the system's
    PULS_SETTING(int, stageStyle, setStageStyle, 0) // 0 cover, 1 black hole
    PULS_SETTING(bool, systemFrame, setSystemFrame, false)
    PULS_SETTING(bool, keepRunning, setKeepRunning, false)
    PULS_SETTING(int, videoHeight, setVideoHeight, 1080)
    PULS_SETTING(int, videoSpace, setVideoSpace, 10) // gigabytes for the saved ones, 0 to save none, -1 for no limit
    PULS_SETTING(bool, splitPlaylists, setSplitPlaylists, true) // a folder for every downloaded playlist
    PULS_SETTING(bool, syncAtStart, setSyncAtStart, false) // new songs of the followed playlists
    PULS_SETTING(QString, phone, setPhone, QString()) // as KDE Connect calls it
    PULS_SETTING(QString, phoneStorage, setPhoneStorage, QString()) // a memory card, or nothing for the phone itself
    PULS_SETTING(QString, phoneFolder, setPhoneFolder, QString()) // nothing for PhoneSync::usualFolder
    PULS_SETTING(int, windowWidth, setWindowWidth, 1180)
    PULS_SETTING(int, windowHeight, setWindowHeight, 740)
    PULS_SETTING(bool, windowMaximized, setWindowMaximized, false)

public:
    explicit Settings(QObject *parent)
        : QObject(parent)
    {
    }
    static Settings *create(QQmlEngine *, QJSEngine *);

    // The folder Gapless uses, so that there is nothing to set up for those who come from it.
    static QString guessMusicFolder();
};

} // namespace Puls
