// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file tst_appxcatalog.cpp
 * @brief Проверки каталога Appx без доступа к пакетам пользователя.
 */

#include "appxcatalog.h"

#include <QFile>
#include <QTemporaryDir>
#include <QUrl>
#include <QtTest>

namespace electroclean {

/** @brief Проверяет преобразование данных WinRT и отмену до обращения к системе. */
class AppxCatalogTest : public QObject
{
    Q_OBJECT

private slots:
    /** @brief После обновления пакета выделение можно вернуть по тому же семейству. */
    void programFromAppx_keepsFamilyAcrossVersions()
    {
        AppxPackageInfo info;
        info.familyName = QStringLiteral("Test.Editor_abcdefgh");
        info.name = QStringLiteral("Test.Editor");
        info.displayName = QStringLiteral("Редактор");
        info.publisher = QStringLiteral("Example");
        info.architecture = QStringLiteral("x64");
        info.version = {1, 0, 25, 65535};
        info.installDate = QDate(2025, 1, 2);
        const auto program = programFromAppx(info);
        QCOMPARE(program.group, ProgramGroup::Store);
        QCOMPARE(program.source, QStringLiteral("appx"));
        QCOMPARE(program.name, info.displayName);
        QCOMPARE(program.publisher, info.publisher);
        QCOMPARE(program.version, QStringLiteral("1.0.25.65535"));
        QCOMPARE(program.architecture, info.architecture);
        QCOMPARE(program.installDate, info.installDate);
        QVERIFY(!program.identifier.isEmpty());
        QVERIFY(program.uninstallString.isEmpty());
        info.version = {2, 0, 0, 0};
        QCOMPARE(programFromAppx(info).identifier, program.identifier);
    }

    /** @brief Неразрешённое имя ресурса не должно попадать в список программ. */
    void programFromAppx_missingDisplayName_data()
    {
        QTest::addColumn<QString>("displayName");
        QTest::newRow("empty") << QString();
        QTest::newRow("spaces") << QStringLiteral("  ");
        QTest::newRow("resource") << QStringLiteral("MS-Resource:AppName");
    }

    void programFromAppx_missingDisplayName()
    {
        QFETCH(QString, displayName);
        AppxPackageInfo info;
        info.name = QStringLiteral("Test.Reader");
        info.displayName = displayName;
        const auto program = programFromAppx(info);
        QCOMPARE(program.name, info.name);
        QCOMPARE(program.identifier, info.name);
        QVERIFY(program.iconPath.isEmpty());
        QVERIFY(!program.installDate.isValid());
    }

    /** @brief Файл логотипа может быть указан как URI пакета или локального файла. */
    void programFromAppx_resolvesOnlyLocalPackageIcons()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        AppxPackageInfo info;
        info.installLocation = root.filePath(QStringLiteral("Example"));
        QVERIFY(QDir().mkpath(info.installLocation));
        QFile logo(info.installLocation + QStringLiteral("/Test Icon.scale-100.png"));
        QVERIFY(logo.open(QIODevice::WriteOnly));
        logo.close();
        info.logo = QUrl(QStringLiteral("ms-appx:///Test%20Icon.png"));
        QCOMPARE(programFromAppx(info).iconPath, logo.fileName());
        info.logo = QUrl::fromLocalFile(logo.fileName());
        QCOMPARE(programFromAppx(info).iconPath, logo.fileName());
        info.logo = QUrl(QStringLiteral("https://example.invalid/Test%20Icon.png"));
        QVERIFY(programFromAppx(info).iconPath.isEmpty());
        QFile outside(root.filePath(QStringLiteral("outside.png")));
        QVERIFY(outside.open(QIODevice::WriteOnly));
        outside.close();
        info.logo = QUrl::fromLocalFile(outside.fileName());
        QVERIFY(programFromAppx(info).iconPath.isEmpty());
        info.logo = QUrl(QStringLiteral("ms-appx:///../outside.png"));
        QVERIFY(programFromAppx(info).iconPath.isEmpty());
    }

    /** @brief Отмена не является ошибкой перечисления пакетов. */
    void appxPrograms_cancelled_doesNotQueryWindows()
    {
        const std::atomic_bool cancelled{true};
        QString error = QStringLiteral("previous error");
        QVERIFY(appxPrograms(cancelled, error).isEmpty());
        QVERIFY(error.isEmpty());
    }
};

} // namespace electroclean

QTEST_GUILESS_MAIN(electroclean::AppxCatalogTest)
#include "tst_appxcatalog.moc"
