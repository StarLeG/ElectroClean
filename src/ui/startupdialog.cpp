// SPDX-License-Identifier: GPL-3.0-or-later

#include "startupdialog.h"

#include <algorithm>
#include <utility>

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QShortcut>
#include <QSortFilterProxyModel>
#include <QStandardItemModel>
#include <QTableView>
#include <QVBoxLayout>
#include <QtConcurrentRun>

namespace electroclean {

StartupDialog::StartupDialog(std::shared_ptr<const IStartupManager> manager, QWidget *parent)
    : QDialog(parent), m_manager(std::move(manager))
{
    setWindowTitle(tr("Автозагрузка"));
    resize(1080, 520);

    auto *search = new QLineEdit(this);
    search->setObjectName(QStringLiteral("startupSearch"));
    search->setPlaceholderText(tr("Поиск по имени, команде, расположению или учётной записи"));
    search->setAccessibleName(search->placeholderText());
    search->setClearButtonEnabled(true);

    m_model = new QStandardItemModel(this);
    m_model->setHorizontalHeaderLabels({tr("Имя"), tr("Источник"), tr("Состояние"), tr("Цель"),
                                        tr("Команда"), tr("Учётная запись"), tr("Расположение")});
    m_filter = new QSortFilterProxyModel(this);
    m_filter->setSourceModel(m_model);
    m_filter->setFilterKeyColumn(-1);
    m_filter->setFilterCaseSensitivity(Qt::CaseInsensitive);
    m_filter->setSortCaseSensitivity(Qt::CaseInsensitive);

    m_table = new QTableView(this);
    m_table->setObjectName(QStringLiteral("startupTable"));
    m_table->setModel(m_filter);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_table->setAlternatingRowColors(true);
    m_table->setSortingEnabled(true);
    m_table->sortByColumn(0, Qt::AscendingOrder);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->setColumnWidth(0, 170);
    m_table->setColumnWidth(1, 150);
    m_table->setColumnWidth(2, 114);
    m_table->setColumnWidth(3, 114);
    m_table->setColumnWidth(4, 225);
    m_table->setColumnWidth(5, 135);
    m_table->verticalHeader()->hide();

    m_status = new QLabel(this);
    m_status->setObjectName(QStringLiteral("startupStatus"));
    m_warning = new QLabel(this);
    m_warning->setObjectName(QStringLiteral("startupWarning"));
    m_warning->setTextFormat(Qt::PlainText);
    m_warning->setWordWrap(true);
    m_warning->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_warning->hide();
    m_feedback = new QLabel(this);
    m_feedback->setObjectName(QStringLiteral("startupFeedback"));
    m_feedback->setTextFormat(Qt::PlainText);
    m_feedback->setWordWrap(true);
    m_feedback->hide();
    m_details = new QPushButton(tr("Подробности…"), this);
    m_details->setObjectName(QStringLiteral("startupReportDetails"));
    m_details->setAutoDefault(false);
    m_details->hide();
    m_progress = new QProgressBar(this);
    m_progress->setAccessibleName(tr("Ход чтения автозагрузки"));

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    m_close = buttons->button(QDialogButtonBox::Close);
    m_enable = buttons->addButton(tr("Включить"), QDialogButtonBox::ActionRole);
    m_enable->setObjectName(QStringLiteral("startupEnable"));
    m_enable->setAutoDefault(false);
    m_disable = buttons->addButton(tr("Отключить"), QDialogButtonBox::ActionRole);
    m_disable->setObjectName(QStringLiteral("startupDisable"));
    m_disable->setAutoDefault(false);
    m_add = buttons->addButton(tr("Добавить…"), QDialogButtonBox::ActionRole);
    m_add->setObjectName(QStringLiteral("startupAdd"));
    m_add->setAutoDefault(false);
    m_remove = buttons->addButton(tr("Удалить…"), QDialogButtonBox::ActionRole);
    m_remove->setObjectName(QStringLiteral("startupRemove"));
    m_remove->setAutoDefault(false);
    m_reload = buttons->addButton(tr("Обновить"), QDialogButtonBox::ActionRole);
    m_reload->setObjectName(QStringLiteral("startupReload"));
    m_cancel = buttons->addButton(tr("Отменить чтение"), QDialogButtonBox::ActionRole);
    m_cancel->setObjectName(QStringLiteral("startupCancel"));
    auto *reloadShortcut = new QShortcut(QKeySequence(Qt::Key_F5), this);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(search);
    layout->addWidget(m_table, 1);
    layout->addWidget(m_status);
    layout->addWidget(m_warning);
    auto *feedbackRow = new QHBoxLayout;
    feedbackRow->addWidget(m_feedback, 1);
    feedbackRow->addWidget(m_details);
    layout->addLayout(feedbackRow);
    layout->addWidget(m_progress);
    auto *scope = new QLabel(tr("Выделяйте несколько записей с Ctrl или Shift. Системные записи "
                                "изменяются по одной с запросом UAC. RunOnce и задания "
                                "планировщика доступны только для просмотра."),
                             this);
    scope->setWordWrap(true);
    layout->addWidget(scope);
    layout->addWidget(buttons);

    connect(search, &QLineEdit::textChanged, m_filter,
            &QSortFilterProxyModel::setFilterFixedString);
    connect(search, &QLineEdit::textChanged, this, &StartupDialog::updateCount);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_reload, &QPushButton::clicked, this, &StartupDialog::reload);
    connect(m_table->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this] {
        updateActions();
        updateCount();
    });
    connect(m_enable, &QPushButton::clicked, this, [this] { changeEnabled(true); });
    connect(m_disable, &QPushButton::clicked, this, [this] { changeEnabled(false); });
    connect(m_add, &QPushButton::clicked, this, &StartupDialog::showAddForm);
    connect(m_remove, &QPushButton::clicked, this, &StartupDialog::previewRemoval);
    connect(m_details, &QPushButton::clicked, this, &StartupDialog::showReportDetails);
    connect(&m_changeWatcher, &QFutureWatcherBase::finished, this, &StartupDialog::finishChanging);
    connect(&m_changeWatcher, &QFutureWatcherBase::progressRangeChanged, m_progress,
            &QProgressBar::setRange);
    connect(&m_changeWatcher, &QFutureWatcherBase::progressValueChanged, m_progress,
            &QProgressBar::setValue);
    connect(reloadShortcut, &QShortcut::activated, this, &StartupDialog::reload);
    connect(m_cancel, &QPushButton::clicked, this, [this] {
        m_cancel->setEnabled(false);
        if (m_stopBatch) {
            m_stopBatch->store(true);
            m_feedback->setText(tr("Остановка после текущей записи…"));
        } else {
            m_watcher.cancel();
            m_status->setText(tr("Отмена чтения…"));
        }
    });
    connect(&m_watcher, &QFutureWatcherBase::progressRangeChanged, m_progress,
            &QProgressBar::setRange);
    connect(&m_watcher, &QFutureWatcherBase::progressValueChanged, m_progress,
            &QProgressBar::setValue);
    connect(&m_watcher, &QFutureWatcherBase::finished, this, &StartupDialog::finishLoading);
    search->setFocus();
    reload();
}

