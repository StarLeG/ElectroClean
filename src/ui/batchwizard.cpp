// SPDX-License-Identifier: GPL-3.0-or-later
/** @file batchwizard.cpp
 * @brief Связь мастера с очередью деинсталляторов и общей очисткой.
 */
#include "removalwizarddialog.h"
#include "removalexport.h"
#include "uninstallrunner.h"
#ifdef Q_OS_WIN
#include "appxcatalog.h"
#include "registrysoftwarecatalog.h"
#endif
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QStackedWidget>
#include <QTimer>
#include <QtConcurrentRun>
#include <utility>

namespace electroclean {
RemovalWizardDialog::RemovalWizardDialog(BatchRemoval batch, QWidget *parent)
    : QDialog(parent), m_force(batch.operation == BatchMode::Force)
{
    if (batch.rows.size() == 1 && batch.operation != BatchMode::Records &&
        batch.rows.first().program.group != ProgramGroup::Store) {
        m_program = batch.rows.first().program;
    } else {
        m_batch.emplace(std::move(batch));
        m_program.name = recordsOnly() ? tr("Удаление записей из списка") : tr("Пакетное удаление");
#ifdef Q_OS_WIN
        m_removePackage = removeAppxPackage;
        m_matchesRecord = RegistrySoftwareCatalog::matchesProgram;
#endif
        m_packageWatcher = new QFutureWatcher<QString>(this);
        connect(m_packageWatcher, &QFutureWatcher<QString>::finished, this, [this] {
            const QString error = m_packageWatcher->result();
            finishBatchRow(m_activeRow, error.isEmpty(), error);
        });
    }
    initializePlatform();
}

void RemovalWizardDialog::reject()
{
    if (m_removalRunning)
        return;
    if (m_pages && m_pages->currentIndex() == ProgressPage) {
        if (m_batch || m_scanActive)
            cancelOperation();
        return;
    }
    if (m_batch && m_pages && m_pages->currentIndex() == LeftoverPage) {
        showResult(tr("Очистка отменена"), tr("Найденные остатки не удалялись."));
        return;
    }
    QDialog::reject();
}

void RemovalWizardDialog::advanceBatch()
{
    if (m_cancelled) {
        showResult(tr("Очередь отменена"), tr("Очистка не выполнялась."));
        return;
    }
    m_activeRow = removalOptions().mode == RemovalMode::DryRun ? -1 : m_batch->next();
    if (m_activeRow < 0) {
        if (m_batch->scanRows(removalOptions().mode == RemovalMode::DryRun).isEmpty()) {
            showResult(removalOptions().mode == RemovalMode::DryRun ? tr("Тестовый прогон завершён")
                                                                    : tr("Итоги очереди"),
                       {});
            return;
        }
        beginScan();
        return;
    }
    const auto &program = m_batch->rows.at(m_activeRow).program;
    showPage(ProgressPage);
    m_cancelButton->setEnabled(true);
    m_progressTitle->setText(tr("Удаление %1 из %2: %3")
                                 .arg(m_activeRow + 1)
                                 .arg(m_batch->rows.size())
                                 .arg(program.name));
    m_progressDetail->setText(tr("Отмена остановит очередь после текущей программы."));
    m_progressBar->setRange(0, int(m_batch->rows.size()));
    m_progressBar->setValue(int(m_activeRow));
    if (program.group == ProgramGroup::Store) {
        if (!m_removePackage) {
            finishBatchRow(m_activeRow, false, tr("Удаление пакетов недоступно."));
            return;
        }
        m_packageWatcher->setFuture(QtConcurrent::run(m_removePackage, program));
        return;
    }
    QString error;
    if (!m_uninstaller->start(program.uninstallString, error))
        finishBatchRow(m_activeRow, false, error);
}

void RemovalWizardDialog::finishBatchRow(qsizetype index, bool success, const QString &message)
{
    if (!m_batch->finish(index, success, message))
        return;
    const bool store = m_batch->rows.at(index).program.group == ProgramGroup::Store;
    m_programListChanged |= success || !store;
    m_activeRow = -1;
    /** Следующий запуск не должен переиспользовать QProcess внутри его сигнала finished. */
    QTimer::singleShot(0, this, &RemovalWizardDialog::advanceBatch);
}

QList<Leftover> RemovalWizardDialog::scanBatch(const QList<qsizetype> &indices)
{
    qsizetype completed = 0;
    for (const auto index : indices) {
        if (m_cancelled)
            return {};
        const auto &program = m_batch->rows.at(index).program;
        const auto progress = [this, name = program.name, completed,
                               count = indices.size()](const QString &source, int, int) {
            QMetaObject::invokeMethod(
                this,
                [this, name, completed, count, source] {
                    if (!m_scanActive || m_cancelled)
                        return;
                    m_progressBar->setRange(0, int(count));
                    m_progressBar->setValue(int(completed));
                    m_progressDetail->setText(
                        tr("%1 из %2: %3\n%4").arg(completed + 1).arg(count).arg(name, source));
                },
                Qt::QueuedConnection);
        };
        progress({}, 0, 0);
        if (recordsOnly()) {
            m_candidates.add(index, {program.registryPath,
                                     MatchConfidence::High,
                                     tr("Запись в списке программ"),
                                     true,
                                     {}});
        } else {
            const auto found = m_scanner->scan(program, m_cancelled, progress);
            for (const auto &item : found)
                m_candidates.add(index, item);
        }
        ++completed;
    }
    return m_candidates.review(*m_batch);
}

RemovalReport RemovalWizardDialog::applySelection(QList<Leftover> selected,
                                                  const RemovalOptions &options)
{
    if (!recordsOnly())
        return m_remover->remove(selected, options);
    return m_remover->remove(selected, options, [this](const Leftover &item) -> QString {
        const auto sources = m_candidates.owners(item);
        if (sources.size() == 1 && m_matchesRecord && item.registryValueName.isEmpty()) {
            const auto &program = m_batch->rows.at(sources.first()).program;
            if (program.registryPath == item.path && item.path == item.path.trimmed() &&
                m_matchesRecord(program))
                return {};
        }
        return tr("Запись изменилась или недоступна.");
    });
}

QStringList RemovalWizardDialog::batchSummary(bool final) const
{
    QStringList lines;
    QHash<BatchState, int> counts;
    QHash<QString, QList<qsizetype>> owners;
    QHash<qsizetype, QStringList> outcomes;
    if (m_reportAvailable) {
        for (const auto &item : m_leftovers)
            owners[item.path].append(m_candidates.owners(item));
        for (const auto &entry : m_report.entries) {
            const auto indices = owners.value(entry.path);
            for (const auto index : indices)
                outcomes[index].append(removalActionText(entry.action));
        }
    }
    for (qsizetype i = 0; i < m_batch->rows.size(); ++i) {
        const auto &row = m_batch->rows.at(i);
        ++counts[row.state];
        const auto &program = row.program;
        QString status;
        switch (row.state) {
        case BatchState::Pending:
            status = program.group == ProgramGroup::Store ? tr("Удаление через Microsoft Store")
                                                          : tr("Штатный деинсталлятор");
            break;
        case BatchState::Ready:
            status = recordsOnly() ? tr("Только запись") : tr("Только поиск остатков");
            break;
        case BatchState::Skipped:
            status = recordsOnly() ? tr("Пропуск: нет допустимого ключа Uninstall")
                                   : (program.group == ProgramGroup::Store
                                          ? tr("Пропуск: пакет не поддерживается")
                                          : tr("Пропуск: нет команды удаления"));
            break;
        case BatchState::Success:
            status = tr("Удалено");
            break;
        case BatchState::Failed:
            status = tr("Ошибка");
            break;
        case BatchState::Cancelled:
            status = tr("Отменено");
            break;
        }
        const QString identity =
            program.group == ProgramGroup::Store ? program.packageFullName : program.registryPath;
        QString line = QStringLiteral("#%1 %2 — %3").arg(i + 1).arg(program.name, status);
        if (!row.detail.isEmpty())
            line += QStringLiteral(": ") + row.detail;
        if (!identity.isEmpty())
            line += QStringLiteral("\n    ") + identity;
        if (m_reportAvailable &&
            (row.state == BatchState::Ready || row.state == BatchState::Success ||
             row.state == BatchState::Pending) &&
            program.group != ProgramGroup::Store) {
            auto actions = outcomes.value(i);
            actions.removeDuplicates();
            line += tr("\n    Очистка: %1")
                        .arg(actions.isEmpty() ? tr("нет операций")
                                               : actions.join(QStringLiteral(", ")));
        }
        lines.append(line);
    }
    if (final) {
        if (removalOptions().mode == RemovalMode::DryRun)
            lines.prepend(tr("Тестовый прогон: программы и записи не изменялись."));
        else if (m_batch->operation == BatchMode::Uninstall)
            lines.prepend(tr("Успешно: %1, ошибок: %2, пропущено: %3, отменено: %4")
                              .arg(counts.value(BatchState::Success))
                              .arg(counts.value(BatchState::Failed))
                              .arg(counts.value(BatchState::Skipped))
                              .arg(counts.value(BatchState::Cancelled)));
    }
    for (const auto &path : m_candidates.excluded)
        lines.append(
            tr("Исключено: защищённый объект или пересечение с другой установкой: %1").arg(path));
    return lines;
}
} // namespace electroclean
