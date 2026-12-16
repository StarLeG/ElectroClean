// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file removalwizarddialog.cpp
 * @brief Мастер удаления программы.
 */

#include "removalwizarddialog.h"

#include "leftovertreemodel.h"
#include "processmatching.h"
#include "processmanager.h"
#include "quarantinedialog.h"
#include "removalexport.h"
#include "uninstallrunner.h"

#ifdef Q_OS_WIN
#include "leftoverscanner.h"
#include "removalbackends.h"
#endif

#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStackedWidget>
#include <utility>
#include <QStandardPaths>
#include <QTreeView>
#include <QVBoxLayout>
#include <QtConcurrentRun>

namespace electroclean {

namespace {

/**
 * @brief Делает заголовок страницы заметнее.
 * @param[in] text Текст заголовка.
 * @return Настроенная подпись; владение переходит вызывающему.
 */
QLabel *createTitle(const QString &text)
{
    auto *label = new QLabel(text);
    QFont font = label->font();
    font.setBold(true);
    font.setPointSize(14);
    label->setFont(font);
    label->setWordWrap(true);
    return label;
}

/**
 * @brief Создаёт подпись с переносом строк.
 * @param[in] text Текст подписи.
 * @return Настроенная подпись; владение переходит вызывающему.
 */
QLabel *createHint(const QString &text)
{
    auto *label = new QLabel(text);
    label->setWordWrap(true);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    return label;
}

} // namespace

RemovalWizardDialog::RemovalWizardDialog(const InstalledProgram &program, bool force,
                                         QWidget *parent)
    : QDialog(parent), m_program(program), m_force(force)
{
    initializePlatform();
}

void RemovalWizardDialog::initializePlatform()
{
#ifdef Q_OS_WIN
    m_ownedScanner = std::make_unique<WindowsLeftoverScanner>();
    m_ownedRemover = std::make_unique<LeftoverRemover>(std::make_unique<WindowsDeferredDeleter>(),
                                                       std::make_unique<WindowsRegistryBackup>());
#else
    // Поиск остатков для Linux появится вместе с платформенным бэкендом.
    m_ownedRemover = std::make_unique<LeftoverRemover>();
#endif
    m_ownedProcesses = createProcessManager();
    m_scanner = m_ownedScanner.get();
    m_remover = m_ownedRemover.get();
    m_processes = m_ownedProcesses.get();
    initialize();
}

RemovalWizardDialog::RemovalWizardDialog(const InstalledProgram &program, ILeftoverScanner *scanner,
                                         LeftoverRemover *remover, IProcessManager *processManager,
                                         bool force, QWidget *parent)
    : QDialog(parent), m_program(program), m_force(force), m_scanner(scanner), m_remover(remover),
      m_processes(processManager)
{
    initialize();
}

RemovalWizardDialog::~RemovalWizardDialog()
{
    m_cancelled = true;
    if (m_packageWatcher && m_packageWatcher->isRunning())
        m_packageWatcher->waitForFinished();
    if (m_scanActive && m_scanWatcher != nullptr) {
        m_scanWatcher->cancel();
        m_scanWatcher->waitForFinished();
    }
    if (m_removalWatcher != nullptr && m_removalWatcher->isRunning())
        m_removalWatcher->waitForFinished();
    if (m_uninstaller != nullptr)
        m_uninstaller->cancel();
}

void RemovalWizardDialog::initialize()
{
    setObjectName(QStringLiteral("removalWizard"));
    setWindowTitle(tr("Удаление: %1").arg(m_program.name));
    setModal(true);
    resize(980, 700);

    m_uninstaller = new UninstallRunner(this);
    connect(m_uninstaller, &UninstallRunner::finished, this,
            &RemovalWizardDialog::onUninstallerFinished);

    m_scanWatcher = new QFutureWatcher<QList<Leftover>>(this);
    connect(m_scanWatcher, &QFutureWatcher<QList<Leftover>>::finished, this,
            &RemovalWizardDialog::onScanFinished);

    m_removalWatcher = new QFutureWatcher<RemovalReport>(this);
    connect(m_removalWatcher, &QFutureWatcher<RemovalReport>::finished, this,
            &RemovalWizardDialog::onRemovalFinished);

    buildUi();
}

void RemovalWizardDialog::buildUi()
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(12);

    m_pages = new QStackedWidget(this);
    m_pages->setObjectName(QStringLiteral("pages"));
    m_pages->addWidget(createOptionsPage());
    m_pages->addWidget(createProgressPage());
    m_pages->addWidget(createLeftoverPage());
    m_pages->addWidget(createResultPage());
    layout->addWidget(m_pages);
}

