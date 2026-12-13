// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file uninstallrunner.h
 * @brief Разбор команды штатного деинсталлятора и её асинхронный запуск.
 */

#ifndef ELECTROCLEAN_CORE_UNINSTALLRUNNER_H
#define ELECTROCLEAN_CORE_UNINSTALLRUNNER_H

#include <QObject>
#include <QStringList>

class QProcess;

namespace electroclean {

/**
 * @brief Команда удаления, разложенная на программу и аргументы.
 */
struct UninstallCommand
{
    QString program;       /**< Исполняемый файл или сценарий. */
    QStringList arguments; /**< Аргументы без самого файла. */

    /**
     * @brief Проверяет, что команда содержит исполняемый файл.
     * @return true, если поле program не пусто.
     */
    bool isValid() const { return !program.trimmed().isEmpty(); }

    /**
     * @brief Разбирает строку команды удаления.
     *
     * Кавычки вокруг пути с пробелами учитываются. Если вся строка является
     * существующим файлом, она считается путём целиком — так исправляются
     * записи реестра с незакавыченным путём в «Program Files».
     *
     * @param[in] commandLine Команда из записи Uninstall.
     * @return Разобранная команда; isValid() == false, если строка пуста.
     */
    static UninstallCommand parse(const QString &commandLine);
};

/**
 * @brief Запускает штатный деинсталлятор и сообщает о завершении.
 *
 * Процесс запускается асинхронно, поэтому интерфейс остаётся отзывчивым, пока
 * пользователь проходит окна деинсталлятора. Вывод внешней программы не
 * читается и не показывается: деинсталлятор сам рисует свой интерфейс.
 *
 * @note Объект должен жить в потоке, где создан, и уничтожаться после
 *       завершения запущенного процесса; деструктор завершает его принудительно.
 */
class UninstallRunner : public QObject
{
    Q_OBJECT

public:
    /**
     * @brief Создаёт запускатель.
     * @param[in] parent Владелец.
     */
    explicit UninstallRunner(QObject *parent = nullptr);

    /** @brief Завершает запущенный процесс, если он ещё работает. */
    ~UninstallRunner() override;

    /**
     * @brief Запускает команду удаления.
     * @param[in] commandLine Команда из записи Uninstall.
     * @param[out] error Причина, по которой запуск не начат.
     * @return true, если процесс запущен или запуск поставлен в очередь.
     */
    bool start(const QString &commandLine, QString &error);

    /** @brief Просит завершить деинсталлятор; сигнал finished придёт после остановки. */
    void cancel();

    /**
     * @brief Сообщает, работает ли деинсталлятор.
     * @return true, пока процесс запущен.
     */
    bool isRunning() const;

signals:
    /** @brief Испускается сразу после успешного start(). */
    void started();

    /**
     * @brief Испускается один раз после завершения деинсталлятора.
     * @param[in] success true только при нормальном выходе с кодом 0 и без отмены.
     * @param[in] exitCode Код возврата; -1, если процесс не запустился или убит.
     * @param[in] message Пояснение для журнала: код возврата, ошибка или отмена.
     */
    void finished(bool success, int exitCode, const QString &message);

private:
    /**
     * @brief Завершает операцию и испускает finished ровно один раз.
     * @param[in] success Успешно ли завершился деинсталлятор.
     * @param[in] exitCode Код возврата.
     * @param[in] message Пояснение.
     */
    void reportFinished(bool success, int exitCode, const QString &message);

    QProcess *m_process = nullptr;   /**< Внешний деинсталлятор. */
    bool m_cancelRequested = false;  /**< Пользователь просил остановить процесс. */
    bool m_finishedReported = false; /**< Защита от повторного сигнала. */
};

} // namespace electroclean

#endif