StartupDialog::~StartupDialog()
{
    m_watcher.cancel();
    if (m_stopBatch)
        m_stopBatch->store(true);
}

void StartupDialog::reject()
{
    if (m_operation == Operation::Idle)
        QDialog::reject();
}

void StartupDialog::reload()
{
    if (!m_reload->isEnabled())
        return;
    m_reload->setEnabled(false);
    updateActions();
    m_feedback->hide();
    m_details->hide();
    m_cancel->setText(tr("Отменить чтение"));
    m_cancel->setEnabled(true);
    m_cancel->show();
    m_progress->setAccessibleName(tr("Ход чтения автозагрузки"));
    m_progress->setRange(0, 0);
    m_progress->show();
    m_status->setText(tr("Чтение записей автозагрузки…"));
    m_watcher.setFuture(
        QtConcurrent::run([manager = m_manager](QPromise<StartupSnapshot> &promise) {
            auto snapshot = manager->load([&promise] { return promise.isCanceled(); },
                                          [&promise](int completed, int total) {
                                              if (completed == 0)
                                                  promise.setProgressRange(0, total);
                                              promise.setProgressValue(completed);
                                          });
            if (!promise.isCanceled())
                promise.addResult(std::move(snapshot));
        }));
}

void StartupDialog::finishLoading()
{
    m_loadCancelled = m_watcher.isCanceled();
    if (!m_loadCancelled) {
        auto snapshot = m_watcher.result();
        m_model->removeRows(0, m_model->rowCount());
        m_entries = std::move(snapshot.entries);
        for (const auto &entry : std::as_const(m_entries)) {
            const QStringList cells = {entry.name.isEmpty() ? tr("(По умолчанию)") : entry.name,
                                       sourceText(entry.source),
                                       statusText(entry.status),
                                       targetText(entry.target),
                                       entry.command,
                                       entry.account,
                                       entry.location};
            QList<QStandardItem *> row;
            for (const auto &cell : cells) {
                auto *item = new QStandardItem(cell);
                // Qt воспринимает HTML в подсказках; строки из системы показываем как текст.
                auto escaped = cell.toHtmlEscaped();
                escaped.replace(u'\n', QStringLiteral("<br>"));
                item->setToolTip(QStringLiteral("<qt>%1</qt>").arg(escaped));
                row.append(item);
            }
            m_model->appendRow(row);
        }
        m_warning->setVisible(!snapshot.incompleteSources.isEmpty());
        m_warning->setText(tr("Не удалось полностью прочитать: %1")
                               .arg(snapshot.incompleteSources.join(QLatin1String(", "))));
    }
    m_cancel->hide();
    m_progress->hide();
    m_reload->setEnabled(true);
    updateActions();
    updateCount();
}

