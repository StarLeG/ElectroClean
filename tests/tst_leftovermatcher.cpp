// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file tst_leftovermatcher.cpp
 * @brief Проверка оценки уверенности сопоставления остатков с программой.
 */

#include "leftovermatcher.h"

#include <QtTest>

#include <atomic>

using electroclean::InstalledProgram;
using electroclean::Leftover;
using electroclean::LeftoverMatcher;
using electroclean::MatchConfidence;

namespace {

/** @brief Собирает запись установленной программы из значимых для сопоставления полей. */
InstalledProgram makeProgram(const QString &name, const QString &publisher = {},
                             const QString &installLocation = {}, const QString &registryPath = {},
                             const QString &identifier = {})
{
    InstalledProgram program;
    program.name = name;
    program.publisher = publisher;
    program.installLocation = installLocation;
    program.registryPath = registryPath;
    program.identifier = identifier;
    return program;
}

/** @brief Сканер, который умеет только обычный вызов без прогресса. */
class PlainScannerStub final : public electroclean::ILeftoverScanner
{
public:
    using electroclean::ILeftoverScanner::scan;

    mutable int calls = 0; /**< Сколько раз вызвали обычное сканирование. */

    QList<Leftover> scan(const InstalledProgram &) const override
    {
        ++calls;
        return {};
    }
};

} // namespace

/** @brief Проверяет, какие остатки программа признаёт своими и с какой уверенностью. */
class LeftoverMatcherTest : public QObject
{
    Q_OBJECT

private slots:
    /** @brief Файл внутри каталога установки принадлежит программе без сомнений. */
    void evaluate_installLocationEvidence_returnsHigh_data();
    void evaluate_installLocationEvidence_returnsHigh();

    /** @brief Соседний каталог с похожим именем не считается каталогом установки. */
    void evaluate_siblingPath_returnsLow();

    /** @brief Ключ из записи Uninstall и его подразделы принадлежат программе. */
    void evaluate_registryEvidence_returnsHigh_data();
    void evaluate_registryEvidence_returnsHigh();

    /** @brief Код продукта в пути или ключе даёт высокую уверенность. */
    void evaluate_productCodeEvidence_returnsHigh_data();
    void evaluate_productCodeEvidence_returnsHigh();

    /** @brief Компонент пути или ярлык с названием программы даёт среднюю уверенность. */
    void evaluate_nameEvidence_returnsMedium_data();
    void evaluate_nameEvidence_returnsMedium();

    /** @brief Совпадение только с издателем или частью названия — низкая уверенность. */
    void evaluate_weakEvidence_returnsLow_data();
    void evaluate_weakEvidence_returnsLow();

    /** @brief Защищённое расположение не поднимается выше низкой уверенности. */
    void evaluate_protectedLocation_returnsLow_data();
    void evaluate_protectedLocation_returnsLow();

    /** @brief Пустой путь и посторонний каталог дают низкую уверенность с объяснением. */
    void evaluate_missingEvidence_returnsLowWithReason();

    /** @brief Низкая уверенность по умолчанию не отмечается к удалению. */
    void isCheckedByDefault_onlyEvidenceAboveLow();

    /** @brief Признак принадлежности отличает слабое совпадение от постороннего пути. */
    void evaluate_relatedFlag_reflectsEvidence();

    /** @brief Метод с прогрессом по умолчанию вызывает обычное сканирование. */
    void interface_scanWithProgressDelegatesToPlainScan();

    /** @brief Совпадение имени файла или процесса с названием программы. */
    void nameMatches_followsNameAndWords_data();
    /** @brief Совпадение имени файла или процесса с названием программы. */
    void nameMatches_followsNameAndWords();
};

void LeftoverMatcherTest::evaluate_installLocationEvidence_returnsHigh_data()
{
    QTest::addColumn<QString>("installLocation");
    QTest::addColumn<QString>("location");

    QTest::newRow("exact") << QStringLiteral("C:/Program Files/Vendor App")
                           << QStringLiteral("C:/Program Files/Vendor App");
    QTest::newRow("subdirectory") << QStringLiteral("C:/Program Files/Vendor App")
                                  << QStringLiteral("C:/Program Files/Vendor App/bin/app.exe");
    QTest::newRow("backslashes") << QStringLiteral("C:\\Program Files\\Vendor App")
                                 << QStringLiteral("C:\\Program Files\\Vendor App\\cache");
    QTest::newRow("different-case")
        << QStringLiteral("C:/Program Files/Vendor App")
        << QStringLiteral("c:/PROGRAM FILES/VENDOR APP/config/settings.ini");
    QTest::newRow("trailing-separator") << QStringLiteral("C:/Program Files/Vendor App/")
                                        << QStringLiteral("C:/Program Files/Vendor App/data");
    QTest::newRow("linux") << QStringLiteral("/opt/vendor/app")
                           << QStringLiteral("/opt/vendor/app/share/locale");
}

