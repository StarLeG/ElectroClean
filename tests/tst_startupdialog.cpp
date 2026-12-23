// SPDX-License-Identifier: GPL-3.0-or-later

#include "startupdialog.h"

#include <atomic>

#include <QComboBox>
#include <QDeadlineTimer>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMutex>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSemaphore>
#include <QTableView>
#include <QTranslator>
#include <QThread>
#include <QTimer>
#include <QtConcurrent>
#include <QtTest>

using namespace electroclean;

namespace {

class FakeStartupManager final : public IStartupManager
{
public:
    StartupSnapshot load(const Cancelled &cancelled, const Progress &progress) const override
    {
        calledOffGuiThread = QThread::currentThread() != QCoreApplication::instance()->thread();
        progress(0, 1);
        if (waitForCancel) {
            QDeadlineTimer deadline(5000);
            while (!cancelled() && !deadline.hasExpired())
                QThread::msleep(1);
            sawCancel = cancelled();
            return {};
        }
        progress(1, 1);
        StartupSnapshot snapshot;
        snapshot.incompleteSources = {QStringLiteral("HKLM\\Run")};
        if (!removed)
            snapshot.entries.append({QStringLiteral("Alpha"), QStringLiteral("alpha.exe --safe"),
                                     QStringLiteral("HKCU\\Run"), StartupSource::Run, status.load(),
                                     StartupTarget::Missing, true, QByteArrayLiteral("test"),
                                     true});
        snapshot.entries.append({QStringLiteral("Beta"),
                                 QStringLiteral("beta.exe"),
                                 QStringLiteral("C:/Startup"),
                                 StartupSource::Folder,
                                 StartupStatus::Enabled,
                                 StartupTarget::Exists,
                                 false,
                                 {},
                                 false});
        if (added.load())
            snapshot.entries.append({QStringLiteral("Gamma"),
                                     QStringLiteral("C:/sample.exe --hello"),
                                     QStringLiteral("C:/Startup/Gamma.lnk"),
                                     StartupSource::Folder,
                                     StartupStatus::Enabled,
                                     StartupTarget::Exists,
                                     true,
                                     {},
                                     true});
        if (includeTask) {
            StartupEntry task;
            task.name = QStringLiteral("Desk logon");
            task.command = QStringLiteral("first.exe <label>\nsecond.exe");
            task.location = QStringLiteral("\\Example\\Desk logon");
            task.source = StartupSource::ScheduledTask;
            task.status = StartupStatus::Enabled;
            task.canToggle = true;
            task.requiresElevation = true;
            task.account = QStringLiteral("EXAMPLE\\operator");
            snapshot.entries.append(task);
        }
        if (includeSystemEntry && !systemRemoved) {
            StartupEntry system;
            system.name = QStringLiteral("System Example");
            system.command = QStringLiteral("example.exe");
            system.location = QStringLiteral("HKLM\\Run");
            system.status = systemStatus.load();
            system.canToggle = true;
            system.canRemove = true;
            system.requiresElevation = true;
            snapshot.entries.append(system);
        }
        if (systemAdded.load()) {
            StartupEntry addedSystem;
            addedSystem.name = QStringLiteral("System Added");
            addedSystem.command = QStringLiteral("C:/Program Files/Example/App.exe");
            addedSystem.location = QStringLiteral("HKLM\\Run");
            addedSystem.status = StartupStatus::Enabled;
            addedSystem.requiresElevation = true;
            snapshot.entries.append(addedSystem);
        }
        return snapshot;
    }

    StartupChangeResult setEnabled(const StartupEntry &entry, bool enabled) const override
    {
        calledOffGuiThread = QThread::currentThread() != QCoreApplication::instance()->thread();
        if (entry.requiresElevation && entry.name == QStringLiteral("System Example")) {
            ++systemCalls;
            const auto outcome = systemResult.load();
            if (outcome == StartupChangeResult::Applied)
                systemStatus.store(enabled ? StartupStatus::Enabled : StartupStatus::Disabled);
            return outcome;
        }
        if (entry.name != QStringLiteral("Alpha") || entry.status != status.load())
            return StartupChangeResult::Changed;
        const auto result = changeResult.load();
        if (result == StartupChangeResult::Applied)
            status.store(enabled ? StartupStatus::Enabled : StartupStatus::Disabled);
        return result;
    }

    StartupChangeResult add(const NewStartupEntry &entry) const override
    {
        if (entry.systemWide) {
            ++systemAddCalls;
            lastAdded = entry;
            const auto outcome = systemAddResult.load();
            systemAdded.store(true);
            if (outcome != StartupChangeResult::Applied)
                return outcome;
            if (entry.source != StartupSource::Run ||
                entry.name != QStringLiteral("System Added") ||
                entry.executable != QStringLiteral("C:/Program Files/Example/App.exe") ||
                !entry.arguments.isEmpty())
                return StartupChangeResult::InvalidInput;
            systemAdded.store(true);
            return StartupChangeResult::Applied;
        }
        if (entry.name != QStringLiteral("Gamma") ||
            entry.executable != QStringLiteral("C:/sample.exe") ||
            entry.arguments != QStringLiteral("--hello") || entry.source != StartupSource::Folder)
            return StartupChangeResult::InvalidInput;
        added.store(true);
        return StartupChangeResult::Applied;
    }

    StartupChangeResult remove(const StartupEntry &entry, StartupRemovalMode mode) const override
    {
        if (entry.requiresElevation && entry.name == QStringLiteral("System Example")) {
            if (mode == StartupRemovalMode::DryRun) {
                ++systemRemovalPreviews;
                return StartupChangeResult::Planned;
            }
            systemRemoved = true;
            return StartupChangeResult::Applied;
        }
        if (entry.name != QStringLiteral("Alpha"))
            return StartupChangeResult::ReadOnly;
        if (mode == StartupRemovalMode::DryRun) {
            ++previews;
            return StartupChangeResult::Planned;
        }
        removed = true;
        return StartupChangeResult::Applied;
    }

