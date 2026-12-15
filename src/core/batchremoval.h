// SPDX-License-Identifier: GPL-3.0-or-later
/** @file batchremoval.h
 * @brief Очередь удаления и объединение кандидатов из нескольких установок.
 */
#pragma once

#include "platforminterfaces.h"
#include <QHash>
#include <QStringList>

namespace electroclean {
/** @brief Способ обработки снимка выбора. */
enum class BatchMode
{
    Uninstall, /**< Штатные деинсталляторы по очереди. */
    Force,     /**< Только поиск следов. */
    Records    /**< Только ключи каталога. */
};
/** @brief Результат шага до очистки. */
enum class BatchState
{
    Pending,  /**< Ожидает запуска. */
    Ready,    /**< Готова к поиску или обработке записи. */
    Success,  /**< Деинсталлятор завершился успешно. */
    Failed,   /**< Деинсталляция не удалась. */
    Skipped,  /**< Нет подходящего исполнителя. */
    Cancelled /**< Не запущена из-за отмены. */
};
/** @brief Состояние одной строки исходного выбора. */
struct BatchRow
{
    InstalledProgram program;
    BatchState state = BatchState::Skipped;
    QString detail;
};
/** @brief Хранит порядок строк и принимает завершение только текущего запуска. */
class BatchRemoval
{
public:
    /** @brief Формирует очередь, не обращаясь к системе.
     * @param[in] programs Программы в порядке отображения.
     * @param[in] mode Вид операции.
     * @param[in] validKey Проверка пути записи платформой; без проверки записи запрещены.
     */
    BatchRemoval(const QList<InstalledProgram> &programs, BatchMode mode,
                 const std::function<bool(const QString &)> &validKey = {});
    /** @brief Проверяет наличие хотя бы одной поддерживаемой строки. */
    bool hasWork() const;
    /** @brief Резервирует следующую строку. @return Индекс или -1, если запуск запрещён. */
    qsizetype next();
    /** @brief Принимает одно завершение.
     * @param[in] index Индекс, полученный при запуске.
     * @param[in] success Признак успеха.
     * @param[in] detail Сообщение исполнителя.
     * @return false для повторного или чужого результата.
     */
    bool finish(qsizetype index, bool success, const QString &detail);
    /** @brief Отменяет оставшиеся запуски и поиск. */
    void cancel();
    /** @brief Выбирает строки для поиска или просмотра записей.
     * @param[in] preview Разрешить поиск до деинсталляции в тестовом режиме.
     * @return Индексы допустимых установок.
     */
    QList<qsizetype> scanRows(bool preview = false) const;
    const BatchMode operation; /**< Режим, по которому отобраны строки. */
    QList<BatchRow> rows;      /**< Снимок выбора с результатами. */
private:
    qsizetype m_cursor = 0;
    qsizetype m_active = -1;
    bool m_cancelled = false;
};

/** @brief Объединяет совпадения, сохраняя происхождение каждого объекта. */
class BatchCandidates
{
public:
    /** @brief Регистрирует результат одного сканера.
     * @param[in] row Номер программы.
     * @param[in] item Кандидат на очистку.
     */
    void add(qsizetype row, const Leftover &item);
    /** @brief Формирует безопасный список с источниками для дерева и экспорта.
     * @param[in] queue Результаты всех запусков.
     * @return Уникальные объекты вне защищённых и исключённых установок.
     */
    QList<Leftover> review(const BatchRemoval &queue);
    /** @brief Находит источники объекта.
     * @param[in] item Кандидат из дерева.
     * @return Номера исходных строк.
     */
    QList<qsizetype> owners(const Leftover &item) const;
    /** @brief Исключает повторную обработку потомков и проверяет снятые флажки.
     * @param[in] all Все показанные кандидаты.
     * @param[in] checked Отмеченные кандидаты.
     * @return Непересекающиеся объекты или пустой список при конфликте.
     */
    static QList<Leftover> selection(const QList<Leftover> &all, const QList<Leftover> &checked);
    QStringList excluded; /**< Исключённые пересечения для журнала. */
private:
    QList<Leftover> m_items;
    QHash<QString, QList<qsizetype>> m_owners;
};
} // namespace electroclean
