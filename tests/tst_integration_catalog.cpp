// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file tst_integration_catalog.cpp
 * @brief Сквозные проверки каталога с подставным источником программ.
 */

#include "mainwindow.h"
#include "programactions.h"
#include "programlistloader.h"

#include <QAction>
#include <QDesktopServices>
#include <QDialog>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QRadioButton>
#include <QScopeGuard>
#include <QSettings>
#include <QStatusBar>
#include <QTableView>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrlQuery>
#include <QtTest>

namespace electroclean {

/** @brief Возвращает записи в порядке, отличном от видимого в таблице. */
class CatalogBackend final : public IPlatformBackend
{
public:
    /** @brief Путь к тестовому логотипу, созданному до запуска загрузчика. */
    QString iconPath;

    /** @brief Читает очередную версию каталога. @return Тестовые программы. */
    QList<InstalledProgram> installedPrograms() const override
    {
        InstalledProgram player;
        player.name = QStringLiteral("Zulu");
        player.identifier = QStringLiteral("player");
        player.source = QStringLiteral("registry");
        player.publisher = QStringLiteral("Studio");
        player.version = QString::number(++m_generation);
        InstalledProgram editor = player;
        editor.identifier = QStringLiteral("editor");
        editor.name = m_generation == 1 ? QStringLiteral("Alpha") : QStringLiteral("Zulu Pro");
        InstalledProgram store;
        store.name = QStringLiteral("Store App");
        store.source = QStringLiteral("appx");
        store.iconPath = iconPath;
        store.identifier = QStringLiteral("package");
        store.group = ProgramGroup::Store;
        return {player, editor, store};
    }

private:
    mutable int m_generation = 0;
};

/** @brief Две записи с одинаковым именем подраздела в разных ветках Uninstall. */
class RegistryFixture final : public IPlatformBackend
{
public:
    QString installationDirectory;
    mutable QString openedKey; /**< Получатель команды вместо запуска внешнего редактора. */

    /** @copydoc IPlatformBackend::installedPrograms */
    QList<InstalledProgram> installedPrograms() const override
    {
        InstalledProgram local;
        local.name = QStringLiteral("Редактор C++");
        local.identifier = QStringLiteral("Editor");
        local.registryPath = QStringLiteral("HKCU\\Uninstall\\Editor");
        local.installLocation = installationDirectory;
        local.uninstallString = QStringLiteral("remove.exe /x");
        local.installDate = QDate(2025, 1, 2);
        local.isTracked = true;
        local.sizeBytes = 2048;
        InstalledProgram common = local;
        common.name = QStringLiteral("Среда");
        common.registryPath = QStringLiteral("HKLM\\Uninstall\\Editor");
        return {common, local};
    }

    /** @copydoc IPlatformBackend::loadPrograms */
    QList<InstalledProgram> loadPrograms(const std::atomic_bool &cancelled,
                                         QString &warning) const override
    {
        warning = QStringLiteral("Часть пакетов недоступна");
        return cancelled ? QList<InstalledProgram>{} : installedPrograms();
    }

