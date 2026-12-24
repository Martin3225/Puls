#pragma once

#include "dsp/equalizer.h"

#include <QList>
#include <QString>

namespace Puls
{

struct SoundProfile
{
    QString id;
    QString name;
    Bands bands;
};

// The profiles that come with the program. The first one changes nothing.
const QList<SoundProfile> &builtInProfiles();

} // namespace Puls
