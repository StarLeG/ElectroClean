// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file programactions.h
 * @brief Команды для записей таблицы установленных программ.
 */

#ifndef ELECTROCLEAN_UI_PROGRAMACTIONS_H
#define ELECTROCLEAN_UI_PROGRAMACTIONS_H

#include "platforminterfaces.h"

#include <QObject>
#include <QUrl>

class QAction;
class QMenu;
class QTableView;

namespace electroclean {

enum class BatchMode;
class ProgramFilterProxy;
class ProgramListModel;

/** @brief Строит команды из текущего выделения с учётом сортировки и фильтра. */
class ProgramActions final : public QObject
{
    Q_OBJECT

public:
    /**
     * @brief Подключает контекстное меню и сочетания клавиш.
     * @param[in] table Таблица, которая владеет контроллером.
     * @param[in] proxy Модель, отображаемая в таблице.
     * @param[in] model Источник записей до фильтрации.
     * @param[in] backend Платформенные действия; принадлежит окну.
     */
    ProgramActions(QTableView *table, ProgramFilterProxy *proxy, ProgramListModel *model,
                   IPlatformBackend *backend);

    /**
     * @brief Собирает текст выделенных записей для буфера обмена.
     * @param[in] field Имя поля или пустая строка для всех сведений.
     * @return Текст в порядке строк таблицы.
     */
    QString selectionText(const QString &field = {}) const;

    /**
     * @brief Формирует запрос только по названию программы.
     * @param[in] name Название без путей и служебных аргументов.
     * @return Адрес поиска с закодированным параметром.
     */
    static QUrl searchUrl(const QString &name);

signals:
    /** @brief Испускается, если мастер удаления изменил список программ. */
    void programListChanged();

private:
    /** @brief Возвращает записи, отсортированные по положению в таблице. */
    QList<InstalledProgram> selection() const;
    /** @brief Обновляет доступность команд при смене выделения. */
    void updateActions();
    /** @brief Показывает сведения о выбранной программе. */
    void showProperties();
    /** @brief Открывает только существующий каталог, не исполняемый файл. */
    void openFolder();
    /** @brief Запрашивает подтверждение перед запуском редактора реестра. */
    void openRegistry();
    /**
     * @brief Передаёт мастеру снимок выделения.
     * @param[in] mode Вид операции для всех строк.
     */
    void removePrograms(BatchMode mode);
    QAction *m_removeRecords; /**< Удаление только регистрационных записей. */

    QTableView *m_table;
    ProgramFilterProxy *m_proxy;
    ProgramListModel *m_model;
    IPlatformBackend *m_backend;
    QMenu *m_menu;
    QMenu *m_copy;
    QAction *m_properties;
    QAction *m_folder;
    QAction *m_registry;
    QAction *m_search;
    QAction *m_uninstall;
    QAction *m_forceUninstall;
};

} // namespace electroclean

#endif
