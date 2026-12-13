// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file appxcatalog.h
 * @brief Каталог основных пакетов Appx текущего пользователя Windows.
 */

#ifndef ELECTROCLEAN_PLATFORM_WINDOWS_APPXCATALOG_H
#define ELECTROCLEAN_PLATFORM_WINDOWS_APPXCATALOG_H

#include "platforminterfaces.h"

#include <QUrl>

#include <array>
#include <atomic>

namespace electroclean {

/** @brief Снимок метаданных пакета, не зависящий от времени жизни объектов WinRT. */
struct AppxPackageInfo
{
    QString familyName; /**< Идентификатор без версии и архитектуры. */
    QString name;       /**< Техническое имя из манифеста. */
    QString displayName;
    QString publisher;
    QString architecture;
    std::array<quint16, 4> version{}; /**< Major, Minor, Build, Revision. */
    QDate installDate;
    QString installLocation;
    QUrl logo; /**< URI ресурса из манифеста или уже разрешённого локального файла. */
};

/**
 * @brief Преобразует снимок пакета в запись группы Microsoft Store.
 * @param[in] info Сведения без ссылок на объекты WinRT.
 * @return Запись с устойчивым идентификатором семейства пакетов.
 */
InstalledProgram programFromAppx(const AppxPackageInfo &info);

/**
 * @brief Перечисляет пакеты текущего пользователя в рабочем потоке.
 * @param[in] cancelled Запрос остановки между пакетами.
 * @param[out] error Сообщение Windows при ошибке, иначе пустая строка.
 * @return Прочитанные записи без пакетов ресурсов и библиотек.
 */
QList<InstalledProgram> appxPrograms(const std::atomic_bool &cancelled, QString &error);

} // namespace electroclean

#endif
