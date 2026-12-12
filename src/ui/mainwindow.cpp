// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file mainwindow.cpp
 * @brief Реализация главного окна.
 */

#include "mainwindow.h"

#include "aboutdialog.h"

#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QLabel>
#include <QMenuBar>
#include <QSettings>
#include <QStatusBar>

namespace electroclean {

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setObjectName(QStringLiteral("mainWindow"));
    setWindowTitle(QApplication::applicationName());

    buildUi();

    // Геометрия прошлого запуска; без неё окно открывается с разумным размером.
    const QSettings settings;
    const QByteArray geometry = settings.value(QStringLiteral("mainWindow/geometry")).toByteArray();
    if (geometry.isEmpty() || !restoreGeometry(geometry))
        resize(960, 640);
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

    m_placeholder = new QLabel(
        tr("Список установленных программ появится здесь на следующем этапе."), this);
    m_placeholder->setObjectName(QStringLiteral("placeholderLabel"));
    m_placeholder->setAlignment(Qt::AlignCenter);
    setCentralWidget(m_placeholder);

    statusBar()->showMessage(tr("Готово"));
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