QWidget *RemovalWizardDialog::createOptionsPage()
{
    auto *page = new QWidget(this);
    page->setObjectName(QStringLiteral("optionsPage"));
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);

    layout->addWidget(
        createTitle(m_batch ? m_program.name : tr("Удаление программы «%1»").arg(m_program.name)));

    QStringList details;
    if (!m_program.publisher.isEmpty())
        details.append(tr("Издатель: %1").arg(m_program.publisher));
    if (!m_program.version.isEmpty())
        details.append(tr("Версия: %1").arg(m_program.version));
    if (!m_program.installLocation.isEmpty())
        details.append(tr("Каталог установки: %1").arg(m_program.installLocation));
    if (!details.isEmpty())
        layout->addWidget(createHint(details.join(QLatin1Char('\n'))));

    if (m_batch) {
        auto *list = new QListWidget(page);
        list->setObjectName(QStringLiteral("batchPrograms"));
        list->addItems(batchSummary(false));
        list->setSelectionMode(QAbstractItemView::NoSelection);
        layout->addWidget(list, 1);
        if (recordsOnly())
            layout->addWidget(
                createHint(tr("Программы останутся на диске. После удаления записей штатное "
                              "удаление через список может стать недоступным.")));
        else if (!m_force)
            layout->addWidget(
                createHint(tr("Карантин относится только к остаткам. Действия деинсталляторов и "
                              "удаление пакетов Store он не отменяет. В тестовом прогоне показано "
                              "текущее состояние до удаления.")));
    } else if (m_force) {
        layout->addWidget(createHint(
            tr("Принудительное удаление: штатный деинсталлятор не запускается, выполняется "
               "только поиск и удаление остатков.")));
    } else if (m_program.uninstallString.trimmed().isEmpty()) {
        layout->addWidget(createHint(
            tr("У программы нет команды удаления. Будет выполнен только поиск остатков.")));
    } else {
        m_runUninstaller = new QCheckBox(tr("Сначала запустить штатный деинсталлятор"), page);
        m_runUninstaller->setObjectName(QStringLiteral("runUninstaller"));
        m_runUninstaller->setChecked(true);
        layout->addWidget(m_runUninstaller);
        layout->addWidget(createHint(tr("Команда: %1").arg(m_program.uninstallString)));
    }

    layout->addSpacing(8);
    layout->addWidget(new QLabel(tr("Режим удаления остатков:"), page));
    m_mode = new QComboBox(page);
    m_mode->setObjectName(QStringLiteral("modeSelector"));
    m_mode->addItem(tr("Карантин с возможностью восстановления"), int(RemovalMode::Quarantine));
    m_mode->addItem(tr("Удалить сразу (без возможности отмены)"), int(RemovalMode::Delete));
    m_mode->addItem(tr("Тестовый прогон: показать план"), int(RemovalMode::DryRun));
    connect(m_mode, qOverload<int>(&QComboBox::currentIndexChanged), this,
            &RemovalWizardDialog::updateRemovalButton);
    layout->addWidget(m_mode);

    layout->addWidget(
        createHint(tr("Низкая уверенность по умолчанию не отмечается: такие записи нужно включать "
                      "вручную.")));
    layout->addStretch();

    auto *buttons = new QHBoxLayout;
    buttons->addStretch();
    auto *cancel = new QPushButton(tr("Отмена"), page);
    cancel->setObjectName(QStringLiteral("cancelOptions"));
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    m_startButton = new QPushButton(tr("Продолжить"), page);
    m_startButton->setObjectName(QStringLiteral("startRemoval"));
    m_startButton->setEnabled(!m_batch || m_batch->hasWork());
    m_startButton->setDefault(true);
    connect(m_startButton, &QPushButton::clicked, this, &RemovalWizardDialog::startOperation);
    buttons->addWidget(cancel);
    buttons->addWidget(m_startButton);
    layout->addLayout(buttons);
    return page;
}

