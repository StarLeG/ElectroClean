// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file leftovermatcher.h
 * @brief Оценка уверенности сопоставления остатка с установленной программой.
 */

#ifndef ELECTROCLEAN_CORE_LEFTOVERMATCHER_H
#define ELECTROCLEAN_CORE_LEFTOVERMATCHER_H

#include "platforminterfaces.h"

namespace electroclean {

/**
 * @brief Решает, принадлежит ли найденный путь или ключ удаляемой программе.
 *
 * Сопоставление идёт по совокупности признаков: каталог установки, ключ
 * Uninstall, код продукта, название и издатель. Чем меньше признаков, тем ниже
 * уверенность. Защищённые расположения никогда не поднимаются выше низкой
 * уверенности, даже если формально совпали с каталогом установки.
 *
 * @note Класс не обращается к диску и реестру и не хранит состояния, поэтому
 *       его можно использовать при сканировании в фоновом потоке.
 */
class LeftoverMatcher
{
public:
    /**
     * @brief Оценивает принадлежность расположения программе.
     * @param[in] program Установленная программа, чьи остатки ищутся.
     * @param[in] location Найденный путь файловой системы или ключ реестра.
     * @return Заполненная запись остатка: путь, уверенность и объяснение.
     */
    static Leftover evaluate(const InstalledProgram &program, const QString &location);

    /**
     * @brief Сообщает, отмечать ли остаток к удалению по умолчанию.
     * @param[in] confidence Оценка уверенности.
     * @return false только для низкой уверенности.
     */
    static bool isCheckedByDefault(MatchConfidence confidence);

    /**
     * @brief Проверяет совпадение имени файла или процесса с названием программы.
     *
     * Используется для имён без пути, которые нельзя оценить как расположение:
     * защита путей отбрасывает относительные строки как небезопасные.
     *
     * @param[in] program Проверяемая программа.
     * @param[in] text Имя исполняемого файла, ярлыка или каталога.
     * @return true при совпадении названия целиком или по словам.
     */
    static bool nameMatches(const InstalledProgram &program, const QString &text);
};

} // namespace electroclean

#endif
