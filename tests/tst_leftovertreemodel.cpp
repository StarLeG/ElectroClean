// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file tst_leftovertreemodel.cpp
 * @brief Проверка дерева остатков с флажками.
 */

#include "leftovertreemodel.h"

#include <QAbstractItemModelTester>
#include <QtTest>

namespace electroclean {

/** @brief Проверяет категории, флажки и выбор остатков. */
class LeftoverTreeModelTest : public QObject
{
    Q_OBJECT

private slots:
    /** @brief Категория определяется по пути остатка. */
    void category_detectsPathKind_data();
    /** @brief Категория определяется по пути остатка. */
    void category_detectsPathKind();
    /** @brief Категории показываются в устойчивом порядке. */
    void categories_haveStableOrder();
    /** @brief Пустой результат даёт пустую модель. */
    void emptyResult_hasNoRows();
    /** @brief Высокая и средняя уверенность отмечаются, низкая — нет. */
    void setLeftovers_checksByConfidence();
    /** @brief Флажок категории управляет всеми детьми. */
    void groupCheck_togglesChildren();
    /** @brief Флажок ребёнка переводит категорию в частичное состояние. */
    void childCheck_updatesGroupState();
    /** @brief setAllChecked изменяет все флажки сразу. */
    void setAllChecked_changesEveryLeftover();
    /** @brief Модель корректно отдаёт индексы, родителей и данные. */
    void model_passesStandardChecker();
    /** @brief leftoverAt и isCategory различают строки дерева. */
    void leftoverAt_distinguishesGroupsAndItems();

private:
    /** @brief Остаток с заданным путём и уверенностью. */
    static Leftover makeLeftover(const QString &path, MatchConfidence confidence);
    /** @brief Создаёт модель с одним остатком в каждой категории. */
    static LeftoverTreeModel *populatedModel(QObject *parent);
};

Leftover LeftoverTreeModelTest::makeLeftover(const QString &path, MatchConfidence confidence)
{
    Leftover leftover;
    leftover.path = path;
    leftover.confidence = confidence;
    leftover.reason = QStringLiteral("Причина");
    leftover.isRelated = true;
    return leftover;
}

LeftoverTreeModel *LeftoverTreeModelTest::populatedModel(QObject *parent)
{
    auto *model = new LeftoverTreeModel(parent);
    model->setLeftovers({
        makeLeftover(QStringLiteral("C:\\Program Files\\App\\app.exe"), MatchConfidence::High),
        makeLeftover(QStringLiteral("C:\\Users\\User\\AppData\\Local\\App\\cache.dat"),
                     MatchConfidence::Low),
        makeLeftover(QStringLiteral("HKCU\\Software\\Vendor\\App"), MatchConfidence::Medium),
        makeLeftover(
            QStringLiteral("HKLM\\SYSTEM\\CurrentControlSet\\Services\\SharedAccess\\Parameters\\"
                           "FirewallPolicy\\FirewallRules\\{RULE}"),
            MatchConfidence::High),
    });
    return model;
}

void LeftoverTreeModelTest::category_detectsPathKind_data()
{
    QTest::addColumn<QString>("path");
    QTest::addColumn<int>("category");

    const auto row = [](const char *name, const QString &path, LeftoverCategory category) {
        QTest::newRow(name) << path << int(category);
    };
    row("file", QStringLiteral("C:\\Program Files\\App\\app.exe"), LeftoverCategory::Files);
    row("shortcut",
        QStringLiteral("C:\\ProgramData\\Microsoft\\Windows\\Start "
                       "Menu\\Programs\\App.lnk"),
        LeftoverCategory::Shortcuts);
    row("url", QStringLiteral("C:\\Users\\User\\Desktop\\App.url"), LeftoverCategory::Shortcuts);
    row("startup", QStringLiteral("HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Run\\App"),
        LeftoverCategory::Startup);
    row("service", QStringLiteral("HKLM\\SYSTEM\\CurrentControlSet\\Services\\AppSvc"),
        LeftoverCategory::Services);
    row("task", QStringLiteral("C:\\Windows\\System32\\Tasks\\AppTask"),
        LeftoverCategory::ScheduledTasks);
    row("firewall",
        QStringLiteral("HKLM\\SYSTEM\\CurrentControlSet\\Services\\SharedAccess\\Parameters\\"
                       "FirewallPolicy\\FirewallRules\\{RULE}"),
        LeftoverCategory::Firewall);
    row("registry", QStringLiteral("HKCU\\Software\\Vendor\\App"), LeftoverCategory::Registry);
}

void LeftoverTreeModelTest::category_detectsPathKind()
{
    QFETCH(QString, path);
    QFETCH(int, category);
    QCOMPARE(int(leftoverCategory(makeLeftover(path, MatchConfidence::High))), category);
}

void LeftoverTreeModelTest::categories_haveStableOrder()
{
    const QList<LeftoverCategory> categories = leftoverCategories();
    QCOMPARE(categories.first(), LeftoverCategory::Files);
    QCOMPARE(categories.last(), LeftoverCategory::Registry);
    QCOMPARE(categories.size(), 7);
}

void LeftoverTreeModelTest::emptyResult_hasNoRows()
{
    LeftoverTreeModel model;
    QCOMPARE(model.rowCount(), 0);
    QCOMPARE(model.checkedCount(), 0);
    QVERIFY(model.checkedLeftovers().isEmpty());
    QVERIFY(!model.isCategory(QModelIndex()));
}

void LeftoverTreeModelTest::setLeftovers_checksByConfidence()
{
    LeftoverTreeModel model;
    model.setLeftovers({
        makeLeftover(QStringLiteral("C:\\A\\high.dat"), MatchConfidence::High),
        makeLeftover(QStringLiteral("C:\\A\\medium.dat"), MatchConfidence::Medium),
        makeLeftover(QStringLiteral("C:\\A\\low.dat"), MatchConfidence::Low),
    });

    QCOMPARE(model.checkedCount(), 2);
    QCOMPARE(model.checkedLeftovers().size(), 2);
    QCOMPARE(model.checkedLeftovers().at(0).path, QStringLiteral("C:\\A\\high.dat"));
    QCOMPARE(model.checkedLeftovers().at(1).path, QStringLiteral("C:\\A\\medium.dat"));

    const QModelIndex group = model.index(0, LeftoverTreeModel::Path);
    QCOMPARE(group.data(Qt::CheckStateRole).toInt(), int(Qt::PartiallyChecked));
    QCOMPARE(group.data(Qt::DisplayRole).toString(), QStringLiteral("Файлы и каталоги"));
    QCOMPARE(group.data(Qt::DisplayRole).toString(),
             leftoverCategoryLabel(LeftoverCategory::Files));
}

void LeftoverTreeModelTest::groupCheck_togglesChildren()
{
    LeftoverTreeModel model;
    model.setLeftovers({
        makeLeftover(QStringLiteral("C:\\A\\one.dat"), MatchConfidence::Low),
        makeLeftover(QStringLiteral("C:\\A\\two.dat"), MatchConfidence::Low),
    });
    QCOMPARE(model.checkedCount(), 0);

    const QModelIndex group = model.index(0, LeftoverTreeModel::Path);
    QVERIFY(model.setData(group, Qt::Checked, Qt::CheckStateRole));
    QCOMPARE(model.checkedCount(), 2);
    QCOMPARE(group.data(Qt::CheckStateRole).toInt(), int(Qt::Checked));

    QVERIFY(model.setData(group, Qt::Unchecked, Qt::CheckStateRole));
    QCOMPARE(model.checkedCount(), 0);
    QVERIFY(!model.setData(group, Qt::Unchecked, Qt::CheckStateRole));
}

void LeftoverTreeModelTest::childCheck_updatesGroupState()
{
    LeftoverTreeModel model;
    model.setLeftovers({
        makeLeftover(QStringLiteral("C:\\A\\one.dat"), MatchConfidence::High),
        makeLeftover(QStringLiteral("C:\\A\\two.dat"), MatchConfidence::Low),
    });
    const QModelIndex group = model.index(0, LeftoverTreeModel::Path);
    const QModelIndex first = model.index(0, LeftoverTreeModel::Path, group);
    const QModelIndex second = model.index(1, LeftoverTreeModel::Path, group);

    QCOMPARE(group.data(Qt::CheckStateRole).toInt(), int(Qt::PartiallyChecked));
    QCOMPARE(first.data(Qt::CheckStateRole).toInt(), int(Qt::Checked));
    QCOMPARE(second.data(Qt::CheckStateRole).toInt(), int(Qt::Unchecked));

    QVERIFY(model.setData(first, Qt::Unchecked, Qt::CheckStateRole));
    QCOMPARE(model.checkedCount(), 0);
    QCOMPARE(group.data(Qt::CheckStateRole).toInt(), int(Qt::Unchecked));
    QVERIFY(model.checkedLeftovers().isEmpty());

    QVERIFY(model.setData(second, Qt::Checked, Qt::CheckStateRole));
    QCOMPARE(model.checkedCount(), 1);
    QCOMPARE(group.data(Qt::CheckStateRole).toInt(), int(Qt::PartiallyChecked));
    QCOMPARE(model.checkedLeftovers().at(0).path, QStringLiteral("C:\\A\\two.dat"));
}

void LeftoverTreeModelTest::setAllChecked_changesEveryLeftover()
{
    LeftoverTreeModel model;
    model.setLeftovers({
        makeLeftover(QStringLiteral("C:\\A\\one.dat"), MatchConfidence::Low),
        makeLeftover(QStringLiteral("HKCU\\Software\\App"), MatchConfidence::High),
    });
    QCOMPARE(model.checkedCount(), 1);

    model.setAllChecked(true);
    QCOMPARE(model.checkedCount(), 2);
    QCOMPARE(model.checkedLeftovers().size(), 2);

    model.setAllChecked(false);
    QCOMPARE(model.checkedCount(), 0);
}

void LeftoverTreeModelTest::model_passesStandardChecker()
{
    QScopedPointer<LeftoverTreeModel> model(populatedModel(nullptr));
    QAbstractItemModelTester tester(model.data(),
                                    QAbstractItemModelTester::FailureReportingMode::QtTest);
    QCOMPARE(model->rowCount(), 3);
    QCOMPARE(model->columnCount(), int(LeftoverTreeModel::ColumnCount));
}

void LeftoverTreeModelTest::leftoverAt_distinguishesGroupsAndItems()
{
    QScopedPointer<LeftoverTreeModel> model(populatedModel(nullptr));
    const QModelIndex group = model->index(0, LeftoverTreeModel::Path);
    const QModelIndex child = model->index(0, LeftoverTreeModel::Path, group);

    QVERIFY(model->isCategory(group));
    QVERIFY(!model->isCategory(child));
    QVERIFY(!model->leftoverAt(group).has_value());
    const auto leftover = model->leftoverAt(child);
    QVERIFY(leftover.has_value());
    QCOMPARE(leftover->path, QStringLiteral("C:\\Program Files\\App\\app.exe"));
    QCOMPARE(child.parent(), group);
    QCOMPARE(group.parent(), QModelIndex());
    QCOMPARE(child.data(Qt::DisplayRole).toString(), leftover->path);
    QCOMPARE(child.siblingAtColumn(LeftoverTreeModel::Confidence).data(Qt::DisplayRole).toString(),
             QStringLiteral("Высокая"));
    QCOMPARE(child.siblingAtColumn(LeftoverTreeModel::Reason).data(Qt::DisplayRole).toString(),
             QStringLiteral("Причина"));
    QCOMPARE(model->headerData(LeftoverTreeModel::Path, Qt::Horizontal).toString(),
             QStringLiteral("Остаток"));
}

} // namespace electroclean

QTEST_GUILESS_MAIN(electroclean::LeftoverTreeModelTest)

#include "tst_leftovertreemodel.moc"