QList<int> StartupDialog::selectedSourceRows() const
{
    auto selected = m_table->selectionModel()->selectedRows();
    std::sort(selected.begin(), selected.end(),
              [](const QModelIndex &first, const QModelIndex &second) {
                  return first.row() < second.row();
              });
    QList<int> rows;
    rows.reserve(selected.size());
    for (const auto &index : std::as_const(selected)) {
        const int row = m_filter->mapToSource(index).row();
        if (row >= 0 && row < m_entries.size())
            rows.append(row);
    }
    return rows;
}

StartupDialog::SkipReason StartupDialog::skipReason(const StartupEntry &entry, Operation operation,
                                                    bool singleSelection)
{
    const auto selection = entry.requiresElevation && !singleSelection
                               ? SkipReason::SystemNeedsSingleSelection
                               : SkipReason::None;
    if (operation == Operation::PreviewRemoval || operation == Operation::Remove)
        return entry.canRemove ? selection : SkipReason::Unsupported;
    if (!entry.canToggle || entry.status == StartupStatus::Unknown)
        return SkipReason::Unsupported;
    const auto desired =
        operation == Operation::Enable ? StartupStatus::Enabled : StartupStatus::Disabled;
    return entry.status == desired ? SkipReason::AlreadySet : selection;
}

void StartupDialog::updateActions()
{
    const bool ready = m_reload->isEnabled();
    bool enable = false;
    bool disable = false;
    bool remove = false;
    if (ready) {
        const auto rows = selectedSourceRows();
        const bool singleSelection = rows.size() == 1;
        for (const int row : rows) {
            const auto &entry = m_entries.at(row);
            enable =
                enable || skipReason(entry, Operation::Enable, singleSelection) == SkipReason::None;
            disable = disable ||
                      skipReason(entry, Operation::Disable, singleSelection) == SkipReason::None;
            remove = remove || skipReason(entry, Operation::PreviewRemoval, singleSelection) ==
                                   SkipReason::None;
        }
    }
    m_enable->setEnabled(enable);
    m_disable->setEnabled(disable);
    m_add->setEnabled(ready);
    m_remove->setEnabled(remove);
}

void StartupDialog::changeEnabled(bool enabled)
{
    if (!(enabled ? m_enable : m_disable)->isEnabled())
        return;
    const auto rows = selectedSourceRows();
    if (rows.size() == 1) {
        const auto &entry = m_entries.at(rows.first());
        if (entry.requiresElevation && !confirmSystemChange(entry, enabled))
            return;
    }
    startBatch(enabled ? Operation::Enable : Operation::Disable, rows,
               tr("Изменение состояния автозагрузки…"));
}

bool StartupDialog::confirmSystemChange(const StartupEntry &entry, bool enabled)
{
    const QString action = enabled ? tr("Включить") : tr("Отключить");
    QMessageBox confirmation(QMessageBox::Question, tr("Права администратора"),
                             tr("%1 системную запись «%2»?\n\nРасположение: %3\n\nПрава "
                                "администратора нужны только для этой операции.")
                                 .arg(action, entry.name, entry.location),
                             QMessageBox::Yes | QMessageBox::Cancel, this);
    confirmation.setObjectName(QStringLiteral("startupConfirmElevation"));
    confirmation.setTextFormat(Qt::PlainText);
    confirmation.setDefaultButton(QMessageBox::Cancel);
    return confirmation.exec() == QMessageBox::Yes;
}