    bool includeTask = false;
    bool includeSystemEntry = false;
    mutable std::atomic_int systemCalls = 0;
    mutable std::atomic_int systemAddCalls = 0;
    mutable NewStartupEntry lastAdded{};
    std::atomic<StartupChangeResult> systemAddResult = StartupChangeResult::Applied;
    mutable std::atomic_bool systemAdded = false;
    mutable std::atomic_int systemRemovalPreviews = 0;
    mutable std::atomic_bool systemRemoved = false;
    mutable std::atomic<StartupStatus> systemStatus = StartupStatus::Disabled;
    std::atomic<StartupChangeResult> systemResult = StartupChangeResult::Applied;
    mutable std::atomic_int previews = 0;
    mutable std::atomic_bool removed = false;
    mutable std::atomic_bool added = false;
    std::atomic<StartupChangeResult> changeResult = StartupChangeResult::Applied;
    mutable std::atomic<StartupStatus> status = StartupStatus::Disabled;
    std::atomic_bool waitForCancel = false;
    mutable std::atomic_bool sawCancel = false;
    mutable std::atomic_bool calledOffGuiThread = false;
};

class BatchStartupManager final : public IStartupManager
{
public:
    StartupSnapshot load(const Cancelled &, const Progress &progress) const override
    {
        StartupSnapshot snapshot;
        // Порядок источника отличается от сортировки по имени в таблице.
        for (const auto &name :
             {QStringLiteral("Delta"), QStringLiteral("Bravo"), QStringLiteral("Alpha"),
              QStringLiteral("Echo"), QStringLiteral("Charlie")}) {
            const bool readOnly = name == QStringLiteral("Echo");
            snapshot.entries.append(
                {name,
                 name + QStringLiteral(".exe"),
                 readOnly ? QStringLiteral("HKLM\\Run") : QStringLiteral("HKCU\\Run"),
                 StartupSource::Run,
                 name == QStringLiteral("Bravo") ? StartupStatus::Enabled : StartupStatus::Disabled,
                 StartupTarget::Exists,
                 !readOnly,
                 {},
                 !readOnly});
        }
        progress(1, 1);
        return snapshot;
    }

    StartupChangeResult setEnabled(const StartupEntry &entry, bool) const override
    {
        {
            const QMutexLocker lock(&m_mutex);
            m_toggles.append(entry.name);
        }
        if (entry.name == QStringLiteral("Charlie")) {
            if (pauseToggle)
                pause();
            if (failToggle)
                return StartupChangeResult::AccessDenied;
        }
        return StartupChangeResult::Applied;
    }

    StartupChangeResult add(const NewStartupEntry &) const override
    {
        return StartupChangeResult::ReadOnly;
    }

    StartupChangeResult remove(const StartupEntry &entry, StartupRemovalMode mode) const override
    {
        if (mode == StartupRemovalMode::DryRun) {
            {
                const QMutexLocker lock(&m_mutex);
                m_previews.append(entry.name);
            }
            if (entry.name == QStringLiteral("Charlie")) {
                if (pausePreview)
                    pause();
                return StartupChangeResult::Changed;
            }
            return StartupChangeResult::Planned;
        }
        const QMutexLocker lock(&m_mutex);
        m_removals.append(entry.name);
        return entry.name == QStringLiteral("Bravo") ? StartupChangeResult::Changed
                                                     : StartupChangeResult::Applied;
    }

    QStringList toggles() const
    {
        const QMutexLocker lock(&m_mutex);
        return m_toggles;
    }

    QStringList previews() const
    {
        const QMutexLocker lock(&m_mutex);
        return m_previews;
    }

    QStringList removals() const
    {
        const QMutexLocker lock(&m_mutex);
        return m_removals;
    }

    bool failToggle = false;
    bool pauseToggle = false;
    bool pausePreview = false;
    mutable std::atomic_bool waitingForStop = false;
    mutable QSemaphore resumeWorker;

private:
    void pause() const
    {
        waitingForStop.store(true);
        resumeWorker.tryAcquire(1, 5000);
    }

    mutable QMutex m_mutex;
    mutable QStringList m_toggles;
    mutable QStringList m_previews;
    mutable QStringList m_removals;
};

} // namespace

class StartupDialogTest : public QObject
{
    Q_OBJECT

private slots:
    void displaysAndFiltersEntries();
    void displaysScheduledTasksAsReadOnly();
    void elevatesOnlyOneConfirmedSystemEntry();
    void removesSystemEntryOnlyAfterSingleEntryPreviewAndConfirmation();
    void cancelsRefreshWithoutClearingList();
    void togglesOnlyTheSelectedEditableEntry();
    void reportsStaleEntriesWithoutChangingTheirDisplayedStatus();
    void submitsAddFormAndRefreshesTheList();
    void addsForAllUsersOnlyAfterConfirmationAndWithoutArguments();
    void addsCommonStartupShortcutWithArguments();
    void refreshesWhenSystemAdditionResultIsUnknown();
    void translatesStartupDialog();
    void previewsRemovalAndOnlyAppliesAfterConfirmation();
    void batchToggleSkipsIneligibleRowsAndReportsFailures();
    void batchRemovalAppliesOnlyThePreviewAndKeepsFailedRows();
    void stopsBatchAfterCurrentEntryWithoutRollingBack();
    void stoppingRemovalPreviewNeverStartsRemoval();
};

void StartupDialogTest::displaysAndFiltersEntries()
{
    auto manager = std::make_shared<FakeStartupManager>();
    StartupDialog dialog(manager);
    const auto *table = dialog.findChild<QTableView *>(QStringLiteral("startupTable"));
    auto *search = dialog.findChild<QLineEdit *>(QStringLiteral("startupSearch"));
    const auto *warning = dialog.findChild<QLabel *>(QStringLiteral("startupWarning"));
    QVERIFY(table && search && warning);
    const auto *model = table->model();
    QTRY_COMPARE(model->rowCount(), 2);
    QVERIFY(manager->calledOffGuiThread.load());
    QCOMPARE(model->index(0, 0).data().toString(), QStringLiteral("Alpha"));
    QCOMPARE(model->index(0, 1).data().toString(), QStringLiteral("Run"));
    QCOMPARE(model->index(0, 2).data().toString(), QStringLiteral("Отключено"));
    QCOMPARE(model->index(0, 3).data().toString(), QStringLiteral("Не найдена"));
    QVERIFY(warning->text().contains(QStringLiteral("HKLM\\Run")));
    search->setText(QStringLiteral("--SAFE"));
    QCOMPARE(model->rowCount(), 1);
    QCOMPARE(model->index(0, 0).data().toString(), QStringLiteral("Alpha"));
    search->setText(QStringLiteral("c:/startup"));
    QCOMPARE(model->rowCount(), 1);
    QCOMPARE(model->index(0, 0).data().toString(), QStringLiteral("Beta"));
    search->setText(QStringLiteral("nothing"));
    QCOMPARE(model->rowCount(), 0);
}

