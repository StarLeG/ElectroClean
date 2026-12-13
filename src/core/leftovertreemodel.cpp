// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file leftovertreemodel.cpp
 * @brief Дерево найденных остатков с флажками для мастера удаления.
 */

#include "leftovertreemodel.h"

#include "leftovermatcher.h"

#include <algorithm>

#include <QCoreApplication>

namespace electroclean {

namespace {

/** @brief Служебный бит, отделяющий индекс остатка от строки категории. */
constexpr quintptr ChildIdentifierBit = quintptr(1) << (sizeof(quintptr) * 8 - 1);

/** @brief Переводит подпись интерфейса. */
QString modelText(const char *text)
{
    return QCoreApplication::translate("LeftoverTreeModel", text);
}

/**
 * @brief Переводит уверенность в подпись для пользователя.
 * @param[in] confidence Оценка сопоставления.
 * @return «Высокая», «Средняя» или «Низкая».
 */
QString confidenceLabel(MatchConfidence confidence)
{
    switch (confidence) {
    case MatchConfidence::High:
        return modelText("Высокая");
    case MatchConfidence::Medium:
        return modelText("Средняя");
    case MatchConfidence::Low:
        return modelText("Низкая");
    }
    return modelText("Низкая");
}

} // namespace

LeftoverTreeModel::LeftoverTreeModel(QObject *parent) : QAbstractItemModel(parent) {}

void LeftoverTreeModel::setLeftovers(const QList<Leftover> &leftovers)
{
    beginResetModel();
    m_leftovers = leftovers;
    m_checked.clear();
    m_checked.reserve(leftovers.size());
    for (const Leftover &leftover : leftovers) {
        m_checked.append(leftover.isRelated &&
                         LeftoverMatcher::isCheckedByDefault(leftover.confidence));
    }

    m_groups.clear();
    m_groupOfLeftover.clear();
    const QList<LeftoverCategory> categories = leftoverCategories();
    for (LeftoverCategory category : categories) {
        Group group;
        group.category = category;
        for (int index = 0; index < leftovers.size(); ++index) {
            if (leftoverCategory(leftovers.at(index)) != category)
                continue;
            group.leftovers.append(index);
            m_groupOfLeftover.insert(index, int(m_groups.size()));
        }
        if (!group.leftovers.isEmpty())
            m_groups.append(group);
    }
    endResetModel();
    emitCheckedCount();
}

QList<Leftover> LeftoverTreeModel::checkedLeftovers() const
{
    QList<Leftover> selected;
    for (int index = 0; index < m_leftovers.size(); ++index) {
        if (m_checked.value(index, false))
            selected.append(m_leftovers.at(index));
    }
    return selected;
}

int LeftoverTreeModel::checkedCount() const
{
    return int(std::count(m_checked.cbegin(), m_checked.cend(), true));
}

void LeftoverTreeModel::setAllChecked(bool checked)
{
    if (m_checked.isEmpty())
        return;
    for (int index = 0; index < m_checked.size(); ++index)
        m_checked[index] = checked;

    for (int groupRow = 0; groupRow < m_groups.size(); ++groupRow) {
        const QModelIndex group = index(groupRow, Path, QModelIndex());
        emit dataChanged(group, index(groupRow, ColumnCount - 1, QModelIndex()),
                         {Qt::CheckStateRole});
        for (int childRow = 0; childRow < m_groups.at(groupRow).leftovers.size(); ++childRow) {
            const QModelIndex child = childIndex(groupRow, childRow, Path);
            emit dataChanged(child, child, {Qt::CheckStateRole});
        }
    }
    emitCheckedCount();
}

std::optional<Leftover> LeftoverTreeModel::leftoverAt(const QModelIndex &index) const
{
    const int leftoverIndex = leftoverIndexFor(index);
    if (leftoverIndex < 0 || leftoverIndex >= m_leftovers.size())
        return std::nullopt;
    return m_leftovers.at(leftoverIndex);
}

bool LeftoverTreeModel::isCategory(const QModelIndex &index) const
{
    return index.isValid() && index.internalId() < ChildIdentifierBit;
}

QModelIndex LeftoverTreeModel::index(int row, int column, const QModelIndex &parent) const
{
    if (!hasIndex(row, column, parent))
        return {};

    if (!parent.isValid())
        return createIndex(row, column, quintptr(row + 1));

    if (parent.internalId() >= ChildIdentifierBit)
        return {};
    const int groupRow = int(parent.internalId()) - 1;
    if (groupRow < 0 || groupRow >= m_groups.size())
        return {};
    const Group &group = m_groups.at(groupRow);
    if (row < 0 || row >= group.leftovers.size())
        return {};
    return createIndex(row, column, ChildIdentifierBit | quintptr(group.leftovers.at(row)));
}

QModelIndex LeftoverTreeModel::parent(const QModelIndex &index) const
{
    if (!index.isValid() || index.internalId() < ChildIdentifierBit)
        return {};

    const int leftoverIndex = int(index.internalId() & ~ChildIdentifierBit);
    const int groupRow = m_groupOfLeftover.value(leftoverIndex, -1);
    if (groupRow < 0)
        return {};
    return createIndex(groupRow, Path, quintptr(groupRow + 1));
}

int LeftoverTreeModel::rowCount(const QModelIndex &parent) const
{
    if (!parent.isValid())
        return int(m_groups.size());
    // Дети есть только у первого столбца; иначе QAbstractItemModelTester
    // считает, что второй столбец дублирует дерево.
    if (parent.column() != Path)
        return 0;
    if (parent.internalId() >= ChildIdentifierBit)
        return 0;
    const int groupRow = int(parent.internalId()) - 1;
    if (groupRow < 0 || groupRow >= m_groups.size())
        return 0;
    return int(m_groups.at(groupRow).leftovers.size());
}

int LeftoverTreeModel::columnCount(const QModelIndex &parent) const
{
    Q_UNUSED(parent)
    return ColumnCount;
}

QVariant LeftoverTreeModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid())
        return {};

    const int leftoverIndex = leftoverIndexFor(index);
    if (leftoverIndex < 0) {
        if (isCategory(index)) {
            if (role == Qt::DisplayRole) {
                const Group &group = m_groups.at(index.row());
                if (index.column() == Path)
                    return leftoverCategoryLabel(group.category);
                if (index.column() == Confidence)
                    return int(group.leftovers.size());
            }
            if (role == Qt::CheckStateRole && index.column() == Path)
                return int(groupCheckState(index.row()));
        }
        return {};
    }

    const Leftover &leftover = m_leftovers.at(leftoverIndex);
    switch (role) {
    case Qt::DisplayRole:
        if (index.column() == Path)
            return leftover.path;
        if (index.column() == Confidence)
            return confidenceLabel(leftover.confidence);
        if (index.column() == Reason)
            return leftover.reason;
        return {};
    case Qt::CheckStateRole:
        if (index.column() == Path)
            return int(m_checked.value(leftoverIndex, false) ? Qt::Checked : Qt::Unchecked);
        return {};
    case Qt::ToolTipRole:
        return leftover.path;
    default:
        return {};
    }
}