void StartupDialog::showAddForm()
{
    if (!m_add->isEnabled())
        return;
    QDialog form(this);
    form.setObjectName(QStringLiteral("startupAddForm"));
    form.setWindowTitle(tr("Добавление записи автозагрузки"));
    auto *layout = new QFormLayout(&form);
    auto *name = new QLineEdit(m_addDraft.name, &form);
    name->setObjectName(QStringLiteral("startupNewName"));
    name->setMaxLength(128);
    auto *path = new QLineEdit(m_addDraft.executable, &form);
    path->setObjectName(QStringLiteral("startupExecutable"));
    auto *browse = new QPushButton(tr("Обзор…"), &form);
    auto *pathRow = new QHBoxLayout;
    pathRow->addWidget(path, 1);
    pathRow->addWidget(browse);
    auto *arguments = new QLineEdit(m_addDraft.arguments, &form);
    arguments->setObjectName(QStringLiteral("startupArguments"));
    arguments->setMaxLength(1023);
    auto *source = new QComboBox(&form);
    source->setObjectName(QStringLiteral("startupNewSource"));
    constexpr int systemWideRole = Qt::UserRole + 1;
    source->addItem(tr("Реестр (Run)"), static_cast<int>(StartupSource::Run));
    source->addItem(tr("Ярлык в папке автозагрузки"), static_cast<int>(StartupSource::Folder));
    source->addItem(tr("Реестр (Run для всех пользователей)"),
                    static_cast<int>(StartupSource::Run));
    source->setItemData(source->count() - 1, true, systemWideRole);
    source->addItem(tr("Общая папка автозагрузки"), static_cast<int>(StartupSource::Folder));
    source->setItemData(source->count() - 1, true, systemWideRole);
    source->setCurrentIndex(m_addDraft.systemWide
                                ? source->findData(true, systemWideRole)
                                : source->findData(static_cast<int>(m_addDraft.source)));
    layout->addRow(tr("Имя:"), name);
    layout->addRow(tr("Программа (.exe):"), pathRow);
    layout->addRow(tr("Аргументы (необязательно):"), arguments);
    layout->addRow(tr("Источник:"), source);
    auto *note = new QLabel(&form);
    note->setWordWrap(true);
    layout->addRow(note);
    const auto updateScope = [source, arguments, note] {
        const bool systemRun =
            source->currentData(systemWideRole).toBool() &&
            source->currentData().toInt() == static_cast<int>(StartupSource::Run);
        arguments->setEnabled(!systemRun);
        note->setText(systemRun
                          ? tr("Для всех пользователей: выберите .exe из Program Files. Аргументы "
                               "недоступны; Windows запросит права администратора.")
                          : tr("Запись создаётся для текущего пользователя. Для Run действует "
                               "ограничение Windows на длину команды."));
    };
    connect(source, &QComboBox::currentIndexChanged, &form, updateScope);
    updateScope();
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, &form);
    auto *add = buttons->addButton(tr("Добавить"), QDialogButtonBox::AcceptRole);
    add->setObjectName(QStringLiteral("startupAddSubmit"));
    layout->addRow(buttons);
    const auto updateButton = [name, path, add] {
        add->setEnabled(!name->text().trimmed().isEmpty() && !path->text().trimmed().isEmpty());
    };
    connect(name, &QLineEdit::textChanged, &form, updateButton);
    connect(path, &QLineEdit::textChanged, &form, updateButton);
    connect(browse, &QPushButton::clicked, &form, [&form, path, name, source] {
        const QString directory = source->currentData(systemWideRole).toBool()
                                      ? qEnvironmentVariable("ProgramFiles")
                                      : QString{};
        const QString file = QFileDialog::getOpenFileName(
            &form, tr("Выберите программу"), directory, tr("Программы Windows (*.exe)"));
        if (file.isEmpty())
            return;
        path->setText(QDir::toNativeSeparators(file));
        if (name->text().trimmed().isEmpty())
            name->setText(QFileInfo(file).completeBaseName());
    });
    connect(buttons, &QDialogButtonBox::accepted, &form, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &form, &QDialog::reject);
    updateButton();
    form.resize(560, form.sizeHint().height());

    const auto validShortcutName = [](const QString &shortcutName) {
        const QString invalid = QStringLiteral("<>\"|?*:/\\");
        if (shortcutName.isEmpty() || shortcutName == QLatin1String(".") ||
            shortcutName == QLatin1String("..") || shortcutName.endsWith(u'.') ||
            shortcutName.endsWith(u' ') ||
            std::any_of(shortcutName.cbegin(), shortcutName.cend(),
                        [&invalid](QChar c) { return c.unicode() < 32 || invalid.contains(c); }))
            return false;
        const QString base = shortcutName.section(u'.', 0, 0).trimmed().toUpper();
        if (base == QLatin1String("CON") || base == QLatin1String("PRN") ||
            base == QLatin1String("AUX") || base == QLatin1String("NUL") ||
            base == QLatin1String("CONIN$") || base == QLatin1String("CONOUT$"))
            return false;
        return base.size() != 4 ||
               !(base.startsWith(QLatin1String("COM")) || base.startsWith(QLatin1String("LPT"))) ||
               !QStringLiteral("123456789¹²³").contains(base.back());
    };

    if (form.exec() != QDialog::Accepted)
        return;
    const bool systemWide = source->currentData(systemWideRole).toBool();
    const bool systemFolder =
        systemWide && source->currentData().toInt() == static_cast<int>(StartupSource::Folder);
    m_addDraft = {name->text().trimmed(), path->text().trimmed(),
                  systemWide && !systemFolder ? QString{} : arguments->text(),
                  static_cast<StartupSource>(source->currentData().toInt()), systemWide};
    if (systemFolder && !validShortcutName(m_addDraft.name)) {
        m_feedback->setText(tr("Проверьте имя, путь к локальному файлу .exe и длину команды."));
        m_feedback->show();
        return;
    }
    if (systemWide && !confirmSystemAdd(m_addDraft))
        return;
    startChange(Operation::Add, tr("Добавление записи…"), false);
    m_changeWatcher.setFuture(QtConcurrent::run([manager = m_manager, entry = m_addDraft] {
        return ChangeReport{{{-1, manager->add(entry)}}};
    }));
}

