// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file programlistmodel.cpp
 * @brief Табличная модель списка установленных программ.
 */

#include "programlistmodel.h"

#include <QLocale>

namespace electroclean {

namespace {

/**
 * @brief Форматирует размер для показа в ячейке.
 * @param[in] sizeBytes Размер в байтах; 0 означает, что размер неизвестен.
 * @return Текст размера либо пустая строка для неизвестного.
 */
QString formatSize(qint64 sizeBytes)
{
    if (sizeBytes <= 0)
        return {};
    return QLocale().formattedDataSize(sizeBytes);
}

} // namespace

ProgramListModel::ProgramListModel(QObject *parent) : QAbstractTableModel(parent) {}

void ProgramListModel::setPrograms(const QList<InstalledProgram> &programs)
{
    beginResetModel();
    m_programs = programs;
    endResetModel();
}

std::optional<InstalledProgram> ProgramListModel::programAt(int row) const
{
    if (row < 0 || row >= m_programs.size())
        return std::nullopt;
    return m_programs.at(row);
}

int ProgramListModel::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid())
        return 0;
    // size() возвращает qsizetype, а модель Qt ждёт int. Список программ в этот
    // предел укладывается, но сужение нужно сделать явным.
    return static_cast<int>(m_programs.size());
}

int ProgramListModel::columnCount(const QModelIndex &parent) const
{
    if (parent.isValid())
        return 0;
    return static_cast<int>(ProgramColumn::Count);
}

QVariant ProgramListModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_programs.size())
        return {};

    const InstalledProgram &program = m_programs.at(index.row());
    const auto column = static_cast<ProgramColumn>(index.column());

    // Для сортировки отдаются сырые значения: размер числом, дата датой.
    // Строковое сравнение «9 МБ» и «12 КБ» дало бы неверный порядок.
    if (role == Qt::UserRole) {
        switch (column) {
        case ProgramColumn::Size:
            return program.sizeBytes;
        case ProgramColumn::InstallDate:
            return program.installDate;
        case ProgramColumn::Tracked:
            return program.isTracked;
        default:
            break;
        }
    }

    if (role != Qt::DisplayRole)
        return {};

    switch (column) {
    case ProgramColumn::Name:
        return program.name;
    case ProgramColumn::Publisher:
        return program.publisher;
    case ProgramColumn::Version:
        return program.version;
    case ProgramColumn::Size:
        return formatSize(program.sizeBytes);
    case ProgramColumn::InstallDate:
        return program.installDate.isValid() ? program.installDate.toString(Qt::ISODate)
                                             : QString();
    case ProgramColumn::InstallLocation:
        return program.installLocation;
    case ProgramColumn::Architecture:
        return program.architecture;
    case ProgramColumn::Tracked:
        return program.isTracked ? tr("Да") : QString();
    case ProgramColumn::Count:
        break;
    }
    return {};
}

QVariant ProgramListModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
        return {};

    switch (static_cast<ProgramColumn>(section)) {
    case ProgramColumn::Name:
        return tr("Имя");
    case ProgramColumn::Publisher:
        return tr("Издатель");
    case ProgramColumn::Version:
        return tr("Версия");
    case ProgramColumn::Size:
        return tr("Размер");
    case ProgramColumn::InstallDate:
        return tr("Установлена");
    case ProgramColumn::InstallLocation:
        return tr("Путь установки");
    case ProgramColumn::Architecture:
        return tr("Разрядность");
    case ProgramColumn::Tracked:
        return tr("Отслежено");
    case ProgramColumn::Count:
        break;
    }
    return {};
}

} // namespace electroclean