QWidget *RemovalWizardDialog::createProgressPage()
{
    auto *page = new QWidget(this);
    page->setObjectName(QStringLiteral("progressPage"));
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);
    layout->addStretch();

    m_progressTitle = createTitle(QString());
    m_progressTitle->setObjectName(QStringLiteral("progressTitle"));
    m_progressBar = new QProgressBar(page);
    m_progressBar->setRange(0, 0);
    m_progressBar->setTextVisible(true);
    m_progressDetail = createHint(QString());
    m_progressDetail->setObjectName(QStringLiteral("progressDetail"));
    m_progressDetail->setAlignment(Qt::AlignCenter);

    layout->addWidget(m_progressTitle);
    layout->addWidget(m_progressBar);
    layout->addWidget(m_progressDetail);
    layout->addStretch();

    auto *buttons = new QHBoxLayout;
    buttons->addStretch();
    m_cancelButton = new QPushButton(tr("Отмена"), page);
    m_cancelButton->setObjectName(QStringLiteral("cancelOperation"));
    connect(m_cancelButton, &QPushButton::clicked, this, &RemovalWizardDialog::cancelOperation);
    buttons->addWidget(m_cancelButton);
    layout->addLayout(buttons);
    return page;
}

QWidget *RemovalWizardDialog::createLeftoverPage()
{
    auto *page = new QWidget(this);
    page->setObjectName(QStringLiteral("leftoverPage"));
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);

    m_leftoverSummary = createHint(QString());
    m_leftoverSummary->setObjectName(QStringLiteral("leftoverSummary"));
    layout->addWidget(m_leftoverSummary);

    m_leftoverModel = new LeftoverTreeModel(this);
    m_leftoverTree = new QTreeView(page);
    m_leftoverTree->setObjectName(QStringLiteral("leftoverTree"));
    m_leftoverTree->setModel(m_leftoverModel);
    m_leftoverTree->setUniformRowHeights(true);
    m_leftoverTree->setAlternatingRowColors(true);
    m_leftoverTree->setRootIsDecorated(true);
    m_leftoverTree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_leftoverTree->header()->setSectionResizeMode(LeftoverTreeModel::Path, QHeaderView::Stretch);
    m_leftoverTree->header()->setSectionResizeMode(LeftoverTreeModel::Confidence,
                                                   QHeaderView::ResizeToContents);
    m_leftoverTree->header()->setSectionResizeMode(LeftoverTreeModel::Reason,
                                                   QHeaderView::ResizeToContents);
    connect(m_leftoverModel, &LeftoverTreeModel::checkedCountChanged, this,
            &RemovalWizardDialog::updateCheckedSummary);
    layout->addWidget(m_leftoverTree, 1);

    auto *selectionRow = new QHBoxLayout;
    auto *markAll = new QPushButton(tr("Отметить всё"), page);
    markAll->setObjectName(QStringLiteral("markAll"));
    connect(markAll, &QPushButton::clicked, this, [this] { m_leftoverModel->setAllChecked(true); });
    auto *clearAll = new QPushButton(tr("Снять всё"), page);
    clearAll->setObjectName(QStringLiteral("clearAll"));
    connect(clearAll, &QPushButton::clicked, this,
            [this] { m_leftoverModel->setAllChecked(false); });
    m_exportXml = new QPushButton(tr("Экспорт в XML…"), page);
    m_exportXml->setObjectName(QStringLiteral("exportXml"));
    connect(m_exportXml, &QPushButton::clicked, this, &RemovalWizardDialog::exportLeftoversXml);
    m_exportJson = new QPushButton(tr("Экспорт в JSON…"), page);
    m_exportJson->setObjectName(QStringLiteral("exportJson"));
    connect(m_exportJson, &QPushButton::clicked, this, &RemovalWizardDialog::exportLeftoversJson);
    selectionRow->addWidget(markAll);
    selectionRow->addWidget(clearAll);
    selectionRow->addStretch();
    selectionRow->addWidget(m_exportXml);
    selectionRow->addWidget(m_exportJson);
    layout->addLayout(selectionRow);

    auto *processBox = new QGroupBox(tr("Процессы программы"), page);
    processBox->setObjectName(QStringLiteral("processBox"));
    auto *processLayout = new QVBoxLayout(processBox);
    m_processHint = createHint(QString());
    m_processHint->setObjectName(QStringLiteral("processHint"));
    m_processList = new QListWidget(processBox);
    m_processList->setObjectName(QStringLiteral("processesList"));
    m_processList->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_processList->setMaximumHeight(120);
    auto *processRow = new QHBoxLayout;
    auto *refresh = new QPushButton(tr("Обновить"), processBox);
    refresh->setObjectName(QStringLiteral("refreshProcesses"));
    connect(refresh, &QPushButton::clicked, this, &RemovalWizardDialog::refreshProcesses);
    m_terminateButton = new QPushButton(tr("Завершить выбранные"), processBox);
    m_terminateButton->setObjectName(QStringLiteral("terminateProcesses"));
    m_terminateButton->setEnabled(false);
    connect(m_terminateButton, &QPushButton::clicked, this,
            &RemovalWizardDialog::terminateSelectedProcesses);
    processRow->addWidget(refresh);
    processRow->addWidget(m_terminateButton);
    processRow->addStretch();
    processLayout->addWidget(m_processHint);
    processLayout->addWidget(m_processList);
    processLayout->addLayout(processRow);
    processBox->setVisible(!recordsOnly());
    layout->addWidget(processBox);

    auto *buttons = new QHBoxLayout;
    auto *cancel = new QPushButton(tr("Отмена"), page);
    cancel->setObjectName(QStringLiteral("cancelLeftovers"));
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    m_removeButton = new QPushButton(tr("Удалить отмеченные…"), page);
    m_removeButton->setObjectName(QStringLiteral("removeChecked"));
    m_removeButton->setDefault(true);
    m_removeButton->setEnabled(false);
    connect(m_removeButton, &QPushButton::clicked, this, &RemovalWizardDialog::beginRemoval);
    buttons->addWidget(cancel);
    buttons->addStretch();
    buttons->addWidget(m_removeButton);
    layout->addLayout(buttons);
    return page;
}

