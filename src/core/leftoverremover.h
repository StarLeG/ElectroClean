// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file leftoverremover.h
 * @brief Карантин, восстановление и удаление найденных остатков.
 */

#ifndef ELECTROCLEAN_CORE_LEFTOVERREMOVER_H
#define ELECTROCLEAN_CORE_LEFTOVERREMOVER_H

#include "platforminterfaces.h"

#include <memory>

#include <QDateTime>
#include <QList>
#include <QString>

namespace electroclean {

/** @brief Что делать с выбранными остатками. */
enum class RemovalMode
{
    DryRun,     /**< Только показать план, ничего не меняя. */
    Quarantine, /**< Переместить в карантин с возможностью восстановления. */
    Delete      /**< Удалить сразу; занятое — после перезагрузки. */
};

/** @brief Итог шага по одному остатку. */
enum class RemovalAction
{
    Planned,     /**< Будет выполнено при тестовом прогоне. */
    Quarantined, /**< Перемещено в карантин. */
    Deleted,     /**< Удалено. */
    Deferred,    /**< Будет удалено после перезагрузки. */
    Restored,    /**< Возвращено из карантина. */
    Skipped,     /**< Пропущено: защищённое, пустое или уже отсутствует. */
    Failed       /**< Не удалось выполнить. */
};

/** @brief Одна строка подробного журнала операции. */
struct RemovalLogEntry
{
    QString path;                                 /**< Обрабатываемый путь или ключ. */
    RemovalAction action = RemovalAction::Failed; /**< Что произошло. */
    QString message;                              /**< Объяснение для журнала и пользователя. */
};

/** @brief Подробный итог удаления или восстановления. */
struct RemovalReport
{
    QList<RemovalLogEntry> entries;         /**< Журнал по каждому остатку. */
    QString quarantineDirectory;            /**< Сеанс карантина; пусто при тестовом прогоне. */
    RemovalMode mode = RemovalMode::DryRun; /**< Режим, в котором выполнялась операция. */
    int plannedCount = 0;                   /**< Записей в плане тестового прогона. */
    int quarantinedCount = 0;               /**< Остатков в карантине. */
    int deletedCount = 0;                   /**< Немедленно удалённых остатков. */
    int deferredCount = 0;                  /**< Отложенных до перезагрузки. */
    int restoredCount = 0;                  /**< Возвращённых из карантина. */
    int skippedCount = 0;                   /**< Пропущенных остатков. */
    int failedCount = 0;                    /**< Неудачных операций. */
};

/** @brief Параметры операции удаления. */
struct RemovalOptions
{
    RemovalMode mode = RemovalMode::DryRun; /**< Режим работы. */
    QString quarantineRoot;                 /**< Корень карантина; пусто — каталог приложения. */
    bool allowDeferredDeletion = true;      /**< Планировать удаление занятых файлов. */
};

/**
 * @brief Описывает сохранённый элемент карантинного сеанса.
 *
 * Читается из manifest.json без применения каких-либо изменений, чтобы
 * интерфейс мог показать содержимое сеанса до восстановления.
 */
struct QuarantineItem
{
    QString path;            /**< Исходный путь файла или ключа реестра. */
    QString stored;          /**< Относительное имя внутри каталога сеанса. */
    bool registry = false;   /**< Сохранён реестр, а не файловая система. */
    QString registryKey;     /**< Ключ для значения реестра; пусто для целого ключа. */
    QString registryValue;   /**< Имя значения реестра; пусто для целого ключа. */
    qint64 sizeBytes = 0;    /**< Размер сохранённого файла либо 0. */
    QDateTime quarantinedAt; /**< Момент помещения в карантин, если записан. */
};

/** @brief Содержимое одного карантинного сеанса. */
struct QuarantineSession
{
    QString directory;           /**< Каталог сеанса. */
    QDateTime created;           /**< Время создания из манифеста. */
    QList<QuarantineItem> items; /**< Сохранённые элементы в порядке манифеста. */
    bool manifestValid = false;  /**< Манифест прочитан без ошибок. */
    QString error;               /**< Причина, если манифест не прочитан. */
};

/**
 * @brief Планирует удаление файла или каталога при следующей перезагрузке.
 * @note На Windows реализуется через MoveFileEx; без повышенных прав может
 *       отказать.
 */
class IDeferredDeleter
{
public:
    virtual ~IDeferredDeleter() = default;

    /**
     * @brief Ставит путь в очередь отложенного удаления.
     * @param[in] path Путь к файлу или каталогу.
     * @param[out] error Причина отказа.
     * @return true, если удаление запланировано.
     */
    virtual bool schedule(const QString &path, QString &error) = 0;
};

/**
 * @brief Резервная копия и удаление ключей реестра.
 *
 * Реализация для Windows экспортирует ключ в .reg и возвращает его обратно;
 * тесты подставляют фальшивую реализацию.
 */
class IRegistryBackup
{
public:
    virtual ~IRegistryBackup() = default;

