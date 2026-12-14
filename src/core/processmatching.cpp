// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file processmatching.cpp
 * @brief Отбор процессов, принадлежащих удаляемой программе.
 */

#include "processmatching.h"

#include "leftovermatcher.h"

#include <QCoreApplication>

namespace electroclean {

namespace {

/**
 * @brief Оценивает, похож ли текст на след программы.
 * @param[in] program Удаляемая программа.
 * @param[in] text Имя файла или полный путь процесса.
 * @return true только при средней или высокой уверенности.
 */
bool hasReliableMatch(const InstalledProgram &program, const QString &text)
{
    if (text.trimmed().isEmpty())
        return false;
    const Leftover leftover = LeftoverMatcher::evaluate(program, text);
    return leftover.isRelated && LeftoverMatcher::isCheckedByDefault(leftover.confidence);
}

} // namespace

bool processBelongsToProgram(const ProgramProcess &process, const InstalledProgram &program)
{
    if (process.processId <= 0)
        return false;
    if (QCoreApplication::instance() != nullptr &&
        process.processId == QCoreApplication::applicationPid()) {
        return false;
    }

    if (hasReliableMatch(program, process.executablePath))
        return true;
    // Имя процесса — не путь: защита путей отбросила бы его как относительный.
    return LeftoverMatcher::nameMatches(program, process.name);
}

QList<ProgramProcess> programProcesses(const QList<ProgramProcess> &processes,
                                       const InstalledProgram &program)
{
    QList<ProgramProcess> matching;
    for (const ProgramProcess &process : processes) {
        if (processBelongsToProgram(process, program))
            matching.append(process);
    }
    return matching;
}

} // namespace electroclean
