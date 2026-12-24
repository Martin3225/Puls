#pragma once

#include <QStringList>

// The moods offered in the menus. The database and the rules of mixes know them by their English
// names, so that they mean the same in every language. Other words of the user stay as they are.
namespace Puls::Moods
{

QStringList all();
QString shown(const QString &mood); // in the language of the program
QString known(const QString &word); // the English name, from any language Puls has spoken so far
QStringList known(const QStringList &words); // each of them once

} // namespace Puls::Moods