void StartupDialogTest::displaysScheduledTasksAsReadOnly()
{
    auto manager = std::make_shared<FakeStartupManager>();
    manager->includeTask = true;
    StartupDialog dialog(manager);
    auto *table = dialog.findChild<QTableView *>(QStringLiteral("startupTable"));
    auto *search = dialog.findChild<QLineEdit *>(QStringLiteral("startupSearch"));
    const auto *enable = dialog.findChild<QPushButton *>(QStringLiteral("startupEnable"));
    const auto *disable = dialog.findChild<QPushButton *>(QStringLiteral("startupDisable"));
    const auto *remove = dialog.findChild<QPushButton *>(QStringLiteral("startupRemove"));
    QVERIFY(table && search && enable && disable && remove);
    const auto *model = table->model();
    QTRY_COMPARE(model->rowCount(), 3);
    search->setText(QStringLiteral("EXAMPLE\\operator"));
    QCOMPARE(model->rowCount(), 1);
    QCOMPARE(model->index(0, 0).data().toString(), QStringLiteral("Desk logon"));
    QCOMPARE(model->index(0, 1).data().toString(), QStringLiteral("Планировщик заданий"));
    QCOMPARE(model->index(0, 2).data().toString(), QStringLiteral("Включено"));
    QVERIFY(model->index(0, 4)
                .data(Qt::ToolTipRole)
                .toString()
                .contains(QStringLiteral("&lt;label&gt;<br>")));
    QCOMPARE(model->index(0, 5).data().toString(), QStringLiteral("EXAMPLE\\operator"));
    QCOMPARE(model->index(0, 6).data().toString(), QStringLiteral("\\Example\\Desk logon"));
    table->selectRow(0);
    QVERIFY(!enable->isEnabled());
    QVERIFY(disable->isEnabled());
    QVERIFY(!remove->isEnabled());
    bool sawTaskConfirmation = false;
    QTimer::singleShot(0, &dialog, [&] {
        auto *box = dialog.findChild<QMessageBox *>(QStringLiteral("startupConfirmElevation"));
        if (!box)
            return;
        sawTaskConfirmation = box->text().contains(QStringLiteral("Desk logon")) &&
                              box->text().contains(QStringLiteral("\\Example\\Desk logon"));
        if (auto *button = box->button(QMessageBox::Cancel))
            button->click();
        else
            box->reject();
    });
    const_cast<QPushButton *>(disable)->click();
    QTRY_VERIFY(sawTaskConfirmation);
    QCOMPARE(manager->systemCalls.load(), 0);
}

void StartupDialogTest::elevatesOnlyOneConfirmedSystemEntry()
{
    auto manager = std::make_shared<FakeStartupManager>();
    manager->includeSystemEntry = true;
    StartupDialog dialog(manager);
    auto *table = dialog.findChild<QTableView *>(QStringLiteral("startupTable"));
    auto *search = dialog.findChild<QLineEdit *>(QStringLiteral("startupSearch"));
    auto *enable = dialog.findChild<QPushButton *>(QStringLiteral("startupEnable"));
    const auto *remove = dialog.findChild<QPushButton *>(QStringLiteral("startupRemove"));
    const auto *feedback = dialog.findChild<QLabel *>(QStringLiteral("startupFeedback"));
    QVERIFY(table && search && enable && remove && feedback);
    const auto *model = table->model();
    QTRY_COMPARE(model->rowCount(), 3);
    table->selectAll();
    enable->click();
    QTRY_VERIFY(
        feedback->text().contains(QStringLiteral("Выполнено: 1. Пропущено: 2. Ошибок: 0.")));
    QCOMPARE(manager->status.load(), StartupStatus::Enabled);
    QCOMPARE(manager->systemCalls.load(), 0);

    search->setText(QStringLiteral("System Example"));
    QCOMPARE(model->rowCount(), 1);
    table->selectRow(0);
    QVERIFY(enable->isEnabled());
    QVERIFY(remove->isEnabled());

    bool sawExpectedConfirmation = false;
    const auto answer = [&](QMessageBox::StandardButton choice) {
        QTimer::singleShot(0, &dialog, [&, choice] {
            auto *box = dialog.findChild<QMessageBox *>(QStringLiteral("startupConfirmElevation"));
            if (!box)
                return;
            sawExpectedConfirmation = box->text().contains(QStringLiteral("System Example")) &&
                                      box->text().contains(QStringLiteral("HKLM\\Run")) &&
                                      box->defaultButton() == box->button(QMessageBox::Cancel);
            if (auto *button = box->button(choice))
                button->click();
            else
                box->reject();
        });
        enable->click();
    };
    answer(QMessageBox::Cancel);
    QVERIFY(sawExpectedConfirmation);
    QCOMPARE(manager->systemCalls.load(), 0);
    manager->systemResult = StartupChangeResult::ElevationCancelled;
    answer(QMessageBox::Yes);
    QTRY_VERIFY(feedback->text().contains(QStringLiteral("Запрос повышения прав отменён")));
    QCOMPARE(manager->systemCalls.load(), 1);
    QCOMPARE(model->index(0, 2).data().toString(), QStringLiteral("Отключено"));
    QVERIFY(enable->isEnabled());

    manager->systemResult = StartupChangeResult::Applied;
    answer(QMessageBox::Yes);
    QTRY_COMPARE(model->index(0, 2).data().toString(), QStringLiteral("Включено"));
    QCOMPARE(manager->systemCalls.load(), 2);
}

