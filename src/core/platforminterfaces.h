// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file platforminterfaces.h
 * @brief Интерфейсы, за которыми скрыт платформозависимый код.
 *
 * Реализации живут в src/platform/windows и src/platform/linux и выбираются в
 * CMake. Ядро и интерфейс зависят только от этих абстракций, поэтому бизнес-логику
 * можно тестировать на подставной реализации без настоящего реестра и пакетных
 * менеджеров.
 */

#ifndef ELECTROCLEAN_CORE_PLATFORMINTERFACES_H
#define ELECTROCLEAN_CORE_PLATFORMINTERFACES_H

#include <atomic>
#include <functional>

#include <QByteArray>
#include <QDate>
#include <QList>
#include <QString>
#include <QStringList>

namespace electroclean {

/**
 * @brief Группа, к которой относится запись в списке программ.
 *
 * Переключатель групп внизу окна показывает по одной такой группе за раз.
 * Названия групп общие для платформ: на Windows «системные» — это компоненты и
 * обновления, на Linux — системные пакеты.
 */
enum class ProgramGroup
{
    Applications, /**< Обычные установленные приложения. */
    System,       /**< Компоненты, обновления, среды выполнения и драйверы. */
    Hidden,       /**< Скрытые компоненты и записи без команды удаления. */
    Store,        /**< Пакеты магазинов: Microsoft Store, Flatpak, Snap. */
    Libraries     /**< Разделяемые библиотеки; осмысленно на Linux. */
};

/**
 * @brief Запись об установленной программе.
 *
 * Наполнение зависит от источника: у записи из реестра Windows заполнены одни
 * поля, у пакета Linux — другие. Пустое поле означает, что источник его не дал.
 */
struct InstalledProgram
{
    QString identifier;      /**< Устойчивый идентификатор внутри источника. */
    QString name;            /**< Отображаемое имя. */
    QString publisher;       /**< Издатель. */
    QString version;         /**< Версия. */
    QString installLocation; /**< Каталог установки. */
    QString uninstallString; /**< Команда штатного удаления. */
    qint64 sizeBytes = 0;    /**< Оценочный размер, байт; 0 — неизвестен. */
    QDate installDate;       /**< Дата установки; невалидна, если источник её не дал. */
    QString architecture;    /**< Разрядность, например "x64". */
    QString registryPath;    /**< Полный путь к ключу Uninstall с учётом ветки и разрядности. */
    QString iconPath;        /**< Значок установленной программы, иногда с индексом ресурса. */
    QString source;          /**< Откуда взята запись: реестр, пакетный менеджер. */
    ProgramGroup group = ProgramGroup::Applications; /**< Группа в списке. */
    bool isSystemComponent = false;                  /**< Системный компонент, а не приложение. */
    bool isTracked = false;  /**< Установка отслежена монитором установки. */
    QString packageFullName; /**< Полное имя конкретной версии пакета Appx для удаления. */
};

/**
 * @brief Доступ к списку установленных программ конкретной платформы.
 *
 * Реализация ничего не удаляет и не меняет: только читает. Тяжёлое чтение
 * вызывающий выполняет вне GUI-потока.
 */
class IPlatformBackend
{
public:
    virtual ~IPlatformBackend() = default;

    /**
     * @brief Читает список установленных программ.
     * @return Записи в порядке, данном источником; пустой список, если источник недоступен.
     */
    virtual QList<InstalledProgram> installedPrograms() const = 0;

    /**
     * @brief Выполняет чтение с возможностью прерывания между записями.
     * @param[in] cancelled Запрос отмены; неполный список загрузчик отбрасывает.
     * @param[out] warning Причина недоступности одного из источников.
     * @return Записи доступных источников.
     */
    virtual QList<InstalledProgram> loadPrograms(const std::atomic_bool &cancelled,
                                                 QString &warning) const
    {
        warning.clear();
        return cancelled ? QList<InstalledProgram>{} : installedPrograms();
    }

    /**
     * @brief Открывает системный редактор на записи установленной программы.
     * @param[in] path Полный путь к ключу Uninstall.
     * @return Удалось ли запустить редактор; без поддержки реестра всегда false.
     */
    virtual bool openRegistryKey(const QString &path) const
    {
        Q_UNUSED(path)
        return false;
    }
};

enum class StartupSource
{
    Run,
    RunOnce,
    Folder,
    ScheduledTask
};
enum class StartupStatus
{
    Enabled,
    Disabled,
    Unknown
};
enum class StartupTarget
{
    Exists,
    Missing,
    Unchecked
};

/** @brief Запись автозапуска; состояние включения не зависит от наличия файла. */
struct StartupEntry
{
    QString name;
    QString command;
    QString location; /**< Ключ реестра, путь к файлу автозагрузки или путь задачи. */
    StartupSource source = StartupSource::Run;
    StartupStatus status = StartupStatus::Unknown;
    StartupTarget target = StartupTarget::Unchecked;
    bool canToggle = false;
    QByteArray revision; /**< Метка для проверки, что запись не заменили после чтения. */
    bool canRemove = false;
    QString account{}; /**< Учётная запись или группа запуска, если указана источником. */
    bool requiresElevation = false; /**< Изменение требует отдельного системного запроса. */
};

struct NewStartupEntry
{
    QString name;
    QString executable;
    QString arguments;
    StartupSource source = StartupSource::Run;
    bool systemWide = false;
};

enum class StartupRemovalMode
{
    DryRun,
    Apply
};

enum class StartupChangeResult
{
    Applied,
    Planned,
    Changed,
    ReadOnly,
    AccessDenied,
    ElevationCancelled,
    AlreadyExists,
    InvalidInput,
    UnsafeExecutable,
    Unknown,
    Failed
};

struct StartupSnapshot
{
    QList<StartupEntry> entries;
    QStringList incompleteSources; /**< Расположения, прочитанные с ошибками. */
};

/** @brief Читает и меняет поддерживаемые записи автозапуска. */
class IStartupManager
{
public:
    using Cancelled = std::function<bool()>;
    using Progress = std::function<void(int completed, int total)>;

