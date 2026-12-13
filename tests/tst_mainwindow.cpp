// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file tst_mainwindow.cpp
 * @brief Проверка списка программ в главном окне.
 */

#include "mainwindow.h"

#include "programfilterproxy.h"
#include "programlistloader.h"
#include "programlistmodel.h"

#include <QLabel>
#ifdef Q_OS_LINUX
#include "linuxbackend.h"
#endif
#include <QLineEdit>
#include <QRadioButton>
#include <QScopedPointer>
#include <QSignalSpy>
#include <QStackedWidget>
#include <QTableView>

#include <QtTest>

namespace electroclean {

/**
 * @brief Проверяет, что окно показывает список и фильтрует его.
 */
class MainWindowTest : public QObject
{
    Q_OBJECT

private slots:
#ifdef Q_OS_LINUX
    /** @brief Заглушка Linux завершает чтение без ошибок и без фиктивных записей. */
    void linuxCatalog_emptyUntilImplemented()
    {
        LinuxBackend backend;
        QString warning;
        QVERIFY(backend.loadPrograms(std::atomic_bool{false}, warning).isEmpty());
        QVERIFY(warning.isEmpty());
    }
#endif

    /** @brief Загрузка списка сменяет экран ожидания на таблицу. */
    void showsTableAfterLoading();

    /** @brief Строка поиска сужает таблицу по мере ввода. */
    void searchNarrowsTheTable();

    /** @brief Переключатель групп показывает только выбранную группу. */
    void groupSwitchChangesRows();

private:
    /**
     * @brief Источник списка, который ничего не читает.
     *
     * Тесту окна настоящий реестр не нужен: данные он передаёт напрямую, а фоновое
     * чтение только мешало бы, завершаясь уже после уничтожения окна.
     */
    class EmptyBackend : public IPlatformBackend
    {
    public:
        QList<InstalledProgram> installedPrograms() const override { return {}; }
    };

    /** @brief Окно с пустым источником списка для тестов. Владение у вызывающего. */
    MainWindow *testWindow()
    {
        auto *window = new MainWindow(nullptr, new EmptyBackend);
        // Конструктор запускает чтение списка. Дожидаемся его здесь, чтобы к концу
        // теста в пуле потоков не оставалось задачи, обращающейся к окну.
        QSignalSpy loaded(window->m_loader, &ProgramListLoader::loaded);
        loaded.wait(5000);
        return window;
    }
    void loadInto(electroclean::MainWindow &window,
                  const QList<electroclean::InstalledProgram> &programs);
};

void MainWindowTest::loadInto(MainWindow &window, const QList<InstalledProgram> &programs)
{
    window.showPrograms(programs);
}

void MainWindowTest::showsTableAfterLoading()
{
    QScopedPointer<MainWindow> window(testWindow());

    // testWindow() дожидается фоновой загрузки, поэтому таблица уже на экране.
    auto *pages = window->findChild<QStackedWidget *>(QStringLiteral("pages"));
    QVERIFY(pages != nullptr);
    QCOMPARE(pages->currentWidget()->objectName(), QStringLiteral("programTable"));

    InstalledProgram program;
    program.name = QStringLiteral("Редактор");
    program.group = ProgramGroup::Applications;
    loadInto(*window, {program});

    QCOMPARE(pages->currentWidget()->objectName(), QStringLiteral("programTable"));
    QCOMPARE(window->m_programTable->model()->rowCount(), 1);
}

void MainWindowTest::searchNarrowsTheTable()
{
    InstalledProgram editor;
    editor.name = QStringLiteral("Редактор");
    editor.publisher = QStringLiteral("Пример");
    editor.group = ProgramGroup::Applications;

    InstalledProgram player;
    player.name = QStringLiteral("Проигрыватель");
    player.group = ProgramGroup::Applications;

    QScopedPointer<MainWindow> window(testWindow());
    loadInto(*window, {editor, player});

    auto *search = window->findChild<QLineEdit *>(QStringLiteral("searchField"));
    QVERIFY(search != nullptr);

    search->setText(QStringLiteral("редак"));
    QCOMPARE(window->m_programTable->model()->rowCount(), 1);

    search->clear();
    QCOMPARE(window->m_programTable->model()->rowCount(), 2);
}

void MainWindowTest::groupSwitchChangesRows()
{
    InstalledProgram application;
    application.name = QStringLiteral("Редактор");
    application.group = ProgramGroup::Applications;

    InstalledProgram component;
    component.name = QStringLiteral("Среда выполнения");
    component.group = ProgramGroup::System;

    QScopedPointer<MainWindow> window(testWindow());
    loadInto(*window, {application, component});
    QCOMPARE(window->m_programTable->model()->rowCount(), 1);

    auto *systemGroup = window->findChild<QRadioButton *>(QStringLiteral("groupSystem"));
    QVERIFY(systemGroup != nullptr);
    systemGroup->setChecked(true);

    QCOMPARE(window->m_programTable->model()->rowCount(), 1);
    const QModelIndex name =
        window->m_programTable->model()->index(0, static_cast<int>(ProgramColumn::Name));
    QCOMPARE(window->m_programTable->model()->data(name).toString(),
             QStringLiteral("Среда выполнения"));
}

} // namespace electroclean

QTEST_MAIN(electroclean::MainWindowTest)
#include "tst_mainwindow.moc"