bool StartupDialog::confirmSystemAdd(const NewStartupEntry &entry)
{
    const QString prompt =
        entry.source == StartupSource::Folder
            ? tr("Добавить ярлык «%1» в общую папку автозагрузки?\n\nКоманда: \"%2\" %3\n\nЯрлык "
                 "создаётся для всех пользователей компьютера. Windows запросит права "
                 "администратора только для добавления ярлыка.")
                  .arg(entry.name + QStringLiteral(".lnk"), entry.executable, entry.arguments)
            : tr("Добавить системную запись «%1»?\n\nПрограмма: %2\n\nЗапись создаётся для всех "
                 "пользователей компьютера. Windows запросит права администратора только для "
                 "добавления записи.")
                  .arg(entry.name, entry.executable);
    QMessageBox confirmation(QMessageBox::Question, tr("Права администратора"), prompt,
                             QMessageBox::Yes | QMessageBox::Cancel, this);
    confirmation.setObjectName(QStringLiteral("startupConfirmSystemAdd"));
    confirmation.setTextFormat(Qt::PlainText);
    confirmation.setDefaultButton(QMessageBox::Cancel);
    return confirmation.exec() == QMessageBox::Yes;
}

void StartupDialog::previewRemoval()
{
    if (m_remove->isEnabled())
        startBatch(Operation::PreviewRemoval, selectedSourceRows(),
                   tr("Проверка записей перед удалением…"));
}

