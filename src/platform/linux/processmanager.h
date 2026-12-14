// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file processmanager.h
 * @brief Перечисление и завершение процессов Linux через /proc.
 */

#ifndef ELECTROCLEAN_PLATFORM_LINUX_PROCESSMANAGER_H
#define ELECTROCLEAN_PLATFORM_LINUX_PROCESSMANAGER_H

#include "platforminterfaces.h"

#include <memory>

namespace electroclean {

/**
 * @brief Читает процессы из /proc и завершает их сигналом SIGTERM.
 *
 * Символическая ссылка /proc/<pid>/exe может быть недоступна для чужих
 * процессов; в этом случае остаётся имя файла, полученное из ссылки или пустое.
 */
class LinuxProcessManager final : public IProcessManager
{
public:
    /** @copydoc IProcessManager::processes */
    QList<ProgramProcess> processes() const override;
    /** @copydoc IProcessManager::terminate */
    bool terminate(qint64 processId, QString &error) override;
};

/**
 * @brief Создаёт менеджер процессов Linux.
 * @return Реализация для текущей платформы. Владение переходит вызывающему.
 */
std::unique_ptr<IProcessManager> createProcessManager();

} // namespace electroclean

#endif
