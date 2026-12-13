// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file tst_removalexport.cpp
 * @brief Проверка экспорта остатков и текстового журнала удаления.
 */

#include "removalexport.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QXmlStreamReader>
#include <QtTest>

namespace electroclean {

/** @brief Проверяет JSON, XML, сохранение файлов и журнал операции. */
class RemovalExportTest : public QObject
{
    Q_OBJECT

private slots:
    /** @brief JSON содержит программу, остатки и стабильные ключи. */
    void toJson_containsProgramAndLeftovers();
    /** @brief XML экранирует специальные символы и содержит атрибуты. */
    void toXml_escapesValuesAndDescribesLeftovers();
    /** @brief Сохранение выбирает формат по расширению и пишет файл. */
    void saveLeftovers_writesJsonAndXml();
    /** @brief Неизвестное расширение отклоняется с понятной ошибкой. */
    void saveLeftovers_rejectsUnknownExtension();
    /** @brief Текстовый журнал содержит режим, счётчики и каждую строку. */
    void removalReportText_describesOperation();

private:
    /** @brief Программа для экспорта. */
    static InstalledProgram program();
    /** @brief Найденные остатки для экспорта. */
    static QList<Leftover> leftovers();
};

InstalledProgram RemovalExportTest::program()
{
    InstalledProgram value;
    value.name = QStringLiteral("Vendor App");
    value.publisher = QStringLiteral("Vendor & Co");
    value.version = QStringLiteral("1.2.3");
    value.identifier = QStringLiteral("{12345678-1234-1234-1234-1234567890AB}");
    value.installLocation = QStringLiteral("C:\\Program Files\\Vendor App");
    value.registryPath =
        QStringLiteral("HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\App");
    value.source = QStringLiteral("registry");
    return value;
}

QList<Leftover> RemovalExportTest::leftovers()
{
    Leftover file;
    file.path = QStringLiteral("C:\\Program Files\\Vendor App\\app.exe");
    file.confidence = MatchConfidence::High;
    file.reason = QStringLiteral("Находится в каталоге установки.");
    file.isRelated = true;

    Leftover value;
    value.path =
        QStringLiteral("HKLM\\SYSTEM\\CurrentControlSet\\Services\\SharedAccess\\Parameters\\"
                       "FirewallPolicy\\FirewallRules\\{ABCD}");
    value.confidence = MatchConfidence::Medium;
    value.reason = QStringLiteral("Правило брандмауэра & запись.");
    value.isRelated = true;
    value.registryValueName = QStringLiteral("{ABCD}");

    Leftover weak;
    weak.path = QStringLiteral("C:\\Users\\User\\AppData\\Local\\Vendor\\cache.dat");
    weak.confidence = MatchConfidence::Low;
    weak.reason = QStringLiteral("Совпадает только с издателем.");
    weak.isRelated = true;
    return {file, value, weak};
}

void RemovalExportTest::toJson_containsProgramAndLeftovers()
{
    const QByteArray json = leftoversToJson(program(), leftovers());
    QJsonParseError parseError{};
    const QJsonDocument document = QJsonDocument::fromJson(json, &parseError);
    QCOMPARE(parseError.error, QJsonParseError::NoError);
    QVERIFY(document.isObject());

    const QJsonObject root = document.object();
    QCOMPARE(root.value(QStringLiteral("format")).toString(),
             QStringLiteral("electroclean-leftovers"));
    QCOMPARE(root.value(QStringLiteral("formatVersion")).toInt(), 1);
    QCOMPARE(
        root.value(QStringLiteral("program")).toObject().value(QStringLiteral("name")).toString(),
        QStringLiteral("Vendor App"));

    const QJsonArray items = root.value(QStringLiteral("leftovers")).toArray();
    QCOMPARE(items.size(), 3);
    const QJsonObject first = items.at(0).toObject();
    QCOMPARE(first.value(QStringLiteral("confidence")).toString(), QStringLiteral("high"));
    QCOMPARE(first.value(QStringLiteral("category")).toString(), QStringLiteral("files"));
    QCOMPARE(items.at(1).toObject().value(QStringLiteral("category")).toString(),
             QStringLiteral("firewall"));
    QCOMPARE(items.at(1).toObject().value(QStringLiteral("registryValueName")).toString(),
             QStringLiteral("{ABCD}"));
    QCOMPARE(items.at(2).toObject().value(QStringLiteral("confidence")).toString(),
             QStringLiteral("low"));
}

void RemovalExportTest::toXml_escapesValuesAndDescribesLeftovers()
{
    const QByteArray xml = leftoversToXml(program(), leftovers());
    QXmlStreamReader reader(xml);
    int leftoverCount = 0;
    QString publisher;
    QString reason;
    while (!reader.atEnd()) {
        reader.readNext();
        if (reader.isStartElement() && reader.name() == QStringLiteral("program"))
            publisher = reader.attributes().value(QStringLiteral("publisher")).toString();
        if (reader.isStartElement() && reader.name() == QStringLiteral("leftover")) {
            ++leftoverCount;
            if (leftoverCount == 2)
                QCOMPARE(reader.attributes().value(QStringLiteral("category")).toString(),
                         QStringLiteral("firewall"));
        }
        if (reader.isStartElement() && reader.name() == QStringLiteral("reason") &&
            reader.readNext() == QXmlStreamReader::Characters) {
            reason = reader.text().toString();
        }
    }
    QVERIFY2(!reader.hasError(), qPrintable(reader.errorString()));
    QCOMPARE(leftoverCount, 3);
    QCOMPARE(publisher, QStringLiteral("Vendor & Co"));
    QCOMPARE(reason, QStringLiteral("Совпадает только с издателем."));
}

void RemovalExportTest::saveLeftovers_writesJsonAndXml()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    const QString jsonPath = directory.filePath(QStringLiteral("leftovers.JSON"));
    QString error;
    QVERIFY2(saveLeftovers(jsonPath, program(), leftovers(), error), qPrintable(error));
    QFile jsonFile(jsonPath);
    QVERIFY(jsonFile.open(QIODevice::ReadOnly));
    QVERIFY(QJsonDocument::fromJson(jsonFile.readAll()).isObject());

