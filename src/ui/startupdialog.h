// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef ELECTROCLEAN_UI_STARTUPDIALOG_H
#define ELECTROCLEAN_UI_STARTUPDIALOG_H

#include "platforminterfaces.h"

#include <atomic>
#include <memory>

#include <QDialog>
#include <QFutureWatcher>

class QLabel;
class QProgressBar;
class QPushButton;
class QSortFilterProxyModel;
class QStandardItemModel;
class QTableView;

namespace electroclean {

class StartupDialog : public QDialog
{
    Q_OBJECT

public:
    explicit StartupDialog(std::shared_ptr<const IStartupManager> manager,
                           QWidget *parent = nullptr);
    ~StartupDialog() override;
    void reject() override;

protected:
    enum class Operation
    {
        Idle,
        Enable,
        Disable,
        Add,
        PreviewRemoval,
        Remove
    };
    enum class SkipReason
    {
        None,
        Unsupported,
        AlreadySet,
        SystemNeedsSingleSelection,
        Stopped
    };
    struct ItemResult
    {
        int row;
        StartupChangeResult outcome = StartupChangeResult::Failed;
        SkipReason skipped = SkipReason::None;
    };
    struct ChangeReport
    {
        QList<ItemResult> items;
        bool stopped = false;
    };

    void reload();
    void finishLoading();
    void updateCount();
    void updateActions();
    QList<int> selectedSourceRows() const;
    void changeEnabled(bool enabled);
    bool confirmSystemChange(const StartupEntry &entry, bool enabled);
    void showAddForm();
    bool confirmSystemAdd(const NewStartupEntry &entry);
    void previewRemoval();
    void confirmRemoval(const ChangeReport &report);
    void startChange(Operation operation, const QString &message, bool stoppable);
    void startBatch(Operation operation, const QList<int> &rows, const QString &message);
    void finishChanging();
    void endChange(const QString &message, const QString &details = {}, bool reloadList = false);
    void applyResults(const ChangeReport &report);
    void showReportDetails();
    static SkipReason skipReason(const StartupEntry &entry, Operation operation,
                                 bool singleSelection);
    QString countResults(const ChangeReport &report, StartupChangeResult success) const;
    QString reportDetails(const ChangeReport &report) const;
    QString resultText(const ItemResult &item) const;
    QString sourceText(StartupSource source) const;
    QString statusText(StartupStatus status) const;
    QString targetText(StartupTarget target) const;

    std::shared_ptr<const IStartupManager> m_manager;
    QFutureWatcher<StartupSnapshot> m_watcher;
    QFutureWatcher<ChangeReport> m_changeWatcher;
    Operation m_operation = Operation::Idle;
    std::shared_ptr<std::atomic_bool> m_stopBatch;
    QList<ItemResult> m_previewExcluded;
    QString m_reportDetails;
    QList<StartupEntry> m_entries;
    NewStartupEntry m_addDraft;
    QTableView *m_table = nullptr;
    QStandardItemModel *m_model = nullptr;
    QSortFilterProxyModel *m_filter = nullptr;
    QProgressBar *m_progress = nullptr;
    QLabel *m_status = nullptr;
    QLabel *m_warning = nullptr;
    QLabel *m_feedback = nullptr;
    QPushButton *m_reload = nullptr;
    QPushButton *m_cancel = nullptr;
    QPushButton *m_enable = nullptr;
    QPushButton *m_disable = nullptr;
    QPushButton *m_add = nullptr;
    QPushButton *m_remove = nullptr;
    QPushButton *m_close = nullptr;
    QPushButton *m_details = nullptr;
    bool m_loadCancelled = false;
};

} // namespace electroclean

#endif
