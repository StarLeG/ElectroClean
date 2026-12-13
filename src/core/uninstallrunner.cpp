// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file uninstallrunner.cpp
 * @brief Разбор команды штатного деинсталлятора и её асинхронный запуск.
 */

#include "uninstallrunner.h"

#include <QFileInfo>
#include <QProcess>

namespace electroclean {

UninstallCommand UninstallCommand::parse(const QString &commandLine)
{
    UninstallCommand command;
    const QString trimmed = commandLine.trimmed();
    if (trimmed.isEmpty())
        return command;

    QStringList parts = QProcess::splitCommand(trimmed);
    if (parts.isEmpty())
        return command;

    // Некоторые установщики пишут путь с пробелами без кавычек. Если первая
    // часть не существует, а вся строка — существующий файл, доверяем строке.
    if (parts.size() > 1 && !QFileInfo::exists(parts.first()) && QFileInfo(trimmed).isFile())
        parts = QStringList{trimmed};

    command.program = parts.takeFirst();
    command.arguments = parts;
    return command;
}

UninstallRunner::UninstallRunner(QObject *parent) : QObject(parent) {}

UninstallRunner::~UninstallRunner()
{
    if (m_process != nullptr && m_process->state() != QProcess::NotRunning) {
        m_process->kill();
        m_process->waitForFinished(3000);
    }
}

bool UninstallRunner::start(const QString &commandLine, QString &error)
{
    error.clear();
    if (isRunning()) {
        error = tr("Деинсталлятор уже запущен.");
        return false;
    }

    const UninstallCommand command = UninstallCommand::parse(commandLine);
    if (!command.isValid()) {
        error = tr("В записи программы нет команды удаления.");
        return false;
    }

    if (m_process == nullptr) {
        m_process = new QProcess(this);
        connect(m_process, &QProcess::errorOccurred, this,
                [this](QProcess::ProcessError processError) {
                    if (processError == QProcess::FailedToStart) {
                        reportFinished(false, -1,
                                       m_process->errorString().isEmpty()
                                           ? tr("Не удалось запустить деинсталлятор.")
                                           : m_process->errorString());
                    }
                });
        connect(m_process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
                [this](int exitCode, QProcess::ExitStatus status) {
                    if (m_cancelRequested) {
                        reportFinished(false, exitCode, tr("Запуск деинсталлятора отменён."));
                        return;
                    }
                    const bool success = status == QProcess::NormalExit && exitCode == 0;
                    const QString message =
                        success ? tr("Штатный деинсталлятор завершился успешно.")
                                : tr("Штатный деинсталлятор завершился с кодом %1.").arg(exitCode);
                    reportFinished(success, exitCode, message);
                });
    }

    m_cancelRequested = false;
    m_finishedReported = false;
    m_process->start(command.program, command.arguments);
    emit started();
    return true;
}

void UninstallRunner::cancel()
{
    if (!isRunning())
        return;
    m_cancelRequested = true;
    m_process->kill();
}

bool UninstallRunner::isRunning() const
{
    return m_process != nullptr && m_process->state() != QProcess::NotRunning;
}

void UninstallRunner::reportFinished(bool success, int exitCode, const QString &message)
{
    if (m_finishedReported)
        return;
    m_finishedReported = true;
    emit finished(success, exitCode, message);
}

} // namespace electroclean