void StartupDialog::confirmRemoval(const ChangeReport &report)
{
    QList<int> planned;
    QList<ItemResult> excluded;
    for (const auto &item : report.items) {
        if (item.skipped == SkipReason::None && item.outcome == StartupChangeResult::Planned)
            planned.append(item.row);
        else
            excluded.append(item);
    }
    m_progress->hide();
    m_cancel->hide();
    QString message;
    QString details;
    if (report.items.size() == 1) {
        const auto &entry = m_entries.at(planned.first());
        message = tr("Удалить запись «%1» из автозагрузки?\n\nРасположение: %2\n\nСама программа "
                     "не будет удалена.")
                      .arg(entry.name, entry.location);
        if (entry.requiresElevation)
            message +=
                tr("\n\nДля удаления этой системной записи Windows запросит права администратора. "
                   "Запись не будет помещена в карантин.");
        details = entry.command;
    } else {
        message = tr("Удалить проверенные записи из автозагрузки? Сами программы не будут "
                     "удалены.\n\n%1\n\nПолный список записей можно раскрыть в подробностях.")
                      .arg(countResults(report, StartupChangeResult::Planned));
        details = reportDetails(report);
    }
    auto *confirmation = new QMessageBox(QMessageBox::Warning, tr("Удаление записей автозагрузки"),
                                         message, QMessageBox::Cancel, this);
    confirmation->setTextFormat(Qt::PlainText);
    confirmation->setObjectName(QStringLiteral("startupConfirmRemove"));
    confirmation->setAttribute(Qt::WA_DeleteOnClose);
    if (!details.isEmpty())
        confirmation->setDetailedText(details);
    auto *remove = confirmation->addButton(tr("Удалить"), QMessageBox::DestructiveRole);
    remove->setObjectName(QStringLiteral("startupConfirmSubmit"));
    confirmation->setDefaultButton(QMessageBox::Cancel);
    connect(confirmation, &QDialog::finished, this,
            [this, confirmation, remove, planned, excluded] {
                if (confirmation->clickedButton() == remove) {
                    m_previewExcluded = excluded;
                    startBatch(Operation::Remove, planned, tr("Удаление записей…"));
                } else {
                    endChange({});
                }
            });
    confirmation->open();
}

void StartupDialog::startChange(Operation operation, const QString &message, bool stoppable)
{
    m_operation = operation;
    m_stopBatch = stoppable ? std::make_shared<std::atomic_bool>(false) : nullptr;
    m_reload->setEnabled(false);
    m_close->setEnabled(false);
    updateActions();
    m_feedback->setText(message);
    m_feedback->show();
    m_details->hide();
    m_cancel->setText(tr("Остановить"));
    m_cancel->setEnabled(stoppable);
    m_cancel->setVisible(stoppable);
    m_progress->setAccessibleName(tr("Ход операции с автозагрузкой"));
    m_progress->setRange(0, 0);
    m_progress->show();
}

void StartupDialog::startBatch(Operation operation, const QList<int> &rows, const QString &message)
{
    // Передаём снимки: изменение сортировки, фильтра или выделения не меняет очередь.
    QList<std::pair<int, StartupEntry>> entries;
    entries.reserve(rows.size());
    for (const int row : rows)
        entries.append({row, m_entries.at(row)});
    startChange(operation, message, rows.size() > 1);
    m_changeWatcher.setFuture(
        QtConcurrent::run([manager = m_manager, entries = std::move(entries), operation,
                           stop = m_stopBatch](QPromise<ChangeReport> &promise) {
            ChangeReport report;
            report.items.reserve(entries.size());
            promise.setProgressRange(0, static_cast<int>(entries.size()));
            int completed = 0;
            for (const auto &[row, entry] : entries) {
                ItemResult result{row};
                result.skipped = skipReason(entry, operation, entries.size() == 1);
                if (result.skipped == SkipReason::None) {
                    if (stop && stop->load()) {
                        result.skipped = SkipReason::Stopped;
                        report.stopped = true;
                    } else if (operation == Operation::Enable || operation == Operation::Disable) {
                        result.outcome = manager->setEnabled(entry, operation == Operation::Enable);
                    } else {
                        result.outcome =
                            manager->remove(entry, operation == Operation::PreviewRemoval
                                                       ? StartupRemovalMode::DryRun
                                                       : StartupRemovalMode::Apply);
                    }
                }
                report.items.append(result);
                promise.setProgressValue(++completed);
            }
            // Отмена проверки не должна приводить к подтверждению даже после последней записи.
            if (operation == Operation::PreviewRemoval && stop && stop->load())
                report.stopped = true;
            promise.addResult(std::move(report));
        }));
}

