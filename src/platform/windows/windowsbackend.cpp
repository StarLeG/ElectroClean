// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file windowsbackend.cpp
 * @brief Чтение каталога Windows и открытие выбранного ключа в редакторе.
 */

#include "windowsbackend.h"

#include "appxcatalog.h"
#include "registrysoftwarecatalog.h"

#include <string>

#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QSettings>

#include <qt_windows.h>
#include <shellapi.h>

namespace electroclean {

QList<InstalledProgram> WindowsBackend::installedPrograms() const
{
    QString warning;
    return loadPrograms(std::atomic_bool{false}, warning);
}

QList<InstalledProgram> WindowsBackend::loadPrograms(const std::atomic_bool &cancelled,
                                                     QString &warning) const
{
    auto programs = RegistrySoftwareCatalog().programs(cancelled);
    programs.append(appxPrograms(cancelled, warning));
    return programs;
}

bool WindowsBackend::openRegistryKey(const QString &path) const
{
    if (!RegistrySoftwareCatalog::isProgramKey(path))
        return false;
    wchar_t directory[MAX_PATH];
    const DWORD length = GetWindowsDirectoryW(directory, MAX_PATH);
    if (length == 0 || length >= MAX_PATH)
        return false;
    const QString editor = QString::fromWCharArray(directory) + QStringLiteral("\\regedit.exe");
    /** Regedit не принимает ключ аргументом. Меняем только позицию в профиле пользователя. */
    QSettings settings(
        QStringLiteral(
            "HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Applets\\Regedit"),
        QSettings::NativeFormat);
    const QString lastKey = QStringLiteral("Computer\\") + path;
    settings.setValue(QStringLiteral("LastKey"), lastKey);
    settings.sync();
    if (settings.status() != QSettings::NoError)
        return false;
    const auto result = ShellExecuteW(nullptr, L"open", reinterpret_cast<LPCWSTR>(editor.utf16()),
                                      L"/m", nullptr, SW_SHOWNORMAL);
    return reinterpret_cast<INT_PTR>(result) > 32;
}

QImage readWindowsIcon(QString iconPath)
{
    int resource = 0;
    const auto comma = iconPath.lastIndexOf(QLatin1Char(','));
    if (comma >= 0) {
        bool validIndex = false;
        resource = iconPath.mid(comma + 1).toInt(&validIndex);
        if (validIndex)
            iconPath.truncate(comma);
    }
    iconPath = iconPath.trimmed();
    if (iconPath.startsWith(QLatin1Char('"')) && iconPath.endsWith(QLatin1Char('"')))
        iconPath = iconPath.mid(1, iconPath.size() - 2);
    if (iconPath.isEmpty() || iconPath.contains(QChar::Null))
        return {};
    const auto *input = reinterpret_cast<LPCWSTR>(iconPath.utf16());
    const DWORD capacity = ExpandEnvironmentStringsW(input, nullptr, 0);
    if (!capacity || capacity > 32768)
        return {};
    std::wstring expanded(capacity, L'\0');
    const DWORD length = ExpandEnvironmentStringsW(input, expanded.data(), capacity);
    if (!length || length > capacity)
        return {};
    const auto filePath = QString::fromWCharArray(expanded.c_str());
    const QString path = QDir::fromNativeSeparators(filePath);
    /** Не обращаемся к сетевым ресурсам из непроверенного DisplayIcon. */
    if (path.size() < 4 || path.mid(1, 2) != QStringLiteral(":/"))
        return {};
    const QString drive = QDir::toNativeSeparators(path.left(3));
    if (GetDriveTypeW(reinterpret_cast<LPCWSTR>(drive.utf16())) != DRIVE_FIXED)
        return {};
    const QFileInfo file(path);
    if (!file.isFile())
        return {};
    const auto suffix = file.suffix().toLower();
    if (suffix == QStringLiteral("png") || suffix == QStringLiteral("jpg") ||
        suffix == QStringLiteral("bmp")) {
        QImageReader reader(path);
        reader.setScaledSize(QSize(32, 32));
        return reader.read();
    }
    if (suffix != QStringLiteral("exe") && suffix != QStringLiteral("dll") &&
        suffix != QStringLiteral("ico"))
        return {};
    HICON icon = nullptr;
    ExtractIconExW(expanded.c_str(), resource, &icon, nullptr, 1);
    if (!icon)
        return {};
    const auto image = QImage::fromHICON(icon);
    DestroyIcon(icon);
    return image;
}

} // namespace electroclean
