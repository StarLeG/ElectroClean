// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file programlistloader.h
 * @brief Загрузка списка программ вне интерфейсного потока.
 */

#ifndef ELECTROCLEAN_UI_PROGRAMLISTLOADER_H
#define ELECTROCLEAN_UI_PROGRAMLISTLOADER_H

#include "platforminterfaces.h"

#include <QFutureWatcher>
#include <QObject>

namespace electroclean {

class IPlatformBackend;

/**
 * @brief Читает список программ в фоне и отдаёт его сигналом.
 *
 * Чтение реестра на большой системе занимает заметное время, поэтому оно идёт
 * через QtConcurrent, а не в потоке интерфейса. Загрузчик не владеет бэкендом:
 * тот должен жить дольше, чем выполняется чтение.
 */
class ProgramListLoader : public QObject
{
    Q_OBJECT

public:
    /**
     * @brief Создаёт загрузчик.
     * @param[in] backend Источник списка программ; загрузчик его не удаляет.
     * @param[in] parent Владелец.
     */
    explicit ProgramListLoader(IPlatformBackend *backend, QObject *parent = nullptr);

    /**
     * @brief Запускает чтение списка.
     *
     * Повторный вызов, пока предыдущее чтение не закончилось, ничего не делает.
     */
    void load();

    /** @brief Просит прервать чтение. Ранее показанные записи остаются в таблице. */
    void cancel();

    /** @brief Последнее предупреждение источника. */
    QString warning() const { return m_warning; }

    /**
     * @brief Дожидается текущего чтения, если оно ещё идёт.
     *
     * Бэкенд принадлежит окну и исчезнет вместе с ним, поэтому оставлять чтение
     * работать после загрузчика нельзя.
     */
    ~ProgramListLoader() override;

signals:
    /**
     * @brief Сообщает, что список прочитан.
     * @param[in] programs Найденные программы.
     */
    void loaded(const QList<electroclean::InstalledProgram> &programs);

    /** @brief Чтение отменено, частичные данные отброшены. */
    void cancelled();

private:
    /** @brief Результат одной попытки чтения в рабочем потоке. */
    struct Result
    {
        QList<InstalledProgram> programs;
        QString warning;
    };
    std::atomic_bool m_cancelRequested{false};
    QString m_warning;
    IPlatformBackend *m_backend = nullptr;       /**< Источник списка, не во владении. */
    QFutureWatcher<Result> *m_watcher = nullptr; /**< Текущее чтение. */
};

} // namespace electroclean

#endif
