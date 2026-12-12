// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file linuxbackend.h
 * @brief Заготовка реализации доступа к списку программ Linux.
 *
 * Чтение dpkg, rpm, pacman, Flatpak и Snap появится на этапе Linux-бэкенда.
 */

#ifndef ELECTROCLEAN_PLATFORM_LINUX_LINUXBACKEND_H
#define ELECTROCLEAN_PLATFORM_LINUX_LINUXBACKEND_H

#include "platforminterfaces.h"

namespace electroclean {

/**
 * @brief Реализация IPlatformBackend для Linux.
 * @note Пока не обращается к пакетным менеджерам и возвращает пустой список.
 */
class LinuxBackend final : public IPlatformBackend
{
public:
    QList<InstalledProgram> installedPrograms() const override;
};

} // namespace electroclean

#endif
