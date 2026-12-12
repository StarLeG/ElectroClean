// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file registrysoftwarecatalog.cpp
 * @brief Чтение списка установленных программ из реестра Windows.
 */

#include "registrysoftwarecatalog.h"

#include "uninstallkeyreader.h"

#include <QSettings>

namespace electroclean {

namespace {

/**
 * @brief Одна ветка реестра, в которой лежат ключи Uninstall.
 */
struct UninstallHive
{
    const char *path;        /**< Путь ветки для QSettings. */
    const char *architecture; /**< Разрядность программ в этой ветке. */
};

/** @brief Ветки, откуда читается список установленных программ. */
const UninstallHive hives[] = {
    {"HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall", "x64"},
    {"HKEY_LOCAL_MACHINE\\SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall",
     "x86"},
    {"HKEY_CURRENT_USER\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall", "x64"},
};

/**
 * @brief Читает программы из одной ветки Uninstall.
 * @param[in] hive Описание ветки.
 * @return Найденные в ветке программы.
 */
QList<InstalledProgram> programsInHive(const UninstallHive &hive)
{
    QList<InstalledProgram> found;

    QSettings registry(QString::fromLatin1(hive.path), QSettings::NativeFormat);
    const QStringList keyNames = registry.childGroups();
    for (const QString &keyName : keyNames) {
        registry.beginGroup(keyName);

        QMap<QString, QString> values;
        const QStringList valueNames = registry.childKeys();
        for (const QString &valueName : valueNames)
            values.insert(valueName, registry.value(valueName).toString());

        registry.endGroup();

        if (auto program = programFromUninstallValues(keyName, values,
                                                      QString::fromLatin1(hive.architecture)))
            found.append(*program);
    }

    return found;
}

} // namespace

QList<InstalledProgram> RegistrySoftwareCatalog::programs() const
{
    QList<InstalledProgram> all;
    for (const UninstallHive &hive : hives)
        all.append(programsInHive(hive));
    return all;
}

} // namespace electroclean
