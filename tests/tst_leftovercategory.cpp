// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file tst_leftovercategory.cpp
 * @brief Проверка категорий остатков: определение по пути, ключи и подписи.
 */

#include "leftovercategory.h"

#include <QtTest>

namespace electroclean {

/** @brief Проверяет определение, ключи и подписи категорий остатков. */
class LeftoverCategoryTest : public QObject
{
    Q_OBJECT

private slots:
    /** @brief Тип пути различается по форме, а не по содержанию. */
    void category_detectsPathKind_data();
    /** @brief Тип пути различается по форме, а не по содержанию. */
    void category_detectsPathKind();
    /** @brief Имена ветвей реестра распознаются во всех написаниях. */
    void category_detectsRegistryHives_data();
    /** @brief Имена ветвей реестра распознаются во всех написаниях. */
    void category_detectsRegistryHives();
    /** @brief Ключ и подпись определены для каждой категории. */
    void keyAndLabel_areDefinedForEveryCategory();
    /** @brief Порядок категорий и их число не меняются. */
    void categories_haveStableOrderAndSize();
    /** @brief Ветка Tasks реестра не путается с папкой планировщика. */
    void category_taskRegistryAndFolderAreDistinct();
};

void LeftoverCategoryTest::category_detectsPathKind_data()
{
    QTest::addColumn<QString>("path");
    QTest::addColumn<int>("category");

    const auto row = [](const char *name, const QString &path, LeftoverCategory category) {
        QTest::newRow(name) << path << int(category);
    };
    row("file", QStringLiteral("C:\\Program Files\\App\\app.exe"), LeftoverCategory::Files);
    row("directory", QStringLiteral("/opt/app/lib"), LeftoverCategory::Files);
    row("lnk", QStringLiteral("C:\\Users\\U\\Desktop\\App.lnk"), LeftoverCategory::Shortcuts);
    row("url-upper", QStringLiteral("C:\\Users\\U\\Desktop\\App.URL"), LeftoverCategory::Shortcuts);
    row("run", QStringLiteral("HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Run\\App"),
        LeftoverCategory::Startup);
    row("runonce", QStringLiteral("HKLM\\Software\\Microsoft\\Windows\\CurrentVersion\\RunOnce\\A"),
        LeftoverCategory::Startup);
    row("service", QStringLiteral("HKLM\\SYSTEM\\CurrentControlSet\\Services\\AppSvc"),
        LeftoverCategory::Services);
    row("firewall",
        QStringLiteral("HKLM\\SYSTEM\\CurrentControlSet\\Services\\SharedAccess\\Parameters\\"
                       "FirewallPolicy\\FirewallRules\\{RULE}"),
        LeftoverCategory::Firewall);
    row("registry-tasks",
        QStringLiteral("HKLM\\SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\"
                       "Schedule\\TaskCache\\Tasks\\{GUID}"),
        LeftoverCategory::ScheduledTasks);
    row("planned-folder", QStringLiteral("C:\\Windows\\System32\\Tasks\\AppTask"),
        LeftoverCategory::ScheduledTasks);
    row("registry", QStringLiteral("HKCU\\Software\\Vendor\\App"), LeftoverCategory::Registry);
}

void LeftoverCategoryTest::category_detectsPathKind()
{
    QFETCH(QString, path);
    QFETCH(int, category);

    Leftover leftover;
    leftover.path = path;
    QCOMPARE(int(leftoverCategory(leftover)), category);
}

void LeftoverCategoryTest::category_detectsRegistryHives_data()
{
    QTest::addColumn<QString>("path");

    QTest::newRow("hkey") << QStringLiteral("HKEY_LOCAL_MACHINE\\Software\\Vendor");
    QTest::newRow("hkcu") << QStringLiteral("HKCU\\Software\\Vendor");
    QTest::newRow("hklm") << QStringLiteral("hklm\\software\\vendor");
    QTest::newRow("hkcr") << QStringLiteral("HKCR\\Vendor.ProgId");
    QTest::newRow("hku") << QStringLiteral("HKU\\S-1-5-21-1\\Software\\Vendor");
    QTest::newRow("hkcc") << QStringLiteral("HKCC\\Software\\Vendor");
    QTest::newRow("spaces") << QStringLiteral("  HKCU\\Software\\Vendor  ");
}

void LeftoverCategoryTest::category_detectsRegistryHives()
{
    QFETCH(QString, path);

    Leftover leftover;
    leftover.path = path;
    QCOMPARE(leftoverCategory(leftover), LeftoverCategory::Registry);
}

void LeftoverCategoryTest::keyAndLabel_areDefinedForEveryCategory()
{
    QHash<QString, LeftoverCategory> seen;
    for (LeftoverCategory category : leftoverCategories()) {
        const QString key = leftoverCategoryKey(category);
        const QString label = leftoverCategoryLabel(category);
        QVERIFY2(!key.isEmpty(), qPrintable(QString::number(int(category))));
        QVERIFY2(!label.isEmpty(), qPrintable(QString::number(int(category))));
        QVERIFY2(!seen.contains(key), qPrintable(key));
        seen.insert(key, category);
    }
    QCOMPARE(seen.size(), leftoverCategories().size());
    QCOMPARE(leftoverCategoryKey(LeftoverCategory::Files), QStringLiteral("files"));
    QCOMPARE(leftoverCategoryKey(LeftoverCategory::ScheduledTasks),
             QStringLiteral("scheduled-tasks"));
    QCOMPARE(leftoverCategoryLabel(LeftoverCategory::Files), QStringLiteral("Файлы и каталоги"));
    QCOMPARE(leftoverCategoryLabel(LeftoverCategory::Registry), QStringLiteral("Реестр"));
}

void LeftoverCategoryTest::categories_haveStableOrderAndSize()
{
    const QList<LeftoverCategory> categories = leftoverCategories();
    QCOMPARE(categories.size(), 7);
    QCOMPARE(categories.first(), LeftoverCategory::Files);
    QCOMPARE(categories.at(1), LeftoverCategory::Shortcuts);
    QCOMPARE(categories.last(), LeftoverCategory::Registry);
}

void LeftoverCategoryTest::category_taskRegistryAndFolderAreDistinct()
{
    Leftover registryTask;
    registryTask.path = QStringLiteral("HKLM\\SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\"
                                       "Schedule\\TaskCache\\Tasks\\{GUID}");
    Leftover folderTask;
    folderTask.path = QStringLiteral("C:\\Windows\\System32\\Tasks\\App");

    QCOMPARE(leftoverCategory(registryTask), LeftoverCategory::ScheduledTasks);
    QCOMPARE(leftoverCategory(folderTask), LeftoverCategory::ScheduledTasks);
    QCOMPARE(leftoverCategoryKey(leftoverCategory(registryTask)),
             QStringLiteral("scheduled-tasks"));
}

} // namespace electroclean

QTEST_GUILESS_MAIN(electroclean::LeftoverCategoryTest)

#include "tst_leftovercategory.moc"
