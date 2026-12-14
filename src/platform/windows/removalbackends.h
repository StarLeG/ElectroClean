// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file removalbackends.h
 * @brief Системные реализации отложенного удаления и работы с реестром.
 */

#ifndef ELECTROCLEAN_PLATFORM_WINDOWS_REMOVALBACKENDS_H
#define ELECTROCLEAN_PLATFORM_WINDOWS_REMOVALBACKENDS_H

#include "leftoverremover.h"

namespace electroclean {

/**
 * @brief Планирует удаление занятого файла при следующей перезагрузке.
 *
 * Использует MoveFileEx с MOVEFILE_DELAY_UNTIL_REBOOT. Для записи в очередь
 * Windows обычно нужны права администратора; вызывающий сам запрашивает их.
 */
class WindowsDeferredDeleter final : public IDeferredDeleter
{
public:
    /** @copydoc IDeferredDeleter::schedule */
    bool schedule(const QString &path, QString &error) override;
};

/**
 * @brief Работа с ключами реестра через reg.exe.
 *
 * Экспорт создаёт .reg для карантина, импорт возвращает ключ, удаление убирает
 * его вместе с подразделами. Реализация не обращается к API реестра напрямую,
 * поэтому повторяет поведение штатного reg.exe без дополнительных прав на
 * чтение/запись отдельных значений.
 */
class WindowsRegistryBackup final : public IRegistryBackup
{
public:
    /** @copydoc IRegistryBackup::exportKey */
    bool exportKey(const QString &keyPath, const QString &filePath, QString &error) override;

    /** @copydoc IRegistryBackup::importKey */
    bool importKey(const QString &filePath, QString &error) override;

    /** @copydoc IRegistryBackup::removeKey */
    bool removeKey(const QString &keyPath, QString &error) override;

    /** @copydoc IRegistryBackup::exportValue */
    bool exportValue(const QString &keyPath, const QString &valueName, const QString &filePath,
                     QString &error) override;

    /** @copydoc IRegistryBackup::importValue */
    bool importValue(const QString &filePath, QString &error) override;

    /** @copydoc IRegistryBackup::removeValue */
    bool removeValue(const QString &keyPath, const QString &valueName, QString &error) override;
};

} // namespace electroclean

#endif
