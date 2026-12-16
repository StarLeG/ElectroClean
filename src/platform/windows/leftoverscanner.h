// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file leftoverscanner.h
 * @brief Поиск остатков удалённой программы в Windows.
 */

#ifndef ELECTROCLEAN_PLATFORM_WINDOWS_LEFTOVERSCANNER_H
#define ELECTROCLEAN_PLATFORM_WINDOWS_LEFTOVERSCANNER_H

#include "platforminterfaces.h"

#include <memory>

#include <QStringList>

namespace electroclean {

/**
 * @brief Источники, которые обходит сканер остатков.
 *
 * Настройки вынесены в структуру, чтобы тесты работали на песочнице и
 * подставном реестре, а не на живой системе.
 */
struct LeftoverScanSettings
{
    QStringList programRoots;  /**< Каталоги программ и пользовательских данных. */
    QStringList shortcutRoots; /**< Меню «Пуск», рабочие столы. */
    QStringList tempRoots;     /**< Каталоги временных файлов. */
    QStringList taskRoots;     /**< Каталоги файлов заданий планировщика. */
    QStringList registryRoots; /**< Ветки SOFTWARE для поиска ключей программы. */
    QString servicesRoot;      /**< Ветка со службами. */
    QStringList startupRoots;  /**< Ключи Run и RunOnce. */
    QString classesRoot;       /**< Ветка Classes с ассоциациями и COM. */
    QString firewallRulesRoot; /**< Ветка с правилами брандмауэра. */

    /**
     * @brief Собирает источники текущей системы из переменных окружения.
     * @return Настройки для обычного запуска на Windows.
     */
    static LeftoverScanSettings current();
};

/**
 * @brief Доступ к реестру, нужный сканеру остатков.
 *
 * Абстракция позволяет тестировать сканер без реального реестра.
 */
class IRegistryReader
{
public:
    virtual ~IRegistryReader() = default;

    /**
     * @brief Проверяет, существует ли ключ.
     * @param[in] keyPath Полный путь ключа.
     * @return true, если ключ доступен для чтения, даже если он пуст.
     */
    virtual bool keyExists(const QString &keyPath) const = 0;

    /**
     * @brief Перечисляет непосредственные подразделы ключа.
     * @param[in] keyPath Полный путь ключа.
     * @return Полные пути подразделов в порядке реестра.
     */
    virtual QStringList childKeys(const QString &keyPath) const = 0;

    /**
     * @brief Перечисляет имена значений ключа.
     * @param[in] keyPath Полный путь ключа.
     * @return Имена значений без пути.
     */
    virtual QStringList valueNames(const QString &keyPath) const = 0;

    /**
     * @brief Читает значение ключа как строку.
     * @param[in] keyPath Полный путь ключа.
     * @param[in] valueName Имя значения.
     * @return Строковое значение либо пустая строка, если значения нет.
     */
    virtual QString value(const QString &keyPath, const QString &valueName) const = 0;
};

/** @brief Читает реестр через Windows API без создания отсутствующих ключей. */
class WindowsRegistryReader final : public IRegistryReader
{
public:
    /** @copydoc IRegistryReader::keyExists */
    bool keyExists(const QString &keyPath) const override;
    /** @copydoc IRegistryReader::childKeys */
    QStringList childKeys(const QString &keyPath) const override;
    /** @copydoc IRegistryReader::valueNames */
    QStringList valueNames(const QString &keyPath) const override;
    /** @copydoc IRegistryReader::value */
    QString value(const QString &keyPath, const QString &valueName) const override;
};

/**
 * @brief Ищет остатки программы в файловой системе и реестре Windows.
 *
 * Обход идёт по известным каталогам и веткам реестра. Кандидаты оценивает
 * LeftoverMatcher, защищённые расположения отбрасывает ProtectedLocations.
 * Тяжёлый обход рассчитан на фоновый поток: сканер не трогает интерфейс и
 * проверяет отмену между записями.
 */
class WindowsLeftoverScanner final : public ILeftoverScanner
{
public:
    /**
     * @brief Создаёт сканер.
     * @param[in] settings Источники обхода.
     * @param[in] registry Чтение реестра; при nullptr используется Windows API.
     */
    explicit WindowsLeftoverScanner(LeftoverScanSettings settings = LeftoverScanSettings::current(),
                                    std::unique_ptr<IRegistryReader> registry = {});

    /** @copydoc ILeftoverScanner::scan */
    QList<Leftover> scan(const InstalledProgram &program) const override;

    /** @copydoc ILeftoverScanner::scan */
    QList<Leftover> scan(const InstalledProgram &program, const std::atomic_bool &cancelled,
                         const LeftoverScanProgress &progress) const override;

private:
    LeftoverScanSettings m_settings;             /**< Источники обхода. */
    std::unique_ptr<IRegistryReader> m_registry; /**< Чтение реестра, во владении сканера. */
};

} // namespace electroclean

#endif
