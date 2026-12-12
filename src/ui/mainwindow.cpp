// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file mainwindow.cpp
 * @brief Главное окно со списком установленных программ.
 */

#include "mainwindow.h"

#include "aboutdialog.h"
#include "programfilterproxy.h"
#include "programlistloader.h"
#include "programlistmodel.h"

#ifdef Q_OS_WIN
#include "windowsbackend.h"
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
#include <QMenuBar>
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

    buildUi();

    const QSettings settings;
    const QByteArray geometry = settings.value(QStringLiteral("mainWindow/geometry")).toByteArray();
    if (geometry.isEmpty() || !restoreGeometry(geometry))
        resize(1080, 680);

    m_loader = new ProgramListLoader(m_backend.data(), this);
    // Соединение через указатель на метод молча не срабатывает: у сигнала и
    // слота параметр — список из другого пространства имён, и метатип не
    // сопоставляется. Лямбда связывает их напрямую.
    connect(m_loader, &ProgramListLoader::loaded, this,
            [this](const QList<InstalledProgram> &programs) { showPrograms(programs); });
    m_loader->load();
}

void MainWindow::buildUi()
{
    auto *aboutAction = new QAction(tr("О программе..."), this);
    aboutAction->setObjectName(QStringLiteral("actionAbout"));
    connect(aboutAction, &QAction::triggered, this, &MainWindow::showAbout);

    auto *quitAction = new QAction(tr("Выход"), this);
    quitAction->setObjectName(QStringLiteral("actionQuit"));
    quitAction->setShortcut(QKeySequence::Quit);
    connect(quitAction, &QAction::triggered, this, &QWidget::close);

    auto *programMenu = menuBar()->addMenu(tr("Программа"));
    programMenu->setObjectName(QStringLiteral("menuProgram"));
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
    m_programTable->horizontalHeader()->setStretchLastSection(true);
    m_programTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    m_programTable->sortByColumn(static_cast<int>(ProgramColumn::Name), Qt::AscendingOrder);

    connect(m_searchField, &QLineEdit::textChanged, m_filterProxy,
            &ProgramFilterProxy::setFilterText);
    connect(m_filterProxy, &QSortFilterProxyModel::modelReset, this, [this] {
        statusBar()->showMessage(tr("Показано: %1").arg(m_filterProxy->rowCount()));
    });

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

    statusBar()->showMessage(tr("Чтение списка..."));
}

void MainWindow::applyGroup(ProgramGroup group)
{
    m_filterProxy->setGroup(group);
    statusBar()->showMessage(tr("Показано: %1").arg(m_filterProxy->rowCount()));
}

void MainWindow::showPrograms(const QList<InstalledProgram> &programs)
{
    m_programModel->setPrograms(programs);
    m_pages->setCurrentWidget(m_programTable);
    statusBar()->showMessage(tr("Показано: %1").arg(m_filterProxy->rowCount()));
}

void MainWindow::showAbout()
{
    AboutDialog dialog(this);
    dialog.exec();
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    QSettings settings;
    settings.setValue(QStringLiteral("mainWindow/geometry"), saveGeometry());
    QMainWindow::closeEvent(event);
}

} // namespace electroclean
