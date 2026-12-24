#include "app.h"
#include "core/mixes.h"
#include "core/moods.h"
#include "language.h"

#include <QFile>
#include <QJsonArray>
#include <QRegularExpression>
#include <QTest>
#include <QXmlStreamReader>

using namespace Puls;

class LanguageTest : public QObject
{
    Q_OBJECT

private slots:
    void cleanup()
    {
        chooseLanguage("en");
    }

    void plurals()
    {
        chooseLanguage("en");
        QCOMPARE(App::songs(1), QString("1 song"));
        QCOMPARE(App::songs(2), QString("2 songs"));
        QCOMPARE(App::songs(0), QString("0 songs"));
        QCOMPARE(App::songs(1234), QString("1,234 songs"));
        chooseLanguage("cs");
        QCOMPARE(App::songs(1), QString("1 skladba"));
        QCOMPARE(App::songs(3), QString("3 skladby"));
        QCOMPARE(App::songs(5), QString("5 skladeb"));
        QCOMPARE(App::songs(22), QString("22 skladeb"));
        QCOMPARE(App::songs(1234).simplified(), QString("1 234 skladeb"));
    }

    void numbersAndDates()
    {
        const double day = static_cast<double>(QDateTime(QDate(2025, 3, 7), QTime(12, 0)).toMSecsSinceEpoch());
        chooseLanguage("en");
        QCOMPARE(App::date(day), QString("7 Mar 2025"));
        QCOMPARE(App::size(1.5e9), QString("1.5 GB"));
        chooseLanguage("cs");
        QCOMPARE(App::date(day), QString("7. 3. 2025"));
        QCOMPARE(App::size(1.5e9), QString("1,5 GB"));
        QCOMPARE(App::date(static_cast<double>(QDateTime::currentMSecsSinceEpoch())), QString("dnes"));
    }

    // A mood means the same whatever language it was chosen in.
    void moods()
    {
        for (const char *language : {"en", "cs"}) {
            chooseLanguage(language);
            QCOMPARE(Moods::known(QString("Klidná")), QString("Calm"));
            QCOMPARE(Moods::known(QString("na soustředění")), QString("Focus"));
            QCOMPARE(Moods::known(QString("workout")), QString("Workout"));
            QCOMPARE(Moods::known(QString("Na cestu")), QString("Na cestu"));
            QCOMPARE(Moods::known(QStringList{"Temná", "Dark", "Na cestu"}), QStringList({"Dark", "Na cestu"}));
            QCOMPARE(MixRules::fromJson({{"moods", QJsonArray{"Veselá", "Epic"}}}).moods, QStringList({"Happy", "Epic"}));
            for (const QString &mood : Moods::all()) {
                QCOMPARE(Moods::known(Moods::shown(mood)), mood);
            }
        }
        chooseLanguage("cs");
        QCOMPARE(Moods::shown("Calm"), QString("Klidná"));
        QCOMPARE(Moods::shown("Na cestu"), QString("Na cestu"));
    }

    // Nothing is left out and nothing that is filled in later gets lost.
    void translations()
    {
        QFile file(QFINDTESTDATA("../i18n/puls_cs.ts"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        static const QRegularExpression places(QStringLiteral("%(?:Ln|n|\\d)"));
        const auto placesIn = [](const QString &text) {
            QStringList list;
            for (const auto &match : places.globalMatch(text)) {
                list.append(match.captured());
            }
            list.sort();
            return list;
        };
        QXmlStreamReader xml(&file);
        QString source;
        int texts = 0;
        const auto check = [&](const QString &text) {
            ++texts;
            QVERIFY2(!text.isEmpty(), qPrintable(source));
            QVERIFY2(placesIn(text) == placesIn(source), qPrintable(source + " / " + text));
        };
        while (!xml.atEnd()) {
            if (xml.readNext() != QXmlStreamReader::StartElement) {
                continue;
            }
            if (xml.name() == u"source") {
                source = xml.readElementText();
            } else if (xml.name() == u"translation") {
                QVERIFY2(!xml.attributes().hasAttribute("type"), qPrintable(source));
                QString text;
                bool several = false;
                while (xml.readNext() != QXmlStreamReader::EndElement || xml.name() != u"translation") {
                    if (xml.isStartElement()) {
                        several = true;
                        check(xml.readElementText());
                    } else if (xml.isCharacters()) {
                        text += xml.text();
                    }
                }
                if (!several) {
                    check(text);
                }
            }
        }
        QVERIFY(!xml.hasError());
        QVERIFY(texts > 600);
    }
};

QTEST_GUILESS_MAIN(LanguageTest)
#include "tst_language.moc"