void LeftoverMatcherTest::evaluate_installLocationEvidence_returnsHigh()
{
    QFETCH(QString, installLocation);
    QFETCH(QString, location);

    const InstalledProgram program = makeProgram(QStringLiteral("Vendor App"), {}, installLocation);
    const Leftover match = LeftoverMatcher::evaluate(program, location);

    QCOMPARE(match.confidence, MatchConfidence::High);
    QVERIFY(!match.reason.isEmpty());
    QCOMPARE(match.path, location);
}

void LeftoverMatcherTest::evaluate_siblingPath_returnsLow()
{
    const InstalledProgram program = makeProgram(QStringLiteral("Vendor App"), {},
                                                 QStringLiteral("C:/Program Files/Vendor App"));
    const Leftover match =
        LeftoverMatcher::evaluate(program, QStringLiteral("C:/Program Files/Vendor App2/cache"));

    QCOMPARE(match.confidence, MatchConfidence::Low);
}

void LeftoverMatcherTest::evaluate_registryEvidence_returnsHigh_data()
{
    QTest::addColumn<QString>("registryPath");
    QTest::addColumn<QString>("location");

    QTest::newRow("same-key") << QStringLiteral("HKCU\\Software\\Vendor\\App")
                              << QStringLiteral("HKCU\\Software\\Vendor\\App");
    QTest::newRow("different-case") << QStringLiteral("HKEY_CURRENT_USER\\Software\\Vendor\\App")
                                    << QStringLiteral("hkcu\\software\\vendor\\app");
    QTest::newRow("long-hive") << QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\Vendor\\App")
                               << QStringLiteral("HKLM\\SOFTWARE\\Vendor\\App");
    QTest::newRow("subkey") << QStringLiteral("HKCU\\Software\\Vendor\\App")
                            << QStringLiteral("HKCU\\Software\\Vendor\\App\\Settings");
    QTest::newRow("uninstall-record")
        << QStringLiteral("HKLM\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\"
                          "{11111111-1111-1111-1111-111111111111}")
        << QStringLiteral("HKLM\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\"
                          "{11111111-1111-1111-1111-111111111111}");
}

void LeftoverMatcherTest::evaluate_registryEvidence_returnsHigh()
{
    QFETCH(QString, registryPath);
    QFETCH(QString, location);

    const InstalledProgram program =
        makeProgram(QStringLiteral("Vendor App"), {}, {}, registryPath);
    const Leftover match = LeftoverMatcher::evaluate(program, location);

    QCOMPARE(match.confidence, MatchConfidence::High);
    QVERIFY(!match.reason.isEmpty());
}

void LeftoverMatcherTest::evaluate_productCodeEvidence_returnsHigh_data()
{
    QTest::addColumn<QString>("identifier");
    QTest::addColumn<QString>("location");

    QTest::newRow("braced-guid")
        << QStringLiteral("{0F8FAD5B-D9CB-469F-A165-70867728950E}")
        << QStringLiteral("C:/ProgramData/Vendor/{0f8fad5b-d9cb-469f-a165-70867728950e}");
    QTest::newRow("unbraced-guid")
        << QStringLiteral("{0F8FAD5B-D9CB-469F-A165-70867728950E}")
        << QStringLiteral("HKCU\\Software\\Vendor\\0F8FAD5B-D9CB-469F-A165-70867728950E");
    QTest::newRow("unbraced-identifier")
        << QStringLiteral("0F8FAD5B-D9CB-469F-A165-70867728950E")
        << QStringLiteral("C:/ProgramData/Vendor/{0f8fad5b-d9cb-469f-a165-70867728950e}\\data");
}

void LeftoverMatcherTest::evaluate_productCodeEvidence_returnsHigh()
{
    QFETCH(QString, identifier);
    QFETCH(QString, location);

    const InstalledProgram program =
        makeProgram(QStringLiteral("Vendor App"), {}, {}, {}, identifier);
    const Leftover match = LeftoverMatcher::evaluate(program, location);

    QCOMPARE(match.confidence, MatchConfidence::High);
    QVERIFY(!match.reason.isEmpty());
}