void StartupDialogTest::removesSystemEntryOnlyAfterSingleEntryPreviewAndConfirmation()
{
    auto manager = std::make_shared<FakeStartupManager>();
    manager->includeSystemEntry = true;
    StartupDialog dialog(manager);
    auto *table = dialog.findChild<QTableView *>(QStringLiteral("startupTable"));
    auto *search = dialog.findChild<QLineEdit *>(QStringLiteral("startupSearch"));
    auto *remove = dialog.findChild<QPushButton *>(QStringLiteral("startupRemove"));
    QVERIFY(table && search && remove);
    const auto *model = table->model();
    QTRY_COMPARE(model->rowCount(), 3);
    const auto confirmation = [&dialog] {
        return dialog.findChild<QMessageBox *>(QStringLiteral("startupConfirmRemove"));
    };

    table->selectAll();
    remove->click();
    QTRY_VERIFY(confirmation());
    QCOMPARE(manager->previews.load(), 1);
    QCOMPARE(manager->systemRemovalPreviews.load(), 0);
    QVERIFY(!manager->systemRemoved.load());
    confirmation()->button(QMessageBox::Cancel)->click();
    QTRY_VERIFY(!confirmation());

    search->setText(QStringLiteral("System Example"));
    QCOMPARE(model->rowCount(), 1);
    table->selectRow(0);
    QVERIFY(remove->isEnabled());
    remove->click();
    QTRY_VERIFY(confirmation());
    QCOMPARE(manager->systemRemovalPreviews.load(), 1);
    QVERIFY(!manager->systemRemoved.load());
    QVERIFY(confirmation()->text().contains(QStringLiteral("HKLM\\Run")));
    QVERIFY(
        confirmation()->text().contains(QStringLiteral("Windows запросит права администратора")));
    QVERIFY(confirmation()->text().contains(QStringLiteral("Запись не будет помещена в карантин")));
    QVERIFY(confirmation()->defaultButton() == confirmation()->button(QMessageBox::Cancel));
    confirmation()->button(QMessageBox::Cancel)->click();
    QTRY_VERIFY(!confirmation());
    QVERIFY(!manager->systemRemoved.load());

    remove->click();
    QTRY_VERIFY(confirmation());
    QCOMPARE(manager->systemRemovalPreviews.load(), 2);
    auto *submit = confirmation()->findChild<QPushButton *>(QStringLiteral("startupConfirmSubmit"));
    QVERIFY(submit);
    submit->click();
    QTRY_COMPARE(model->rowCount(), 0);
    QVERIFY(manager->systemRemoved.load());
    QVERIFY(!manager->removed.load());
}

void StartupDialogTest::cancelsRefreshWithoutClearingList()
{
    auto manager = std::make_shared<FakeStartupManager>();
    StartupDialog dialog(manager);
    const auto *table = dialog.findChild<QTableView *>(QStringLiteral("startupTable"));
    auto *reload = dialog.findChild<QPushButton *>(QStringLiteral("startupReload"));
    auto *cancel = dialog.findChild<QPushButton *>(QStringLiteral("startupCancel"));
    const auto *status = dialog.findChild<QLabel *>(QStringLiteral("startupStatus"));
    QVERIFY(table && reload && cancel && status);
    QTRY_VERIFY(reload->isEnabled());
    QCOMPARE(table->model()->rowCount(), 2);
    manager->waitForCancel = true;
    manager->calledOffGuiThread = false;
    reload->click();
    QTRY_VERIFY(manager->calledOffGuiThread.load());
    cancel->click();
    QTRY_VERIFY(reload->isEnabled());
    QVERIFY(manager->sawCancel.load());
    QCOMPARE(table->model()->rowCount(), 2);
    QVERIFY(status->text().contains(QStringLiteral("Чтение отменено")));
}

void StartupDialogTest::togglesOnlyTheSelectedEditableEntry()
{
    auto manager = std::make_shared<FakeStartupManager>();
    StartupDialog dialog(manager);
    auto *table = dialog.findChild<QTableView *>(QStringLiteral("startupTable"));
    auto *enable = dialog.findChild<QPushButton *>(QStringLiteral("startupEnable"));
    auto *disable = dialog.findChild<QPushButton *>(QStringLiteral("startupDisable"));
    QVERIFY(table && enable && disable);
    const auto *model = table->model();
    QTRY_COMPARE(model->rowCount(), 2);
    QVERIFY(!enable->isEnabled() && !disable->isEnabled());

    table->sortByColumn(0, Qt::DescendingOrder);
    table->selectRow(0);
    QCOMPARE(model->index(0, 0).data().toString(), QStringLiteral("Beta"));
    QVERIFY(!enable->isEnabled() && !disable->isEnabled());
    table->selectRow(1);
    QCOMPARE(model->index(1, 0).data().toString(), QStringLiteral("Alpha"));
    QVERIFY(enable->isEnabled() && !disable->isEnabled());
    manager->calledOffGuiThread = false;
    enable->click();
    QVERIFY(!enable->isEnabled() && !disable->isEnabled());
    QTRY_VERIFY(disable->isEnabled());
    QVERIFY(manager->calledOffGuiThread.load());
    QCOMPARE(model->index(1, 2).data().toString(), QStringLiteral("Включено"));
    QCOMPARE(manager->status.load(), StartupStatus::Enabled);
    disable->click();
    QTRY_VERIFY(enable->isEnabled());
    QCOMPARE(model->index(1, 2).data().toString(), QStringLiteral("Отключено"));
    QCOMPARE(manager->status.load(), StartupStatus::Disabled);
}

