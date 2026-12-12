// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file uninstallkeyreader.h
 * @brief Разбор одной записи об установленной программе из реестра Windows.
 *
 * Чтение самого реестра отделено от разбора: функция принимает уже прочитанные
 * пары «имя значения — строка», поэтому её можно проверить на фиктивных данных
 * без настоящего реестра.
 */

#ifndef ELECTROCLEAN_PLATFORM_WINDOWS_UNINSTALLKEYREADER_H
#define ELECTROCLEAN_PLATFORM_WINDOWS_UNINSTALLKEYREADER_H

#include "platforminterfaces.h"

#include <optional>

#include <QMap>

namespace electroclean {

/**
 * @brief Собирает запись о программе из значений одного ключа Uninstall.
 *
 * Решает, к какой группе отнести запись: обновления и компоненты Windows — в
 * системные, записи с признаком скрытности — в скрытые, остальные — в
 * приложения. Запись без отображаемого имени считается непрограммной
 * (например, ключ обновления без названия) и не возвращается.
 * @param[in] keyName Имя подраздела реестра, становится идентификатором записи.
 * @param[in] values Значения подраздела: имя значения и его текст.
 * @param[in] architecture Разрядность ветки, из которой прочитан подраздел.
 * @return Запись о программе либо пустое значение, если подраздел не о программе.
 */
std::optional<InstalledProgram> programFromUninstallValues(const QString &keyName,
                                                           const QMap<QString, QString> &values,
                                                           const QString &architecture);

} // namespace electroclean

#endif
