#include "moods.h"

#include <QCoreApplication>

#include <algorithm>
#include <array>

namespace Puls::Moods
{
namespace
{

struct Mood
{
    const char *name;
    const char *czech; // Puls wrote these into the database before it could speak English
};

constexpr std::array kMoods{
    Mood{QT_TRANSLATE_NOOP("Moods", "Calm"), "Klidná"},
    Mood{QT_TRANSLATE_NOOP("Moods", "Happy"), "Veselá"},
    Mood{QT_TRANSLATE_NOOP("Moods", "Sad"), "Smutná"},
    Mood{QT_TRANSLATE_NOOP("Moods", "Energetic"), "Energická"},
    Mood{QT_TRANSLATE_NOOP("Moods", "Epic"), "Epická"},
    Mood{QT_TRANSLATE_NOOP("Moods", "Dark"), "Temná"},
    Mood{QT_TRANSLATE_NOOP("Moods", "Nostalgic"), "Nostalgická"},
    Mood{QT_TRANSLATE_NOOP("Moods", "Focus"), "Na soustředění"},
    Mood{QT_TRANSLATE_NOOP("Moods", "Workout"), "Na cvičení"},
};

} // namespace

QStringList all()
{
    QStringList names;
    for (const Mood &mood : kMoods) {
        names.append(QString::fromUtf8(mood.name));
    }
    return names;
}

QString shown(const QString &mood)
{
    const auto found = std::find_if(kMoods.begin(), kMoods.end(), [&mood](const Mood &one) { return mood == QLatin1StringView(one.name); });
    return found == kMoods.end() ? mood : QCoreApplication::translate("Moods", found->name);
}

QString known(const QString &word)
{
    for (const Mood &mood : kMoods) {
        const QString name = QString::fromUtf8(mood.name);
        for (const QString &form : {name, QString::fromUtf8(mood.czech), shown(name)}) {
            if (word.compare(form, Qt::CaseInsensitive) == 0) {
                return name;
            }
        }
    }
    return word;
}

QStringList known(const QStringList &words)
{
    QStringList names;
    for (const QString &word : words) {
        if (const QString name = known(word); !names.contains(name, Qt::CaseInsensitive)) {
            names.append(name);
        }
    }
    return names;
}

} // namespace Puls::Moods