void StartupDialogTest::reportsStaleEntriesWithoutChangingTheirDisplayedStatus()
{
    auto manager = std::make_shared<FakeStartupManager>();
    manager->changeResult = StartupChangeResult::Changed;
    StartupDialog dialog(manager);
    auto *table = dialog.findChild<QTableView *>(QStringLiteral("startupTable"));
    auto *enable = dialog.findChild<QPushButton *>(QStringLiteral("startupEnable"));
    auto *reload = dialog.findChild<QPushButton *>(QStringLiteral("startupReload"));
    const auto *feedback = dialog.findChild<QLabel *>(QStringLiteral("startupFeedback"));
    QVERIFY(table && enable && reload && feedback);
    QTRY_VERIFY(reload->isEnabled());
    table->selectRow(0);
    QVERIFY(enable->isEnabled());
    enable->click();
    QTRY_VERIFY(reload->isEnabled());
    QVERIFY(!enable->isEnabled());
    QCOMPARE(table->model()->index(0, 2).data().toString(), QStringLiteral("Отключено"));
    QVERIFY(feedback->text().contains(QStringLiteral("Обновите список")));
}

void StartupDialogTest::submitsAddFormAndRefreshesTheList()
{
    auto manager = std::make_shared<FakeStartupManager>();
    StartupDialog dialog(manager);
    const auto *table = dialog.findChild<QTableView *>(QStringLiteral("startupTable"));
    auto *add = dialog.findChild<QPushButton *>(QStringLiteral("startupAdd"));
    QVERIFY(table && add);
    QTRY_VERIFY(add->isEnabled());
    QTimer::singleShot(0, &dialog, [&dialog] {
        auto *form = dialog.findChild<QDialog *>(QStringLiteral("startupAddForm"));
        if (!form)
            return;
        auto *name = form->findChild<QLineEdit *>(QStringLiteral("startupNewName"));
        auto *path = form->findChild<QLineEdit *>(QStringLiteral("startupExecutable"));
        auto *arguments = form->findChild<QLineEdit *>(QStringLiteral("startupArguments"));
        auto *source = form->findChild<QComboBox *>(QStringLiteral("startupNewSource"));
        auto *submit = form->findChild<QPushButton *>(QStringLiteral("startupAddSubmit"));
        if (!name || !path || !arguments || !source || !submit) {
            form->reject();
            return;
        }
        name->setText(QStringLiteral("Gamma"));
        path->setText(QStringLiteral("C:/sample.exe"));
        arguments->setText(QStringLiteral("--hello"));
        source->setCurrentIndex(source->findData(static_cast<int>(StartupSource::Folder)));
        if (submit->isEnabled())
            submit->click();
        else
            form->reject();
    });
    add->click();
    QTRY_COMPARE(table->model()->rowCount(), 3);
    QVERIFY(manager->added.load());
    QCOMPARE(table->model()->index(2, 0).data().toString(), QStringLiteral("Gamma"));
}

void StartupDialogTest::addsForAllUsersOnlyAfterConfirmationAndWithoutArguments()
{
    auto manager = std::make_shared<FakeStartupManager>();
    StartupDialog dialog(manager);
    const auto *table = dialog.findChild<QTableView *>(QStringLiteral("startupTable"));
    auto *add = dialog.findChild<QPushButton *>(QStringLiteral("startupAdd"));
    QVERIFY(table && add);
    QTRY_COMPARE(table->model()->rowCount(), 2);
    bool argumentsDisabled = false;
    bool sawSystemConfirmation = false;
    const auto submitForm = [&](QMessageBox::StandardButton choice) {
        QTimer::singleShot(0, &dialog, [&, choice] {
            auto *form = dialog.findChild<QDialog *>(QStringLiteral("startupAddForm"));
            if (!form)
                return;
            auto *name = form->findChild<QLineEdit *>(QStringLiteral("startupNewName"));
            auto *path = form->findChild<QLineEdit *>(QStringLiteral("startupExecutable"));
            auto *args = form->findChild<QLineEdit *>(QStringLiteral("startupArguments"));
            auto *source = form->findChild<QComboBox *>(QStringLiteral("startupNewSource"));
            auto *submit = form->findChild<QPushButton *>(QStringLiteral("startupAddSubmit"));
            if (!name || !path || !args || !source || !submit ||
                source->findData(true, Qt::UserRole + 1) < 0) {
                form->reject();
                return;
            }
            name->setText(QStringLiteral("System Added"));
            path->setText(QStringLiteral("C:/Program Files/Example/App.exe"));
            args->setText(QStringLiteral("--stale-user-arguments"));
            source->setCurrentIndex(source->findData(true, Qt::UserRole + 1));
            argumentsDisabled = !args->isEnabled();
            if (!submit->isEnabled()) {
                form->reject();
                return;
            }
            QTimer::singleShot(0, &dialog, [&, choice] {
                auto *box =
                    dialog.findChild<QMessageBox *>(QStringLiteral("startupConfirmSystemAdd"));
                if (!box)
                    return;
                sawSystemConfirmation =
                    box->text().contains(QStringLiteral("System Added")) &&
                    box->text().contains(QStringLiteral("C:/Program Files/Example/App.exe")) &&
                    box->defaultButton() == box->button(QMessageBox::Cancel);
                if (auto *button = box->button(choice))
                    button->click();
                else
                    box->reject();
            });
            submit->click();
        });
        add->click();
    };
    submitForm(QMessageBox::Cancel);
    QVERIFY(argumentsDisabled);
    QVERIFY(sawSystemConfirmation);
    QCOMPARE(manager->systemAddCalls.load(), 0);
    QCOMPARE(table->model()->rowCount(), 2);

    submitForm(QMessageBox::Yes);
    QTRY_COMPARE(table->model()->rowCount(), 3);
    QCOMPARE(manager->systemAddCalls.load(), 1);
    QVERIFY(manager->systemAdded.load());
    QCOMPARE(table->model()->index(2, 0).data().toString(), QStringLiteral("System Added"));
}

namespace {

constexpr int systemWideRole = Qt::UserRole + 1;

int sourceIndex(const QComboBox *source, StartupSource kind, bool systemWide)
{
    for (int index = 0; index < source->count(); ++index) {
        if (source->itemData(index).toInt() == static_cast<int>(kind) &&
            source->itemData(index, systemWideRole).toBool() == systemWide)
            return index;
    }
    return -1;
}

} // namespace

