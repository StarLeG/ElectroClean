// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file removalbackends.cpp
 * @brief Системные реализации отложенного удаления и работы с реестром.
 */

#include "removalbackends.h"

#include "registrypaths.h"

#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QProcess>
#include <QSettings>
#include <QStringList>

#include <windows.h>

namespace electroclean {

namespace {

/**
 * @brief Записывает резервную копию одного значения реестра.
 * @param[in] filePath Файл .json в карантине.
 * @param[in] keyPath Полный путь ключа.
 * @param[in] valueName Имя значения.
 * @param[in] value Данные значения.
 * @param[out] error Причина отказа.
 * @return true при успешной записи.
 */
bool writeValueBackup(const QString &filePath, const QString &keyPath, const QString &valueName,
                      const QString &value, QString &error)
{
    QJsonObject object;
    object.insert(QStringLiteral("key"), keyPath);
    object.insert(QStringLiteral("name"), valueName);
    object.insert(QStringLiteral("value"), value);

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        error = file.errorString();
        return false;
    }
    if (file.write(QJsonDocument(object).toJson(QJsonDocument::Indented)) < 0) {
        error = file.errorString();
        return false;
    }
    return true;
}

/**
 * @brief Читает резервную копию одного значения реестра.
 * @param[in] filePath Файл .json из карантина.
 * @param[out] keyPath Полный путь ключа.
 * @param[out] valueName Имя значения.
 * @param[out] value Данные значения.
 * @param[out] error Причина отказа.
 * @return true при успешном чтении.
 */
bool readValueBackup(const QString &filePath, QString &keyPath, QString &valueName, QString &value,
                     QString &error)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        error = file.errorString();
        return false;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        error = QCoreApplication::translate("WindowsRegistryBackup",
                                            "Файл значения реестра повреждён.");
        return false;
    }

    const QJsonObject object = document.object();
    keyPath = object.value(QStringLiteral("key")).toString();
    valueName = object.value(QStringLiteral("name")).toString();
    value = object.value(QStringLiteral("value")).toString();
    if (keyPath.isEmpty() || valueName.isEmpty()) {
        error = QCoreApplication::translate("WindowsRegistryBackup",
                                            "В файле значения нет ключа или имени.");
        return false;
    }
    return true;
}

/**
 * @brief Запускает reg.exe и проверяет код возврата.
 * @param[in] arguments Аргументы процесса.
 * @param[out] error Текст ошибки reg.exe или причина запуска.
 * @return true при успешном завершении с кодом 0.
 */
bool runReg(const QStringList &arguments, QString &error)
{
    QProcess process;
    process.setProgram(QStringLiteral("reg.exe"));
    process.setArguments(arguments);
    process.start();

    if (!process.waitForStarted(5000)) {
        error = process.errorString();
        return false;
    }
    if (!process.waitForFinished(30000)) {
        process.kill();
        process.waitForFinished(1000);
        error = QCoreApplication::translate("WindowsRegistryBackup",
                                            "reg.exe не ответил за отведённое время.");
        return false;
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        error = QString::fromLocal8Bit(process.readAllStandardError()).trimmed();
        if (error.isEmpty()) {
            error = QCoreApplication::translate("WindowsRegistryBackup",
                                                "reg.exe завершился с кодом %1.")
                        .arg(process.exitCode());
        }
        return false;
    }
    return true;
}

} // namespace

bool WindowsDeferredDeleter::schedule(const QString &path, QString &error)
{
    if (path.trimmed().isEmpty()) {
        error = QCoreApplication::translate("WindowsDeferredDeleter", "Путь не задан.");
        return false;
    }

    const auto *nativePath = reinterpret_cast<const wchar_t *>(path.utf16());
    if (MoveFileExW(nativePath, nullptr, MOVEFILE_DELAY_UNTIL_REBOOT))
        return true;

    error = QCoreApplication::translate("WindowsDeferredDeleter",
                                        "Windows не приняла путь в очередь удаления (код %1).")
                .arg(static_cast<uint>(GetLastError()));
    return false;
}

bool WindowsRegistryBackup::exportKey(const QString &keyPath, const QString &filePath,
                                      QString &error)
{
    return runReg({QStringLiteral("export"), keyPath, filePath, QStringLiteral("/y")}, error);
}

bool WindowsRegistryBackup::importKey(const QString &filePath, QString &error)
{
    return runReg({QStringLiteral("import"), filePath}, error);
}

bool WindowsRegistryBackup::removeKey(const QString &keyPath, QString &error)
{
    return runReg({QStringLiteral("delete"), keyPath, QStringLiteral("/f")}, error);
}

bool WindowsRegistryBackup::exportValue(const QString &keyPath, const QString &valueName,
                                        const QString &filePath, QString &error)
{
    const QSettings settings(nativeRegistryPath(keyPath), QSettings::NativeFormat);
    if (!settings.contains(valueName)) {
        error =
            QCoreApplication::translate("WindowsRegistryBackup", "Значение реестра не найдено.");
        return false;
    }
    return writeValueBackup(filePath, keyPath, valueName, settings.value(valueName).toString(),
                            error);
}

bool WindowsRegistryBackup::importValue(const QString &filePath, QString &error)
{
    QString keyPath;
    QString valueName;
    QString value;
    if (!readValueBackup(filePath, keyPath, valueName, value, error))
        return false;

    QSettings settings(nativeRegistryPath(keyPath), QSettings::NativeFormat);
    settings.setValue(valueName, value);
    settings.sync();
    if (settings.status() != QSettings::NoError) {
        error = QCoreApplication::translate("WindowsRegistryBackup",
                                            "Не удалось записать значение реестра.");
        return false;
    }
    return true;
}

bool WindowsRegistryBackup::removeValue(const QString &keyPath, const QString &valueName,
                                        QString &error)
{
    QSettings settings(nativeRegistryPath(keyPath), QSettings::NativeFormat);
    settings.remove(valueName);
    settings.sync();
    if (settings.status() != QSettings::NoError) {
        error = QCoreApplication::translate("WindowsRegistryBackup",
                                            "Не удалось удалить значение реестра.");
        return false;
    }
    return true;
}

} // namespace electroclean