    /**
     * @brief Экспортирует ключ в файл .reg.
     * @param[in] keyPath Полный путь ключа.
     * @param[in] filePath Куда сохранить резервную копию.
     * @param[out] error Причина отказа.
     * @return true при успешном экспорте.
     */
    virtual bool exportKey(const QString &keyPath, const QString &filePath, QString &error) = 0;

    /**
     * @brief Импортирует ключ из файла .reg.
     * @param[in] filePath Файл резервной копии.
     * @param[out] error Причина отказа.
     * @return true при успешном импорте.
     */
    virtual bool importKey(const QString &filePath, QString &error) = 0;

    /**
     * @brief Удаляет ключ вместе с подразделами.
     * @param[in] keyPath Полный путь ключа.
     * @param[out] error Причина отказа.
     * @return true, если ключ удалён.
     */
    virtual bool removeKey(const QString &keyPath, QString &error) = 0;

    /**
     * @brief Экспортирует строковое значение ключа в файл карантина.
     * @param[in] keyPath Полный путь ключа.
     * @param[in] valueName Имя значения.
     * @param[in] filePath Куда сохранить резервную копию.
     * @param[out] error Причина отказа.
     * @return true при успешном экспорте.
     */
    virtual bool exportValue(const QString &keyPath, const QString &valueName,
                             const QString &filePath, QString &error) = 0;

    /**
     * @brief Импортирует значение из файла карантина.
     * @param[in] filePath Файл резервной копии.
     * @param[out] error Причина отказа.
     * @return true при успешном импорте.
     */
    virtual bool importValue(const QString &filePath, QString &error) = 0;

    /**
     * @brief Удаляет значение ключа.
     * @param[in] keyPath Полный путь ключа.
     * @param[in] valueName Имя значения.
     * @param[out] error Причина отказа.
     * @return true, если значение удалено или уже отсутствовало.
     */
    virtual bool removeValue(const QString &keyPath, const QString &valueName, QString &error) = 0;
};

/**
 * @brief Выполняет удаление остатков с карантином и подробным журналом.
 *
 * Слой не доверяет вызывающему: каждый путь заново проверяется по чёрному
 * списку, повторы отбрасываются, пустые и исчезнувшие записи пропускаются.
 * В карантин файлы переносятся с сохранением в манифесте исходного пути, а
 * ключи реестра экспортируются в .reg. Восстановление возвращает всё обратно.
 *
 * @note Операции ввода-вывода выполняются в потоке вызывающего; интерфейс
 *       должен запускать слой в фоновом потоке.
 */
class LeftoverRemover
{
public:
    /**
     * @brief Создаёт слой удаления.
     * @param[in] deferred Планировщик отложенного удаления; nullptr — без него.
     * @param[in] registryBackup Работа с реестром; nullptr — реестр недоступен.
     */
    explicit LeftoverRemover(std::unique_ptr<IDeferredDeleter> deferred = {},
                             std::unique_ptr<IRegistryBackup> registryBackup = {});

    /**
     * @brief Выполняет удаление выбранных остатков.
     * @param[in] leftovers Выбранные пользователем остатки.
     * @param[in] options Режим и параметры карантина.
     * @param[in] verify Проверка перед изменением каждого объекта; непустая причина запрещает
     * операцию.
     * @return Подробный журнал и счётчики операции.
     */
    RemovalReport remove(const QList<Leftover> &leftovers, const RemovalOptions &options,
                         const std::function<QString(const Leftover &)> &verify = {});

    /**
     * @brief Возвращает содержимое карантинного сеанса на исходные места.
     * @param[in] quarantineDirectory Каталог сеанса с manifest.json.
     * @return Журнал восстановления; при полном успехе сеанс удаляется.
     */
    RemovalReport restore(const QString &quarantineDirectory);

    /**
     * @brief Возвращает каталог карантина по умолчанию.
     *
     * Каталог лежит в локальных данных приложения, а если ОС его не сообщает —
     * во временном каталоге. Здесь же лежат сеансы, созданные remove().
     *
     * @return Абсолютный путь к корню карантина.
     */
    static QString defaultQuarantineRoot();

    /**
     * @brief Перечисляет сеансы карантина, новые первыми.
     * @param[in] quarantineRoot Корень карантина; пусто — каталог по умолчанию.
     * @return Каталоги сеансов; несуществующие и посторонние не включаются.
     */
    static QList<QString> sessions(const QString &quarantineRoot = {});

    /**
     * @brief Читает манифест сеанса, ничего не меняя на диске.
     * @param[in] quarantineDirectory Каталог сеанса.
     * @return Содержимое сеанса; при ошибке manifestValid равно false.
     */
    static QuarantineSession describe(const QString &quarantineDirectory);

private:
    std::unique_ptr<IDeferredDeleter> m_deferred;      /**< Отложенное удаление. */
    std::unique_ptr<IRegistryBackup> m_registryBackup; /**< Резервные копии реестра. */
};

} // namespace electroclean

#endif
