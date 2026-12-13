// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file registrysoftwarecatalog.h
 * @brief Чтение списка установленных программ из реестра Windows.
 */

#ifndef ELECTROCLEAN_PLATFORM_WINDOWS_REGISTRYSOFTWARECATALOG_H
#define ELECTROCLEAN_PLATFORM_WINDOWS_REGISTRYSOFTWARECATALOG_H

#include "platforminterfaces.h"

namespace electroclean {

/**
 * @brief Собирает установленные программы из ключей Uninstall реестра.
 *
 * Читает ветки HKLM (64-бит и 32-бит через WOW6432Node) и HKCU. Ничего не
 * изменяет. Пакеты Microsoft Store здесь не читаются — это отдельный источник.
 */
class RegistrySoftwareCatalog
{
public:
    /**
     * @brief Читает программы из всех веток Uninstall.
     * @param[in] cancelled Запрос завершить обход.
     * @return Найденные программы; пустой список, если реестр недоступен.
     */
    QList<InstalledProgram> programs(const std::atomic_bool &cancelled) const;

    /**
     * @brief Проверяет принадлежность пути одному из каталогов Uninstall.
     * @param[in] path Полный путь к ключу.
     * @return true только для непосредственного подраздела допустимой ветки.
     */
    static bool isProgramKey(const QString &path);
};

} // namespace electroclean

#endif
