// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file removalexport.h
 * @brief Экспорт найденных остатков и текстовый журнал операции удаления.
 */

#ifndef ELECTROCLEAN_CORE_REMOVALEXPORT_H
#define ELECTROCLEAN_CORE_REMOVALEXPORT_H

#include "leftoverremover.h"
#include "platforminterfaces.h"

#include <QByteArray>
#include <QString>

namespace electroclean {

/**
 * @brief Формирует JSON со списком найденных остатков.
 *
 * В файл попадают все найденные остатки, а не только отмеченные: экспорт
 * предназначен для разбора и передачи, поэтому отметки пользователя его не
 * обрезают. Уверенность и категория записываются стабильными английскими
 * ключами, а путь и объяснение — как есть.
 *
 * @param[in] program Программа, для которой выполнялся поиск.
 * @param[in] leftovers Найденные остатки в порядке сканирования.
 * @return JSON в кодировке UTF-8 с отступами.
 */
QByteArray leftoversToJson(const InstalledProgram &program, const QList<Leftover> &leftovers);

/**
 * @brief Формирует XML со списком найденных остатков.
 * @param[in] program Программа, для которой выполнялся поиск.
 * @param[in] leftovers Найденные остатки в порядке сканирования.
 * @return XML в кодировке UTF-8.
 */
QByteArray leftoversToXml(const InstalledProgram &program, const QList<Leftover> &leftovers);

/**
 * @brief Сохраняет остатки в файл, выбирая формат по расширению.
 * @param[in] filePath Путь .json или .xml.
 * @param[in] program Программа, для которой выполнялся поиск.
 * @param[in] leftovers Найденные остатки.
 * @param[out] error Причина отказа.
 * @return true, если файл записан.
 */
bool saveLeftovers(const QString &filePath, const InstalledProgram &program,
                   const QList<Leftover> &leftovers, QString &error);

/**
 * @brief Переводит действие журнала в текст для пользователя.
 * @param[in] action Действие над остатком.
 * @return Короткая подпись в квадратных скобках не включается.
 */
QString removalActionText(RemovalAction action);

/**
 * @brief Переводит режим удаления в текст для пользователя.
 * @param[in] mode Режим операции.
 * @return Понятное название режима.
 */
QString removalModeText(RemovalMode mode);

/**
 * @brief Собирает подробный текстовый журнал операции.
 *
 * Журнал содержит итоговые счётчики, каталог карантина и по строке на каждый
 * остаток. Он же сохраняется кнопкой «Сохранить журнал» после удаления.
 *
 * @param[in] programName Название программы для заголовка.
 * @param[in] report Отчёт слоя удаления.
 * @return Многострочный текст журнала.
 */
QString removalReportText(const QString &programName, const RemovalReport &report);

} // namespace electroclean

#endif