QWidget *RemovalWizardDialog::createResultPage()
{
    auto *page = new QWidget(this);
    page->setObjectName(QStringLiteral("resultPage"));
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);

    m_resultTitle = createTitle(QString());
    m_resultTitle->setObjectName(QStringLiteral("resultTitle"));
    layout->addWidget(m_resultTitle);

    m_reportView = new QPlainTextEdit(page);
    m_reportView->setObjectName(QStringLiteral("reportView"));
    m_reportView->setReadOnly(true);
    m_reportView->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_reportView->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    layout->addWidget(m_reportView, 1);

    auto *buttons = new QHBoxLayout;
    m_openQuarantine = new QPushButton(tr("Открыть карантин…"), page);
    m_openQuarantine->setObjectName(QStringLiteral("quarantineFolder"));
    m_openQuarantine->hide();
    connect(m_openQuarantine, &QPushButton::clicked, this,
            &RemovalWizardDialog::openQuarantineFolder);
    m_saveReportButton = new QPushButton(tr("Сохранить журнал…"), page);
    m_saveReportButton->setObjectName(QStringLiteral("saveReport"));
    connect(m_saveReportButton, &QPushButton::clicked, this, &RemovalWizardDialog::saveReport);
    auto *done = new QPushButton(tr("Готово"), page);
    done->setObjectName(QStringLiteral("done"));
    done->setDefault(true);
    connect(done, &QPushButton::clicked, this, &QDialog::accept);
    buttons->addWidget(m_openQuarantine);
    buttons->addWidget(m_saveReportButton);
    buttons->addStretch();
    buttons->addWidget(done);
    layout->addLayout(buttons);
    return page;
}

void RemovalWizardDialog::startOperation()
{
    if (!m_startButton->isEnabled() || m_pages->currentIndex() != OptionsPage)
        return;
    if (m_batch && m_batch->operation == BatchMode::Uninstall && m_confirmRemoval &&
        removalOptions().mode != RemovalMode::DryRun &&
        QMessageBox::question(this, tr("Пакетное удаление"),
                              tr("Начать последовательное удаление? Карантин не восстановит "
                                 "удалённые программы и пакеты Store."),
                              QMessageBox::Yes | QMessageBox::No,
                              QMessageBox::No) != QMessageBox::Yes)
        return;
    m_startButton->setEnabled(false);
    m_cancelled = false;
    if (m_batch) {
        advanceBatch();
        return;
    }

    if (removalOptions().mode != RemovalMode::DryRun && m_runUninstaller != nullptr &&
        m_runUninstaller->isChecked()) {
        showPage(ProgressPage);
        m_progressTitle->setText(tr("Запуск штатного деинсталлятора…"));
        m_progressBar->setRange(0, 0);
        m_progressDetail->setText(tr("Дождитесь завершения работы деинсталлятора. "
                                     "После него будет выполнен поиск остатков."));
        m_cancelButton->setEnabled(true);
        QString error;
        if (!m_uninstaller->start(m_program.uninstallString, error)) {
            QMessageBox::warning(this, tr("Мастер удаления"),
                                 tr("Не удалось запустить деинсталлятор: %1").arg(error));
            beginScan();
        }
        return;
    }
    beginScan();
}

