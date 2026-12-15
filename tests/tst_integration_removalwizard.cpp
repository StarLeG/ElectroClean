// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file tst_integration_removalwizard.cpp
 * @brief Сквозная проверка мастера удаления на подставных источниках.
 */

#include "leftoverremover.h"
#include "leftovertreemodel.h"
#include "removalwizarddialog.h"
#include "uninstallrunner.h"

#include <atomic>
#include <memory>

#include <QCheckBox>
#include <QComboBox>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScopedPointer>
#include <QStackedWidget>
#include <QTemporaryDir>
#include <QThread>
#include <QXmlStreamReader>
#include <QtTest>

namespace electroclean {

/** @brief Возвращает заранее заданные остатки. */
class FakeLeftoverScanner final : public ILeftoverScanner
{
public:
    QList<Leftover> found;         /**< Что вернуть сканеру мастера. */
    mutable int detailedCalls = 0; /**< Сколько раз вызван вариант с отменой. */

    /** @copydoc ILeftoverScanner::scan */
    QList<Leftover> scan(const InstalledProgram &) const override
    {
        ++detailedCalls;
        return found;
    }

    /** @copydoc ILeftoverScanner::scan */
    QList<Leftover> scan(const InstalledProgram &, const std::atomic_bool &cancelled,
                         const LeftoverScanProgress &progress) const override
    {
        ++detailedCalls;
        if (progress)
            progress(QStringLiteral("тестовый источник"), 0, 1);
        if (cancelled)
            return {};
        if (progress)
            progress(QStringLiteral("тестовый источник"), 1, 1);
        return found;
    }
};

/** @brief Медленный сканер, который завершается только по запросу отмены. */
class BlockingLeftoverScanner final : public ILeftoverScanner
{
public:
    /** @copydoc ILeftoverScanner::scan */
    QList<Leftover> scan(const InstalledProgram &) const override { return {}; }

    /** @copydoc ILeftoverScanner::scan */
    QList<Leftover> scan(const InstalledProgram &, const std::atomic_bool &cancelled,
                         const LeftoverScanProgress &progress) const override
    {
        if (progress)
            progress(QStringLiteral("медленный источник"), 0, 1);
        while (!cancelled.load(std::memory_order_relaxed))
            QThread::msleep(5);
        return {};
    }
};

/** @brief Подставной менеджер процессов с известным списком. */
class FakeProcessManager final : public IProcessManager
{
public:
    QList<ProgramProcess> listed; /**< Процессы, которые видит мастер. */
    QList<qint64> terminated;     /**< Идентификаторы, переданные terminate(). */

    /** @copydoc IProcessManager::processes */
    QList<ProgramProcess> processes() const override { return listed; }

    /** @copydoc IProcessManager::terminate */
    bool terminate(qint64 processId, QString &error) override
    {
        error.clear();
        terminated.append(processId);
        listed.removeIf(
            [processId](const ProgramProcess &process) { return process.processId == processId; });
        return true;
    }
};

/** @brief Проверяет шаги мастера на реальном карантине во временном каталоге. */
class RemovalWizardDialogTest : public QObject
{
    Q_OBJECT

private slots:
    /** @brief Подготавливает временный каталог с файлами программы. */
    void init();
    /** @brief Убирает временный каталог и подставные объекты. */
    void cleanup();

    /** @brief Карантин берёт только отмеченные остатки и даёт журнал. */
    void quarantine_respectsChecksAndWritesReport();
    /** @brief Тестовый прогон не трогает файлы и помечает последействия. */
    void dryRun_keepsFilesAndReportsPlan();
    /** @brief Предпросмотр не запускает внешнюю команду и не завершает процессы. */
    void dryRun_blocksExternalChanges()
    {
        m_program.uninstallString =
            QStringLiteral("\"%1\" -functions").arg(QCoreApplication::applicationFilePath());
        QScopedPointer<RemovalWizardDialog> dialog(createDialog(false));
        QSignalSpy started(dialog->m_uninstaller, &UninstallRunner::started);
        dialog->m_mode->setCurrentIndex(dialog->m_mode->findData(int(RemovalMode::DryRun)));
        dialog->startOperation();
        QVERIFY(waitForPage(dialog.data(), "leftoverPage"));
        QCOMPARE(started.count(), 0);
        QVERIFY(!dialog->programListChanged());
        dialog->terminateProcesses({4242});
        QVERIFY(m_processes.terminated.isEmpty());
    }
    /** @brief Экспорт из мастера пишет корректные JSON и XML. */
    void export_writesBothFormats();
    /** @brief Мастер показывает только процессы программы и умеет их завершать. */
    void processes_areFilteredAndTerminated();
    /** @brief Пустой результат поиска сразу показывает итог. */
    void emptyScan_showsResultWithoutRemoval();
    /** @brief Принудительный режим не предлагает штатный деинсталлятор. */
    void forceMode_hidesUninstaller();
    /** @brief Отмена поиска возвращает итог, не запуская удаление. */
    void cancelSearch_stopsWithoutRemoval();
    /** @brief Имя файла очищается от запрещённых символов. */
    void safeFileName_replacesForbiddenCharacters();
    /** @brief Пустое имя после очистки заменяется запасным. */
    void safeFileName_fallsBackForEmptyName();
    /** @brief Путь экспорта строится рядом с документами и содержит суффикс. */
    void defaultExportPath_usesDocumentsAndSuffix();
    /** @brief Закрытие окна во время удаления отменяется. */
    void closeEvent_isIgnoredWhileRemovalRuns();

private:
    /** @brief Создаёт мастер с подставными зависимостями. */
    RemovalWizardDialog *createDialog(bool force = true);
    /** @brief Создаёт остаток с заданным путём и уверенностью. */
    static Leftover makeLeftover(const QString &path, MatchConfidence confidence);
    /** @brief Ждёт появления страницы с указанным именем. */
    static bool waitForPage(RemovalWizardDialog *dialog, const char *objectName);