void StartupDialogTest::addsCommonStartupShortcutWithArguments()
{
    auto manager = std::make_shared<FakeStartupManager>();
    StartupDialog dialog(manager);
    const auto *feedback = dialog.findChild<QLabel *>(QStringLiteral("startupFeedback"));
    auto *add = dialog.findChild<QPushButton *>(QStringLiteral("startupAdd"));
    QVERIFY(feedback && add);
    QTRY_VERIFY(add->isEnabled());

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString executable =
        QDir::toNativeSeparators(QDir(directory.path()).filePath(QStringLiteral("App.exe")));
    QVERIFY(QFile(executable).open(QIODevice::WriteOnly));

    QTimer rejectGuard(nullptr);
    rejectGuard.setSingleShot(true);
    rejectGuard.setInterval(2000);
    QObject::connect(&rejectGuard, &QTimer::timeout, &dialog, [&dialog] {
        if (auto *form = dialog.findChild<QDialog *>(QStringLiteral("startupAddForm")))
            form->reject();
    });

    const auto submit = [&](const QString &name, StartupChangeResult outcome) {
        manager->systemAddCalls = 0;
        manager->systemAddResult = outcome;
        rejectGuard.start();
        QTimer::singleShot(0, &dialog, [&, name] {
            auto *form = dialog.findChild<QDialog *>(QStringLiteral("startupAddForm"));
            if (!form)
                return;
            auto *nameField = form->findChild<QLineEdit *>(QStringLiteral("startupNewName"));
            auto *path = form->findChild<QLineEdit *>(QStringLiteral("startupExecutable"));
            auto *args = form->findChild<QLineEdit *>(QStringLiteral("startupArguments"));
            auto *source = form->findChild<QComboBox *>(QStringLiteral("startupNewSource"));
            auto *button = form->findChild<QPushButton *>(QStringLiteral("startupAddSubmit"));
            const int folder = source ? sourceIndex(source, StartupSource::Folder, true) : -1;
            if (!nameField || !path || !args || !button || folder < 0) {
                form->reject();
                return;
            }
            nameField->setText(name);
            path->setText(executable);
            args->setText(QStringLiteral("--safe"));
            source->setCurrentIndex(folder);
            if (!args->isEnabled() || !button->isEnabled()) {
                form->reject();
                return;
            }
            QTimer::singleShot(0, &dialog, [&dialog, name, executable] {
                auto *box =
                    dialog.findChild<QMessageBox *>(QStringLiteral("startupConfirmSystemAdd"));
                if (!box)
                    return;
                const bool showsShortcut = box->text().contains(name + QStringLiteral(".lnk")) &&
                                           box->text().contains(executable) &&
                                           box->text().contains(QStringLiteral("--safe"));
                if (auto *choice =
                        box->button(showsShortcut ? QMessageBox::Yes : QMessageBox::Cancel))
                    choice->click();
                else
                    box->reject();
            });
            button->click();
        });
        add->click();
    };

    submit(QStringLiteral("Example"), StartupChangeResult::Applied);
    QTRY_COMPARE(manager->systemAddCalls.load(), 1);
    QCOMPARE(manager->lastAdded.source, StartupSource::Folder);
    QCOMPARE(manager->lastAdded.systemWide, true);
    QCOMPARE(manager->lastAdded.name, QStringLiteral("Example"));
    QCOMPARE(manager->lastAdded.executable, executable);
    QCOMPARE(manager->lastAdded.arguments, QStringLiteral("--safe"));

    submit(QStringLiteral("CON"), StartupChangeResult::Applied);
    QTRY_VERIFY(feedback->text().contains(QStringLiteral("Проверьте имя")));
    QCOMPARE(manager->systemAddCalls.load(), 0);

    const auto expectOutcome = [&](StartupChangeResult outcome, const QString &text) {
        submit(QStringLiteral("Example"), outcome);
        QTRY_VERIFY(feedback->text().contains(text));
    };
    expectOutcome(StartupChangeResult::AlreadyExists, QStringLiteral("уже есть"));
    expectOutcome(StartupChangeResult::ElevationCancelled, QStringLiteral("отменён"));
    expectOutcome(StartupChangeResult::Unknown, QStringLiteral("Результат пока неизвестен"));
}

void StartupDialogTest::refreshesWhenSystemAdditionResultIsUnknown()
{
    auto manager = std::make_shared<FakeStartupManager>();
    manager->systemAddResult = StartupChangeResult::Unknown;
    StartupDialog dialog(manager);
    const auto *table = dialog.findChild<QTableView *>(QStringLiteral("startupTable"));
    auto *add = dialog.findChild<QPushButton *>(QStringLiteral("startupAdd"));
    const auto *feedback = dialog.findChild<QLabel *>(QStringLiteral("startupFeedback"));
    QVERIFY(table && add && feedback);
    QTRY_COMPARE(table->model()->rowCount(), 2);
    QTimer::singleShot(0, &dialog, [&dialog] {
        auto *form = dialog.findChild<QDialog *>(QStringLiteral("startupAddForm"));
        if (!form)
            return;
        auto *name = form->findChild<QLineEdit *>(QStringLiteral("startupNewName"));
        auto *path = form->findChild<QLineEdit *>(QStringLiteral("startupExecutable"));
        auto *source = form->findChild<QComboBox *>(QStringLiteral("startupNewSource"));
        auto *submit = form->findChild<QPushButton *>(QStringLiteral("startupAddSubmit"));
        if (!name || !path || !source || !submit) {
            form->reject();
            return;
        }
        name->setText(QStringLiteral("System Added"));
        path->setText(QStringLiteral("C:/Program Files/Example/App.exe"));
        source->setCurrentIndex(source->findData(true, Qt::UserRole + 1));
        QTimer::singleShot(0, form, [&dialog] {
            auto *box = dialog.findChild<QMessageBox *>(QStringLiteral("startupConfirmSystemAdd"));
            if (!box)
                return;
            if (auto *button = box->button(QMessageBox::Yes))
                button->click();
            else
                box->reject();
        });
        submit->click();
    });
    add->click();
    QTRY_COMPARE(manager->systemAddCalls.load(), 1);
    QTRY_VERIFY(feedback->text().contains(QStringLiteral("Результат пока неизвестен")));
    QVERIFY(!feedback->text().contains(QStringLiteral("Не удалось")));
    QTRY_COMPARE(table->model()->rowCount(), 3);
}

