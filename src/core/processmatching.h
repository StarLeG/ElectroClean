// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file processmatching.h
 * @brief Отбор процессов, принадлежащих удаляемой программе.
 */

#ifndef ELECTROCLEAN_CORE_PROCESSMATCHING_H
#define ELECTROCLEAN_CORE_PROCESSMATCHING_H

#include "platforminterfaces.h"

namespace electroclean {

/**
 * @brief Проверяет, запущен ли процесс из каталога установки программы.
 *
 * Сопоставление идёт по тем же правилам, что и поиск остатков: сначала каталог
 * установки, затем имя исполняемого файла. Слабое совпадение (например, только
 * издатель) процессом программы не считается, иначе в список попадали бы чужие
 * процессы из общего каталога издателя. Собственный процесс приложения всегда
 * исключается.
 *
 * @param[in] process Запущенный процесс.
 * @param[in] program Удаляемая программа.
 * @return true, если процесс принадлежит программе и его можно предлагать к завершению.
 */
bool processBelongsToProgram(const ProgramProcess &process, const InstalledProgram &program);

/**
 * @brief Оставляет только процессы, принадлежащие программе.
 * @param[in] processes Все процессы системы.
 * @param[in] program Удаляемая программа.
 * @return Процессы программы в исходном порядке.
 */
QList<ProgramProcess> programProcesses(const QList<ProgramProcess> &processes,
                                       const InstalledProgram &program);

} // namespace electroclean

#endif
