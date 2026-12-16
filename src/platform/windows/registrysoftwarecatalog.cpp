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
    const char *path;         /**< Путь ветки для QSettings. */
    const char *architecture; /**< Разрядность программ в этой ветке. */
};

/** @brief Ветки, откуда читается список установленных программ. */
const UninstallHive hives[] = {
    {"HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall", "x64"},
    {"HKEY_LOCAL_MACHINE\\SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall",
     "x86"},
    {"HKEY_CURRENT_USER\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall", "x64"},
};

} // namespace

QList<InstalledProgram> RegistrySoftwareCatalog::programsInHive(QSettings &registry,
                                                                const QString &path,
                                                                const QString &architecture,
                                                                const std::atomic_bool &cancelled)
{
    QList<InstalledProgram> found;
    const QStringList keyNames = registry.childGroups();
    for (const QString &keyName : keyNames) {
        if (cancelled)
            break;
        registry.beginGroup(keyName);

        QMap<QString, QString> values;
        const QStringList valueNames = registry.childKeys();
        for (const QString &valueName : valueNames)
            values.insert(valueName, registry.value(valueName).toString());

        registry.endGroup();

        if (auto program = programFromUninstallValues(keyName, values, architecture)) {
            program->registryPath = path + QLatin1Char('\\') + keyName;
            found.append(*program);
        }
    }

    return found;
}

QList<InstalledProgram> RegistrySoftwareCatalog::programs(const std::atomic_bool &cancelled) const
{
    QList<InstalledProgram> all;
    for (const UninstallHive &hive : hives) {
        if (cancelled)
            break;
        const QString path = QString::fromLatin1(hive.path);
        QSettings registry(path, QSettings::NativeFormat);
        all.append(
            programsInHive(registry, path, QString::fromLatin1(hive.architecture), cancelled));
    }
    return all;
}

bool RegistrySoftwareCatalog::isProgramKey(const QString &path)
{
    const auto separator = path.lastIndexOf(QLatin1Char('\\'));
    if (separator <= 0 || separator == path.size() - 1 || path.contains(QLatin1Char('/')) ||
        path.contains(QChar::Null))
        return false;
    for (const auto &hive : hives) {
        if (path.left(separator) == QLatin1String(hive.path))
            return true;
    }
    return false;
}

bool RegistrySoftwareCatalog::matchesProgram(const InstalledProgram &program)
{
    const auto &path = program.registryPath;
    if (!isProgramKey(path) || path.section(QLatin1Char('\\'), -1) != program.identifier)
        return false;
    QSettings registry(path.section(QLatin1Char('\\'), 0, -2), QSettings::NativeFormat);
    registry.setFallbacksEnabled(false);
    if (!registry.childGroups().contains(program.identifier))
        return false;
    registry.beginGroup(program.identifier);
    return matchesRecord(program, registry);
}

bool RegistrySoftwareCatalog::matchesRecord(const InstalledProgram &program,
                                            const QSettings &record)
{
    QMap<QString, QString> values;
    const auto keys = record.childKeys();
    for (const auto &key : keys)
        values.insert(key, record.value(key).toString());
    const auto current =
        programFromUninstallValues(program.identifier, values, program.architecture);
    return record.status() == QSettings::NoError && current && current->name == program.name &&
           current->publisher == program.publisher && current->version == program.version &&
           current->installLocation == program.installLocation &&
           current->source == program.source && current->installDate == program.installDate &&
           current->uninstallString == program.uninstallString;
}

} // namespace electroclean