void StartupDialogTest::translatesStartupDialog()
{
    QTranslator translator;
    const QStringList candidates = {
        QCoreApplication::applicationDirPath() + QStringLiteral("/electroclean_en.qm"),
        QCoreApplication::applicationDirPath() + QStringLiteral("/../electroclean_en.qm"),
        QCoreApplication::applicationDirPath() + QStringLiteral("/../../electroclean_en.qm")};
    QString translation;
    for (const auto &candidate : candidates) {
        if (QFileInfo::exists(candidate)) {
            translation = candidate;
            break;
        }
    }
    QVERIFY2(!translation.isEmpty(), qPrintable(candidates.join(u'\n')));
    QVERIFY(translator.load(translation));
    QCoreApplication::installTranslator(&translator);
    auto manager = std::make_shared<FakeStartupManager>();
    StartupDialog dialog(manager);
    const auto *table = dialog.findChild<QTableView *>(QStringLiteral("startupTable"));
    QVERIFY(table);
    QTRY_COMPARE(table->model()->rowCount(), 2);
    QCOMPARE(table->model()->headerData(0, Qt::Horizontal).toString(), QStringLiteral("Name"));
    QCOMPARE(table->model()->index(0, 2).data().toString(), QStringLiteral("Disabled"));
    QCOMPARE(dialog.windowTitle(), QStringLiteral("Startup"));
    QCoreApplication::removeTranslator(&translator);
}

void StartupDialogTest::previewsRemovalAndOnlyAppliesAfterConfirmation()
{
    auto manager = std::make_shared<FakeStartupManager>();
    StartupDialog dialog(manager);
    auto *table = dialog.findChild<QTableView *>(QStringLiteral("startupTable"));
    auto *remove = dialog.findChild<QPushButton *>(QStringLiteral("startupRemove"));
    QVERIFY(table && remove);
    QTRY_COMPARE(table->model()->rowCount(), 2);
    table->selectRow(1);
    QVERIFY(!remove->isEnabled());
    table->selectRow(0);
    QVERIFY(remove->isEnabled());
    const auto confirmation = [&dialog] {
        return dialog.findChild<QMessageBox *>(QStringLiteral("startupConfirmRemove"));
    };
    remove->click();
    QTRY_VERIFY(confirmation());
    QVERIFY(confirmation()->text().contains(QStringLiteral("Alpha")));
    QCOMPARE(manager->previews.load(), 1);
    QVERIFY(!manager->removed.load());
    confirmation()->button(QMessageBox::Cancel)->click();
    QTRY_VERIFY(!confirmation());
    QCOMPARE(table->model()->rowCount(), 2);
    QVERIFY(!manager->removed.load());
    QVERIFY(remove->isEnabled());

    remove->click();
    QTRY_VERIFY(confirmation());
    QCOMPARE(manager->previews.load(), 2);
    auto *submit = confirmation()->findChild<QPushButton *>(QStringLiteral("startupConfirmSubmit"));
    QVERIFY(submit);
    submit->click();
    QTRY_COMPARE(table->model()->rowCount(), 1);
    QVERIFY(manager->removed.load());
    QCOMPARE(table->model()->index(0, 0).data().toString(), QStringLiteral("Beta"));
}

void StartupDialogTest::batchToggleSkipsIneligibleRowsAndReportsFailures()
{
    auto manager = std::make_shared<BatchStartupManager>();
    manager->failToggle = true;
    StartupDialog dialog(manager);
    auto *table = dialog.findChild<QTableView *>(QStringLiteral("startupTable"));
    auto *enable = dialog.findChild<QPushButton *>(QStringLiteral("startupEnable"));
    auto *disable = dialog.findChild<QPushButton *>(QStringLiteral("startupDisable"));
    auto *details = dialog.findChild<QPushButton *>(QStringLiteral("startupReportDetails"));
    const auto *feedback = dialog.findChild<QLabel *>(QStringLiteral("startupFeedback"));
    const auto *status = dialog.findChild<QLabel *>(QStringLiteral("startupStatus"));
    QVERIFY(table && enable && disable && details && feedback && status);
    auto *model = table->model();
    QTRY_COMPARE(model->rowCount(), 5);
    table->selectAll();
    QCOMPARE(table->selectionModel()->selectedRows().size(), 5);
    QVERIFY(status->text().contains(QStringLiteral("Выбрано: 5")));
    QVERIFY(enable->isEnabled() && disable->isEnabled());
    enable->click();
    QTRY_VERIFY(
        feedback->text().contains(QStringLiteral("Выполнено: 2. Пропущено: 2. Ошибок: 1.")));
    QCOMPARE(manager->toggles(), (QStringList{QStringLiteral("Alpha"), QStringLiteral("Charlie"),
                                              QStringLiteral("Delta")}));
    QCOMPARE(model->index(0, 2).data().toString(), QStringLiteral("Включено"));
    QCOMPARE(model->index(2, 2).data().toString(), QStringLiteral("Отключено"));
    QCOMPARE(model->index(3, 2).data().toString(), QStringLiteral("Включено"));
    details->click();
    auto *report = dialog.findChild<QDialog *>(QStringLiteral("startupOperationReport"));
    QVERIFY(report);
    const auto *text = report->findChild<QPlainTextEdit *>();
    QVERIFY(text);
    QVERIFY(text->toPlainText().contains(QStringLiteral("Charlie — Недостаточно прав")));
    QVERIFY(text->toPlainText().contains(QStringLiteral("Bravo — Пропущено: нужное состояние")));
    report->reject();

    QVERIFY(disable->isEnabled());
    disable->click();
    QTRY_VERIFY(
        feedback->text().contains(QStringLiteral("Выполнено: 3. Пропущено: 2. Ошибок: 0.")));
    QCOMPARE(
        manager->toggles().mid(3),
        (QStringList{QStringLiteral("Alpha"), QStringLiteral("Bravo"), QStringLiteral("Delta")}));
    QCOMPARE(model->index(0, 2).data().toString(), QStringLiteral("Отключено"));
    QCOMPARE(model->index(1, 2).data().toString(), QStringLiteral("Отключено"));
    QCOMPARE(model->index(3, 2).data().toString(), QStringLiteral("Отключено"));
}