bool LeftoverTreeModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
    if (role != Qt::CheckStateRole || !index.isValid() || index.column() != Path)
        return false;

    const bool checked = value.toInt() == Qt::Checked;
    const int leftoverIndex = leftoverIndexFor(index);
    if (leftoverIndex >= 0) {
        if (m_checked.value(leftoverIndex) == checked)
            return false;
        m_checked[leftoverIndex] = checked;
        emit dataChanged(index, index, {Qt::CheckStateRole});
        const QModelIndex group = parent(index);
        emit dataChanged(group, group, {Qt::CheckStateRole});
        emitCheckedCount();
        return true;
    }

    if (!isCategory(index))
        return false;

    const Group &group = m_groups.at(index.row());
    bool changed = false;
    for (int childRow = 0; childRow < group.leftovers.size(); ++childRow) {
        const int childLeftover = group.leftovers.at(childRow);
        if (m_checked.value(childLeftover) == checked)
            continue;
        m_checked[childLeftover] = checked;
        changed = true;
        const QModelIndex child = childIndex(index.row(), childRow, Path);
        emit dataChanged(child, child, {Qt::CheckStateRole});
    }
    if (changed) {
        emit dataChanged(index, index, {Qt::CheckStateRole});
        emitCheckedCount();
    }
    return changed;
}

Qt::ItemFlags LeftoverTreeModel::flags(const QModelIndex &index) const
{
    if (!index.isValid())
        return Qt::NoItemFlags;
    return Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable;
}

QVariant LeftoverTreeModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
        return {};
    switch (section) {
    case Path:
        return modelText("Остаток");
    case Confidence:
        return modelText("Уверенность");
    case Reason:
        return modelText("Почему найдено");
    default:
        return {};
    }
}

Qt::CheckState LeftoverTreeModel::groupCheckState(int groupRow) const
{
    if (groupRow < 0 || groupRow >= m_groups.size())
        return Qt::Unchecked;
    const Group &group = m_groups.at(groupRow);
    int checked = 0;
    for (int leftoverIndex : group.leftovers) {
        if (m_checked.value(leftoverIndex, false))
            ++checked;
    }
    if (checked == 0)
        return Qt::Unchecked;
    if (checked == group.leftovers.size())
        return Qt::Checked;
    return Qt::PartiallyChecked;
}

QModelIndex LeftoverTreeModel::childIndex(int groupRow, int childRow, int column) const
{
    if (groupRow < 0 || groupRow >= m_groups.size())
        return {};
    const Group &group = m_groups.at(groupRow);
    if (childRow < 0 || childRow >= group.leftovers.size())
        return {};
    return createIndex(childRow, column,
                       ChildIdentifierBit | quintptr(group.leftovers.at(childRow)));
}

int LeftoverTreeModel::leftoverIndexFor(const QModelIndex &index) const
{
    if (!index.isValid() || index.internalId() < ChildIdentifierBit)
        return -1;
    return int(index.internalId() & ~ChildIdentifierBit);
}

void LeftoverTreeModel::emitCheckedCount()
{
    emit checkedCountChanged(checkedCount());
}

} // namespace electroclean
