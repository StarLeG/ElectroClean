// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file processmanager.cpp
 * @brief Перечисление и завершение процессов Linux через /proc.
 */

#include "processmanager.h"

#include <cerrno>
#include <csignal>
#include <cstring>
#include <limits>

#include <sys/types.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>

namespace electroclean {

namespace {

/** @brief Переводит строку интерфейса. */
QString processText(const char *text)
{
    return QCoreApplication::translate("LinuxProcessManager", text);
}

} // namespace

QList<ProgramProcess> LinuxProcessManager::processes() const
{
    QList<ProgramProcess> result;
    const QDir proc(QStringLiteral("/proc"));
    const QStringList entries = proc.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &entry : entries) {
        bool isNumber = false;
        const qint64 processId = entry.toLongLong(&isNumber);
        if (!isNumber || processId <= 0)
            continue;

        const QString executable = QFile::symLinkTarget(QStringLiteral("/proc/%1/exe").arg(entry));
        ProgramProcess process;
        process.processId = processId;
        process.executablePath = executable;
        process.name = QFileInfo(executable).fileName();
        result.append(process);
    }
    return result;
}

bool LinuxProcessManager::terminate(qint64 processId, QString &error)
{
    error.clear();
    if (processId <= 0 || processId > qint64(std::numeric_limits<pid_t>::max())) {
        error = processText("Недопустимый идентификатор процесса.");
        return false;
    }
    if (::kill(pid_t(processId), SIGTERM) != 0) {
        error = processText("Не удалось завершить процесс: %1")
                    .arg(QString::fromLocal8Bit(std::strerror(errno)));
        return false;
    }
    return true;
}

std::unique_ptr<IProcessManager> createProcessManager()
{
    return std::make_unique<LinuxProcessManager>();
}

} // namespace electroclean
