// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file linuxbackend.cpp
 * @brief Заготовка реализации доступа к списку программ Linux.
 */

#include "linuxbackend.h"

namespace electroclean {

QList<InstalledProgram> LinuxBackend::installedPrograms() const
{
    // Обращение к пакетным менеджерам добавляется на этапе Linux-бэкенда.
    return {};
}

} // namespace electroclean
