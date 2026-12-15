// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file registrysoftwarecatalog.h
 * @brief Чтение списка установленных программ из реестра Windows.
 */

#ifndef ELECTROCLEAN_PLATFORM_WINDOWS_REGISTRYSOFTWARECATALOG_H
#define ELECTROCLEAN_PLATFORM_WINDOWS_REGISTRYSOFTWARECATALOG_H

#include "platforminterfaces.h"

class QSettings;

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
     * @brief Читает подразделы открытой ветки с сохранением текущей группы QSettings.
     * @param[in,out] registry Открытая ветка Uninstall или её снимок в формате INI.
     * @param[in] path Полное имя ветки для формирования путей к ключам.
     * @param[in] architecture Разрядность программ в этой ветке.
     * @param[in] cancelled Запрос завершить обход.
     * @return Записи с отображаемым именем, прочитанные до отмены.
     */
    static QList<InstalledProgram> programsInHive(QSettings &registry, const QString &path,
                                                  const QString &architecture,
                                                  const std::atomic_bool &cancelled);

    /**
     * @brief Проверяет принадлежность пути одному из каталогов Uninstall.
     * @param[in] path Полный путь к ключу.
     * @return true только для непосредственного подраздела допустимой ветки.
     */
    static bool isProgramKey(const QString &path);

    /**
     * @brief Сверяет идентичность установки перед удалением записи.
     * @param[in] program Снимок выбранной строки.
     * @return true для неизменившейся записи из известной ветки Uninstall.
     */
    static bool matchesProgram(const InstalledProgram &program);

    /**
     * @brief Читает поля открытой записи тем же способом, что каталог.
     * @param[in] program Исходная установка.
     * @param[in] record Текущая запись или снимок INI.
     * @return true, если основные сведения об установке совпадают.
     */
    static bool matchesRecord(const InstalledProgram &program, const QSettings &record);
};

} // namespace electroclean

#endif
