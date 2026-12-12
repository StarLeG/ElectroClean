// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file aboutdialog.h
 * @brief Окно «О программе» со вкладками о проекте, авторе, лицензии, поддержке и Qt.
 */

#ifndef ELECTROCLEAN_UI_ABOUTDIALOG_H
#define ELECTROCLEAN_UI_ABOUTDIALOG_H

#include <QDialog>

namespace electroclean {

/**
 * @brief Окно сведений о программе.
 *
 * Вкладки: «О программе», «Разработчик», «Лицензия», «Поддержать», «Qt».
 * Содержимое берётся из projectInfo() и supportDetails(), поэтому сведения о
 * проекте не дублируются. Окно ничего не инициирует само: не показывает
 * напоминаний и не ограничивает функции.
 */
class AboutDialog : public QDialog
{
    Q_OBJECT

public:
    /**
     * @brief Создаёт окно сведений о программе.
     * @param[in] parent Родительский виджет.
     */
    explicit AboutDialog(QWidget *parent = nullptr);

private:
    /** @brief Собирает вкладки. */
    void buildUi();

    /** @brief Копирует текст в буфер обмена. */
    void copyToClipboard(const QString &text) const;
};

} // namespace electroclean

#endif
