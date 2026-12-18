// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef ELECTROCLEAN_PLATFORM_WINDOWS_WINDOWSSCHEDULEDSTARTUP_H
#define ELECTROCLEAN_PLATFORM_WINDOWS_WINDOWSSCHEDULEDSTARTUP_H

#include "platforminterfaces.h"

#include <optional>

namespace electroclean {

struct ScheduledStartupEntry
{
    StartupEntry entry;
    QString executablePath; /**< Цель, только если у задачи одно действие Exec. */
};

struct ParsedStartupTask
{
    bool valid = false;
    std::optional<ScheduledStartupEntry> startup; /**< Пусто, если нет триггера при входе. */
};

struct ScheduledStartupSnapshot
{
    QList<ScheduledStartupEntry> entries;
    bool incomplete = false;
};

/** @brief Извлекает запись автозапуска из XML определения задачи, не запуская её. */
ParsedStartupTask parseScheduledStartupTask(const QString &xml, const QString &path,
                                            std::optional<bool> taskEnabled);

/** @brief Читает доступные задачи локального планировщика. COM должен быть инициализирован. */
ScheduledStartupSnapshot readScheduledStartupTasks(const IStartupManager::Cancelled &cancelled);

} // namespace electroclean

#endif
