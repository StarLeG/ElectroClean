// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file programlistmodel.h
 * @brief Табличная модель списка установленных программ.
 */

#ifndef ELECTROCLEAN_CORE_PROGRAMLISTMODEL_H
#define ELECTROCLEAN_CORE_PROGRAMLISTMODEL_H

#include "platforminterfaces.h"

#include <optional>

#include <QAbstractTableModel>

namespace electroclean {

/**
 * @brief Столбцы таблицы программ.
 *
 * Порядок значений совпадает с порядком столбцов на экране.
 */
enum class ProgramColumn
{
    Name = 0,        /**< Имя. */
    Publisher,       /**< Издатель. */
    Version,         /**< Версия. */
    Size,            /**< Размер. */
    InstallDate,     /**< Дата установки. */
    InstallLocation, /**< Путь установки. */
    Architecture,    /**< Разрядность. */
    Tracked,         /**< Признак отслеженной установки. */
    Count            /**< Число столбцов, не столбец. */
};

/**
 * @brief Список установленных программ как таблица Qt.
 *
 * Хранит записи и отдаёт их построчно. Сортировку и поиск не выполняет — это
 * делает прокси-модель поверх, поэтому смена фильтра не перечитывает данные.
 * Сравнение для сортировки идёт по сырым значениям (размер в байтах, дата), а
 * на экран выводится уже оформленный текст.
 */
class ProgramListModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    /**
     * @brief Создаёт пустую модель.
     * @param[in] parent Владелец модели.
     */
    explicit ProgramListModel(QObject *parent = nullptr);

    /**
     * @brief Заменяет содержимое списка.
     * @param[in] programs Новые записи; прежние отбрасываются.
     */
    void setPrograms(const QList<InstalledProgram> &programs);

    /**
     * @brief Возвращает запись строки.
     * @param[in] row Номер строки в этой модели, не в прокси.
     * @return Запись либо пустое значение, если номера строки нет.
     */
    std::optional<InstalledProgram> programAt(int row) const;

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation,
                        int role = Qt::DisplayRole) const override;

private:
    QList<InstalledProgram> m_programs; /**< Записи списка в исходном порядке. */
};

} // namespace electroclean

#endif
