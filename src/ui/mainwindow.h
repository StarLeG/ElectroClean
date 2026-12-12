// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file mainwindow.h
 * @brief Главное окно приложения.
 */

#ifndef ELECTROCLEAN_UI_MAINWINDOW_H
#define ELECTROCLEAN_UI_MAINWINDOW_H

#include <QMainWindow>

class QCloseEvent;
class QLabel;

namespace electroclean {

/**
 * @brief Главное окно.
 *
 * На этапе каркаса показывает заглушку вместо списка программ: сам список,
 * фильтр и группы появляются следующим этапом. Геометрия сохраняется между
 * запусками.
 */
class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    /**
     * @brief Создаёт главное окно.
     * @param[in] parent Родительский виджет; по умолчанию окно верхнего уровня.
     */
    explicit MainWindow(QWidget *parent = nullptr);

private slots:
    /** @brief Открывает окно «О программе». */
    void showAbout();

protected:
    /**
     * @brief Сохраняет геометрию окна и передаёт закрытие базовому классу.
     * @param[in] event Событие закрытия.
     */
    void closeEvent(QCloseEvent *event) override;

private:
    /** @brief Собирает меню и панели. */
    void buildUi();

    QLabel *m_placeholder = nullptr; /**< Текст-заглушка на месте будущего списка. */
};

} // namespace electroclean

#endif