void StartupDialog::finishChanging()
{
    auto report = m_changeWatcher.result();
    if (m_operation == Operation::Add) {
        const auto &item = report.items.first();
        if (item.outcome == StartupChangeResult::Applied) {
            m_addDraft = {};
            endChange(tr("Запись добавлена в автозагрузку."), {}, true);
        } else if (item.outcome == StartupChangeResult::Unknown) {
            endChange(tr("Результат пока неизвестен. Список обновлён для проверки фактического "
                         "состояния."),
                      {}, true);
        } else if (item.outcome == StartupChangeResult::Changed) {
            endChange(tr(
                "Данные для добавления изменились. Проверьте выбранный файл и повторите попытку."));
        } else {
            endChange(resultText(item));
        }
        return;
    }

    const bool preview = m_operation == Operation::PreviewRemoval;
    if (m_operation == Operation::Remove) {
        report.items.append(m_previewExcluded);
        m_previewExcluded.clear();
    }
    if (preview && !report.stopped && (!m_stopBatch || !m_stopBatch->load()) &&
        std::any_of(report.items.cbegin(), report.items.cend(), [](const ItemResult &item) {
            return item.skipped == SkipReason::None && item.outcome == StartupChangeResult::Planned;
        })) {
        applyResults(report);
        confirmRemoval(report);
        return;
    }

    QString message;
    if (preview && (report.stopped || (m_stopBatch && m_stopBatch->load()))) {
        message = tr("Проверка остановлена. Ни одна запись не удалена.");
    } else if (report.items.size() == 1) {
        const auto &item = report.items.first();
        if (item.outcome != StartupChangeResult::Applied) {
            message = resultText(item);
        } else if (m_operation == Operation::Remove) {
            message = tr("Запись удалена из автозагрузки.");
        } else if (m_operation == Operation::Enable) {
            message = tr("Запись включена. Настройка действует при следующем входе.");
        } else {
            message = tr("Запись отключена. Настройка действует при следующем входе.");
        }
    } else {
        message = countResults(report, preview ? StartupChangeResult::Planned
                                               : StartupChangeResult::Applied);
        if (report.stopped)
            message =
                tr("Операция остановлена. Уже выполненные изменения сохранены. %1").arg(message);
    }
    const QString details = reportDetails(report);
    applyResults(report);
    endChange(message, details);
}

void StartupDialog::applyResults(const ChangeReport &report)
{
    QList<int> removed;
    for (const auto &item : report.items) {
        if (item.skipped != SkipReason::None)
            continue;
        auto &entry = m_entries[item.row];
        if (item.outcome == StartupChangeResult::Applied) {
            if (m_operation == Operation::Remove) {
                removed.append(item.row);
            } else if (m_operation == Operation::Enable || m_operation == Operation::Disable) {
                entry.status = m_operation == Operation::Enable ? StartupStatus::Enabled
                                                                : StartupStatus::Disabled;
                auto *cell = m_model->item(item.row, 2);
                const QString text = statusText(entry.status);
                cell->setText(text);
                cell->setToolTip(text);
            }
        } else if (item.outcome == StartupChangeResult::Changed) {
            entry.canToggle = false;
            entry.canRemove = false;
        } else if (item.outcome == StartupChangeResult::ReadOnly) {
            if (m_operation == Operation::Enable || m_operation == Operation::Disable)
                entry.canToggle = false;
            else
                entry.canRemove = false;
        }
    }
    // Удаляем по исходным индексам с конца, чтобы индексы оставшихся строк не сдвигались.
    std::sort(removed.rbegin(), removed.rend());
    for (const int row : std::as_const(removed)) {
        m_entries.removeAt(row);
        m_model->removeRow(row);
    }
}

QString StartupDialog::countResults(const ChangeReport &report, StartupChangeResult success) const
{
    qsizetype successful = 0;
    qsizetype skipped = 0;
    for (const auto &item : report.items) {
        if (item.skipped != SkipReason::None)
            ++skipped;
        else if (item.outcome == success)
            ++successful;
    }
    const QString counts = success == StartupChangeResult::Planned
                               ? tr("Готово к удалению: %1. Пропущено: %2. Ошибок: %3.")
                               : tr("Выполнено: %1. Пропущено: %2. Ошибок: %3.");
    return counts.arg(successful).arg(skipped).arg(report.items.size() - successful - skipped);
}

QString StartupDialog::reportDetails(const ChangeReport &report) const
{
    QStringList lines;
    for (const auto &item : report.items) {
        const auto &entry = m_entries.at(item.row);
        QString detail =
            tr("%1 — %2\nРасположение: %3").arg(entry.name, resultText(item), entry.location);
        if (!entry.command.isEmpty())
            detail += u'\n' + entry.command;
        lines.append(std::move(detail));
    }
    return lines.join(QStringLiteral("\n\n"));
}

