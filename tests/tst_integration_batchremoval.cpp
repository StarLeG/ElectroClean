// SPDX-License-Identifier: GPL-3.0-or-later
/** @file tst_integration_batchremoval.cpp
 * @brief Сквозные сценарии очереди на подставных установках.
 */
#include "removalwizarddialog.h"
#include "leftovertreemodel.h"
#include "uninstallrunner.h"
#include <QComboBox>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStackedWidget>
#include <QTemporaryDir>
#include <QtTest>

namespace electroclean {
/** @brief Возвращает один общий файл на каждую установку. */
class BatchScanner final : public ILeftoverScanner
{
public:
    QString path;
    mutable QStringList scanned;
    /** @copydoc ILeftoverScanner::scan */
    QList<Leftover> scan(const InstalledProgram &program) const override
    {
        scanned.append(program.name);
        return {{path, MatchConfidence::High, {}, true, {}}};
    }
};

/** @brief Один процесс из общей папки. */
class BatchProcesses final : public IProcessManager
{
public:
    QString path;
    /** @copydoc IProcessManager::processes */
    QList<ProgramProcess> processes() const override
    {
        return {{42, QStringLiteral("test.exe"), path}};
    }
    /** @copydoc IProcessManager::terminate */
    bool terminate(qint64, QString &) override { return false; }
};

/** @brief Проверяет реальные страницы и переходы без обращения к установленным программам. */
class BatchWizardTest : public QObject
{
    Q_OBJECT
    QTemporaryDir m_directory;
    BatchScanner m_scanner;
    BatchProcesses m_processes;
    InstalledProgram m_first, m_second, m_store;
private slots:
    void init()
    {
        QVERIFY(m_directory.isValid());
        m_scanner.scanned.clear();
        m_scanner.path = m_directory.filePath(QStringLiteral("test.exe"));
        m_processes.path = m_scanner.path;
        QFile file(m_scanner.path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        m_first = {};
        m_first.name = QStringLiteral("Editor");
        m_first.uninstallString =
            QStringLiteral("\"%1\" -functions").arg(QCoreApplication::applicationFilePath());
        m_first.installLocation = m_directory.path();
        m_second = m_first;
        m_second.name = QStringLiteral("Player");
        m_store.group = ProgramGroup::Store;
        m_store.name = QStringLiteral("Store App");
        m_store.source = QStringLiteral("appx");
        m_store.identifier = QStringLiteral("Family");
        m_store.packageFullName = QStringLiteral("Family_1_x64__test");
    }
    void force_mergesAndQuarantinesOnce()
    {
        RemovalWizardDialog dialog(BatchRemoval({m_first, m_second}, BatchMode::Force));
        dialog.m_scanner = &m_scanner;
        dialog.m_processes = &m_processes;
        dialog.m_confirmRemoval = false;
        dialog.m_quarantineRoot = m_directory.filePath(QStringLiteral("quarantine"));
        dialog.startOperation();
        QTRY_COMPARE(dialog.m_pages->currentIndex(), int(RemovalWizardDialog::LeftoverPage));
        QCOMPARE(m_scanner.scanned, (QStringList{m_first.name, m_second.name}));
        QCOMPARE(dialog.m_leftovers.size(), 1);
        QCOMPARE(dialog.m_leftoverModel->checkedCount(), 0);
        QCOMPARE(dialog.m_processList->count(), 1);
        for (const auto &suffix : {QStringLiteral("json"), QStringLiteral("xml")}) {
            QFile output(m_directory.filePath(QStringLiteral("export.") + suffix));
            QString error;
            QVERIFY(dialog.saveLeftoversTo(output.fileName(), error));
            QVERIFY(output.open(QIODevice::ReadOnly));
            const auto data = output.readAll();
            QVERIFY(data.contains("Editor") && data.contains("Player"));
        }
        dialog.m_leftoverModel->setAllChecked(true);
        dialog.beginRemoval();
        dialog.reject();
        QTRY_COMPARE(dialog.m_pages->currentIndex(), int(RemovalWizardDialog::ResultPage));
        QCOMPARE(dialog.m_report.quarantinedCount, 1);
        QVERIFY(!QFileInfo::exists(m_scanner.path));
        QVERIFY(dialog.programListChanged());
        QVERIFY(dialog.m_reportView->toPlainText().contains(m_second.name));
    }
    void normal_continuesAfterFailure()
    {
        m_first.uninstallString = m_directory.filePath(QStringLiteral("missing.exe"));
        m_first.installLocation.clear();
        const auto mode = BatchMode::Uninstall;
        RemovalWizardDialog dialog(BatchRemoval({m_first, m_store, m_second}, mode));
        dialog.m_scanner = &m_scanner;
        dialog.m_processes = nullptr;
        dialog.m_confirmRemoval = false;
        dialog.m_removePackage = [](const InstalledProgram &) { return QStringLiteral("denied"); };
        QSignalSpy started(dialog.m_uninstaller, &UninstallRunner::started);
        dialog.startOperation();
        QTRY_COMPARE(dialog.m_pages->currentIndex(), int(RemovalWizardDialog::LeftoverPage));
        QCOMPARE(started.count(), 2);
        QCOMPARE(m_scanner.scanned, QStringList{m_second.name});
        QCOMPARE(dialog.m_batch->rows.at(0).state, BatchState::Failed);
        QCOMPARE(dialog.m_batch->rows.at(1).detail, QStringLiteral("denied"));
        dialog.reject();
        QVERIFY(dialog.m_reportView->toPlainText().contains(QStringLiteral("denied")));
        QVERIFY(dialog.programListChanged());
    }
    /** @brief После ненулевого кода очередь продолжает работу, но не предлагает очистку ошибочной
     * установки. */
    void normal_nonzeroAndSkippedAppearInSummary()
    {
        m_first.uninstallString = QStringLiteral("\"%1\" noSuchTestFunction")
                                      .arg(QCoreApplication::applicationFilePath());
        m_second.uninstallString.clear();
        RemovalWizardDialog dialog(
            BatchRemoval({m_first, m_second, m_store}, BatchMode::Uninstall));
        dialog.m_confirmRemoval = false;
        dialog.m_scanner = &m_scanner;
        dialog.m_removePackage = [](const InstalledProgram &) { return QString(); };
        dialog.startOperation();
        QTRY_COMPARE(dialog.m_pages->currentIndex(), int(RemovalWizardDialog::ResultPage));
        QCOMPARE(dialog.m_batch->rows.first().state, BatchState::Failed);
        QCOMPARE(dialog.m_batch->rows.last().state, BatchState::Success);
        QVERIFY(m_scanner.scanned.isEmpty());
        const auto text = dialog.m_reportView->toPlainText();
        QVERIFY(text.contains(QStringLiteral("Успешно: 1, ошибок: 1, пропущено: 1, отменено: 0")));
    }

    /** @brief Без созданных страниц отмена закрывает диалог, не запуская очередь. */
    void reject_withoutPages_closesDialog()
    {
        RemovalWizardDialog dialog(BatchRemoval({m_first, m_second}, BatchMode::Uninstall));
        QSignalSpy rejected(&dialog, &QDialog::rejected);
        QSignalSpy started(dialog.m_uninstaller, &UninstallRunner::started);
        dialog.m_pages = nullptr;
        dialog.reject();
        QCOMPARE(rejected.count(), 1);
        QCOMPARE(started.count(), 0);
        QVERIFY(!dialog.programListChanged());
    }

    void cancel_waitsForPackageAndSkipsNext()
    {
        const auto mode = BatchMode::Uninstall;
        RemovalWizardDialog dialog(BatchRemoval({m_store, m_second}, mode));
        dialog.m_confirmRemoval = false;
        dialog.m_removePackage = [](const InstalledProgram &) { return QString(); };
        QSignalSpy started(dialog.m_uninstaller, &UninstallRunner::started);
        dialog.startOperation();
        dialog.cancelOperation();
        QTRY_COMPARE(dialog.m_pages->currentIndex(), int(RemovalWizardDialog::ResultPage));
        QCOMPARE(started.count(), 0);
        QCOMPARE(dialog.m_batch->rows.last().state, BatchState::Cancelled);
        QVERIFY(dialog.programListChanged());
    }
#ifdef Q_OS_WIN
    /** @brief В карантин попадает только подтверждённая запись тестовой ветки. */
    void records_revalidateAndRestore()
    {
        const QString root = QStringLiteral("HKEY_CURRENT_USER\\Software\\ElectroCleanTest\\") +
                             QUuid::createUuid().toString(QUuid::WithoutBraces);
        const auto cleanup = qScopeGuard([root] {
            QSettings parent(QStringLiteral("HKEY_CURRENT_USER\\Software\\ElectroCleanTest"),
                             QSettings::NativeFormat);
            parent.remove(root.section(QLatin1Char('\\'), -1));
        });
        m_first.registryPath = root + QStringLiteral("\\One");
        m_second.registryPath = root + QStringLiteral("\\Two");
        for (const auto &program : {m_first, m_second}) {
            QSettings record(program.registryPath, QSettings::NativeFormat);
            record.setValue(QStringLiteral("DisplayName"), program.name);
            record.sync();
            QCOMPARE(record.status(), QSettings::NoError);
        }
        RemovalWizardDialog dialog(
            BatchRemoval({m_first, m_second}, BatchMode::Records, [root](const QString &path) {
                return path.startsWith(root + QLatin1Char('\\'));
            }));
        dialog.m_confirmRemoval = false;
        dialog.m_quarantineRoot = m_directory.filePath(QStringLiteral("records"));
        dialog.m_matchesRecord = [first = m_first.registryPath](const InstalledProgram &program) {
            return program.registryPath == first;
        };
        dialog.startOperation();
        QTRY_COMPARE(dialog.m_pages->currentIndex(), int(RemovalWizardDialog::LeftoverPage));
        dialog.beginRemoval();
        QTRY_COMPARE(dialog.m_pages->currentIndex(), int(RemovalWizardDialog::ResultPage));
        QCOMPARE(dialog.m_report.quarantinedCount, 1);
        QCOMPARE(dialog.m_report.skippedCount, 1);
        QVERIFY(
            !QSettings(root, QSettings::NativeFormat).contains(QStringLiteral("One/DisplayName")));
        QCOMPARE(QSettings(root, QSettings::NativeFormat)
                     .value(QStringLiteral("Two/DisplayName"))
                     .toString(),
                 m_second.name);
        QCOMPARE(dialog.m_remover->restore(dialog.m_report.quarantineDirectory).restoredCount, 1);
        QCOMPARE(QSettings(root, QSettings::NativeFormat)
                     .value(QStringLiteral("One/DisplayName"))
                     .toString(),
                 m_first.name);
    }
#endif
    void dryRun_preventsExternalActions_data()
    {
        QTest::addColumn<int>("operation");
        QTest::newRow("standard") << int(BatchMode::Uninstall);
        QTest::newRow("force") << int(BatchMode::Force);
        QTest::newRow("records") << int(BatchMode::Records);
    }
    void dryRun_preventsExternalActions()
    {
        QFETCH(int, operation);
        const auto mode = BatchMode(operation);
        m_first.registryPath = QStringLiteral("HKCU\\Software\\ElectroCleanTest\\Sample");
        RemovalWizardDialog dialog(BatchRemoval(
            {m_first, m_store}, mode, [](const QString &path) { return !path.isEmpty(); }));
        dialog.m_scanner = &m_scanner;
        dialog.m_processes = &m_processes;
        dialog.m_confirmRemoval = false;
        std::atomic_int calls{0};
        dialog.m_removePackage = [&calls](const InstalledProgram &) {
            ++calls;
            return QString();
        };
        QSignalSpy started(dialog.m_uninstaller, &UninstallRunner::started);
        dialog.m_mode->setCurrentIndex(dialog.m_mode->findData(int(RemovalMode::DryRun)));
        dialog.startOperation();
        QTRY_COMPARE(dialog.m_pages->currentIndex(), int(RemovalWizardDialog::LeftoverPage));
        QVERIFY(!dialog.m_terminateButton->isEnabled());
        QCOMPARE(m_scanner.scanned.size(), mode == BatchMode::Records ? 0 : 1);
        dialog.beginRemoval();
        QTRY_COMPARE(dialog.m_pages->currentIndex(), int(RemovalWizardDialog::ResultPage));
        QCOMPARE(started.count(), 0);
        QCOMPARE(calls.load(), 0);
        QCOMPARE(dialog.m_report.plannedCount, 1);
        QVERIFY(!dialog.programListChanged());
        QVERIFY(QFileInfo::exists(m_scanner.path));
    }
};
} // namespace electroclean
QTEST_MAIN(electroclean::BatchWizardTest)
#include "tst_integration_batchremoval.moc"
