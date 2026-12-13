// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file uninstallkeyreader.cpp
 * @brief Разбор одной записи об установленной программе из реестра Windows.
 */

#include "uninstallkeyreader.h"

#include <limits>

namespace electroclean {

namespace {

/** @brief Источник записей, прочитанных из ключей Uninstall реестра. */
const QString registrySource = QStringLiteral("registry");

/**
 * @brief Приводит дату установки из реестра к дате.
 *
 * Установщики пишут её по-разному: «20240315», «2024-03-15» или «2024/03/15».
 * @param[in] text Текст значения InstallDate.
 * @return Дата либо невалидная дата, если текст не распознан.
 */
QDate parseInstallDate(const QString &text)
{
    const QString digits = QString(text).remove(QLatin1Char('-')).remove(QLatin1Char('/'));
    if (digits.size() != 8)
        return {};
    return QDate::fromString(digits, QStringLiteral("yyyyMMdd"));
}

/**
 * @brief Сообщает, что запись — компонент, а не самостоятельное приложение.
 *
 * В ключах Uninstall так помечены рантаймы, пакеты разработчика, обновления и
 * драйверы: установщик просит не показывать их среди приложений. Именно из них
 * набирается системная группа.
 * @param[in] keyName Имя подраздела.
 * @param[in] name Отображаемое имя.
 * @param[in] systemComponent Значение SystemComponent.
 * @param[in] parentKey Имя родительского ключа, если задано.
 * @return true для компонентов и обновлений.
 */
bool isComponent(const QString &keyName, const QString &name, const QString &systemComponent,
                 const QString &parentKey)
{
    if (systemComponent == QStringLiteral("1"))
        return true;
    if (!parentKey.isEmpty())
        return true;
    if (keyName.startsWith(QStringLiteral("KB"), Qt::CaseInsensitive))
        return true;

    // Пакеты драйверов лежат среди приложений, но SystemComponent им не ставят,
    // поэтому отличить их можно только по названию.
    if (name.startsWith(QStringLiteral("Windows Driver Package"), Qt::CaseInsensitive) ||
        name.startsWith(QStringLiteral("Пакет драйверов Windows"), Qt::CaseInsensitive))
        return true;

    return name.startsWith(QStringLiteral("Security Update"), Qt::CaseInsensitive) ||
           name.startsWith(QStringLiteral("Update for"), Qt::CaseInsensitive) ||
           name.startsWith(QStringLiteral("Hotfix for"), Qt::CaseInsensitive);
}

} // namespace

std::optional<InstalledProgram> programFromUninstallValues(const QString &keyName,
                                                           const QMap<QString, QString> &values,
                                                           const QString &architecture)
{
    const QString name = values.value(QStringLiteral("DisplayName")).trimmed();
    if (name.isEmpty())
        return std::nullopt;

    InstalledProgram program;
    program.identifier = keyName;
    program.name = name;
    program.publisher = values.value(QStringLiteral("Publisher")).trimmed();
    program.version = values.value(QStringLiteral("DisplayVersion")).trimmed();
    program.installLocation = values.value(QStringLiteral("InstallLocation")).trimmed();
    program.iconPath = values.value(QStringLiteral("DisplayIcon")).trimmed();
    program.uninstallString = values.value(QStringLiteral("UninstallString")).trimmed();
    program.installDate = parseInstallDate(values.value(QStringLiteral("InstallDate")));
    program.architecture = architecture;
    program.source = registrySource;

    bool sizeOk = false;
    const qint64 sizeKilobytes = values.value(QStringLiteral("EstimatedSize")).toLongLong(&sizeOk);
    // EstimatedSize хранится в килобайтах; нулевое и нечисловое значение — «неизвестно».
    if (sizeOk && sizeKilobytes > 0 && sizeKilobytes <= std::numeric_limits<qint64>::max() / 1024)
        program.sizeBytes = sizeKilobytes * 1024;

    const QString systemComponent = values.value(QStringLiteral("SystemComponent")).trimmed();
    const QString parentKey = values.value(QStringLiteral("ParentKeyName")).trimmed();
    const bool noUninstallCommand =
        program.uninstallString.isEmpty() &&
        values.value(QStringLiteral("QuietUninstallString")).trimmed().isEmpty();

    if (isComponent(keyName, name, systemComponent, parentKey)) {
        program.group =
            systemComponent == QStringLiteral("1") ? ProgramGroup::Hidden : ProgramGroup::System;
        program.isSystemComponent = true;
    } else if (noUninstallCommand) {
        // Запись, которую нечем удалить и которая не помечена компонентом:
        // показывать её среди приложений незачем, но и прятать в системные нельзя.
        program.group = ProgramGroup::Hidden;
    }

    return program;
}

} // namespace electroclean
