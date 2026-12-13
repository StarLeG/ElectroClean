// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file leftovercategory.cpp
 * @brief Категории остатков для дерева и экспорта.
 */

#include "leftovercategory.h"

#include <QCoreApplication>

namespace electroclean {

namespace {

/** @brief Переводит подпись категории. */
QString categoryText(const char *text)
{
    return QCoreApplication::translate("LeftoverCategory", text);
}

/**
 * @brief Проверяет, похож ли путь на ключ реестра.
 * @param[in] path Путь остатка.
 * @return true для полного пути с именем ветки.
 */
bool isRegistryPath(const QString &path)
{
    const QString upper = path.trimmed().toUpper();
    return upper.startsWith(QStringLiteral("HKEY_")) || upper.startsWith(QStringLiteral("HKCU")) ||
           upper.startsWith(QStringLiteral("HKLM")) || upper.startsWith(QStringLiteral("HKCR")) ||
           upper.startsWith(QStringLiteral("HKU\\")) || upper.startsWith(QStringLiteral("HKCC"));
}

} // namespace

LeftoverCategory leftoverCategory(const Leftover &leftover)
{
    const QString path = leftover.path.trimmed();
    const QString upper = path.toUpper();
    // Задания планировщика — файлы в System32\Tasks, а не ветка реестра.
    if (upper.contains(QStringLiteral("\\SYSTEM32\\TASKS")))
        return LeftoverCategory::ScheduledTasks;
    if (isRegistryPath(path)) {
        // Брандмауэр лежит внутри ветки Services, поэтому проверяется раньше.
        if (upper.contains(QStringLiteral("\\FIREWALLRULES")))
            return LeftoverCategory::Firewall;
        if (upper.contains(QStringLiteral("\\SERVICES\\")))
            return LeftoverCategory::Services;
        if (upper.contains(QStringLiteral("\\TASKS\\")))
            return LeftoverCategory::ScheduledTasks;
        if (upper.contains(QStringLiteral("\\CURRENTVERSION\\RUN")))
            return LeftoverCategory::Startup;
        return LeftoverCategory::Registry;
    }

    const QString lower = path.toLower();
    if (lower.endsWith(QStringLiteral(".lnk")) || lower.endsWith(QStringLiteral(".url")))
        return LeftoverCategory::Shortcuts;
    return LeftoverCategory::Files;
}

QList<LeftoverCategory> leftoverCategories()
{
    return {LeftoverCategory::Files,          LeftoverCategory::Shortcuts,
            LeftoverCategory::Startup,        LeftoverCategory::Services,
            LeftoverCategory::ScheduledTasks, LeftoverCategory::Firewall,
            LeftoverCategory::Registry};
}

QString leftoverCategoryKey(LeftoverCategory category)
{
    switch (category) {
    case LeftoverCategory::Files:
        return QStringLiteral("files");
    case LeftoverCategory::Shortcuts:
        return QStringLiteral("shortcuts");
    case LeftoverCategory::Startup:
        return QStringLiteral("startup");
    case LeftoverCategory::Services:
        return QStringLiteral("services");
    case LeftoverCategory::ScheduledTasks:
        return QStringLiteral("scheduled-tasks");
    case LeftoverCategory::Firewall:
        return QStringLiteral("firewall");
    case LeftoverCategory::Registry:
        return QStringLiteral("registry");
    }
    return QStringLiteral("registry");
}

QString leftoverCategoryLabel(LeftoverCategory category)
{
    switch (category) {
    case LeftoverCategory::Files:
        return categoryText("Файлы и каталоги");
    case LeftoverCategory::Shortcuts:
        return categoryText("Ярлыки");
    case LeftoverCategory::Startup:
        return categoryText("Автозапуск");
    case LeftoverCategory::Services:
        return categoryText("Службы");
    case LeftoverCategory::ScheduledTasks:
        return categoryText("Задания планировщика");
    case LeftoverCategory::Firewall:
        return categoryText("Брандмауэр");
    case LeftoverCategory::Registry:
        return categoryText("Реестр");
    }
    return categoryText("Реестр");
}

} // namespace electroclean
