// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file windowsbackend.cpp
 * @brief Доступ к списку установленных программ Windows.
 */

#include "windowsbackend.h"

#include "registrysoftwarecatalog.h"

namespace electroclean {

QList<InstalledProgram> WindowsBackend::installedPrograms() const
{
    return RegistrySoftwareCatalog().programs();
}

} // namespace electroclean
