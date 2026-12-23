// SPDX-License-Identifier: GPL-3.0-or-later

#include "windowsscheduledstartup.h"

#include <memory>
#include <utility>
#include <vector>

#include <QXmlStreamReader>
#include <qt_windows.h>
#include <oleauto.h>
#include <taskschd.h>
#include <wrl/client.h>

namespace electroclean {
namespace {

using Microsoft::WRL::ComPtr;

bool isElement(const QXmlStreamReader &xml, QLatin1String name)
{
    return xml.name() == name &&
           xml.namespaceUri() ==
               QLatin1String("http://schemas.microsoft.com/windows/2004/02/mit/task");
}

struct LogonTriggers
{
    bool present = false;
    bool enabled = false;
    bool unknown = false;
};

void readTriggers(QXmlStreamReader &xml, LogonTriggers &triggers)
{
    while (xml.readNextStartElement()) {
        if (!isElement(xml, QLatin1String("LogonTrigger"))) {
            xml.skipCurrentElement();
            continue;
        }
        triggers.present = true;
        // В схеме планировщика Enabled по умолчанию true.
        QString enabled = QStringLiteral("true");
        while (xml.readNextStartElement()) {
            if (isElement(xml, QLatin1String("Enabled")))
                enabled = xml.readElementText().trimmed();
            else
                xml.skipCurrentElement();
        }
        if (enabled == QLatin1String("true") || enabled == QLatin1String("1"))
            triggers.enabled = true;
        else if (enabled != QLatin1String("false") && enabled != QLatin1String("0"))
            triggers.unknown = true;
    }
}

struct Principal
{
    QString id;
    QString account;
};

void readPrincipals(QXmlStreamReader &xml, QList<Principal> &principals)
{
    while (xml.readNextStartElement()) {
        if (!isElement(xml, QLatin1String("Principal"))) {
            xml.skipCurrentElement();
            continue;
        }
        const QString id = xml.attributes().value(QLatin1String("id")).toString();
        QString user;
        QString group;
        while (xml.readNextStartElement()) {
            if (isElement(xml, QLatin1String("UserId")))
                user = xml.readElementText().trimmed();
            else if (isElement(xml, QLatin1String("GroupId")))
                group = xml.readElementText().trimmed();
            else
                xml.skipCurrentElement();
        }
        principals.append({id, user.isEmpty() ? group : user});
    }
}

QString principalAccount(const QList<Principal> &principals, const QString &context)
{
    if (context.isEmpty())
        return principals.size() == 1 ? principals.first().account : QString{};
    for (const auto &principal : principals) {
        if (principal.id == context)
            return principal.account;
    }
    return {};
}

struct TaskActions
{
    QString context;
    QStringList commands;
    QString executablePath;
    qsizetype count = 0;
};

void readActions(QXmlStreamReader &xml, TaskActions &actions)
{
    actions.context = xml.attributes().value(QLatin1String("Context")).toString();
    while (xml.readNextStartElement()) {
        ++actions.count;
        if (!isElement(xml, QLatin1String("Exec"))) {
            xml.skipCurrentElement();
            continue;
        }
        QString executable;
        QString arguments;
        while (xml.readNextStartElement()) {
            if (isElement(xml, QLatin1String("Command")))
                executable = xml.readElementText().trimmed();
            else if (isElement(xml, QLatin1String("Arguments")))
                arguments = xml.readElementText();
            else
                xml.skipCurrentElement();
        }
        if (executable.size() >= 2 && executable.startsWith(u'"') && executable.endsWith(u'"'))
            executable = executable.mid(1, executable.size() - 2);
        if (executable.isEmpty())
            continue;
        QString command = u'"' + executable + u'"';
        if (!arguments.isEmpty())
            command += u' ' + arguments;
        actions.commands.append(std::move(command));
        if (actions.count == 1)
            actions.executablePath = std::move(executable);
    }
}

StartupStatus startupStatus(const LogonTriggers &triggers, std::optional<bool> taskEnabled)
{
    if (taskEnabled == false || (!triggers.enabled && !triggers.unknown))
        return StartupStatus::Disabled;
    if (taskEnabled == true && triggers.enabled)
        return StartupStatus::Enabled;
    return StartupStatus::Unknown;
}

struct FreeBString
{
    void operator()(OLECHAR *value) const { SysFreeString(value); }
};
using BString = std::unique_ptr<OLECHAR, FreeBString>;

QString fromBString(const BString &value)
{
    return value ? QString::fromWCharArray(value.get(), SysStringLen(value.get())) : QString{};
}

VARIANT collectionIndex(LONG index)
{
    VARIANT value{};
    value.vt = VT_I4;
    value.lVal = index;
    return value;
}

void readFolderTasks(ITaskFolder *folder, const IStartupManager::Cancelled &cancelled,
                     ScheduledStartupSnapshot &snapshot)
{
    ComPtr<IRegisteredTaskCollection> tasks;
    LONG count = 0;
    if (FAILED(folder->GetTasks(TASK_ENUM_HIDDEN, tasks.GetAddressOf())) || !tasks ||
        FAILED(tasks->get_Count(&count))) {
        snapshot.incomplete = true;
        return;
    }

    for (LONG index = 0; index < count && !cancelled(); ++index) {
        ComPtr<IRegisteredTask> task;
        if (FAILED(tasks->get_Item(collectionIndex(index + 1), task.GetAddressOf())) || !task) {
            snapshot.incomplete = true;
            continue;
        }
        BSTR rawXml = nullptr;
        BSTR rawPath = nullptr;
        const auto xmlResult = task->get_Xml(&rawXml);
        const BString xml(rawXml);
        const auto pathResult = task->get_Path(&rawPath);
        const BString path(rawPath);
        if (FAILED(xmlResult) || FAILED(pathResult) || !xml || !path) {
            snapshot.incomplete = true;
            continue;
        }
        VARIANT_BOOL enabled = VARIANT_FALSE;
        std::optional<bool> taskEnabled;
        if (SUCCEEDED(task->get_Enabled(&enabled)))
            taskEnabled = enabled == VARIANT_TRUE;
        auto parsed = parseScheduledStartupTask(fromBString(xml), fromBString(path), taskEnabled);
        if (!parsed.valid) {
            snapshot.incomplete = true;
        } else if (parsed.startup) {
            if (!taskEnabled.has_value())
                snapshot.incomplete = true;
            snapshot.entries.append(std::move(*parsed.startup));
        }
    }
}

} // namespace

ParsedStartupTask parseScheduledStartupTask(const QString &definition, const QString &path,
                                            std::optional<bool> taskEnabled)
{
    QXmlStreamReader xml(definition);
    while (!xml.atEnd() && !xml.isStartElement()) {
        if (xml.readNext() == QXmlStreamReader::DTD)
            return {};
    }
    if (!isElement(xml, QLatin1String("Task")))
        return {};
    LogonTriggers triggers;
    QList<Principal> principals;
    TaskActions actions;
    while (xml.readNextStartElement()) {
        if (isElement(xml, QLatin1String("Triggers")))
            readTriggers(xml, triggers);
        else if (isElement(xml, QLatin1String("Principals")))
            readPrincipals(xml, principals);
        else if (isElement(xml, QLatin1String("Actions")))
            readActions(xml, actions);
        else
            xml.skipCurrentElement();
    }
    while (!xml.atEnd())
        xml.readNext();
    if (xml.hasError())
        return {};
    if (!triggers.present)
        return {true, std::nullopt};

    ScheduledStartupEntry result;
    result.entry.name = path.section(u'\\', -1);
    if (result.entry.name.isEmpty())
        return {};
    result.entry.location = path;
    result.entry.source = StartupSource::ScheduledTask;
    result.entry.status = startupStatus(triggers, taskEnabled);
    // Переключается только состояние задачи. Триггер при входе и команда не меняются,
    // а непонятное состояние нельзя ни включить, ни выключить.
    result.entry.canToggle =
        taskEnabled.has_value() && result.entry.status != StartupStatus::Unknown;
    result.entry.requiresElevation = result.entry.canToggle;
    result.entry.command = actions.commands.join(u'\n');
    result.entry.account = principalAccount(principals, actions.context);
    if (actions.count == 1)
        result.executablePath = std::move(actions.executablePath);
    return {true, std::move(result)};
}

ScheduledStartupSnapshot readScheduledStartupTasks(const IStartupManager::Cancelled &cancelled)
{
    ScheduledStartupSnapshot snapshot;
    if (cancelled())
        return snapshot;
    ComPtr<ITaskService> service;
    if (FAILED(CoCreateInstance(CLSID_TaskScheduler, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(service.GetAddressOf()))) ||
        !service)
        return {{}, true};

    // Пустые параметры означают локальную службу и учётную запись вызывающего процесса.
    const VARIANT empty{};
    if (FAILED(service->Connect(empty, empty, empty, empty)))
        return {{}, true};
    ComPtr<ITaskFolder> root;
    const BString rootName(SysAllocString(L"\\"));
    if (!rootName || FAILED(service->GetFolder(rootName.get(), root.GetAddressOf())) || !root)
        return {{}, true};

    std::vector<ComPtr<ITaskFolder>> folders;
    folders.push_back(std::move(root));
    while (!folders.empty() && !cancelled()) {
        auto folder = std::move(folders.back());
        folders.pop_back();
        readFolderTasks(folder.Get(), cancelled, snapshot);
        if (cancelled())
            break;
        ComPtr<ITaskFolderCollection> children;
        LONG count = 0;
        if (FAILED(folder->GetFolders(0, children.GetAddressOf())) || !children ||
            FAILED(children->get_Count(&count))) {
            snapshot.incomplete = true;
            continue;
        }
        for (LONG index = 0; index < count && !cancelled(); ++index) {
            ComPtr<ITaskFolder> child;
            if (FAILED(children->get_Item(collectionIndex(index + 1), child.GetAddressOf())) ||
                !child)
                snapshot.incomplete = true;
            else
                folders.push_back(std::move(child));
        }
    }
    return snapshot;
}

} // namespace electroclean
