// SPDX-License-Identifier: GPL-3.0-or-later
/** @file tst_batchremoval.cpp
 * @brief Проверки очереди и границ пакетной очистки.
 */
#include "batchremoval.h"
#include <QtTest>

namespace electroclean {
/** @brief Проверяет переходы между программами без запуска приложений. */
class BatchRemovalTest : public QObject
{
    Q_OBJECT
    InstalledProgram m_app;
private slots:
    void init()
    {
        m_app = {};
        m_app.name = QStringLiteral("Same");
        m_app.uninstallString = QStringLiteral("test");
    }
    void next_waitsForMatchingResult()
    {
        BatchRemoval queue({m_app, {}, m_app}, BatchMode::Uninstall);
        QCOMPARE(queue.next(), 0);
        QCOMPARE(queue.next(), -1);
        QVERIFY(!queue.finish(2, true, {}));
        QVERIFY(queue.finish(0, false, QStringLiteral("error")));
        QVERIFY(!queue.finish(0, true, {}));
        QCOMPARE(queue.next(), 2);
        QVERIFY(queue.finish(2, true, {}));
        QCOMPARE(queue.next(), -1);
        QCOMPARE(queue.rows.at(0).state, BatchState::Failed);
        QCOMPARE(queue.rows.at(1).state, BatchState::Skipped);
        QCOMPARE(queue.scanRows(), QList<qsizetype>{2});
    }
    void cancel_waitsButNeverAdvances()
    {
        BatchRemoval queue({m_app, m_app}, BatchMode::Uninstall);
        QCOMPARE(queue.next(), 0);
        queue.cancel();
        QVERIFY(queue.finish(0, true, {}));
        QCOMPARE(queue.next(), -1);
        QCOMPARE(queue.rows.last().state, BatchState::Cancelled);
        QVERIFY(queue.scanRows().isEmpty());
    }
    void force_excludesStore()
    {
        InstalledProgram store;
        store.group = ProgramGroup::Store;
        m_app.uninstallString.clear();
        BatchRemoval queue({m_app, store}, BatchMode::Force);
        QCOMPARE(queue.scanRows(), QList<qsizetype>{0});
        QCOMPARE(queue.next(), -1);
        QVERIFY(!BatchRemoval({store}, BatchMode::Force).hasWork());
        QVERIFY(!BatchRemoval({}, BatchMode::Records).hasWork());
    }
};

/** @brief Проверяет объединение и исключение пересекающихся объектов. */
class BatchCandidatesTest : public QObject
{
    Q_OBJECT
private slots:
    void merge_preservesOwnersAndProtectsFailedApps()
    {
        InstalledProgram app;
        app.name = QStringLiteral("One");
        auto other = app;
        other.name = QStringLiteral("Two");
        auto failed = app;
        failed.installLocation = QStringLiteral("C:/Tools/B");
        failed.registryPath = QStringLiteral("HKEY_CURRENT_USER\\Software\\Vendor\\B");
        BatchRemoval queue({app, other, failed}, BatchMode::Force);
        queue.rows.last().state = BatchState::Failed;
        BatchCandidates found;
        Leftover file{QStringLiteral("C:/Data/sample.txt"), MatchConfidence::High, {}, true, {}};
        found.add(0, file);
        file.path = QStringLiteral("c:\\data\\sample.txt");
        found.add(1, file);
        for (const auto &path :
             {QStringLiteral("C:/Tools"), QStringLiteral("C:/Tools/B/file"),
              QStringLiteral("HKCU\\Software\\Vendor\\B"), QStringLiteral("C:/Windows")}) {
            file.path = path;
            found.add(0, file);
        }
        const auto result = found.review(queue);
        QCOMPARE(result.size(), 1);
        QCOMPARE(result.first().confidence, MatchConfidence::Low);
        QVERIFY(result.first().reason.contains(other.name));
        QCOMPARE(found.owners(result.first()), (QList<qsizetype>{0, 1}));
        QCOMPARE(found.excluded.size(), 4);
    }
    void selection_respectsValuesAndUncheckedChildren()
    {
        Leftover parent{
            QStringLiteral("HKCU\\Software\\Vendor\\Product"), MatchConfidence::High, {}, true, {}};
        auto value = parent;
        value.registryValueName = QStringLiteral("A");
        value.path += QStringLiteral("\\A");
        auto second = parent;
        second.registryValueName = QStringLiteral("B");
        second.path += QStringLiteral("\\B");
        const QList<Leftover> all{parent, value, second};
        QVERIFY(BatchCandidates::selection(all, {parent, value}).isEmpty());
        QCOMPARE(BatchCandidates::selection(all, all).size(), 1);
        QCOMPARE(BatchCandidates::selection(all, {value, second}).size(), 2);
    }
};
} // namespace electroclean

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    electroclean::BatchRemovalTest queue;
    electroclean::BatchCandidatesTest candidates;
    int result = QTest::qExec(&queue, argc, argv);
    return result | QTest::qExec(&candidates, argc, argv);
}
#include "tst_batchremoval.moc"
