// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef ELECTROCLEAN_PLATFORM_WINDOWS_WINDOWSSTARTUPMANAGER_H
#define ELECTROCLEAN_PLATFORM_WINDOWS_WINDOWSSTARTUPMANAGER_H

#include "platforminterfaces.h"

namespace electroclean {

class WindowsStartupManager final : public IStartupManager
{
public:
    enum class Scope
    {
        User,
        Machine
    };
    enum class RegistryView
    {
        Native,
        X86
    };

    struct ApprovalLocation
    {
        QString key;
        RegistryView view = RegistryView::Native;
    };

    struct RegistryLocation
    {
        Scope scope;
        StartupSource source;
        QString key;
        RegistryView view;
        ApprovalLocation approval;
    };

    struct FolderLocation
    {
        Scope scope;
        QString path; /**< Если не задан, используем соответствующую папку Windows. */
        ApprovalLocation approval;
    };

    WindowsStartupManager();
    /** @brief Использует только переданные источники, без обращения к планировщику. */
    WindowsStartupManager(QList<RegistryLocation> registry, QList<FolderLocation> folders);

    StartupSnapshot load(const Cancelled &cancelled, const Progress &progress) const override;
    StartupChangeResult setEnabled(const StartupEntry &entry, bool enabled) const override;
    StartupChangeResult add(const NewStartupEntry &entry) const override;
    StartupChangeResult remove(const StartupEntry &entry, StartupRemovalMode mode) const override;

private:
    QList<RegistryLocation> m_registry;
    QList<FolderLocation> m_folders;
    bool m_includeScheduler = false;
    bool m_allowSystemElevation = false;
};

} // namespace electroclean

#endif
