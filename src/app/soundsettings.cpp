#include "soundsettings.h"

#include "core/player.h"
#include "settings.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <cmath>

namespace Puls
{
namespace
{

const QString kOwn = QStringLiteral("own:"); // before the name in the id of a profile

QStringList written(const Bands &bands)
{
    QStringList gains;
    for (const Band &band : bands) {
        gains.append(QString::number(band.gain));
    }
    return gains;
}

} // namespace

SoundSettings::SoundSettings(Settings &settings, Player &player, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
    , m_player(player)
{
    loadOwn();
    const SoundProfile *chosen = find(settings.equalizerProfile());
    m_profile = chosen ? *chosen : builtInProfiles().constFirst();
    m_bands = m_profile.bands;
    const QStringList gains = settings.equalizerGains();
    if (chosen && gains.size() == static_cast<qsizetype>(m_bands.size())) {
        for (std::size_t i = 0; i < m_bands.size(); ++i) {
            m_bands[i].gain = std::clamp(gains[static_cast<qsizetype>(i)].toDouble(), -kMaxBandGain, kMaxBandGain);
        }
    }
    connect(&settings, &Settings::equalizerChanged, this, &SoundSettings::switchOver);
    connect(&settings, &Settings::stereoWidthChanged, this, &SoundSettings::apply);
    connect(&settings, &Settings::roomChanged, this, &SoundSettings::apply);
    connect(&settings, &Settings::headphonesChanged, this, &SoundSettings::apply);
    connect(&settings, &Settings::nightChanged, this, &SoundSettings::apply);
    apply();
}

// --- profiles -------------------------------------------------------------------------------

void SoundSettings::loadOwn()
{
    const QJsonArray profiles = QJsonDocument::fromJson(m_settings.equalizerProfiles().toUtf8()).array();
    for (const QJsonValue &value : profiles) {
        SoundProfile profile;
        profile.name = value[QStringLiteral("name")].toString();
        profile.id = kOwn + profile.name;
        const QJsonArray bands = value[QStringLiteral("bands")].toArray();
        for (const QJsonValue &band : bands) {
            profile.bands.push_back({band[0].toDouble(), band[1].toDouble(), band[2].toDouble()});
        }
        const bool sound = !profile.bands.empty() && profile.bands.size() <= kMaxBands
            && std::all_of(profile.bands.begin(), profile.bands.end(), [](const Band &band) { return band.frequency > 0.0 && band.q > 0.0; });
        if (sound && !profile.name.isEmpty() && !find(profile.id)) {
            m_own.append(profile);
        }
    }
}

void SoundSettings::storeOwn()
{
    QJsonArray profiles;
    for (const SoundProfile &profile : std::as_const(m_own)) {
        QJsonArray bands;
        for (const Band &band : profile.bands) {
            bands.append(QJsonArray{band.frequency, band.gain, band.q});
        }
        profiles.append(QJsonObject{{QStringLiteral("name"), profile.name}, {QStringLiteral("bands"), bands}});
    }
    m_settings.setEqualizerProfiles(QString::fromUtf8(QJsonDocument(profiles).toJson(QJsonDocument::Compact)));
    emit profilesChanged();
}

const SoundProfile *SoundSettings::find(const QString &id) const
{
    for (const QList<SoundProfile> *list : {&builtInProfiles(), &m_own}) {
        const auto found = std::find_if(list->begin(), list->end(), [&id](const SoundProfile &profile) { return profile.id == id; });
        if (found != list->end()) {
            return &*found;
        }
    }
    return nullptr;
}

QVariantList SoundSettings::profiles() const
{
    QVariantList list;
    for (const QList<SoundProfile> *some : {&m_own, &builtInProfiles()}) {
        for (const SoundProfile &profile : *some) {
            list.append(QVariantMap{{QStringLiteral("text"), profile.name}, {QStringLiteral("value"), profile.id}});
        }
    }
    return list;
}

bool SoundSettings::isOwn() const
{
    return m_profile.id.startsWith(kOwn);
}

void SoundSettings::choose(const QString &id)
{
    if (const SoundProfile *profile = find(id)) {
        use(*profile, profile->bands);
    }
}

void SoundSettings::use(const SoundProfile &profile, const Bands &bands)
{
    m_profile = profile;
    m_settings.setEqualizerProfile(profile.id);
    emit profileChanged();
    setBands(bands);
}

bool SoundSettings::save(const QString &name)
{
    const QString wanted = name.simplified();
    if (wanted.isEmpty()) {
        return false;
    }
    const SoundProfile profile{kOwn + wanted, wanted, m_bands};
    m_own.removeIf([&profile](const SoundProfile &other) { return other.id == profile.id; });
    m_own.prepend(profile);
    storeOwn();
    use(profile, profile.bands);
    return true;
}

void SoundSettings::remove(const QString &id)
{
    if (m_own.removeIf([&id](const SoundProfile &profile) { return profile.id == id; }) == 0) {
        return;
    }
    storeOwn();
    if (m_profile.id == id) {
        choose(builtInProfiles().constFirst().id);
    }
}

// --- sliders --------------------------------------------------------------------------------

QList<double> SoundSettings::frequencies() const
{
    QList<double> list;
    for (const Band &band : m_bands) {
        list.append(band.frequency);
    }
    return list;
}

QList<double> SoundSettings::gains() const
{
    QList<double> list;
    for (const Band &band : m_bands) {
        list.append(band.gain);
    }
    return list;
}

QList<double> SoundSettings::curve() const
{
    QList<double> list;
    for (std::size_t i = 0; i + 1 < m_bands.size(); ++i) {
        const double ratio = m_bands[i + 1].frequency / m_bands[i].frequency;
        for (int step = 0; step < kCurveSteps; ++step) {
            list.append(gainAt(m_bands, m_bands[i].frequency * std::pow(ratio, static_cast<double>(step) / kCurveSteps)));
        }
    }
    list.append(gainAt(m_bands, m_bands.back().frequency));
    return list;
}

void SoundSettings::setGain(int band, double decibels)
{
    if (band < 0 || band >= static_cast<int>(m_bands.size())) {
        return;
    }
    Bands bands = m_bands;
    bands[static_cast<std::size_t>(band)].gain = std::clamp(decibels, -kMaxBandGain, kMaxBandGain);
    setBands(bands);
}

void SoundSettings::revert()
{
    setBands(m_profile.bands);
}

void SoundSettings::setBands(const Bands &bands)
{
    const QList<double> before = frequencies();
    m_bands = bands;
    m_settings.setEqualizerGains(isChanged() ? written(m_bands) : QStringList());
    if (frequencies() != before) {
        emit frequenciesChanged(); // makes new sliders, so only when it has to be
    }
    emit gainsChanged();
    apply();
}

// --- sound ----------------------------------------------------------------------------------

// With its preamp the equalizer mostly plays quieter than the music is. Without it the music would
// suddenly be loud, so the volume goes down to where it sounds about the same, and up again when the
// equalizer comes back.
void SoundSettings::switchOver()
{
    const double quieter = std::pow(10.0, preamp() / 20.0) * std::sqrt(loudnessChange(m_bands));
    const double step = Player::volumeFor(quieter);
    // What turns the music down always comes first, so that nothing bursts out in between.
    if (m_settings.equalizer()) {
        apply();
        m_settings.setVolume(std::min(1.0, m_settings.volume() / step));
    } else {
        m_settings.setVolume(m_settings.volume() * step);
        apply();
    }
}

void SoundSettings::apply()
{
    Sound sound;
    if (m_settings.equalizer() && std::any_of(m_bands.begin(), m_bands.end(), [](const Band &band) { return band.gain != 0.0; })) {
        sound.bands = m_bands;
    }
    sound.width = m_settings.stereoWidth();
    sound.room = m_settings.room();
    sound.headphones = m_settings.headphones();
    sound.night = m_settings.night();
    if (sound != m_sound) {
        m_sound = sound;
        m_player.engine().setSound(sound);
        emit soundChanged();
    }
}

} // namespace Puls