void StartupDialogTest::batchRemovalAppliesOnlyThePreviewAndKeepsFailedRows()
{
    auto manager = std::make_shared<BatchStartupManager>();
    StartupDialog dialog(manager);
    auto *table = dialog.findChild<QTableView *>(QStringLiteral("startupTable"));
    auto *remove = dialog.findChild<QPushButton *>(QStringLiteral("startupRemove"));
    const auto *feedback = dialog.findChild<QLabel *>(QStringLiteral("startupFeedback"));
    QVERIFY(table && remove && feedback);
    auto *model = table->model();
    QTRY_COMPARE(model->rowCount(), 5);
    table->sortByColumn(0, Qt::DescendingOrder);
    table->selectAll();
    remove->click();
    const auto confirmation = [&dialog] {
        return dialog.findChild<QMessageBox *>(QStringLiteral("startupConfirmRemove"));
    };
    QTRY_VERIFY(confirmation());
    QVERIFY(confirmation()->text().contains(
        QStringLiteral("Готово к удалению: 3. Пропущено: 1. Ошибок: 1.")));
    QVERIFY(confirmation()->detailedText().contains(QStringLiteral("Alpha — Готова к удалению")));
    QVERIFY(confirmation()->detailedText().contains(QStringLiteral("Charlie — Запись изменилась")));
    QVERIFY(confirmation()->detailedText().contains(QStringLiteral("Echo — Пропущено")));
    QCOMPARE(manager->previews(), (QStringList{QStringLiteral("Delta"), QStringLiteral("Charlie"),
                                               QStringLiteral("Bravo"), QStringLiteral("Alpha")}));
    QVERIFY(manager->removals().isEmpty());
    auto *submit = confirmation()->findChild<QPushButton *>(QStringLiteral("startupConfirmSubmit"));
    QVERIFY(submit);
    submit->click();
    QTRY_COMPARE(model->rowCount(), 3);
    QCOMPARE(manager->removals(), (QStringList{QStringLiteral("Delta"), QStringLiteral("Bravo"),
                                               QStringLiteral("Alpha")}));
    QCOMPARE(model->index(0, 0).data().toString(), QStringLiteral("Echo"));
    QCOMPARE(model->index(1, 0).data().toString(), QStringLiteral("Charlie"));
    QCOMPARE(model->index(2, 0).data().toString(), QStringLiteral("Bravo"));
    QVERIFY(feedback->text().contains(QStringLiteral("Выполнено: 2. Пропущено: 1. Ошибок: 2.")));
}

void StartupDialogTest::stopsBatchAfterCurrentEntryWithoutRollingBack()
{
    auto manager = std::make_shared<BatchStartupManager>();
    manager->pauseToggle = true;
    StartupDialog dialog(manager);
    auto *table = dialog.findChild<QTableView *>(QStringLiteral("startupTable"));
    auto *enable = dialog.findChild<QPushButton *>(QStringLiteral("startupEnable"));
    auto *stop = dialog.findChild<QPushButton *>(QStringLiteral("startupCancel"));
    const auto *feedback = dialog.findChild<QLabel *>(QStringLiteral("startupFeedback"));
    QVERIFY(table && enable && stop && feedback);
    const auto *model = table->model();
    QTRY_COMPARE(model->rowCount(), 5);
    table->selectAll();
    enable->click();
    QTRY_VERIFY(manager->waitingForStop.load());
    QVERIFY(stop->isEnabled());
    stop->click();
    manager->resumeWorker.release();
    QTRY_VERIFY(feedback->text().contains(QStringLiteral("Операция остановлена")));
    QVERIFY(feedback->text().contains(QStringLiteral("Выполнено: 2. Пропущено: 3. Ошибок: 0.")));
    QCOMPARE(manager->toggles(), (QStringList{QStringLiteral("Alpha"), QStringLiteral("Charlie")}));
    QCOMPARE(model->index(0, 2).data().toString(), QStringLiteral("Включено"));
    QCOMPARE(model->index(2, 2).data().toString(), QStringLiteral("Включено"));
    QCOMPARE(model->index(3, 2).data().toString(), QStringLiteral("Отключено"));
}

void StartupDialogTest::stoppingRemovalPreviewNeverStartsRemoval()
{
    auto manager = std::make_shared<BatchStartupManager>();
    manager->pausePreview = true;
    StartupDialog dialog(manager);
    auto *table = dialog.findChild<QTableView *>(QStringLiteral("startupTable"));
    auto *remove = dialog.findChild<QPushButton *>(QStringLiteral("startupRemove"));
    auto *stop = dialog.findChild<QPushButton *>(QStringLiteral("startupCancel"));
    const auto *feedback = dialog.findChild<QLabel *>(QStringLiteral("startupFeedback"));
    QVERIFY(table && remove && stop && feedback);
    QTRY_COMPARE(table->model()->rowCount(), 5);
    table->selectAll();
    remove->click();
    QTRY_VERIFY(manager->waitingForStop.load());
    QVERIFY(stop->isEnabled());
    stop->click();
    manager->resumeWorker.release();
    QTRY_VERIFY(feedback->text().contains(QStringLiteral("Проверка остановлена")));
    QVERIFY(!dialog.findChild<QMessageBox *>(QStringLiteral("startupConfirmRemove")));
    QVERIFY(manager->removals().isEmpty());
    QCOMPARE(manager->previews(), (QStringList{QStringLiteral("Alpha"), QStringLiteral("Bravo"),
                                               QStringLiteral("Charlie")}));
    QCOMPARE(table->model()->rowCount(), 5);
}

QTEST_MAIN(StartupDialogTest)
#include "tst_startupdialog.moc"
