// SPDX-License-Identifier: GPL-3.0-or-later
/** @file batchremoval.cpp
 * @brief Последовательный запуск и проверка пересечений перед пакетной очисткой.
 */
#include "batchremoval.h"
#include "protectedlocations.h"
#include <QDir>
#include <QSet>
#include <algorithm>
#include <utility>

namespace electroclean {
namespace {
/** @brief Строит ключ сравнения, отделяя значения от подразделов с тем же именем.
 * @param[in] path Путь объекта; у значения имя уже включено в конец пути сканером.
 * @param[in] value Имя значения реестра.
 * @return Путь для сравнения по границам компонентов, не для удаления.
 */
QString objectKey(QString path, const QString &value = {})
{
    path = path.trimmed();
    if (ProtectedLocations::isRegistryKey(path)) {
        if (!value.isEmpty())
            path = path.section(QLatin1Char('\\'), 0, -2);
        path = ProtectedLocations::normalizedRegistryKey(path).toCaseFolded();
        path.replace(QLatin1Char('\\'), QLatin1Char('/'));
        if (!value.isEmpty())
            path += QStringLiteral("/\0") + value.toCaseFolded();
        return path;
    }
    if (path.size() > 1 && path.at(1) == QLatin1Char(':'))
        path = path.toCaseFolded().replace(QLatin1Char('\\'), QLatin1Char('/'));
    return QDir::cleanPath(path);
}

/** @brief Получает ключ сравнения кандидата.
 * @param[in] item Кандидат из сканера.
 * @return Ключ с учётом вида объекта.
 */
QString keyOf(const Leftover &item)
{
    return objectKey(item.path, item.registryValueName);
}
} // namespace

BatchRemoval::BatchRemoval(const QList<InstalledProgram> &programs, BatchMode mode,
                           const std::function<bool(const QString &)> &validKey)
    : operation(mode)
{
    for (const auto &program : programs) {
        const bool store = program.group == ProgramGroup::Store;
        BatchState state = BatchState::Skipped;
        if (mode == BatchMode::Uninstall) {
            const bool supported = store ? program.source == QStringLiteral("appx") &&
                                               !program.packageFullName.isEmpty() &&
                                               !program.identifier.isEmpty()
                                         : !program.uninstallString.trimmed().isEmpty();
            if (supported)
                state = BatchState::Pending;
        } else if (!store &&
                   (mode == BatchMode::Force || (validKey && validKey(program.registryPath)))) {
            state = BatchState::Ready;
        }
        rows.append(BatchRow{program, state, {}});
    }
}

bool BatchRemoval::hasWork() const
{
    return std::any_of(rows.cbegin(), rows.cend(), [](const BatchRow &row) {
        return row.state == BatchState::Pending || row.state == BatchState::Ready;
    });
}

qsizetype BatchRemoval::next()
{
    if (m_active >= 0 || m_cancelled)
        return -1;
    while (m_cursor < rows.size()) {
        const auto index = m_cursor++;
        if (rows.at(index).state == BatchState::Pending) {
            m_active = index;
            return index;
        }
    }
    return -1;
}

bool BatchRemoval::finish(qsizetype index, bool success, const QString &detail)
{
    if (index < 0 || index != m_active)
        return false;
    rows[index].state = success ? BatchState::Success : BatchState::Failed;
    rows[index].detail = detail;
    m_active = -1;
    return true;
}

void BatchRemoval::cancel()
{
    m_cancelled = true;
    for (qsizetype i = m_cursor; i < rows.size(); ++i) {
        if (rows.at(i).state == BatchState::Pending)
            rows[i].state = BatchState::Cancelled;
    }
}

QList<qsizetype> BatchRemoval::scanRows(bool preview) const
{
    QList<qsizetype> indices;
    if (m_cancelled)
        return indices;
    for (qsizetype i = 0; i < rows.size(); ++i) {
        const auto &row = rows.at(i);
        if (row.program.group != ProgramGroup::Store &&
            (row.state == BatchState::Ready || row.state == BatchState::Success ||
             (preview && row.state == BatchState::Pending)))
            indices.append(i);
    }
    return indices;
}

void BatchCandidates::add(qsizetype row, const Leftover &item)
{
    if (!item.isRelated || item.path.trimmed().isEmpty())
        return;
    auto &sources = m_owners[keyOf(item)];
    if (sources.isEmpty())
        m_items.append(item);
    if (!sources.contains(row))
        sources.append(row);
}

QList<qsizetype> BatchCandidates::owners(const Leftover &item) const
{
    return m_owners.value(keyOf(item));
}

QList<Leftover> BatchCandidates::review(const BatchRemoval &queue)
{
    excluded.clear();
    QSet<QString> blocked;
    for (const auto &row : queue.rows) {
        if (row.state == BatchState::Failed || row.state == BatchState::Skipped ||
            row.program.group == ProgramGroup::Store) {
            for (const auto &path : {row.program.installLocation, row.program.registryPath}) {
                if (!path.trimmed().isEmpty())
                    blocked.insert(objectKey(path));
            }
        }
    }
    QList<Leftover> result;
    for (auto item : std::as_const(m_items)) {
        const QString key = keyOf(item);
        const bool conflict =
            std::any_of(blocked.cbegin(), blocked.cend(), [&key](const QString &root) {
                return key == root || key.startsWith(root + QLatin1Char('/')) ||
                       root.startsWith(key + QLatin1Char('/'));
            });
        if (conflict || ProtectedLocations::isProtected(item.path)) {
            excluded.append(item.path);
            continue;
        }
        const auto sources = owners(item);
        QStringList labels;
        for (auto row : sources)
            labels.append(
                QStringLiteral("#%1 %2").arg(row + 1).arg(queue.rows.at(row).program.name));
        if (sources.size() > 1)
            item.confidence = MatchConfidence::Low;
        item.reason = labels.join(QStringLiteral(", ")) + QStringLiteral(": ") + item.reason;
        result.append(item);
    }
    return result;
}

QList<Leftover> BatchCandidates::selection(const QList<Leftover> &all,
                                           const QList<Leftover> &checked)
{
    QSet<QString> selected;
    for (const auto &item : checked)
        selected.insert(keyOf(item));
    QList<Leftover> result;
    for (const auto &item : all) {
        QString key = keyOf(item);
        const bool marked = selected.contains(key);
        bool covered = false;
        while (key.lastIndexOf(QLatin1Char('/')) > 0) {
            key.truncate(key.lastIndexOf(QLatin1Char('/')));
            if (selected.contains(key)) {
                covered = true;
                break;
            }
        }
        if (covered && !marked)
            return {};
        if (marked && !covered)
            result.append(item);
    }
    return result;
}
} // namespace electroclean
