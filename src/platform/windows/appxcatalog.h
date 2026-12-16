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
    QString fullName;   /**< Полное имя с версией и архитектурой. */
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

/**
 * @brief Проверяет совпадение версии и семейства с выбранной строкой.
 * @param[in] program Строка каталога.
 * @param[in] familyName Семейство установленного пакета.
 * @param[in] fullName Полный идентификатор установленного пакета.
 * @return true только для того же основного пакета.
 */
bool matchesAppxPackage(const InstalledProgram &program, const QString &familyName,
                        const QString &fullName);

/**
 * @brief В рабочем потоке удаляет конкретный пакет текущего пользователя через WinRT.
 * @param[in] program Исходная запись каталога.
 * @return Пустая строка при успехе, иначе описание ошибки.
 */
QString removeAppxPackage(const InstalledProgram &program);

} // namespace electroclean

#endif
