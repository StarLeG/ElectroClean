// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file leftovertreemodel.h
 * @brief Дерево найденных остатков с флажками для мастера удаления.
 */

#ifndef ELECTROCLEAN_CORE_LEFTOVERTREEMODEL_H
#define ELECTROCLEAN_CORE_LEFTOVERTREEMODEL_H

#include "leftovercategory.h"
#include "platforminterfaces.h"

#include <optional>

#include <QAbstractItemModel>
#include <QHash>

namespace electroclean {

/**
 * @brief Дерево «категория → остаток» с независимыми флажками.
 *
 * Верхний уровень — категории (файлы, реестр, службы и т.п.), дочерние строки —
 * сами остатки. Флажок категории управляет всеми её детьми и показывает
 * частичное состояние, если отмечена только часть. Низкая уверенность по
 * умолчанию не отмечается: пользователь должен включить её осознанно.
 *
 * @note Модель хранит копию остатков и не обращается к диску. Изменение флажков
 *       не меняет исходный список; выбранное забирает checkedLeftovers().
 */
class LeftoverTreeModel : public QAbstractItemModel
{
    Q_OBJECT

public:
    /** @brief Номера столбцов дерева. */
    enum Column
    {
        Path = 0,       /**< Путь или название категории. */
        Confidence = 1, /**< Уверенность либо число остатков в категории. */
        Reason = 2,     /**< Почему остаток сочтён принадлежащим программе. */
        ColumnCount     /**< Число столбцов, не столбец. */
    };

    /**
     * @brief Создаёт пустую модель.
     * @param[in] parent Владелец.
     */
    explicit LeftoverTreeModel(QObject *parent = nullptr);

    /**
     * @brief Заменяет дерево новым результатом поиска.
     * @param[in] leftovers Найденные остатки; прежние флажки отбрасываются.
     */
    void setLeftovers(const QList<Leftover> &leftovers);

    /**
     * @brief Возвращает отмеченные остатки в порядке сканирования.
     * @return Копия выбранных записей.
     */
    QList<Leftover> checkedLeftovers() const;

    /**
     * @brief Считает отмеченные остатки.
     * @return Число включённых флажков.
     */
    int checkedCount() const;

    /**
     * @brief Ставит или снимает все флажки.
     * @param[in] checked Новое состояние всех остатков.
     */
    void setAllChecked(bool checked);

    /**
     * @brief Возвращает остаток, стоящий в строке дерева.
     * @param[in] index Индекс дочерней строки; для категории — недействителен.
     * @return Копия остатка либо пустое значение.
     */
    std::optional<Leftover> leftoverAt(const QModelIndex &index) const;

    /**
     * @brief Проверяет, является ли строка категорией.
     * @param[in] index Индекс строки.
     * @return true для строки верхнего уровня.
     */
    bool isCategory(const QModelIndex &index) const;

    /** @copydoc QAbstractItemModel::index */
    QModelIndex index(int row, int column,
                      const QModelIndex &parent = QModelIndex()) const override;
    /** @copydoc QAbstractItemModel::parent */
    QModelIndex parent(const QModelIndex &index) const override;
    /** @copydoc QAbstractItemModel::rowCount */
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    /** @copydoc QAbstractItemModel::columnCount */
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    /** @copydoc QAbstractItemModel::data */
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    /** @copydoc QAbstractItemModel::setData */
    bool setData(const QModelIndex &index, const QVariant &value, int role = Qt::EditRole) override;
    /** @copydoc QAbstractItemModel::flags */
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    /** @copydoc QAbstractItemModel::headerData */
    QVariant headerData(int section, Qt::Orientation orientation,
                        int role = Qt::DisplayRole) const override;

signals:
    /**
     * @brief Сообщает об изменении числа отмеченных остатков.
     * @param[in] count Сколько записей останется отмеченными.
     */
    void checkedCountChanged(int count);

private:
    /** @brief Категория и номера её остатков в исходном списке. */
    struct Group
    {
        LeftoverCategory category; /**< Смысловая группа. */
        QList<int> leftovers;      /**< Индексы в m_leftovers в порядке сканирования. */
    };

    /**
     * @brief Вычисляет состояние флажка категории по детям.
     * @param[in] groupRow Номер строки категории.
     * @return Checked, Unchecked или PartiallyChecked.
     */
    Qt::CheckState groupCheckState(int groupRow) const;

    /**
     * @brief Создаёт индекс дочерней строки.
     * @param[in] groupRow Номер строки категории.
     * @param[in] childRow Номер строки внутри категории.
     * @param[in] column Столбец.
     * @return Индекс ребёнка.
     */
    QModelIndex childIndex(int groupRow, int childRow, int column) const;

    /**
     * @brief Достаёт номер остатка из индекса.
     * @param[in] index Индекс строки.
     * @return Индекс в m_leftovers либо -1 для категории и корня.
     */
    int leftoverIndexFor(const QModelIndex &index) const;

    /** @brief Испускает checkedCountChanged с текущим числом. */
    void emitCheckedCount();

    QList<Leftover> m_leftovers;       /**< Найденные остатки. */
    QList<bool> m_checked;             /**< Флажки параллельно m_leftovers. */
    QList<Group> m_groups;             /**< Непустые категории в порядке показа. */
    QHash<int, int> m_groupOfLeftover; /**< Остаток → строка категории. */
};

} // namespace electroclean

#endif
