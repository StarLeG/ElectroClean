// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file windowsbackend.h
 * @brief Доступ к программам Windows и системным значкам.
 */

#ifndef ELECTROCLEAN_PLATFORM_WINDOWS_WINDOWSBACKEND_H
#define ELECTROCLEAN_PLATFORM_WINDOWS_WINDOWSBACKEND_H

#include "platforminterfaces.h"

class QImage;

namespace electroclean {

/** @brief Объединяет записи Uninstall и основные пакеты текущего пользователя. */
class WindowsBackend final : public IPlatformBackend
{
public:
    /** @copydoc IPlatformBackend::installedPrograms */
    QList<InstalledProgram> installedPrograms() const override;
    /** @copydoc IPlatformBackend::loadPrograms */
    QList<InstalledProgram> loadPrograms(const std::atomic_bool &cancelled,
                                         QString &warning) const override;
    /** @copydoc IPlatformBackend::openRegistryKey */
    bool openRegistryKey(const QString &path) const override;
};

/**
 * @brief Читает изображение или ресурс значка без запуска программы.
 * @param[in] iconPath Значение DisplayIcon или путь к логотипу Appx.
 * @return Изображение для таблицы либо пустое значение.
 */
QImage readWindowsIcon(QString iconPath);

} // namespace electroclean

#endif
