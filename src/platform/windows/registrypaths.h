// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file registrypaths.h
 * @brief Приведение коротких имён веток реестра к полному виду Windows API.
 */

#ifndef ELECTROCLEAN_PLATFORM_WINDOWS_REGISTRYPATHS_H
#define ELECTROCLEAN_PLATFORM_WINDOWS_REGISTRYPATHS_H

#include <QString>

namespace electroclean {

/**
 * @brief Приводит короткое имя ветки к виду HKEY_*.
 *
 * QSettings и часть системных средств не принимают HKCU и HKLM, поэтому ключи
 * перед обращением нормализуются. Разделители прямые и обратные
 * поддерживаются; неизвестная ветка возвращается без изменений.
 * @param[in] keyPath Полный путь ключа.
 * @return Путь с полным именем ветки.
 */
QString nativeRegistryPath(const QString &keyPath);

} // namespace electroclean

#endif