QString StartupDialog::resultText(const ItemResult &item) const
{
    switch (item.skipped) {
    case SkipReason::Unsupported:
        return tr("Пропущено: действие недоступно для этой записи.");
    case SkipReason::AlreadySet:
        return tr("Пропущено: нужное состояние уже установлено.");
    case SkipReason::SystemNeedsSingleSelection:
        return tr("Пропущено: системные записи изменяются только по одной.");
    case SkipReason::Stopped:
        return tr("Пропущено после остановки операции.");
    case SkipReason::None:
        break;
    }
    switch (item.outcome) {
    case StartupChangeResult::Applied:
        return tr("Выполнено");
    case StartupChangeResult::Planned:
        return tr("Готова к удалению");
    case StartupChangeResult::Changed:
        return tr("Запись изменилась вне ElectroClean. Обновите список и повторите попытку.");
    case StartupChangeResult::ReadOnly:
        return tr("Эта запись доступна только для просмотра.");
    case StartupChangeResult::AccessDenied:
        return tr("Недостаточно прав для изменения автозагрузки.");
    case StartupChangeResult::ElevationCancelled:
        return tr("Запрос повышения прав отменён. Запись не изменена.");
    case StartupChangeResult::AlreadyExists:
        return tr("Запись с таким именем уже есть в выбранном источнике. Она не изменена.");
    case StartupChangeResult::InvalidInput:
        return tr("Проверьте имя, путь к локальному файлу .exe и длину команды.");
    case StartupChangeResult::UnsafeExecutable:
        return tr("Для системной автозагрузки нужен локальный .exe из Program Files, недоступный "
                  "для записи обычным пользователям.");
    case StartupChangeResult::Unknown:
        return tr("Результат пока неизвестен. Обновите список и проверьте фактическое состояние.");
    case StartupChangeResult::Failed:
        break;
    }
    return tr("Не удалось выполнить операцию с записью автозагрузки.");
}

void StartupDialog::showReportDetails()
{
    auto *dialog = new QDialog(this);
    dialog->setObjectName(QStringLiteral("startupOperationReport"));
    dialog->setWindowTitle(tr("Результат операции"));
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->resize(640, 380);
    auto *text = new QPlainTextEdit(m_reportDetails, dialog);
    text->setReadOnly(true);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, dialog);
    auto *layout = new QVBoxLayout(dialog);
    layout->addWidget(text, 1);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    dialog->open();
}

void StartupDialog::endChange(const QString &message, const QString &details, bool reloadList)
{
    m_operation = Operation::Idle;
    m_stopBatch.reset();
    m_cancel->hide();
    m_progress->hide();
    m_close->setEnabled(true);
    m_reload->setEnabled(true);
    updateActions();
    updateCount();
    m_feedback->setText(message);
    m_feedback->setVisible(!message.isEmpty());
    m_reportDetails = details;
    m_details->setVisible(!details.isEmpty());
    if (reloadList)
        reload();
}

void StartupDialog::updateCount()
{
    if (!m_reload->isEnabled())
        return;
    QString count = tr("Показано: %1 из %2").arg(m_filter->rowCount()).arg(m_model->rowCount());
    const auto selected = m_table->selectionModel()->selectedRows().size();
    if (selected > 0)
        count += tr(". Выбрано: %1").arg(selected);
    m_status->setText(m_loadCancelled ? tr("Чтение отменено. %1").arg(count) : count);
}

QString StartupDialog::sourceText(StartupSource source) const
{
    switch (source) {
    case StartupSource::Run:
        return QStringLiteral("Run");
    case StartupSource::RunOnce:
        return QStringLiteral("RunOnce");
    case StartupSource::Folder:
        return tr("Папка автозагрузки");
    case StartupSource::ScheduledTask:
        return tr("Планировщик заданий");
    }
    return {};
}

QString StartupDialog::statusText(StartupStatus status) const
{
    switch (status) {
    case StartupStatus::Enabled:
        return tr("Включено");
    case StartupStatus::Disabled:
        return tr("Отключено");
    case StartupStatus::Unknown:
        return tr("Неизвестно");
    }
    return {};
}

QString StartupDialog::targetText(StartupTarget target) const
{
    switch (target) {
    case StartupTarget::Exists:
        return tr("Найдена");
    case StartupTarget::Missing:
        return tr("Не найдена");
    case StartupTarget::Unchecked:
        return tr("Не проверена");
    }
    return {};
}

} // namespace electroclean