void LeftoverMatcherTest::evaluate_nameEvidence_returnsMedium_data()
{
    QTest::addColumn<QString>("name");
    QTest::addColumn<QString>("location");

    QTest::newRow("windows-data") << QStringLiteral("Vendor App")
                                  << QStringLiteral(
                                         "C:/Users/user/AppData/Roaming/Vendor App/settings.ini");
    QTest::newRow("linux-config") << QStringLiteral("Example App")
                                  << QStringLiteral("/home/user/.config/Example App/config.ini");
    QTest::newRow("shortcut") << QStringLiteral("Vendor App")
                              << QStringLiteral("C:/Users/user/Desktop/Vendor App.lnk");
    QTest::newRow("executable") << QStringLiteral("Vendor App")
                                << QStringLiteral("D:/Tools/Vendor App.exe");
    QTest::newRow("parenthesized-suffix")
        << QStringLiteral("Vendor App (x64)")
        << QStringLiteral("C:/Users/user/AppData/Local/Vendor App/cache.db");
    QTest::newRow("trademark") << QStringLiteral("Vendor App™")
                               << QStringLiteral("C:/ProgramData/Vendor App/settings.ini");
    QTest::newRow("registry-leaf")
        << QStringLiteral("Vendor App") << QStringLiteral("HKCU\\Software\\Vendor App");
}

void LeftoverMatcherTest::evaluate_nameEvidence_returnsMedium()
{
    QFETCH(QString, name);
    QFETCH(QString, location);

    const InstalledProgram program = makeProgram(name);
    const Leftover match = LeftoverMatcher::evaluate(program, location);

    QCOMPARE(match.confidence, MatchConfidence::Medium);
    QVERIFY(!match.reason.isEmpty());
}

void LeftoverMatcherTest::evaluate_weakEvidence_returnsLow_data()
{
    QTest::addColumn<QString>("name");
    QTest::addColumn<QString>("publisher");
    QTest::addColumn<QString>("location");

    QTest::newRow("publisher-folder")
        << QStringLiteral("App") << QStringLiteral("Vendor Inc.")
        << QStringLiteral("C:/Program Files/Vendor Inc/tools/other.exe");
    QTest::newRow("publisher-with-punctuation")
        << QStringLiteral("App") << QStringLiteral("Vendor Inc.")
        << QStringLiteral("C:/Program Files/Vendor Inc/other.txt");
    QTest::newRow("publisher-registry") << QStringLiteral("App") << QStringLiteral("Vendor Inc.")
                                        << QStringLiteral("HKCU\\Software\\Vendor Inc\\Other");
    QTest::newRow("partial-name") << QStringLiteral("Vendor App Pro") << QString()
                                  << QStringLiteral(
                                         "C:/Program Files/Vendor App Pro Backup/tool.exe");
    QTest::newRow("unrelated") << QStringLiteral("Vendor App") << QStringLiteral("Vendor Inc.")
                               << QStringLiteral("C:/Program Files/Other Vendor/tool.exe");
}

void LeftoverMatcherTest::evaluate_weakEvidence_returnsLow()
{
    QFETCH(QString, name);
    QFETCH(QString, publisher);
    QFETCH(QString, location);

    const InstalledProgram program = makeProgram(name, publisher);
    const Leftover match = LeftoverMatcher::evaluate(program, location);

    QCOMPARE(match.confidence, MatchConfidence::Low);
    QVERIFY(!match.reason.isEmpty());
}

void LeftoverMatcherTest::evaluate_protectedLocation_returnsLow_data()
{
    QTest::addColumn<QString>("name");
    QTest::addColumn<QString>("installLocation");
    QTest::addColumn<QString>("registryPath");
    QTest::addColumn<QString>("location");

    QTest::newRow("system32") << QStringLiteral("System32") << QStringLiteral("C:/Windows/System32")
                              << QString() << QStringLiteral("C:/Windows/System32/foo.dll");
    QTest::newRow("windows-data") << QStringLiteral("Windows Defender") << QString() << QString()
                                  << QStringLiteral(
                                         "C:/ProgramData/Microsoft/Windows Defender/Definition");
    QTest::newRow("etc") << QStringLiteral("vendor") << QString() << QString()
                         << QStringLiteral("/etc/vendor/app.conf");
    QTest::newRow("uninstall-container")
        << QStringLiteral("Vendor App") << QString()
        << QStringLiteral("HKLM\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall")
        << QStringLiteral("HKLM\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall");
    QTest::newRow("run-container")
        << QStringLiteral("Vendor App") << QString() << QString()
        << QStringLiteral("HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Run");
}