    /** @copydoc IPlatformBackend::openRegistryKey */
    bool openRegistryKey(const QString &path) const override
    {
        openedKey = path;
        return true;
    }
};

/** @brief Проверяет загрузку, выбор строк, команды таблицы и сохранение вида. */
class CatalogIntegrationTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(m_settings.isValid());
        QCoreApplication::setOrganizationName(QStringLiteral("ElectroCleanTest"));
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settings.path());
    }

    void init() { QSettings().clear(); }

    void refresh_preservesFilteredSelectionByIdentity()
    {
        MainWindow window(nullptr, new CatalogBackend);
        auto *table = window.findChild<QTableView *>();
        auto *refresh = window.findChild<QAction *>(QStringLiteral("actionRefresh"));
        QVERIFY(refresh);
        QTRY_COMPARE(table->model()->rowCount(), 2);
        auto *search = window.findChild<QLineEdit *>();
        search->setText(QStringLiteral("alpha"));
        QCOMPARE(window.statusBar()->currentMessage(), QStringLiteral("Показано: 1"));
        search->setText(QStringLiteral("Studio"));
        table->selectRow(0);
        QCOMPARE(table->currentIndex().data().toString(), QStringLiteral("Alpha"));
        QSignalSpy loaded(window.findChild<ProgramListLoader *>(), &ProgramListLoader::loaded);
        refresh->trigger();
        QVERIFY(!refresh->isEnabled());
        QTRY_COMPARE(loaded.count(), 1);
        QCOMPARE(table->selectionModel()->selectedRows().size(), 1);
        QCOMPARE(table->currentIndex().data().toString(), QStringLiteral("Zulu Pro"));
        QCOMPARE(search->text(), QStringLiteral("Studio"));
        QVERIFY(refresh->isEnabled());
    }

    /** @brief После фильтрации мастер получает все строки в порядке таблицы. */
    void actions_batchPreservesOrder()
    {
        MainWindow window(nullptr, new CatalogBackend);
        auto *table = window.findChild<QTableView *>();
        QTRY_COMPARE(table->model()->rowCount(), 2);
        window.findChild<QLineEdit *>()->setText(QStringLiteral("Studio"));
        table->selectAll();
        auto *force = window.findChild<QAction *>(QStringLiteral("actionForceUninstall"));
        QVERIFY(force->isEnabled());
        QCOMPARE(force->shortcut(), QKeySequence(Qt::SHIFT | Qt::Key_Delete));
        bool correct = false;
        QTimer::singleShot(0, &window, [&correct] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog)
                return;
            auto *list = dialog->findChild<QListWidget *>(QStringLiteral("batchPrograms"));
            correct = list && list->count() == 2 &&
                      list->item(0)->text().contains(QStringLiteral("Alpha")) &&
                      list->item(1)->text().contains(QStringLiteral("Zulu"));
            dialog->reject();
        });
        force->trigger();
        QVERIFY(correct);
    }

    void actions_followSelectionAndSource()
    {
        MainWindow window(nullptr, new CatalogBackend);
        auto *table = window.findChild<QTableView *>();
        QTRY_COMPARE(table->model()->rowCount(), 2);
        auto *properties = window.findChild<QAction *>(QStringLiteral("actionProperties"));
        QVERIFY(properties);
        QVERIFY(!properties->isEnabled());
        table->selectRow(0);
        QVERIFY(properties->isEnabled());
        properties->trigger();
        auto *dialog = window.findChild<QDialog *>(QStringLiteral("programProperties"));
        QVERIFY(dialog);
        QCOMPARE(dialog->windowTitle(), QStringLiteral("Свойства: Alpha"));
        auto *form = dialog->findChild<QFormLayout *>();
        QVERIFY(form);
        QVERIFY(form->parentWidget());
        QCOMPARE(form->parentWidget()->layout(), form);
        QSignalSpy destroyedForm(form, &QObject::destroyed);
        dialog->close();
        QTRY_COMPARE(destroyedForm.count(), 1);
        table->selectAll();
        QVERIFY(!properties->isEnabled());
        window.findChild<QRadioButton *>(QStringLiteral("groupStore"))->click();
        QCOMPARE(table->model()->rowCount(), 1);
        table->selectRow(0);
        QVERIFY(properties->isEnabled());
        for (const auto &name :
             {QStringLiteral("actionRegistry"), QStringLiteral("actionFolder"),
              QStringLiteral("actionUninstall"), QStringLiteral("actionForceUninstall"),
              QStringLiteral("actionCopyCommand")}) {
            auto *action = window.findChild<QAction *>(name);
            QVERIFY(action);
            QVERIFY(!action->isEnabled());
        }
    }

    void copy_respectsDisplayOrderAndFilter()
    {
        MainWindow window(nullptr, new CatalogBackend);
        auto *table = window.findChild<QTableView *>();
        auto *actions = window.findChild<ProgramActions *>();
        QVERIFY(actions);
        QTRY_COMPARE(table->model()->rowCount(), 2);
        QVERIFY(actions->selectionText().isEmpty());
        table->selectAll();
        QCOMPARE(actions->selectionText(QStringLiteral("Name")), QStringLiteral("Alpha\nZulu"));
        QVERIFY(actions->selectionText().contains(QStringLiteral("Издатель: Studio")));
        table->sortByColumn(0, Qt::DescendingOrder);
        QCOMPARE(actions->selectionText(QStringLiteral("Name")), QStringLiteral("Zulu\nAlpha"));
        window.findChild<QLineEdit *>()->setText(QStringLiteral("Alpha"));
        table->selectRow(0);
        QCOMPARE(actions->selectionText(QStringLiteral("Name")), QStringLiteral("Alpha"));
        QCOMPARE(actions->selectionText(QStringLiteral("Version")), QStringLiteral("1"));
        QCOMPARE(actions->selectionText(QStringLiteral("Publisher")), QStringLiteral("Studio"));
        QVERIFY(actions->selectionText(QStringLiteral("Path")).isEmpty());
        QVERIFY(actions->selectionText(QStringLiteral("Command")).isEmpty());
    }

    /** @brief После F5 совпадение имён ключей HKCU и HKLM не расширяет выделение. */
    void refresh_keepsDistinctRegistryPathsAndReportsPartialLoad()
    {
        MainWindow window(nullptr, new RegistryFixture);
        auto *table = window.findChild<QTableView *>();
        QTRY_COMPARE(table->model()->rowCount(), 2);
        QVERIFY(window.statusBar()->currentMessage().contains(
            QStringLiteral("Часть пакетов недоступна")));
        table->selectRow(0);
        QCOMPARE(table->currentIndex().data().toString(), QStringLiteral("Редактор C++"));
        QSignalSpy loaded(window.findChild<ProgramListLoader *>(), &ProgramListLoader::loaded);
        window.findChild<QAction *>(QStringLiteral("actionRefresh"))->trigger();
        QTRY_COMPARE(loaded.count(), 1);
        QCOMPARE(table->selectionModel()->selectedRows().size(), 1);
        QCOMPARE(table->currentIndex().data().toString(), QStringLiteral("Редактор C++"));
        auto *actions = window.findChild<ProgramActions *>();
        QVERIFY(actions);
        const auto text = actions->selectionText();
        QVERIFY(text.contains(QStringLiteral("HKCU\\Uninstall\\Editor")));
        QVERIFY(!text.contains(QStringLiteral("HKLM\\Uninstall\\Editor")));
        QVERIFY(text.contains(QStringLiteral("2025-01-02")));
        QCOMPARE(actions->selectionText(QStringLiteral("Command")),
                 QStringLiteral("remove.exe /x"));
    }

    /** @brief Команды передают каталог и поисковый запрос без запуска браузера или проводника. */
    void actions_routeUrlsToSelectedProgram()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        auto *backend = new RegistryFixture;
        backend->installationDirectory = directory.path();
        MainWindow window(nullptr, backend);
        auto *table = window.findChild<QTableView *>();
        QTRY_COMPARE(table->model()->rowCount(), 2);
        table->selectRow(0);
        QDesktopServices::setUrlHandler(QStringLiteral("file"), this, "captureUrl");
        QDesktopServices::setUrlHandler(QStringLiteral("https"), this, "captureUrl");
        const auto restoreHandlers = qScopeGuard([] {
            QDesktopServices::unsetUrlHandler(QStringLiteral("file"));
            QDesktopServices::unsetUrlHandler(QStringLiteral("https"));
        });
        auto *folder = window.findChild<QAction *>(QStringLiteral("actionFolder"));
        auto *search = window.findChild<QAction *>(QStringLiteral("actionSearchOnline"));
        QVERIFY(folder && folder->isEnabled());
        QVERIFY(search && search->isEnabled());
        folder->trigger();
        QCOMPARE(m_url, QUrl::fromLocalFile(directory.path()));
        search->trigger();
        QCOMPARE(m_url.scheme(), QStringLiteral("https"));
        QCOMPARE(QUrlQuery(m_url).queryItemValue(QStringLiteral("q"), QUrl::FullyDecoded),
                 QStringLiteral("Редактор C++"));
        QVERIFY(!m_url.toString().contains(directory.path()));
    }

    /** @brief Только явное согласие отправляет выбранный ключ в платформенный бэкенд. */
    void registry_requiresConfirmation()
    {
        auto *backend = new RegistryFixture;
        MainWindow window(nullptr, backend);
        auto *table = window.findChild<QTableView *>();
        QTRY_COMPARE(table->model()->rowCount(), 2);
        table->selectRow(1);
        auto *registry = window.findChild<QAction *>(QStringLiteral("actionRegistry"));
        QVERIFY(registry && registry->isEnabled());
        for (auto answer : {QMessageBox::No, QMessageBox::Yes}) {
            bool prompted = false;
            QTimer::singleShot(0, &window, [answer, &prompted] {
                auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                if (box && box->button(answer)) {
                    prompted = true;
                    box->button(answer)->click();
                }
            });
            registry->trigger();
            QVERIFY(prompted);
            if (answer == QMessageBox::No)
                QVERIFY(backend->openedKey.isEmpty());
            else
                QCOMPARE(backend->openedKey, QStringLiteral("HKLM\\Uninstall\\Editor"));
        }
    }

    /** @brief На пустом месте меню не открывается, на строке выбирается именно эта запись. */
    void contextMenu_targetsClickedRowAndPreservesMultiSelection()
    {
        MainWindow window(nullptr, new CatalogBackend);
        window.show();
        auto *table = window.findChild<QTableView *>();
        QTRY_COMPARE(table->model()->rowCount(), 2);
        auto *menu = window.findChild<QMenu *>(QStringLiteral("programContextMenu"));
        QVERIFY(menu);
        QSignalSpy opened(menu, &QMenu::aboutToShow);
        table->customContextMenuRequested(QPoint(-1, -1));
        QCOMPARE(opened.count(), 0);
        const auto point = table->visualRect(table->model()->index(1, 0)).center();
        table->customContextMenuRequested(point);
        QCOMPARE(opened.count(), 1);
        QCOMPARE(table->currentIndex().data().toString(), QStringLiteral("Zulu"));
        menu->close();
        table->selectAll();
        table->customContextMenuRequested(point);
        QCOMPARE(opened.count(), 2);
        QCOMPARE(table->selectionModel()->selectedRows().size(), 2);
        menu->close();
        auto *column = window.findChild<QAction *>(QStringLiteral("column1"));
        QVERIFY(column && column->parent());
        auto *columnMenu = qobject_cast<QMenu *>(column->parent());
        QVERIFY(columnMenu);
        QSignalSpy columnsOpened(columnMenu, &QMenu::aboutToShow);
        table->horizontalHeader()->customContextMenuRequested(QPoint(2, 2));
        QCOMPARE(columnsOpened.count(), 1);
        columnMenu->close();
    }

    void onlineSearch_escapesQuery()
    {
        const QString name = QStringLiteral("Редактор C++ & a=2 #x?");
        const auto url = ProgramActions::searchUrl(name);
        QCOMPARE(url.scheme(), QStringLiteral("https"));
        QCOMPARE(url.host(), QStringLiteral("www.google.com"));
        QVERIFY(!url.hasFragment());
        const QUrlQuery query(url);
        QCOMPARE(query.queryItems().size(), 1);
        QCOMPARE(query.queryItemValue(QStringLiteral("q"), QUrl::FullyDecoded), name);
    }

