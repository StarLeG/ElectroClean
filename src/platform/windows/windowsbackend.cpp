// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file windowsbackend.cpp
 * @brief Заготовка реализации доступа к списку программ Windows.
 */

#include "windowsbackend.h"

namespace electroclean {

QList<InstalledProgram> WindowsBackend::installedPrograms() const
{
    // Чтение ключей Uninstall и Appx-пакетов добавляется на этапе списка программ.
    return {};
}

} // namespace electroclean
