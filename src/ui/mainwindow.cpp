// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file mainwindow.cpp
 * @brief Главное окно со списком установленных программ.
 */

#include "mainwindow.h"

#include "aboutdialog.h"
#include "programactions.h"
#include "programfilterproxy.h"
#include "programlistloader.h"
#include "programlistmodel.h"
#include "quarantinedialog.h"

#ifdef Q_OS_WIN
#include "startupdialog.h"
#include "windowsbackend.h"
#include "windowsstartupmanager.h"
#else
#include "linuxbackend.h"
#endif

#include <QAction>
#include <QApplication>
#include <QButtonGroup>
#include <QCloseEvent>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QProgressBar>
#include <QSet>
#include <QStyle>
#include <QtConcurrentRun>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QStatusBar>
#include <QStackedWidget>
#include <QTableView>
#include <QVBoxLayout>
#include <QWidget>

namespace electroclean {

namespace {

/**
 * @brief Создаёт платформенный источник списка программ.
 * @return Бэкенд текущей системы. Владение переходит вызывающему.
 */
IPlatformBackend *createBackend()
{
#ifdef Q_OS_WIN
    return new WindowsBackend;
#else
    return new LinuxBackend;
#endif
}

} // namespace

MainWindow::MainWindow(QWidget *parent, IPlatformBackend *backend)
    : QMainWindow(parent), m_backend(backend ? backend : createBackend())
{
    setObjectName(QStringLiteral("mainWindow"));
    setWindowTitle(QApplication::applicationName());

    m_loader = new ProgramListLoader(m_backend.data(), this);
    buildUi();

    const QSettings settings;
    const QByteArray geometry = settings.value(QStringLiteral("mainWindow/geometry")).toByteArray();
    if (geometry.isEmpty() || !restoreGeometry(geometry))
        resize(1080, 680);

    connect(m_loader, &ProgramListLoader::loaded, this, &MainWindow::showPrograms);
    connect(m_loader, &ProgramListLoader::cancelled, this, [this] {
        m_pages->setCurrentWidget(m_programTable);
        m_progress->hide();
        m_refresh->setEnabled(true);
        statusBar()->showMessage(tr("Чтение отменено"));
    });
    refreshPrograms();
}

MainWindow::~MainWindow()
{
    if (m_icons)
        m_icons->cancel();
    /** QObject удалил бы дочерний загрузчик уже после освобождения m_backend. */
    delete m_loader;
}

void MainWindow::buildUi()
{
    auto *aboutAction = new QAction(tr("О программе..."), this);
    aboutAction->setObjectName(QStringLiteral("actionAbout"));
    connect(aboutAction, &QAction::triggered, this, &MainWindow::showAbout);

    auto *quarantineAction = new QAction(tr("Карантин…"), this);
    quarantineAction->setObjectName(QStringLiteral("actionQuarantine"));
    connect(quarantineAction, &QAction::triggered, this, &MainWindow::showQuarantine);

    auto *quitAction = new QAction(tr("Выход"), this);
    quitAction->setObjectName(QStringLiteral("actionQuit"));
    quitAction->setShortcut(QKeySequence::Quit);
    connect(quitAction, &QAction::triggered, this, &QWidget::close);

    auto *programMenu = menuBar()->addMenu(tr("Программа"));
    programMenu->setObjectName(QStringLiteral("menuProgram"));
    m_refresh = programMenu->addAction(tr("Обновить список"));
    m_refresh->setObjectName(QStringLiteral("actionRefresh"));
    m_refresh->setShortcut(QKeySequence(Qt::Key_F5));
    connect(m_refresh, &QAction::triggered, this, &MainWindow::refreshPrograms);
#ifdef Q_OS_WIN
    auto *startupAction = programMenu->addAction(tr("Автозагрузка…"));
    startupAction->setObjectName(QStringLiteral("actionStartup"));
    connect(startupAction, &QAction::triggered, this, [this] {
        StartupDialog dialog(std::make_shared<WindowsStartupManager>(), this);
        dialog.exec();
    });
#endif
    programMenu->addAction(quarantineAction);
    programMenu->addSeparator();
    programMenu->addAction(aboutAction);
    programMenu->addSeparator();
    programMenu->addAction(quitAction);

    m_searchField = new QLineEdit;
    m_searchField->setObjectName(QStringLiteral("searchField"));
    m_searchField->setPlaceholderText(tr("Поиск по имени, издателю или версии"));
    m_searchField->setClearButtonEnabled(true);

    m_programModel = new ProgramListModel(this);
    m_filterProxy = new ProgramFilterProxy(this);
    m_filterProxy->setSourceModel(m_programModel);

    m_programTable = new QTableView;
    m_programTable->setObjectName(QStringLiteral("programTable"));
    m_programTable->setModel(m_filterProxy);
    m_programTable->setSortingEnabled(true);
    m_programTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_programTable->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_programTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_programTable->setAlternatingRowColors(true);
    m_programTable->setShowGrid(false);
    m_programTable->verticalHeader()->setVisible(false);
    m_programTable->setIconSize(QSize(20, 20));
    m_programModel->setDefaultIcons(style()->standardIcon(QStyle::SP_ComputerIcon),
                                    style()->standardIcon(QStyle::SP_DialogApplyButton));
    configureColumns();
    auto *actions =
        new ProgramActions(m_programTable, m_filterProxy, m_programModel, m_backend.data());
    connect(actions, &ProgramActions::programListChanged, this, &MainWindow::refreshPrograms);

    connect(m_searchField, &QLineEdit::textChanged, m_filterProxy,
            &ProgramFilterProxy::setFilterText);
    connect(m_searchField, &QLineEdit::textChanged, this, &MainWindow::updateCount);

    auto *loadingLabel = new QLabel(tr("Чтение списка установленных программ..."));
    loadingLabel->setObjectName(QStringLiteral("loadingLabel"));
    loadingLabel->setAlignment(Qt::AlignCenter);

    m_pages = new QStackedWidget;
    m_pages->setObjectName(QStringLiteral("pages"));
    m_pages->addWidget(loadingLabel);
    m_pages->addWidget(m_programTable);

    // Переключатель групп внизу окна. Каждая кнопка показывает одну группу.
    auto *groupBar = new QWidget;
    groupBar->setObjectName(QStringLiteral("groupBar"));
    auto *groupLayout = new QHBoxLayout(groupBar);
    groupLayout->setContentsMargins(0, 0, 0, 0);

    struct GroupButton
    {
        const char *objectName;
        const char *text;
        ProgramGroup group;
    };
    const GroupButton groupButtons[] = {
        {"groupApplications", QT_TR_NOOP("Приложения"), ProgramGroup::Applications},
        {"groupSystem", QT_TR_NOOP("Системные"), ProgramGroup::System},
        {"groupHidden", QT_TR_NOOP("Скрытые"), ProgramGroup::Hidden},
        {"groupStore", QT_TR_NOOP("Microsoft Store"), ProgramGroup::Store},
    };

    auto *groupSelector = new QButtonGroup(this);
    for (const GroupButton &groupButton : groupButtons) {
        auto *button = new QRadioButton(tr(groupButton.text));
        button->setObjectName(QString::fromLatin1(groupButton.objectName));
        groupSelector->addButton(button);
        groupLayout->addWidget(button);
        connect(button, &QRadioButton::toggled, this,
                [this, group = groupButton.group](bool checked) {
                    if (checked)
                        applyGroup(group);
                });
    }
    groupLayout->addStretch();
    if (QAbstractButton *first = groupSelector->buttons().value(0))
        first->setChecked(true);

    auto *central = new QWidget;
    auto *layout = new QVBoxLayout(central);
    layout->addWidget(m_searchField);
    layout->addWidget(m_pages, 1);
    layout->addWidget(groupBar);
    setCentralWidget(central);

    m_progress = new QWidget(statusBar());
    auto *progressLayout = new QHBoxLayout(m_progress);
    progressLayout->setContentsMargins(0, 0, 0, 0);
    auto *busy = new QProgressBar(m_progress);
    busy->setRange(0, 0);
    auto *cancel = new QPushButton(tr("Отмена"), m_progress);
    cancel->setObjectName(QStringLiteral("cancelLoading"));
    connect(cancel, &QPushButton::clicked, m_loader, &ProgramListLoader::cancel);
    progressLayout->addWidget(busy);
    progressLayout->addWidget(cancel);
    statusBar()->addPermanentWidget(m_progress);
}

void MainWindow::configureColumns()
{
    auto *header = m_programTable->horizontalHeader();
    header->setSectionsMovable(true);
    header->setSectionResizeMode(QHeaderView::Interactive);
    m_programTable->sortByColumn(static_cast<int>(ProgramColumn::Name), Qt::AscendingOrder);
    header->resizeSection(static_cast<int>(ProgramColumn::Name), 260);
    header->resizeSection(static_cast<int>(ProgramColumn::Publisher), 170);
    header->resizeSection(static_cast<int>(ProgramColumn::InstallLocation), 230);
    const auto state = QSettings().value(QStringLiteral("mainWindow/programHeader")).toByteArray();
    if (!state.isEmpty() && header->restoreState(state)) {
        header->showSection(static_cast<int>(ProgramColumn::Name));
        m_programTable->sortByColumn(header->sortIndicatorSection(), header->sortIndicatorOrder());
    }
    auto *menu = menuBar()->addMenu(tr("Столбцы"));
    for (int column = 0; column < header->count(); ++column) {
        auto *action =
            menu->addAction(m_programModel->headerData(column, Qt::Horizontal).toString());
        action->setObjectName(QStringLiteral("column%1").arg(column));
        action->setCheckable(true);
        action->setChecked(!header->isSectionHidden(column));
        action->setEnabled(column != static_cast<int>(ProgramColumn::Name));
        connect(action, &QAction::toggled, header,
                [header, column](bool visible) { header->setSectionHidden(column, !visible); });
    }
    header->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(header, &QHeaderView::customContextMenuRequested, menu,
            [header, menu](const QPoint &point) {
                menu->popup(header->viewport()->mapToGlobal(point));
            });
}

void MainWindow::refreshPrograms()
{
    m_refresh->setEnabled(false);
    m_progress->show();
    statusBar()->showMessage(tr("Чтение списка..."));
    m_loader->load();
}

void MainWindow::updateCount()
{
    if (!m_refresh->isEnabled())
        return;
    QString message = tr("Показано: %1").arg(m_filterProxy->rowCount());
    if (!m_loader->warning().isEmpty())
        message +=
            tr(". Не удалось прочитать часть пакетов Microsoft Store: %1").arg(m_loader->warning());
    statusBar()->showMessage(message);
}

void MainWindow::applyGroup(ProgramGroup group)
{
    m_filterProxy->setGroup(group);
    updateCount();
}

void MainWindow::showPrograms(const QList<InstalledProgram> &programs)
{
    /** В разных ветках Uninstall нередко встречаются одноимённые ключи. */
    const auto identity = [](const InstalledProgram &program) -> QString {
        if (!program.registryPath.isEmpty())
            return program.registryPath;
        if (program.identifier.isEmpty())
            return {};
        return program.source + QLatin1Char(':') + program.identifier;
    };
    auto *selection = m_programTable->selectionModel();
    QSet<QString> selected;
    QString current;
    const auto rows = selection->selectedRows();
    for (const auto &row : rows) {
        const auto program = m_programModel->programAt(m_filterProxy->mapToSource(row).row());
        if (!program)
            continue;
        const QString key = identity(*program);
        if (!key.isEmpty())
            selected.insert(key);
        if (row.row() == selection->currentIndex().row())
            current = key;
    }
    m_programModel->setPrograms(programs);
    m_pages->setCurrentWidget(m_programTable);
    QItemSelection restored;
    QModelIndex active;
    for (int row = 0; !selected.isEmpty() && row < m_programModel->rowCount(); ++row) {
        const auto key = identity(programs.at(row));
        if (!selected.contains(key))
            continue;
        const auto index = m_filterProxy->mapFromSource(m_programModel->index(row, 0));
        if (!index.isValid())
            continue;
        restored.select(index, index);
        if (!active.isValid() || key == current)
            active = index;
    }
    selection->select(restored, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    if (active.isValid()) {
        selection->setCurrentIndex(active, QItemSelectionModel::NoUpdate);
        m_programTable->scrollTo(active);
    }
    m_progress->hide();
    m_refresh->setEnabled(true);
    updateCount();
    loadIcons(programs);
}

void MainWindow::loadIcons(const QList<InstalledProgram> &programs)
{
#ifdef Q_OS_WIN
    if (m_icons) {
        m_icons->cancel();
        delete m_icons;
    }
    using RowImage = QPair<int, QImage>;
    m_icons = new QFutureWatcher<RowImage>(this);
    connect(m_icons, &QFutureWatcherBase::resultReadyAt, this, [this](int index) {
        const auto result = m_icons->resultAt(index);
        m_programModel->setProgramIcon(result.first, QIcon(QPixmap::fromImage(result.second)));
    });
    /** Задача владеет снимком записей и не обращается к окну. */
    m_icons->setFuture(QtConcurrent::run([programs](QPromise<RowImage> &promise) {
        for (int row = 0; row < programs.size() && !promise.isCanceled(); ++row) {
            const auto &path = programs.at(row).iconPath;
            if (path.isEmpty())
                continue;
            const auto image = readWindowsIcon(path);
            if (!image.isNull())
                promise.addResult(RowImage{row, image});
        }
    }));
#else
    Q_UNUSED(programs)
#endif
}

void MainWindow::showAbout()
{
    AboutDialog dialog(this);
    dialog.exec();
}

void MainWindow::showQuarantine()
{
    QuarantineDialog dialog(this);
    dialog.exec();
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    QSettings settings;
    settings.setValue(QStringLiteral("mainWindow/geometry"), saveGeometry());
    settings.setValue(QStringLiteral("mainWindow/programHeader"),
                      m_programTable->horizontalHeader()->saveState());
    QMainWindow::closeEvent(event);
}

} // namespace electroclean