void LeftoverMatcherTest::evaluate_protectedLocation_returnsLow()
{
    QFETCH(QString, name);
    QFETCH(QString, installLocation);
    QFETCH(QString, registryPath);
    QFETCH(QString, location);

    const InstalledProgram program = makeProgram(name, {}, installLocation, registryPath);
    const Leftover match = LeftoverMatcher::evaluate(program, location);

    QCOMPARE(match.confidence, MatchConfidence::Low);
    QVERIFY(!match.reason.isEmpty());
}

void LeftoverMatcherTest::evaluate_missingEvidence_returnsLowWithReason()
{
    const InstalledProgram program = makeProgram(QStringLiteral("Vendor App"));

    const Leftover empty = LeftoverMatcher::evaluate(program, QString());
    QCOMPARE(empty.confidence, MatchConfidence::Low);
    QVERIFY(!empty.reason.isEmpty());

    const Leftover unrelated =
        LeftoverMatcher::evaluate(program, QStringLiteral("C:/Program Files/Other/tool.exe"));
    QCOMPARE(unrelated.confidence, MatchConfidence::Low);
    QVERIFY(!unrelated.reason.isEmpty());
}

void LeftoverMatcherTest::isCheckedByDefault_onlyEvidenceAboveLow()
{
    QVERIFY(LeftoverMatcher::isCheckedByDefault(MatchConfidence::High));
    QVERIFY(LeftoverMatcher::isCheckedByDefault(MatchConfidence::Medium));
    QVERIFY(!LeftoverMatcher::isCheckedByDefault(MatchConfidence::Low));
}

void LeftoverMatcherTest::evaluate_relatedFlag_reflectsEvidence()
{
    const InstalledProgram program =
        makeProgram(QStringLiteral("Vendor App"), QStringLiteral("Vendor"),
                    QStringLiteral("C:/Program Files/Vendor App"),
                    QStringLiteral("HKCU\\Software\\Vendor\\App"));

    QVERIFY(
        LeftoverMatcher::evaluate(program, QStringLiteral("C:/Program Files/Vendor App/app.exe"))
            .isRelated);
    QVERIFY(LeftoverMatcher::evaluate(program, QStringLiteral("C:/Program Files/Vendor/tool.exe"))
                .isRelated);
    QVERIFY(!LeftoverMatcher::evaluate(program, QStringLiteral("C:/Program Files/Other/tool.exe"))
                 .isRelated);
    QVERIFY(!LeftoverMatcher::evaluate(program, QStringLiteral("C:/Windows/System32/kernel32.dll"))
                 .isRelated);
    QVERIFY(!LeftoverMatcher::evaluate(program, QString()).isRelated);
}

void LeftoverMatcherTest::interface_scanWithProgressDelegatesToPlainScan()
{
    PlainScannerStub scanner;
    std::atomic_bool cancelled = false;

    const QList<Leftover> leftovers = scanner.scan(InstalledProgram{}, cancelled, {});

    QVERIFY(leftovers.isEmpty());
    QCOMPARE(scanner.calls, 1);
}

void LeftoverMatcherTest::nameMatches_followsNameAndWords_data()
{
    QTest::addColumn<QString>("text");
    QTest::addColumn<bool>("matches");

    QTest::newRow("full-name") << QStringLiteral("Vendor App") << true;
    QTest::newRow("exe-name") << QStringLiteral("Vendor App.exe") << true;
    QTest::newRow("word-match") << QStringLiteral("vendor app helper.dll") << true;
    QTest::newRow("shortcut") << QStringLiteral("Vendor App.lnk") << true;
    QTest::newRow("pasted-words") << QStringLiteral("VendorApp.exe") << false;
    QTest::newRow("other") << QStringLiteral("OtherTool.exe") << false;
    QTest::newRow("empty") << QString() << false;
    QTest::newRow("spaces") << QStringLiteral("   ") << false;
}

void LeftoverMatcherTest::nameMatches_followsNameAndWords()
{
    QFETCH(QString, text);
    QFETCH(bool, matches);

    const InstalledProgram program = makeProgram(QStringLiteral("Vendor App"));
    QCOMPARE(LeftoverMatcher::nameMatches(program, text), matches);
}

QTEST_GUILESS_MAIN(LeftoverMatcherTest)
#include "tst_leftovermatcher.moc"
