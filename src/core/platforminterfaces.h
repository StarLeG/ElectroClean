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

#include <QDate>
#include <QList>
#include <QString>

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
    bool isTracked = false; /**< Установка отслежена монитором установки. */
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

/**
 * @brief Запись автозапуска.
 */
struct StartupEntry
{
    QString name;          /**< Имя записи. */
    QString command;       /**< Запускаемая команда с аргументами. */
    QString location;      /**< Где хранится: ключ реестра, каталог, юнит systemd. */
    bool isEnabled = true; /**< Включена ли запись. */
};

/**
 * @brief Управление записями автозапуска.
 *
 * Изменяющие методы требуют повышенных прав для системных расположений;
 * запрос повышения — забота вызывающего, а не реализации.
 */
class IStartupManager
{
public:
    virtual ~IStartupManager() = default;

    /**
     * @brief Читает записи автозапуска.
     * @return Найденные записи; пустой список, если их нет.
     */
    virtual QList<StartupEntry> entries() const = 0;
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
    QString reason; /**< Почему остаток сочтён принадлежащим программе. */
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
};

} // namespace electroclean

#endif