    virtual ~IStartupManager() = default;

    /** @brief Загружает записи в рабочем потоке. При отмене результат отбрасывается. */
    virtual StartupSnapshot load(const Cancelled &cancelled, const Progress &progress) const = 0;

    /** @brief Проверяет снимок записи и меняет только её состояние в рабочем потоке. */
    virtual StartupChangeResult setEnabled(const StartupEntry &entry, bool enabled) const = 0;

    /** @brief Добавляет запись, не заменяя существующее имя, в рабочем потоке. */
    virtual StartupChangeResult add(const NewStartupEntry &entry) const = 0;

    /** @brief Проверяет снимок записи; DryRun не меняет систему. */
    virtual StartupChangeResult remove(const StartupEntry &entry,
                                       StartupRemovalMode mode) const = 0;
};

/**
 * @brief Отслеживание изменений во время установки программы.
 *
 * Конкретный механизм (ETW на Windows, fanotify на Linux) выбирает реализация.
 * Драйвер ядра не используется.
 */
class IInstallTracker
{
public:
    virtual ~IInstallTracker() = default;

    /**
     * @brief Сообщает, идёт ли отслеживание прямо сейчас.
     * @return true, пока сессия отслеживания не остановлена.
     */
    virtual bool isTracking() const = 0;
};

/**
 * @brief Оценка того, насколько найденный остаток принадлежит программе.
 */
enum class MatchConfidence
{
    High,   /**< Принадлежность практически несомненна. */
    Medium, /**< Вероятная принадлежность, стоит показать пользователю. */
    Low     /**< Слабое совпадение; по умолчанию не отмечается к удалению. */
};

/**
 * @brief Найденный остаток удалённой или удаляемой программы.
 */
struct Leftover
{
    QString path; /**< Путь к файлу, каталогу или ветке реестра. */
    MatchConfidence confidence = MatchConfidence::Low; /**< Уверенность сопоставления. */
    QString reason;            /**< Почему остаток сочтён принадлежащим программе. */
    bool isRelated = false;    /**< Найден хотя бы слабый признак принадлежности программе. */
    QString registryValueName; /**< Имя значения, если остаток — значение в ключе реестра. */
};

/**
 * @brief Сообщает о ходе поиска остатков.
 *
 * Параметры вызова: источник или путь, который обрабатывается сейчас, число уже
 * пройденных источников и общее их число. Нулевое общее число означает, что
 * объём работы ещё неизвестен. Обратный вызов выполняется в потоке сканера.
 */
using LeftoverScanProgress = std::function<void(const QString &source, int completed, int total)>;

/**
 * @brief Процесс, запущенный с диска.
 */
struct ProgramProcess
{
    qint64 processId = 0;   /**< Идентификатор процесса в системе. */
    QString name;           /**< Имя исполняемого файла, например "app.exe". */
    QString executablePath; /**< Полный путь к исполняемому файлу, если доступен. */
};

/**
 * @brief Поиск и завершение процессов конкретной платформы.
 *
 * Реализация перечисляет процессы без запроса прав администратора: для чужих
 * процессов путь может быть недоступен, тогда остаётся только имя.
 */
class IProcessManager
{
public:
    virtual ~IProcessManager() = default;

    /**
     * @brief Перечисляет запущенные процессы.
     * @return Процессы в порядке, данном системой; недоступные поля пусты.
     */
    virtual QList<ProgramProcess> processes() const = 0;

    /**
     * @brief Принудительно завершает процесс.
     * @param[in] processId Идентификатор процесса.
     * @param[out] error Причина отказа.
     * @return true, если процесс завершён или уже завершился.
     */
    virtual bool terminate(qint64 processId, QString &error) = 0;
};

/**
 * @brief Поиск остатков программы в файловой системе и реестре.
 */
class ILeftoverScanner
{
public:
    virtual ~ILeftoverScanner() = default;

    /**
     * @brief Ищет остатки указанной программы.
     * @param[in] program Программа, чьи следы нужно найти.
     * @return Найденные остатки; пустой список, если ничего не найдено.
     */
    virtual QList<Leftover> scan(const InstalledProgram &program) const = 0;

    /**
     * @brief Ищет остатки с возможностью отмены и сообщением о ходе работы.
     *
     * Базовая реализация отмену игнорирует и вызывает обычный scan(), поэтому
     * сканер, которому важны прогресс и отмена, переопределяет этот метод.
     * @param[in] program Программа, чьи следы нужно найти.
     * @param[in] cancelled Запрос отмены; проверяется между источниками и записями.
     * @param[in] progress Обратный вызов о начале обработки очередного источника.
     * @return Найденные остатки; при отмене — уже найденное.
     */
    virtual QList<Leftover> scan(const InstalledProgram &program, const std::atomic_bool &cancelled,
                                 const LeftoverScanProgress &progress) const
    {
        Q_UNUSED(cancelled)
        Q_UNUSED(progress)
        return scan(program);
    }
};

} // namespace electroclean

#endif
