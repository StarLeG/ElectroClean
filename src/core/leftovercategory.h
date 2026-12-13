// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file leftovercategory.h
 * @brief Категории остатков для дерева и экспорта.
 */

#ifndef ELECTROCLEAN_CORE_LEFTOVERCATEGORY_H
#define ELECTROCLEAN_CORE_LEFTOVERCATEGORY_H

#include "platforminterfaces.h"

#include <QList>
#include <QString>

namespace electroclean {

/**
 * @brief Смысловая группа остатка.
 *
 * Категория определяется по пути, который вернул сканер: реестр узнаётся по
 * имени ветки, службы и задания — по служебным подразделам, ярлыки — по
 * расширению. Отдельного поля в Leftover нет, чтобы сканер и экспорт не
 * расходились в классификации.
 */
enum class LeftoverCategory
{
    Files,          /**< Файлы и каталоги. */
    Shortcuts,      /**< Ярлыки меню «Пуск» и рабочего стола. */
    Startup,        /**< Значения автозапуска Run/RunOnce. */
    Services,       /**< Записи служб и драйверов. */
    ScheduledTasks, /**< Задания планировщика. */
    Firewall,       /**< Правила брандмауэра. */
    Registry        /**< Прочие ключи и значения реестра. */
};

/**
 * @brief Определяет категорию остатка по его пути.
 * @param[in] leftover Найденный остаток.
 * @return Категория для группировки в дереве и экспорте.
 */
LeftoverCategory leftoverCategory(const Leftover &leftover);

/**
 * @brief Возвращает порядок категорий в дереве.
 * @return Категории в том порядке, в каком они показываются.
 */
QList<LeftoverCategory> leftoverCategories();

/**
 * @brief Переводит категорию в стабильный ключ экспорта.
 * @param[in] category Категория остатка.
 * @return "files", "shortcuts", "startup", "services", "scheduled-tasks",
 *         "firewall" или "registry".
 */
QString leftoverCategoryKey(LeftoverCategory category);

/**
 * @brief Переводит категорию в подпись интерфейса.
 * @param[in] category Категория остатка.
 * @return Название группы на языке интерфейса.
 */
QString leftoverCategoryLabel(LeftoverCategory category);

} // namespace electroclean

#endif