    const QString xmlPath = directory.filePath(QStringLiteral("leftovers.xml"));
    QVERIFY2(saveLeftovers(xmlPath, program(), leftovers(), error), qPrintable(error));
    QFile xmlFile(xmlPath);
    QVERIFY(xmlFile.open(QIODevice::ReadOnly));
    QVERIFY(xmlFile.readAll().startsWith("<?xml"));
}

void RemovalExportTest::saveLeftovers_rejectsUnknownExtension()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QString error;
    QVERIFY(!saveLeftovers(directory.filePath(QStringLiteral("leftovers.txt")), program(),
                           leftovers(), error));
    QVERIFY(!error.isEmpty());
}

void RemovalExportTest::removalReportText_describesOperation()
{
    RemovalReport report;
    report.mode = RemovalMode::Quarantine;
    report.quarantineDirectory = QStringLiteral("C:\\Quarantine\\session");
    report.quarantinedCount = 1;
    report.skippedCount = 1;
    report.failedCount = 1;
    report.entries = {
        RemovalLogEntry{QStringLiteral("C:\\App\\file.dat"), RemovalAction::Quarantined,
                        QStringLiteral("перемещено")},
        RemovalLogEntry{QStringLiteral("C:\\Windows\\System32"), RemovalAction::Skipped,
                        QStringLiteral("защищённый путь")},
        RemovalLogEntry{QStringLiteral("HKCU\\Software\\App"), RemovalAction::Failed,
                        QStringLiteral("нет доступа")},
    };

    const QString text = removalReportText(QStringLiteral("Vendor App"), report);
    QVERIFY(text.contains(QStringLiteral("Vendor App")));
    QVERIFY(text.contains(QStringLiteral("Карантин")));
    QVERIFY(text.contains(QStringLiteral("C:\\Quarantine\\session")));
    QVERIFY(text.contains(QStringLiteral("[карантин]")));
    QVERIFY(text.contains(QStringLiteral("[пропущено]")));
    QVERIFY(text.contains(QStringLiteral("[ошибка]")));
    QVERIFY(text.contains(QStringLiteral("нет доступа")));
}

} // namespace electroclean

QTEST_GUILESS_MAIN(electroclean::RemovalExportTest)

#include "tst_removalexport.moc"
