// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file programfilterproxy.h
 * @brief Фильтр списка программ по тексту и группе.
 */

#ifndef ELECTROCLEAN_CORE_PROGRAMFILTERPROXY_H
#define ELECTROCLEAN_CORE_PROGRAMFILTERPROXY_H

#include "platforminterfaces.h"

#include <QSortFilterProxyModel>

namespace electroclean {

/**
 * @brief Оставляет в списке программы выбранной группы, подходящие под текст.
 *
 * Текст ищется по имени, издателю и версии без учёта регистра. Сравнение идёт
 * по заранее приведённым к нижнему регистру полям, поэтому фильтрация тысяч
 * записей на каждое нажатие клавиши не пересчитывает регистр заново.
 */
class ProgramFilterProxy : public QSortFilterProxyModel
{
    Q_OBJECT

public:
    /**
     * @brief Создаёт прокси.
     * @param[in] parent Владелец.
     */
    explicit ProgramFilterProxy(QObject *parent = nullptr);

    /**
     * @brief Задаёт текст фильтра.
     * @param[in] text Строка поиска; пустая показывает все записи группы.
     */
    void setFilterText(const QString &text);

    /**
     * @brief Ограничивает список одной группой.
     * @param[in] group Показываемая группа.
     */
    void setGroup(ProgramGroup group);

private:
    /**
     * @brief Пересчитывает видимые строки после смены условия фильтра.
     *
     * Вызов зависит от версии Qt: новые версии требуют пару beginFilterChange и
     * endFilterChange, а Qt 6.5 знает только invalidateFilter.
     */
    void invalidateRows();

protected:
    /**
     * @brief Решает, показывать ли строку.
     * @param[in] sourceRow Номер строки в исходной модели.
     * @param[in] sourceParent Родитель строки.
     * @return true, если строка принадлежит группе и подходит под текст.
     */
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override;

    /**
     * @brief Сравнивает две строки для сортировки.
     *
     * Размер и дата сравниваются по сырым значениям, остальное — по тексту.
     * @param[in] left Левая строка.
     * @param[in] right Правая строка.
     * @return true, если левая должна идти раньше правой.
     */
    bool lessThan(const QModelIndex &left, const QModelIndex &right) const override;

private:
    QString m_filterText;                              /**< Текст фильтра в нижнем регистре. */
    ProgramGroup m_group = ProgramGroup::Applications; /**< Показываемая группа. */
};

} // namespace electroclean

#endif
