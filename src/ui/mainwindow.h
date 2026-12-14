// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file mainwindow.h
 * @brief Главное окно приложения.
 */

#ifndef ELECTROCLEAN_UI_MAINWINDOW_H
#define ELECTROCLEAN_UI_MAINWINDOW_H

#include "platforminterfaces.h"

#include <QFutureWatcher>
#include <QImage>
#include <QMainWindow>
#include <QScopedPointer>

class QCloseEvent;
class QLineEdit;
class QStackedWidget;
class QTableView;

namespace electroclean {

class IPlatformBackend;
class ProgramFilterProxy;
class ProgramListLoader;
class ProgramListModel;

/**
 * @brief Главное окно со списком установленных программ.
 *
 * Список читается в фоне и показывается таблицей. Строка поиска фильтрует его
 * по мере ввода, переключатель внизу окна выбирает группу. Геометрия окна
 * сохраняется между запусками.
 */
class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    /**
     * @brief Создаёт главное окно.
     * @param[in] parent Родительский виджет; по умолчанию окно верхнего уровня.
     * @param[in] backend Источник списка программ. Если не задан, берётся бэкенд
     *                    текущей системы. Окно принимает владение в обоих случаях.
     */
    explicit MainWindow(QWidget *parent = nullptr, IPlatformBackend *backend = nullptr);

    /** @brief Останавливает фоновое чтение до уничтожения источника. */
    ~MainWindow() override;

private slots:
    /** @brief Открывает окно «О программе». */
    void showAbout();
    /** @brief Открывает карантин удалённых остатков. */
    void showQuarantine();

    /**
     * @brief Показывает прочитанный список программ.
     * @param[in] programs Найденные программы.
     */
    void showPrograms(const QList<electroclean::InstalledProgram> &programs);

protected:
    /**
     * @brief Сохраняет геометрию окна и передаёт закрытие базовому классу.
     * @param[in] event Событие закрытия.
     */
    void closeEvent(QCloseEvent *event) override;

private:
    /** @brief Собирает меню, таблицу, поиск и переключатель групп. */
    void buildUi();

    /**
     * @brief Ограничивает список выбранной группой.
     * @param[in] group Показываемая группа.
     */
    void applyGroup(ProgramGroup group);

    /** @brief Восстанавливает столбцы и добавляет меню заголовка. */
    void configureColumns();
    /** @brief Запускает повторное чтение с возможностью отмены. */
    void refreshPrograms();
    /** @brief Показывает число видимых записей и предупреждение источника. */
    void updateCount();
    /**
     * @brief Асинхронно заполняет значки, не задерживая показ списка.
     * @param[in] programs Записи в порядке исходной модели.
     */
    void loadIcons(const QList<InstalledProgram> &programs);

    QAction *m_refresh = nullptr;
    QWidget *m_progress = nullptr;
    QFutureWatcher<QPair<int, QImage>> *m_icons = nullptr;
    QLineEdit *m_searchField = nullptr;          /**< Строка поиска. */
    QTableView *m_programTable = nullptr;        /**< Таблица программ. */
    QStackedWidget *m_pages = nullptr;           /**< Загрузка либо таблица. */
    ProgramListModel *m_programModel = nullptr;  /**< Данные списка. */
    ProgramFilterProxy *m_filterProxy = nullptr; /**< Фильтр по тексту и группе. */
    ProgramListLoader *m_loader = nullptr;       /**< Фоновое чтение списка. */
    QScopedPointer<IPlatformBackend> m_backend;  /**< Источник списка, во владении окна. */

    friend class MainWindowTest; /**< Тест проверяет список, фильтр и группы. */
};

} // namespace electroclean

#endif
