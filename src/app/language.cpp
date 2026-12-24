#include "language.h"

#include <QCoreApplication>
#include <QLocale>
#include <QPointer>
#include <QTranslator>

namespace Puls
{
namespace
{

// The first language of the system that Puls speaks as well.
bool isCzech(const QString &wanted)
{
    const QStringList languages = wanted.isEmpty() ? QLocale::system().uiLanguages() : QStringList{wanted};
    for (const QString &language : languages) {
        const QLocale::Language one = QLocale(language).language();
        if (one == QLocale::Czech || one == QLocale::English) {
            return one == QLocale::Czech;
        }
    }
    return false;
}

} // namespace

void chooseLanguage(const QString &wanted)
{
    static QPointer<QTranslator> current;
    delete current;
    const bool czech = isCzech(wanted);
    QLocale::setDefault(czech ? QLocale(QLocale::Czech, QLocale::Czechia) : QLocale(QLocale::English, QLocale::UnitedKingdom));
    current = new QTranslator(QCoreApplication::instance());
    // Even English has its file, with the plurals.
    if (current->load(czech ? QStringLiteral(":/i18n/puls_cs.qm") : QStringLiteral(":/i18n/puls_en.qm"))) {
        QCoreApplication::installTranslator(current);
    }
}

} // namespace Puls
