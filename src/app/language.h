#pragma once

#include <QString>

namespace Puls
{

// The texts in the code are English, translations are in the folder i18n. Takes "en", "cs", or
// nothing for the language of the system. Numbers, dates and the order of names follow it.
void chooseLanguage(const QString &wanted);

} // namespace Puls