void RemovalWizardDialog::cancelOperation()
{
    if (m_removalRunning)
        return;
    if (m_batch && !m_scanActive) {
        m_cancelled = true;
        m_batch->cancel();
        m_cancelButton->setEnabled(false);
        m_progressDetail->setText(tr("Ожидание завершения текущей программы…"));
        return;
    }
    if (m_uninstaller != nullptr && m_uninstaller->isRunning()) {
        m_cancelled = true;
        m_uninstallerMessage = tr("Запуск деинсталлятора отменён пользователем.");
        m_uninstaller->cancel();
        m_cancelButton->setEnabled(false);
        m_progressDetail->setText(tr("Останавливаем штатный деинсталлятор…"));
        return;
    }
    if (m_scanActive) {
        m_cancelled = true;
        m_cancelButton->setEnabled(false);
        m_progressDetail->setText(tr("Останавливаем поиск остатков…"));
        return;
    }
    reject();
}

void RemovalWizardDialog::onUninstallerFinished(bool success, int, const QString &message)
{
    if (m_batch) {
        finishBatchRow(m_activeRow, success, message);
        return;
    }
    m_programListChanged = true;
    if (m_cancelled) {
        showResult(tr("Операция отменена"), m_uninstallerMessage);
        return;
    }
    m_uninstallerMessage = message;
    if (!success) {
        const auto answer = QMessageBox::question(
            this, tr("Штатный деинсталлятор"), tr("%1\n\nПродолжить поиск остатков?").arg(message),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
        if (answer != QMessageBox::Yes) {
            showResult(tr("Удаление не выполнено"), message);
            return;
        }
    }
    beginScan();
}

void RemovalWizardDialog::beginScan()
{
    if (m_scanner == nullptr && !recordsOnly()) {
        showResult(tr("Поиск остатков недоступен"),
                   tr("Для этой платформы поиск остатков ещё не реализован. Штатный "
                      "деинсталлятор можно запустить, но глубокую очистку выполнить нельзя."));
        return;
    }

    m_cancelled = false;
    m_leftovers.clear();
    m_reportAvailable = false;
    showPage(ProgressPage);
    m_progressTitle->setText(tr("Поиск остатков…"));
    m_progressBar->setRange(0, 0);
    m_progressDetail->setText(tr("Сканируются файловая система и реестр."));
    m_cancelButton->setEnabled(true);

    ILeftoverScanner *scanner = m_scanner;
    const InstalledProgram program = m_program;
    m_scanActive = true;
    if (m_batch) {
        if (recordsOnly()) {
            m_progressTitle->setText(tr("Проверка записей списка…"));
            m_progressDetail->clear();
        }
        const auto indices = m_batch->scanRows(removalOptions().mode == RemovalMode::DryRun);
        m_scanWatcher->setFuture(QtConcurrent::run([this, indices] { return scanBatch(indices); }));
        return;
    }
    m_scanWatcher->setFuture(QtConcurrent::run([this, scanner, program] {
        return scanner->scan(
            program, m_cancelled, [this](const QString &source, int completed, int total) {
                QMetaObject::invokeMethod(
                    this,
                    [this, source, completed, total] {
                        if (m_pages->currentIndex() != int(ProgressPage))
                            return;
                        if (total > 0) {
                            m_progressBar->setRange(0, total);
                            m_progressBar->setValue(completed);
                        } else {
                            m_progressBar->setRange(0, 0);
                        }
                        m_progressDetail->setText(tr("Поиск: %1\nПройдено источников: %2 из %3")
                                                      .arg(source)
                                                      .arg(completed)
                                                      .arg(total));
                    },
                    Qt::QueuedConnection);
            });
    }));
}

void RemovalWizardDialog::onScanFinished()
{
    m_scanActive = false;
    if (m_cancelled) {
        showResult(tr("Поиск отменён"), tr("Найденные остатки не удалялись."));
        return;
    }

    m_leftovers = m_scanWatcher->result();
    m_leftovers.removeIf([](const Leftover &leftover) {
        return !leftover.isRelated || leftover.path.trimmed().isEmpty();
    });
    m_leftoverModel->setLeftovers(m_leftovers);

    if (m_leftovers.isEmpty()) {
        showResult(tr("Остатки не найдены"),
                   tr("Следов программы в файловой системе и реестре не найдено."));
        return;
    }
    refreshProcesses();
    showLeftovers();
}

void RemovalWizardDialog::showLeftovers()
{
    m_leftoverTree->expandAll();
    updateCheckedSummary();
    updateRemovalButton();
    showPage(LeftoverPage);
}

void RemovalWizardDialog::refreshProcesses()
{
    m_processList->clear();
    if (m_processes == nullptr) {
        m_processHint->setText(tr("Управление процессами недоступно на этой платформе."));
        m_terminateButton->setEnabled(false);
        return;
    }

    if (recordsOnly())
        return;
    const auto running = m_processes->processes();
    QList<ProgramProcess> processes;
    if (!m_batch) {
        processes = programProcesses(running, m_program);
    } else {
        QSet<qint64> seen;
        const auto eligible = m_batch->scanRows(removalOptions().mode == RemovalMode::DryRun);
        for (qsizetype i = 0; i < m_batch->rows.size(); ++i) {
            if (!eligible.contains(i)) {
                const auto excluded = programProcesses(running, m_batch->rows.at(i).program);
                for (const auto &process : excluded)
                    seen.insert(process.processId);
            }
        }
        for (const auto index : eligible) {
            const auto matches = programProcesses(running, m_batch->rows.at(index).program);
            for (const auto &process : matches) {
                if (!seen.contains(process.processId)) {
                    seen.insert(process.processId);
                    processes.append(process);
                }
            }
        }
    }
    for (const ProgramProcess &process : std::as_const(processes)) {
        const QString label = process.name.isEmpty()
                                  ? tr("PID %1").arg(process.processId)
                                  : tr("%1 (PID %2)").arg(process.name).arg(process.processId);
        auto *item = new QListWidgetItem(label, m_processList);
        item->setData(Qt::UserRole, process.processId);
        item->setToolTip(process.executablePath);
    }
    updateProcessHint();
}

void RemovalWizardDialog::updateProcessHint()
{
    const int count = m_processList->count();
    m_terminateButton->setEnabled(count > 0 && removalOptions().mode != RemovalMode::DryRun);
    m_processHint->setText(
        count > 0
            ? tr("Запущены процессы программы: %1. Их можно завершить перед удалением.").arg(count)
            : tr("Процессы программы не запущены."));
}

QList<qint64> RemovalWizardDialog::selectedProcessIds() const
{
    QList<qint64> ids;
    const auto items = m_processList->selectedItems();
    for (const QListWidgetItem *item : items)
        ids.append(item->data(Qt::UserRole).toLongLong());
    return ids;
}

QList<qint64> RemovalWizardDialog::allProcessIds() const
{
    QList<qint64> ids;
    for (int row = 0; row < m_processList->count(); ++row)
        ids.append(m_processList->item(row)->data(Qt::UserRole).toLongLong());
    return ids;
}

void RemovalWizardDialog::terminateSelectedProcesses()
{
    QList<qint64> ids = selectedProcessIds();
    const bool all = ids.isEmpty();
    if (all)
        ids = allProcessIds();
    if (ids.isEmpty()) {
        QMessageBox::information(this, tr("Процессы"), tr("В списке нет процессов программы."));
        return;
    }

    const QString question = all ? tr("Завершить все процессы программы (%1)?").arg(ids.size())
                                 : tr("Завершить выбранные процессы (%1)?").arg(ids.size());
    if (QMessageBox::question(this, tr("Завершение процессов"),
                              question + tr("\n\nНесохранённые данные программы могут быть "
                                            "потеряны."),
                              QMessageBox::Yes | QMessageBox::No,
                              QMessageBox::No) != QMessageBox::Yes) {
        return;
    }
    terminateProcesses(ids);
}

void RemovalWizardDialog::terminateProcesses(const QList<qint64> &processIds)
{
    if (removalOptions().mode == RemovalMode::DryRun)
        return;
    QStringList failures;
    for (qint64 processId : processIds) {
        QString error;
        if (m_processes == nullptr || !m_processes->terminate(processId, error)) {
            failures.append(tr("PID %1: %2")
                                .arg(processId)
                                .arg(error.isEmpty() ? tr("не удалось завершить") : error));
        }
    }
    refreshProcesses();
    if (!failures.isEmpty()) {
        QMessageBox::warning(this, tr("Завершение процессов"),
                             tr("Не удалось завершить:\n%1").arg(failures.join(QLatin1Char('\n'))));
    }
}

void RemovalWizardDialog::beginRemoval()
{
    if (m_removalRunning || m_remover == nullptr || m_pages->currentIndex() != LeftoverPage)
        return;

    QList<Leftover> selected = m_leftoverModel->checkedLeftovers();
    if (m_batch && !selected.isEmpty()) {
        selected = BatchCandidates::selection(m_leftovers, selected);
        if (selected.isEmpty()) {
            QMessageBox::warning(
                this, tr("Конфликт выбора"),
                tr("В отмеченном каталоге или ключе есть неотмеченный объект. Снимите отметку с "
                   "родителя или отметьте все вложенные объекты."));
            return;
        }
    }
    if (selected.isEmpty()) {
        QMessageBox::information(this, tr("Удаление остатков"),
                                 tr("Не выбрано ни одного остатка."));
        return;
    }

    const RemovalOptions options = removalOptions();
    if (m_confirmRemoval) {
        QString text = tr("Будет обработано остатков: %1.\nРежим: %2.")
                           .arg(selected.size())
                           .arg(removalModeText(options.mode));
        if (m_processList->count() > 0) {
            text += tr("\n\nПроцессы программы всё ещё запущены (%1). Удаление занятых "
                       "файлов может быть отложено до перезагрузки.")
                        .arg(m_processList->count());
        }
        if (recordsOnly() && options.mode != RemovalMode::DryRun)
            text += tr("\n\nУдалить только записи из списка? Программы останутся на диске, но их "
                       "штатное удаление через список может стать недоступным.");
        if (options.mode == RemovalMode::Delete)
            text += tr("\n\nНемедленное удаление нельзя отменить.");
        else if (options.mode == RemovalMode::DryRun)
            text += tr("\n\nТестовый прогон ничего не изменит.");
        if (QMessageBox::question(this, tr("Удаление остатков"), text,
                                  QMessageBox::Yes | QMessageBox::No,
                                  QMessageBox::No) != QMessageBox::Yes) {
            return;
        }
    }

    m_removalRunning = true;
    showPage(ProgressPage);
    m_progressTitle->setText(tr("Удаление остатков…"));
    m_progressBar->setRange(0, 0);
    m_progressDetail->setText(
        tr("Обрабатывается записей: %1. Не закрывайте мастер.").arg(selected.size()));
    m_cancelButton->setEnabled(false);

    m_removalWatcher->setFuture(
        QtConcurrent::run([this, selected, options] { return applySelection(selected, options); }));
}

void RemovalWizardDialog::onRemovalFinished()
{
    m_removalRunning = false;
    m_report = m_removalWatcher->result();
    m_reportAvailable = true;
    if (m_report.deletedCount || m_report.quarantinedCount || m_report.deferredCount)
        m_programListChanged = true;

    QString title;
    switch (m_report.mode) {
    case RemovalMode::Quarantine:
        title = tr("Остатки перемещены в карантин");
        break;
    case RemovalMode::Delete:
        title = tr("Удаление завершено");
        break;
    case RemovalMode::DryRun:
        title = tr("Тестовый прогон завершён");
        break;
    }
    showResult(title, removalReportText(m_program.name, m_report));
}

void RemovalWizardDialog::showResult(const QString &title, const QString &text)
{
    m_resultTitle->setText(m_batch && !m_cancelled && removalOptions().mode != RemovalMode::DryRun
                               ? tr("Итоги очереди")
                               : title);
    QStringList lines;
    if (m_batch)
        lines = batchSummary(true);
    if (!text.isEmpty())
        lines.append(text);
    m_reportView->setPlainText(lines.join(QLatin1Char('\n')));
    m_saveReportButton->setEnabled(!lines.isEmpty());
    m_openQuarantine->setVisible(m_reportAvailable && !m_report.quarantineDirectory.isEmpty());
    showPage(ResultPage);
}

void RemovalWizardDialog::updateCheckedSummary()
{
    if (m_leftoverModel == nullptr || m_leftoverSummary == nullptr)
        return;
    const int checked = m_leftoverModel->checkedCount();
    m_leftoverSummary->setText(
        tr("Найдено остатков: %1. Отмечено к удалению: %2.").arg(m_leftovers.size()).arg(checked));
    if (m_removeButton != nullptr)
        m_removeButton->setEnabled(checked > 0 && !m_removalRunning);
}

void RemovalWizardDialog::updateRemovalButton()
{
    if (m_removeButton == nullptr)
        return;
    const bool preview = removalOptions().mode == RemovalMode::DryRun;
    if (m_runUninstaller)
        m_runUninstaller->setEnabled(!preview);
    if (m_terminateButton)
        m_terminateButton->setEnabled(!preview && !recordsOnly() && m_processList->count() > 0);
    m_removeButton->setText(preview ? tr("Показать план…") : tr("Удалить отмеченные…"));
}

RemovalOptions RemovalWizardDialog::removalOptions() const
{
    RemovalOptions options;
    options.mode =
        m_mode != nullptr ? RemovalMode(m_mode->currentData().toInt()) : RemovalMode::Quarantine;
    options.quarantineRoot = m_quarantineRoot;
    options.allowDeferredDeletion = true;
    return options;
}

void RemovalWizardDialog::exportLeftoversXml()
{
    const QString filePath = QFileDialog::getSaveFileName(this, tr("Экспорт остатков в XML"),
                                                          defaultExportPath(QStringLiteral("xml")),
                                                          tr("XML (*.xml);;Все файлы (*)"));
    if (filePath.isEmpty())
        return;
    QString error;
    if (!saveLeftoversTo(filePath, error)) {
        QMessageBox::warning(this, tr("Экспорт остатков"),
                             tr("Не удалось сохранить файл: %1").arg(error));
        return;
    }
    QMessageBox::information(this, tr("Экспорт остатков"), tr("Список остатков сохранён."));
}

void RemovalWizardDialog::exportLeftoversJson()
{
    const QString filePath = QFileDialog::getSaveFileName(this, tr("Экспорт остатков в JSON"),
                                                          defaultExportPath(QStringLiteral("json")),
                                                          tr("JSON (*.json);;Все файлы (*)"));
    if (filePath.isEmpty())
        return;
    QString error;
    if (!saveLeftoversTo(filePath, error)) {
        QMessageBox::warning(this, tr("Экспорт остатков"),
                             tr("Не удалось сохранить файл: %1").arg(error));
        return;
    }
    QMessageBox::information(this, tr("Экспорт остатков"), tr("Список остатков сохранён."));
}

bool RemovalWizardDialog::saveLeftoversTo(const QString &filePath, QString &error)
{
    return saveLeftovers(filePath, m_program, m_leftovers, error);
}

QString RemovalWizardDialog::defaultExportPath(const QString &suffix) const
{
    const QString directory = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    return QDir(directory).filePath(safeFileName(m_program.name) + QStringLiteral("-leftovers.") +
                                    suffix);
}

QString RemovalWizardDialog::safeFileName(const QString &text) const
{
    QString name = text.trimmed();
    static const QRegularExpression forbidden(QStringLiteral("[\\\\/:*?\"<>|]"));
    name.replace(forbidden, QStringLiteral("_"));
    if (name.isEmpty())
        name = QStringLiteral("electroclean");
    return name;
}

void RemovalWizardDialog::saveReport()
{
    const QString directory = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    const QString defaultPath =
        QDir(directory).filePath(safeFileName(m_program.name) + QStringLiteral("-removal-log.txt"));
    const QString filePath = QFileDialog::getSaveFileName(
        this, tr("Сохранить журнал"), defaultPath, tr("Текстовый файл (*.txt);;Все файлы (*)"));
    if (filePath.isEmpty())
        return;

    const QByteArray content = m_reportView->toPlainText().toUtf8();
    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly) || file.write(content) != content.size() ||
        !file.commit()) {
        QMessageBox::warning(this, tr("Журнал"),
                             tr("Не удалось сохранить журнал: %1").arg(file.errorString()));
        return;
    }
    QMessageBox::information(this, tr("Журнал"), tr("Журнал сохранён."));
}

void RemovalWizardDialog::openQuarantineFolder()
{
    if (m_report.quarantineDirectory.isEmpty())
        return;
    QuarantineDialog dialog(this);
    dialog.exec();
}

void RemovalWizardDialog::showPage(Page page)
{
    m_pages->setCurrentIndex(int(page));
    if (page == LeftoverPage)
        updateRemovalButton();
}

void RemovalWizardDialog::closeEvent(QCloseEvent *event)
{
    if (m_removalRunning) {
        event->ignore();
        QMessageBox::information(this, tr("Удаление остатков"),
                                 tr("Дождитесь завершения удаления остатков."));
        return;
    }
    if (m_uninstaller != nullptr && m_uninstaller->isRunning()) {
        event->ignore();
        QMessageBox::information(this, tr("Штатный деинсталлятор"),
                                 tr("Дождитесь завершения работы штатного деинсталлятора."));
        return;
    }
    // Флаг m_cancelled сканеру уже передан по ссылке и должен оставаться
    // сброшенным: иначе его трогает закрытие вложенных окон.
    QDialog::closeEvent(event);
}

} // namespace electroclean
