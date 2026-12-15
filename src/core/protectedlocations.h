// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file protectedlocations.h
 * @brief Чёрный список путей и веток реестра, которые нельзя удалять.
 */

#ifndef ELECTROCLEAN_CORE_PROTECTEDLOCATIONS_H
#define ELECTROCLEAN_CORE_PROTECTEDLOCATIONS_H

#include <QString>

namespace electroclean {

/**
 * @brief Решает, относится ли расположение к системно-критичным.
 *
 * Проверка идёт по нормализованному тексту, без обращения к диску и реестру,
 * поэтому её можно вызывать в фоновом потоке и тестировать на фиктивных
 * строках. Ошибается в безопасную сторону: пустое, относительное или
 * нераспознанное расположение считается защищённым.
 *
 * Для реестра разрешены отдельные глубокие ветки, которыми законно владеет
 * деинсталлятор: конкретные записи Uninstall, значения Run/RunOnce, отдельные
 * ключи под Classes, службы и правила брандмауэра. Отдельные файлы заданий
 * планировщика тоже можно удалять. Сами контейнеры этих веток удалять нельзя.
 *
 * @note Методы только читают входную строку и не обращаются к системе, поэтому
 *       потокобезопасны.
 */
class ProtectedLocations
{
public:
    /**
     * @brief Проверяет расположение любого вида: путь или ключ реестра.
     * @param[in] location Путь файловой системы либо полный ключ реестра.
     * @return true, если удаление запрещено.
     */
    static bool isProtected(const QString &location);

    /**
     * @brief Проверяет путь файловой системы.
     * @param[in] path Путь; допускаются прямые и обратные разделители.
     * @return true, если путь лежит в защищённом каталоге, является корнем
     *         диска, домашним каталогом или задан не абсолютно.
     */
    static bool isProtectedPath(const QString &path);

    /**
     * @brief Проверяет ключ реестра.
     * @param[in] keyPath Полный ключ, начиная с HKLM, HKCU или длинного имени.
     * @return true, если ключ относится к системным или лежит слишком близко к
     *         корню; false только для известной безопасной ветки.
     */
    static bool isProtectedRegistryKey(const QString &keyPath);

    /**
     * @brief Определяет, задаёт ли строка ключ реестра, а не путь файловой системы.
     * @param[in] location Путь или ключ реестра.
     * @return true, если первый компонент строки — известная ветка реестра.
     */
    static bool isRegistryKey(const QString &location);

    /**
     * @brief Приводит имена веток и разделители к единому виду.
     * @param[in] keyPath Исходный ключ в любом написании.
     * @return Нормализованный ключ; пустая строка, если ветка не распознана.
     */
    static QString normalizedRegistryKey(const QString &keyPath);
};

} // namespace electroclean

#endif
