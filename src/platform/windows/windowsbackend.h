// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file windowsbackend.h
 * @brief Заготовка реализации доступа к списку программ Windows.
 *
 * Чтение реестра и Appx-пакетов появится на этапе списка программ. Пока метод
 * честно возвращает пустой список, чтобы каркас собирался и запускался.
 */

#ifndef ELECTROCLEAN_PLATFORM_WINDOWS_WINDOWSBACKEND_H
#define ELECTROCLEAN_PLATFORM_WINDOWS_WINDOWSBACKEND_H

#include "platforminterfaces.h"

namespace electroclean {

/**
 * @brief Реализация IPlatformBackend для Windows.
 * @note Пока не читает реестр: установленные программы возвращаются пустым списком.
 */
class WindowsBackend final : public IPlatformBackend
{
public:
    QList<InstalledProgram> installedPrograms() const override;
};

} // namespace electroclean

#endif