#ifdef Q_OS_WIN
    void icons_loadForStoreThroughProxy()
    {
        const auto path = m_settings.filePath(QStringLiteral("test.png"));
        QImage icon(32, 32, QImage::Format_RGB32);
        icon.fill(QColor(13, 61, 110));
        QVERIFY(icon.save(path));
        auto *backend = new CatalogBackend;
        backend->iconPath = path;
        MainWindow window(nullptr, backend);
        auto *table = window.findChild<QTableView *>();
        window.findChild<QRadioButton *>(QStringLiteral("groupStore"))->click();
        QTRY_COMPARE(table->model()->rowCount(), 1);
        const auto iconColor = [table] {
            const auto cell = table->model()->index(0, 0);
            const QIcon current = cell.data(Qt::DecorationRole).value<QIcon>();
            return current.pixmap(16, 16).toImage().pixelColor(8, 8);
        };
        QTRY_COMPARE(iconColor(), QColor(13, 61, 110));
    }
#endif

    void cancellation_keepsOldRowsAndAllowsRetry()
    {
        MainWindow window(nullptr, new CatalogBackend);
        auto *table = window.findChild<QTableView *>();
        auto *loader = window.findChild<ProgramListLoader *>();
        auto *refresh = window.findChild<QAction *>(QStringLiteral("actionRefresh"));
        QVERIFY(loader && refresh);
        QTRY_COMPARE(table->model()->rowCount(), 2);
        QSignalSpy cancelled(loader, &ProgramListLoader::cancelled);
        QSignalSpy loaded(loader, &ProgramListLoader::loaded);
        refresh->trigger();
        loader->load();
        loader->cancel();
        QTRY_COMPARE(cancelled.count(), 1);
        QCOMPARE(loaded.count(), 0);
        QCOMPARE(table->model()->index(0, 0).data().toString(), QStringLiteral("Alpha"));
        QVERIFY(refresh->isEnabled());
        refresh->trigger();
        QTRY_COMPARE(loaded.count(), 1);
        QCOMPARE(cancelled.count(), 1);
        QVERIFY(loader->warning().isEmpty());
        QCOMPARE(table->model()->rowCount(), 2);
    }

    void columns_persistAcrossWindows()
    {
        {
            MainWindow window(nullptr, new CatalogBackend);
            auto *table = window.findChild<QTableView *>();
            auto *column = window.findChild<QAction *>(QStringLiteral("column1"));
            QVERIFY(column);
            column->trigger();
            QVERIFY(table->isColumnHidden(1));
            table->horizontalHeader()->moveSection(2, 0);
            table->setColumnWidth(0, 284);
            window.close();
        }
        MainWindow reopened(nullptr, new CatalogBackend);
        auto *table = reopened.findChild<QTableView *>();
        QVERIFY(table->isColumnHidden(1));
        QCOMPARE(table->horizontalHeader()->visualIndex(2), 0);
        QCOMPARE(table->columnWidth(0), 284);
        QVERIFY(!table->isColumnHidden(0));
    }

private:
    /**
     * @brief Перехватывает адрес, переданный QDesktopServices, не открывая его.
     * @param[in] url Локальный или поисковый адрес из команды таблицы.
     */
    Q_INVOKABLE void captureUrl(const QUrl &url) { m_url = url; }

    QUrl m_url;
    QTemporaryDir m_settings;
};

} // namespace electroclean

QTEST_MAIN(electroclean::CatalogIntegrationTest)
#include "tst_integration_catalog.moc"
