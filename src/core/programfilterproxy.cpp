// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file programfilterproxy.cpp
 * @brief Фильтр списка программ по тексту и группе.
 */

#include "programfilterproxy.h"

#include "programlistmodel.h"

namespace electroclean {

ProgramFilterProxy::ProgramFilterProxy(QObject *parent) : QSortFilterProxyModel(parent)
{
    setDynamicSortFilter(true);
    setSortRole(Qt::UserRole);
}

void ProgramFilterProxy::setFilterText(const QString &text)
{
    const QString folded = text.trimmed().toLower();
    if (folded == m_filterText)
        return;
    m_filterText = folded;
    invalidateRows();
}

void ProgramFilterProxy::setGroup(ProgramGroup group)
{
    if (group == m_group)
        return;
    m_group = group;
    invalidateRows();
}

void ProgramFilterProxy::invalidateRows()
{
    // beginFilterChange заменил invalidateFilter в Qt 6.10, а в 6.9 был
    // добавлен как новый. На Qt 6.5 его нет, поэтому там остаётся прежний вызов.
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    beginFilterChange();
    endFilterChange(QSortFilterProxyModel::Direction::Rows);
#else
    invalidateFilter();
#endif
}

bool ProgramFilterProxy::filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const
{
    Q_UNUSED(sourceParent)
    const auto *programs = qobject_cast<const ProgramListModel *>(sourceModel());
    if (!programs)
        return false;

    const std::optional<InstalledProgram> program = programs->programAt(sourceRow);
    if (!program || program->group != m_group)
        return false;

    if (m_filterText.isEmpty())
        return true;

    const auto contains = [this](const QString &field) {
        return field.contains(m_filterText, Qt::CaseInsensitive);
    };
    return contains(program->name) || contains(program->publisher) || contains(program->version);
}

bool ProgramFilterProxy::lessThan(const QModelIndex &left, const QModelIndex &right) const
{
    const QVariant leftValue = sourceModel()->data(left, Qt::UserRole);
    const QVariant rightValue = sourceModel()->data(right, Qt::UserRole);

    // Столбцы без сырого значения сортируются по видимому тексту.
    if (!leftValue.isValid() || !rightValue.isValid()) {
        return sourceModel()->data(left, Qt::DisplayRole).toString() <
               sourceModel()->data(right, Qt::DisplayRole).toString();
    }

    // QVariant сам оператора «меньше» не определяет, поэтому сравниваются
    // конкретные типы, которые модель кладёт в роль сортировки.
    if (leftValue.userType() == QMetaType::LongLong)
        return leftValue.toLongLong() < rightValue.toLongLong();
    if (leftValue.userType() == QMetaType::QDate)
        return leftValue.toDate() < rightValue.toDate();
    if (leftValue.userType() == QMetaType::Bool)
        return leftValue.toBool() < rightValue.toBool();

    return leftValue.toString() < rightValue.toString();
}

} // namespace electroclean
