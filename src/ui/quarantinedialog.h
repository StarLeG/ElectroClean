// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file quarantinedialog.h
 * @brief Окно просмотра карантина и восстановления удалённых остатков.
 */

#ifndef ELECTROCLEAN_UI_QUARANTINEDIALOG_H
#define ELECTROCLEAN_UI_QUARANTINEDIALOG_H

#include "leftoverremover.h"

#include <memory>

#include <QDialog>
#include <QFutureWatcher>

class QLabel;
class QListWidget;
class QPlainTextEdit;
class QPushButton;

namespace electroclean {

/**
 * @brief Показывает сеансы карантина и возвращает их содержимое на место.
 *
 * Слева — список сеансов от новых к старым, справа — содержимое выбранного:
 * путь, вид (файл, каталог, ключ или значение реестра), размер и время.
 * Восстановление идёт через LeftoverRemover::restore; удалить сеанс можно,
 * только когда всё из него уже восстановлено. Окно ничего не удаляет само и
 * не трогает сеансы, которые не выбрал пользователь.
 */
class QuarantineDialog : public QDialog
{
    Q_OBJECT

public:
    /**
     * @brief Открывает окно карантина.
     * @param[in] parent Родительское окно.
     */
    explicit QuarantineDialog(QWidget *parent = nullptr);

    /**
     * @brief Открывает окно на заданном каталоге.
     *
     * Вариант для тестов: слой удаления подставной, корень карантина задаётся
     * явно, поэтому настоящий профиль пользователя не читается.
     *
     * @param[in] remover Слой удаления; nullptr создаёт платформенный.
     * @param[in] quarantineRoot Корень карантина; пусто — каталог по умолчанию.
     * @param[in] parent Родительское окно.
     */
    QuarantineDialog(LeftoverRemover *remover, const QString &quarantineRoot,
                     QWidget *parent = nullptr);

    /** @brief Останавливает фоновые операции восстановления. */
    ~QuarantineDialog() override;

    /** @brief Возвращает корень карантина, который показывает окно. */
    QString quarantineRoot() const { return m_quarantineRoot; }

protected:
    /**
     * @brief Не даёт закрыть окно во время восстановления.
     * @param[in] event Событие закрытия.
     */
    void closeEvent(QCloseEvent *event) override;

private slots:
    /** @brief Перечитывает список сеансов. */
    void reload();
    /** @brief Показывает содержимое выбранного сеанса. */
    void showSelectedSession();
    /** @brief Спрашивает подтверждение и возвращает выбранный сеанс на место. */
    void restoreSelected();
    /** @brief Принимает итог фонового восстановления. */
    void onRestoreFinished();
    /** @brief Открывает каталог выбранного сеанса в проводнике. */
    void openSelectedFolder();

private:
    /** @brief Подключает сигналы и собирает интерфейс. */
    void initialize();
    /** @brief Собирает интерфейс. */
    void buildUi();
    /**
     * @brief Возвращает каталог выбранного сеанса.
     * @return Путь либо пустая строка.
     */
    QString selectedDirectory() const;
    /** @brief Обновляет подписи и доступность кнопок. */
    void updateActions();

    std::unique_ptr<LeftoverRemover> m_ownedRemover; /**< Платформенный слой удаления. */
    LeftoverRemover *m_remover = nullptr;            /**< Слой удаления, не во владении. */
    QString m_quarantineRoot;                        /**< Показываемый корень карантина. */
    QFutureWatcher<RemovalReport> *m_restoreWatcher = nullptr; /**< Фоновое восстановление. */
    bool m_restoreRunning = false;                             /**< Идёт восстановление. */
    QString m_restoringDirectory; /**< Сеанс, который восстанавливается. */

    QListWidget *m_sessionList = nullptr;      /**< Сеансы карантина. */
    QLabel *m_sessionHint = nullptr;           /**< Сводка по выбранному сеансу. */
    QPlainTextEdit *m_itemView = nullptr;      /**< Содержимое сеанса. */
    QPushButton *m_restoreButton = nullptr;    /**< Восстановить сеанс. */
    QPushButton *m_openFolderButton = nullptr; /**< Открыть каталог сеанса. */
    QPushButton *m_refreshButton = nullptr;    /**< Перечитать карантин. */

    friend class QuarantineDialogTest; /**< Тест вызывает шаги окна напрямую. */
};

} // namespace electroclean

#endif
