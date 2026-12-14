// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file tst_integration_leftovermatching.cpp
 * @brief Сквозная проверка отбора остатков программы для удаления.
 */

#include "leftovermatcher.h"
#include "protectedlocations.h"

#include <QtTest>

using electroclean::InstalledProgram;
using electroclean::Leftover;
using electroclean::LeftoverMatcher;
using electroclean::MatchConfidence;
using electroclean::ProtectedLocations;

namespace {

/** @brief Остаток, который сканер нашёл бы после удаления программы. */
struct ScanCandidate
{
    const char *location;       /**< Найденный путь или ключ реестра. */
    MatchConfidence confidence; /**< Ожидаемая уверенность. */
};

} // namespace

/** @brief Проверяет полный сценарий отбора остатков и защиту системных путей. */
class IntegrationLeftoverMatchingTest : public QObject
{
    Q_OBJECT

private slots:
    /** @brief Высокая и средняя уверенность отмечаются, низкая и защищённая — нет. */
    void classifiesScanResultsAndSelectsDefaults();
};

void IntegrationLeftoverMatchingTest::classifiesScanResultsAndSelectsDefaults()
{
    InstalledProgram program;
    program.name = QStringLiteral("Vendor App");
    program.publisher = QStringLiteral("Vendor Inc.");
    program.installLocation = QStringLiteral("C:/Program Files/Vendor App");
    program.registryPath =
        QStringLiteral("HKLM\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\"
                       "{11111111-1111-1111-1111-111111111111}");
    program.identifier = QStringLiteral("{11111111-1111-1111-1111-111111111111}");

    const ScanCandidate candidates[] = {
        {"C:/Program Files/Vendor App/app.exe", MatchConfidence::High},
        {"C:/Program Files/Vendor App/plugins/plugin.dll", MatchConfidence::High},
        {"HKLM\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\"
         "{11111111-1111-1111-1111-111111111111}",
         MatchConfidence::High},
        {"C:/Users/user/Desktop/Vendor App.lnk", MatchConfidence::Medium},
        {"C:/Users/user/AppData/Roaming/Vendor App/settings.ini", MatchConfidence::Medium},
        {"C:/Users/user/AppData/Local/Vendor Inc/tools/other.exe", MatchConfidence::Low},
        {"C:/Windows/System32/kernel32.dll", MatchConfidence::Low},
        {"C:/Program Files/Other/tool.exe", MatchConfidence::Low},
    };

    QList<Leftover> matches;
    int selectedCount = 0;
    for (const ScanCandidate &candidate : candidates) {
        const QString location = QString::fromLatin1(candidate.location);
        QVERIFY2(!ProtectedLocations::isProtected(location) ||
                     candidate.confidence == MatchConfidence::Low,
                 candidate.location);

        const Leftover match = LeftoverMatcher::evaluate(program, location);
        QCOMPARE(match.confidence, candidate.confidence);
        QVERIFY(!match.reason.isEmpty());
        QCOMPARE(match.path, location);
        if (LeftoverMatcher::isCheckedByDefault(match.confidence))
            ++selectedCount;
        matches.append(match);
    }

    QCOMPARE(matches.size(), 8);
    QCOMPARE(selectedCount, 5);

    for (const Leftover &match : matches) {
        if (match.confidence == MatchConfidence::Low)
            QVERIFY(!LeftoverMatcher::isCheckedByDefault(match.confidence));
    }
}

QTEST_GUILESS_MAIN(IntegrationLeftoverMatchingTest)
#include "tst_integration_leftovermatching.moc"
