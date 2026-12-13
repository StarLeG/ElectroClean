// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file processmanager.h
 * @brief Перечисление и завершение процессов Windows.
 */

#ifndef ELECTROCLEAN_PLATFORM_WINDOWS_PROCESSMANAGER_H
#define ELECTROCLEAN_PLATFORM_WINDOWS_PROCESSMANAGER_H

#include "platforminterfaces.h"

#include <memory>

namespace electroclean {

/**
 * @brief Работает с процессами через снимок Toolhelp и Win32 API.
 *
 * Для чужих процессов с более высоким уровнем целостности путь может быть
 * недоступен; тогда остаётся имя исполняемого файла. Завершение требует прав на
 * процесс и не запрашивает повышение самостоятельно.
 */
class WindowsProcessManager final : public IProcessManager
{
public:
    /** @copydoc IProcessManager::processes */
    QList<ProgramProcess> processes() const override;
    /** @copydoc IProcessManager::terminate */
    bool terminate(qint64 processId, QString &error) override;
};

/**
 * @brief Создаёт менеджер процессов Windows.
 * @return Реализация для текущей платформы. Владение переходит вызывающему.
 */
std::unique_ptr<IProcessManager> createProcessManager();

} // namespace electroclean

#endif
