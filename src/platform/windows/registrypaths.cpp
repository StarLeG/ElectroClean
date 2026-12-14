// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file registrypaths.cpp
 * @brief Приведение коротких имён веток реестра к полному виду Windows API.
 */

#include "registrypaths.h"

#include <QStringList>

namespace electroclean {

QString nativeRegistryPath(const QString &keyPath)
{
    QString text = keyPath.trimmed();
    text.replace(QLatin1Char('/'), QLatin1Char('\\'));
    QStringList components = text.split(QLatin1Char('\\'), Qt::KeepEmptyParts);
    if (components.isEmpty())
        return text;

    const QString hive = components.first().toUpper();
    if (hive == QLatin1String("HKCU"))
        components[0] = QStringLiteral("HKEY_CURRENT_USER");
    else if (hive == QLatin1String("HKLM"))
        components[0] = QStringLiteral("HKEY_LOCAL_MACHINE");
    else if (hive == QLatin1String("HKCR"))
        components[0] = QStringLiteral("HKEY_CLASSES_ROOT");
    else if (hive == QLatin1String("HKU"))
        components[0] = QStringLiteral("HKEY_USERS");
    else if (hive == QLatin1String("HKCC"))
        components[0] = QStringLiteral("HKEY_CURRENT_CONFIG");
    return components.join(QLatin1Char('\\'));
}

} // namespace electroclean