    std::unique_ptr<QTemporaryDir> m_directory; /**< Песочница теста. */
    FakeLeftoverScanner m_scanner;              /**< Подставной поиск остатков. */
    FakeProcessManager m_processes;             /**< Подставные процессы. */
    std::unique_ptr<LeftoverRemover> m_remover; /**< Реальное удаление файлов. */
    InstalledProgram m_program;                 /**< Удаляемая программа. */
    QString m_highPath;                         /**< Остаток высокой уверенности. */
    QString m_lowPath;                          /**< Остаток низкой уверенности. */
};

void RemovalWizardDialogTest::init()
{
    m_directory = std::make_unique<QTemporaryDir>();
    QVERIFY(m_directory->isValid());

    const QString applicationDirectory = m_directory->filePath(QStringLiteral("Vendor App"));
    QVERIFY(QDir().mkpath(applicationDirectory));
    m_highPath = applicationDirectory + QStringLiteral("/app.dat");
    m_lowPath = applicationDirectory + QStringLiteral("/cache.dat");
    QFile high(m_highPath);
    QVERIFY(high.open(QIODevice::WriteOnly));
    high.write("application data");
    high.close();
    QFile low(m_lowPath);
    QVERIFY(low.open(QIODevice::WriteOnly));
    low.write("cache data");
    low.close();

    m_program = InstalledProgram{};
    m_program.name = QStringLiteral("Vendor App");
    m_program.publisher = QStringLiteral("Vendor");
    m_program.version = QStringLiteral("1.0");
    m_program.installLocation = applicationDirectory;

    m_scanner.found = {makeLeftover(m_highPath, MatchConfidence::High),
                       makeLeftover(m_lowPath, MatchConfidence::Low)};
    m_processes.listed.clear();
    m_processes.terminated.clear();
    m_remover = std::make_unique<LeftoverRemover>();
}

void RemovalWizardDialogTest::cleanup()
{
    m_remover.reset();
    m_directory.reset();
}

Leftover RemovalWizardDialogTest::makeLeftover(const QString &path, MatchConfidence confidence)
{
    Leftover leftover;
    leftover.path = path;
    leftover.confidence = confidence;
    leftover.reason = QStringLiteral("Тестовый остаток.");
    leftover.isRelated = true;
    return leftover;
}

RemovalWizardDialog *RemovalWizardDialogTest::createDialog(bool force)
{
    auto *dialog =
        new RemovalWizardDialog(m_program, &m_scanner, m_remover.get(), &m_processes, force);
    dialog->m_confirmRemoval = false;
    dialog->m_quarantineRoot = m_directory->filePath(QStringLiteral("quarantine"));
    dialog->show();
    return dialog;
}

bool RemovalWizardDialogTest::waitForPage(RemovalWizardDialog *dialog, const char *objectName)
{
    return QTest::qWaitFor(
        [dialog, objectName] {
            return dialog->m_pages->currentWidget()->objectName() == QLatin1String(objectName);
        },
        10000);
}

void RemovalWizardDialogTest::quarantine_respectsChecksAndWritesReport()
{
    QScopedPointer<RemovalWizardDialog> dialog(createDialog());
    dialog->startOperation();
    QVERIFY(waitForPage(dialog.data(), "leftoverPage"));

    QCOMPARE(m_scanner.detailedCalls, 1);
    QCOMPARE(dialog->m_leftoverModel->checkedCount(), 1);
    QCOMPARE(dialog->m_leftoverModel->checkedLeftovers().at(0).path, m_highPath);
    QCOMPARE(dialog->m_processList->count(), 0);

    dialog->beginRemoval();
    QVERIFY(waitForPage(dialog.data(), "resultPage"));

    QVERIFY(!QFileInfo::exists(m_highPath));
    QVERIFY(QFileInfo::exists(m_lowPath));
    QCOMPARE(dialog->m_report.mode, RemovalMode::Quarantine);
    QCOMPARE(dialog->m_report.quarantinedCount, 1);
    QVERIFY(!dialog->m_report.quarantineDirectory.isEmpty());
    QVERIFY(
        QFileInfo::exists(dialog->m_report.quarantineDirectory + QStringLiteral("/manifest.json")));
    const QString report = dialog->m_reportView->toPlainText();
    QVERIFY(report.contains(QStringLiteral("карантин")));
    QVERIFY(report.contains(m_highPath));
    QVERIFY(dialog->programListChanged());
}

void RemovalWizardDialogTest::dryRun_keepsFilesAndReportsPlan()
{
    QScopedPointer<RemovalWizardDialog> dialog(createDialog());
    dialog->startOperation();
    QVERIFY(waitForPage(dialog.data(), "leftoverPage"));

    const int dryRunIndex = dialog->m_mode->findData(int(RemovalMode::DryRun));
    QVERIFY(dryRunIndex >= 0);
    dialog->m_mode->setCurrentIndex(dryRunIndex);
    QCOMPARE(dialog->removalOptions().mode, RemovalMode::DryRun);

    dialog->beginRemoval();
    QVERIFY(waitForPage(dialog.data(), "resultPage"));

    QVERIFY(QFileInfo::exists(m_highPath));
    QVERIFY(QFileInfo::exists(m_lowPath));
    QCOMPARE(dialog->m_report.mode, RemovalMode::DryRun);
    QCOMPARE(dialog->m_report.plannedCount, 1);
    QVERIFY(dialog->m_reportView->toPlainText().contains(QStringLiteral("план")));
    QVERIFY(!dialog->programListChanged());
}

void RemovalWizardDialogTest::export_writesBothFormats()
{
    QScopedPointer<RemovalWizardDialog> dialog(createDialog());
    dialog->startOperation();
    QVERIFY(waitForPage(dialog.data(), "leftoverPage"));

    QString error;
    const QString jsonPath = m_directory->filePath(QStringLiteral("leftovers.json"));
    QVERIFY2(dialog->saveLeftoversTo(jsonPath, error), qPrintable(error));
    QFile jsonFile(jsonPath);
    QVERIFY(jsonFile.open(QIODevice::ReadOnly));
    const QJsonDocument document = QJsonDocument::fromJson(jsonFile.readAll());
    QVERIFY(document.isObject());
    QCOMPARE(document.object().value(QStringLiteral("leftovers")).toArray().size(), 2);

    const QString xmlPath = m_directory->filePath(QStringLiteral("leftovers.xml"));
    QVERIFY2(dialog->saveLeftoversTo(xmlPath, error), qPrintable(error));
    QFile xmlFile(xmlPath);
    QVERIFY(xmlFile.open(QIODevice::ReadOnly));
    QXmlStreamReader reader(xmlFile.readAll());
    int count = 0;
    while (!reader.atEnd()) {
        reader.readNext();
        if (reader.isStartElement() && reader.name() == QStringLiteral("leftover"))
            ++count;
    }
    QVERIFY2(!reader.hasError(), qPrintable(reader.errorString()));
    QCOMPARE(count, 2);
}

void RemovalWizardDialogTest::processes_areFilteredAndTerminated()
{
    ProgramProcess matching;
    matching.processId = 4242;
    matching.name = QStringLiteral("Vendor App.exe");
    matching.executablePath = m_program.installLocation + QStringLiteral("/Vendor App.exe");
    ProgramProcess unrelated;
    unrelated.processId = 4343;
    unrelated.name = QStringLiteral("other.exe");
    unrelated.executablePath = QStringLiteral("C:/Other/other.exe");
    m_processes.listed = {matching, unrelated};

    QScopedPointer<RemovalWizardDialog> dialog(createDialog());
    dialog->startOperation();
    QVERIFY(waitForPage(dialog.data(), "leftoverPage"));

    QCOMPARE(dialog->m_processList->count(), 1);
    QCOMPARE(dialog->m_processList->item(0)->data(Qt::UserRole).toLongLong(), qint64(4242));
    QVERIFY(dialog->m_terminateButton->isEnabled());

    dialog->terminateProcesses({4242});
    QCOMPARE(m_processes.terminated, QList<qint64>{4242});
    QCOMPARE(dialog->m_processList->count(), 0);
    QVERIFY(!dialog->m_terminateButton->isEnabled());
}

void RemovalWizardDialogTest::emptyScan_showsResultWithoutRemoval()
{
    m_scanner.found.clear();
    QScopedPointer<RemovalWizardDialog> dialog(createDialog());
    dialog->startOperation();
    QVERIFY(waitForPage(dialog.data(), "resultPage"));

    QVERIFY(dialog->m_reportView->toPlainText().contains(QStringLiteral("не найдено")));
    QVERIFY(!dialog->programListChanged());
    QVERIFY(!dialog->m_openQuarantine->isVisible());
}

void RemovalWizardDialogTest::forceMode_hidesUninstaller()
{
    m_program.uninstallString = QStringLiteral("uninstall.exe /S");
    QScopedPointer<RemovalWizardDialog> dialog(createDialog(true));
    QVERIFY(dialog->findChild<QCheckBox *>(QStringLiteral("runUninstaller")) == nullptr);
    QVERIFY(dialog->windowTitle().contains(m_program.name));

    QScopedPointer<RemovalWizardDialog> normal(createDialog(false));
    QVERIFY(normal->findChild<QCheckBox *>(QStringLiteral("runUninstaller")) != nullptr);
}

void RemovalWizardDialogTest::cancelSearch_stopsWithoutRemoval()
{
    BlockingLeftoverScanner scanner;
    QScopedPointer<RemovalWizardDialog> dialog(
        new RemovalWizardDialog(m_program, &scanner, m_remover.get(), &m_processes, true));
    dialog->m_confirmRemoval = false;
    dialog->m_quarantineRoot = m_directory->filePath(QStringLiteral("quarantine"));
    dialog->show();

    dialog->startOperation();
    QVERIFY(waitForPage(dialog.data(), "progressPage"));
    dialog->cancelOperation();
    QVERIFY(waitForPage(dialog.data(), "resultPage"));

    QVERIFY(dialog->m_resultTitle->text().contains(QStringLiteral("отмен")));
    QVERIFY(dialog->m_reportView->toPlainText().contains(QStringLiteral("не удалялись")));
    QVERIFY(QFileInfo::exists(m_highPath));
    QVERIFY(QFileInfo::exists(m_lowPath));
    QVERIFY(!dialog->programListChanged());
}

void RemovalWizardDialogTest::safeFileName_replacesForbiddenCharacters()
{
    RemovalWizardDialog dialog(m_program, &m_scanner, m_remover.get(), &m_processes, true);
    QCOMPARE(dialog.safeFileName(QStringLiteral("A/B\\C:D*E?F\"G<H>I|J")),
             QStringLiteral("A_B_C_D_E_F_G_H_I_J"));
    QCOMPARE(dialog.safeFileName(QStringLiteral("  Vendor App  ")), QStringLiteral("Vendor App"));
}

void RemovalWizardDialogTest::safeFileName_fallsBackForEmptyName()
{
    RemovalWizardDialog dialog(m_program, &m_scanner, m_remover.get(), &m_processes, true);
    QCOMPARE(dialog.safeFileName(QStringLiteral("   ")), QStringLiteral("electroclean"));
    QCOMPARE(dialog.safeFileName(QString()), QStringLiteral("electroclean"));
}

void RemovalWizardDialogTest::defaultExportPath_usesDocumentsAndSuffix()
{
    RemovalWizardDialog dialog(m_program, &m_scanner, m_remover.get(), &m_processes, true);
    const QString path = dialog.defaultExportPath(QStringLiteral("xml"));
    QVERIFY(path.endsWith(QStringLiteral("Vendor App-leftovers.xml")));
    QCOMPARE(
        QFileInfo(path).absolutePath(),
        QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).absolutePath());
}

void RemovalWizardDialogTest::closeEvent_isIgnoredWhileRemovalRuns()
{
    QScopedPointer<RemovalWizardDialog> dialog(createDialog());
    dialog->m_removalRunning = true;

    bool prompted = false;
    QTimer::singleShot(0, dialog.data(), [&prompted] {
        auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        if (box != nullptr) {
            prompted = true;
            box->accept();
        }
    });

    QCloseEvent event;
    QApplication::sendEvent(dialog.data(), &event);
    QVERIFY(prompted);
    QVERIFY(!event.isAccepted());
    QVERIFY(dialog->isVisible());

    dialog->m_removalRunning = false;
    QCloseEvent allowed;
    QApplication::sendEvent(dialog.data(), &allowed);
    QVERIFY(allowed.isAccepted());
}

} // namespace electroclean

QTEST_MAIN(electroclean::RemovalWizardDialogTest)

#include "tst_integration_removalwizard.moc"
