// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file processmanager.cpp
 * @brief Перечисление и завершение процессов Windows.
 */

#include "processmanager.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <tlhelp32.h>

#include <string>
#include <system_error>

#include <QCoreApplication>
#include <QFileInfo>

namespace electroclean {

namespace {

/** @brief Переводит строку интерфейса. */
QString processText(const char *text)
{
    return QCoreApplication::translate("WindowsProcessManager", text);
}

/**
 * @brief Переводит код ошибки Win32 в текст.
 * @param[in] errorCode Код из GetLastError().
 * @return Понятное описание.
 */
QString systemError(DWORD errorCode)
{
    return QString::fromLocal8Bit(std::system_category().message(int(errorCode)).c_str());
}

} // namespace

QList<ProgramProcess> WindowsProcessManager::processes() const
{
    QList<ProgramProcess> result;
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
        return result;

    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    if (Process32FirstW(snapshot, &entry)) {
        do {
            ProgramProcess process;
            process.processId = qint64(entry.th32ProcessID);
            process.name = QString::fromWCharArray(entry.szExeFile);
            const HANDLE handle =
                OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID);
            if (handle != nullptr) {
                DWORD size = 32768;
                std::wstring buffer(size, L'\0');
                if (QueryFullProcessImageNameW(handle, 0, buffer.data(), &size))
                    process.executablePath = QString::fromWCharArray(buffer.data(), int(size));
                CloseHandle(handle);
            }
            // Процессы 0 и 4 — псевдопроцессы ядра, завершать их нельзя.
            if (process.processId > 4)
                result.append(process);
        } while (Process32NextW(snapshot, &entry));
    }
    CloseHandle(snapshot);
    return result;
}

bool WindowsProcessManager::terminate(qint64 processId, QString &error)
{
    error.clear();
    if (processId <= 4 || processId > qint64(MAXDWORD)) {
        error = processText("Недопустимый идентификатор процесса.");
        return false;
    }

    const HANDLE handle = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, DWORD(processId));
    if (handle == nullptr) {
        error = processText("Не удалось открыть процесс: %1").arg(systemError(GetLastError()));
        return false;
    }

    const BOOL terminated = TerminateProcess(handle, 1);
    if (terminated)
        WaitForSingleObject(handle, 5000);
    else
        error = processText("Не удалось завершить процесс: %1").arg(systemError(GetLastError()));
    CloseHandle(handle);
    return terminated == TRUE;
}

std::unique_ptr<IProcessManager> createProcessManager()
{
    return std::make_unique<WindowsProcessManager>();
}

} // namespace electroclean
