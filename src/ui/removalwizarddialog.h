// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file removalwizarddialog.h
 * @brief Мастер удаления программы: деинсталлятор, остатки, процессы и журнал.
 */

#ifndef ELECTROCLEAN_UI_REMOVALWIZARDDIALOG_H
#define ELECTROCLEAN_UI_REMOVALWIZARDDIALOG_H

#include "batchremoval.h"
#include "leftoverremover.h"
#include <optional>
#include "platforminterfaces.h"

#include <atomic>
#include <memory>

#include <QDialog>
#include <QFutureWatcher>

class QCheckBox;
class QComboBox;
class QLabel;
class QListWidget;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QStackedWidget;
class QTreeView;

namespace electroclean {

class LeftoverTreeModel;
class UninstallRunner;

/**
 * @brief Проводит пользователя через удаление одной программы или пакета программ.
 *
 * Порядок шагов: выбор режима и штатного деинсталлятора, ожидание и поиск
 * остатков в фоне, просмотр дерева с флажками и списка процессов, удаление в
 * фоне и подробный журнал. Поиск и удаление выполняются вне интерфейсного
 * потока; ход поиска показывается в прогресс-баре, отмена проверяется между
 * источниками.
 *
 * @note Диалог не владеет переданными сканером, слоем удаления и менеджером
 *       процессов. Без инъекции он создаёт платформенные реализации сам.
 */
class RemovalWizardDialog : public QDialog
{
    Q_OBJECT

public:
    /**
     * @brief Создаёт мастер с платформенными реализациями.
     * @param[in] program Удаляемая программа.
     * @param[in] force true — принудительное удаление без штатного деинсталлятора.
     * @param[in] parent Родительское окно.
     */
    explicit RemovalWizardDialog(const InstalledProgram &program, bool force = false,
                                 QWidget *parent = nullptr);

    /**
     * @brief Создаёт мастер с подставными реализациями для тестов.
     * @param[in] program Удаляемая программа.
     * @param[in] scanner Поиск остатков; может быть nullptr.
     * @param[in] remover Слой удаления; может быть nullptr.
     * @param[in] processManager Работа с процессами; может быть nullptr.
     * @param[in] force true — принудительное удаление без штатного деинсталлятора.
     * @param[in] parent Родительское окно.
     */
    RemovalWizardDialog(const InstalledProgram &program, ILeftoverScanner *scanner,
                        LeftoverRemover *remover, IProcessManager *processManager, bool force,
                        QWidget *parent = nullptr);

    /** @brief Создаёт мастер для снимка выбора в таблице.
     * @param[in] batch Очередь в порядке строк на экране.
     * @param[in] parent Родительское окно.
     */
    explicit RemovalWizardDialog(BatchRemoval batch, QWidget *parent = nullptr);
    /** @brief Отменяет очередь без прерывания активного деинсталлятора и блокирует Esc при очистке.
     */
    void reject() override;

    /** @brief Останавливает фоновые задачи и деинсталлятор до уничтожения. */
    ~RemovalWizardDialog() override;

    /**
     * @brief Сообщает, изменился ли список программ после работы мастера.
     * @return true, если запускался деинсталлятор или остатки действительно удалены.
     */
    bool programListChanged() const { return m_programListChanged; }

protected:
    /**
     * @brief Не даёт закрыть окно во время необратимых операций.
     * @param[in] event Событие закрытия.
     */
    void closeEvent(QCloseEvent *event) override;

private slots:
    /** @brief Запускает деинсталлятор либо сразу переходит к поиску. */
    void startOperation();
    /** @brief Отменяет текущий шаг, если он это допускает. */
    void cancelOperation();
    /** @brief Продолжает работу после завершения штатного деинсталлятора. */
    void onUninstallerFinished(bool success, int exitCode, const QString &message);
    /** @brief Принимает результат фонового поиска. */
    void onScanFinished();
    /** @brief Принимает результат фонового удаления. */
    void onRemovalFinished();
    /** @brief Перечитывает процессы программы. */
    void refreshProcesses();
    /** @brief Завершает выбранные процессы после подтверждения. */
    void terminateSelectedProcesses();
    /** @brief Проверяет выбор и запускает удаление в фоне. */
    void beginRemoval();
    /** @brief Экспортирует найденные остатки в XML. */
    void exportLeftoversXml();
    /** @brief Экспортирует найденные остатки в JSON. */
    void exportLeftoversJson();
    /** @brief Сохраняет текстовый журнал операции. */
    void saveReport();
    /** @brief Открывает окно карантина для просмотра и восстановления. */
    void openQuarantineFolder();
    /** @brief Обновляет сводку и доступность кнопки удаления. */
    void updateCheckedSummary();

private:
    /** @brief Страницы мастера. */
    enum Page
    {
        OptionsPage,  /**< Режим и деинсталлятор. */
        ProgressPage, /**< Деинсталляция, поиск или удаление. */
        LeftoverPage, /**< Дерево остатков и процессы. */
        ResultPage    /**< Журнал и итог. */
    };

    /** @brief Подключает сигналы и собирает интерфейс. */
    void initialize();
    /** @brief Собирает все страницы и общие элементы. */
    void buildUi();
    /** @brief Строит страницу выбора режима. */
    QWidget *createOptionsPage();
    /** @brief Строит страницу хода работы. */
    QWidget *createProgressPage();
    /** @brief Строит страницу остатков и процессов. */
    QWidget *createLeftoverPage();
    /** @brief Строит страницу итогового журнала. */
    QWidget *createResultPage();
    /** @brief Запускает поиск остатков в фоне. */
    void beginScan();
    /**
     * @brief Показывает выбранную страницу.
     * @param[in] page Страница мастера.
     */
    void showPage(Page page);
    /**
     * @brief Показывает итог без запуска удаления.
     * @param[in] title Заголовок результата.
     * @param[in] text Пояснение для журнала.
     */
    void showResult(const QString &title, const QString &text);
    /** @brief Показывает страницу остатков с текущим выбором. */
    void showLeftovers();
    /**
     * @brief Собирает параметры удаления из интерфейса.
     * @return Режим, каталог карантина и разрешение отложенного удаления.
     */
    RemovalOptions removalOptions() const;
    /**
     * @brief Сохраняет остатки в выбранный файл.
     * @param[in] filePath Путь .json или .xml.
     * @param[out] error Причина отказа.
     * @return true, если файл записан.
     */
    bool saveLeftoversTo(const QString &filePath, QString &error);
    /**
     * @brief Строит путь экспорта по умолчанию.
     * @param[in] suffix Расширение без точки.
     * @return Путь в папке документов.
     */
    QString defaultExportPath(const QString &suffix) const;
    /**
     * @brief Убирает из имени недопустимые для файла символы.
     * @param[in] text Имя программы.
     * @return Безопасное имя файла.
     */
    QString safeFileName(const QString &text) const;
    /** @brief Возвращает идентификаторы выбранных процессов. */
    QList<qint64> selectedProcessIds() const;
    /** @brief Возвращает идентификаторы всех показанных процессов. */
    QList<qint64> allProcessIds() const;
    /**
     * @brief Завершает процессы и обновляет список.
     * @param[in] processIds Идентификаторы процессов.
     */
    void terminateProcesses(const QList<qint64> &processIds);
    /** @brief Обновляет текст о процессах и доступность кнопки. */
    void updateProcessHint();
    /** @brief Обновляет подпись кнопки удаления под выбранный режим. */
    void updateRemovalButton();

    /** @brief Создаёт платформенные зависимости для обычного и пакетного мастера. */
    void initializePlatform();
    /** @brief Запускает следующую строку или переходит к общему поиску. */
    void advanceBatch();
    /** @brief Принимает результат текущего исполнителя.
     * @param[in] index Индекс запуска.
     * @param[in] success Признак успешного завершения.
     * @param[in] message Подробности для журнала.
     */
    void finishBatchRow(qsizetype index, bool success, const QString &message);
    /** @brief Формирует дерево в рабочем потоке.
     * @param[in] indices Разрешённые индексы с учётом режима и исхода деинсталляции.
     * @return Общие кандидаты.
     */
    QList<Leftover> scanBatch(const QList<qsizetype> &indices);
    /** @brief Формирует строки предпросмотра или отчёта.
     * @param[in] final Включить итоговые счётчики.
     * @return Описание очереди.
     */
    QStringList batchSummary(bool final) const;
    /** @brief Проверяет режим работы только с записями. */
    bool recordsOnly() const { return m_batch && m_batch->operation == BatchMode::Records; }
    /** @brief Перепроверяет выбранные ключи и вызывает слой очистки вне GUI.
     * @param[in] selected Проверенный набор объектов.
     * @param[in] options Режим и параметры карантина.
     * @return Общий журнал операций.
     */
    RemovalReport applySelection(QList<Leftover> selected, const RemovalOptions &options);

    std::optional<BatchRemoval> m_batch; /**< Для одиночной классической программы не нужен. */
    BatchCandidates m_candidates;        /**< Источники объектов общего дерева. */
    qsizetype m_activeRow = -1;          /**< Номер текущего запуска. */
    QFutureWatcher<QString> *m_packageWatcher = nullptr; /**< Удаление пакета Store. */
    std::function<QString(const InstalledProgram &)> m_removePackage;
    std::function<bool(const InstalledProgram &)> m_matchesRecord;
    InstalledProgram m_program;   /**< Одиночная установка или заголовок общего отчёта. */
    bool m_force = false;         /**< Принудительное удаление. */
    bool m_confirmRemoval = true; /**< Спрашивать подтверждение (в тестах выключено). */
    QString m_quarantineRoot;     /**< Корень карантина; пусто — каталог приложения. */

    ILeftoverScanner *m_scanner = nullptr;             /**< Поиск остатков, не во владении. */
    LeftoverRemover *m_remover = nullptr;              /**< Слой удаления, не во владении. */
    IProcessManager *m_processes = nullptr;            /**< Процессы, не во владении. */
    std::unique_ptr<ILeftoverScanner> m_ownedScanner;  /**< Платформенный сканер. */
    std::unique_ptr<LeftoverRemover> m_ownedRemover;   /**< Платформенный слой удаления. */
    std::unique_ptr<IProcessManager> m_ownedProcesses; /**< Платформенные процессы. */

    UninstallRunner *m_uninstaller = nullptr;                  /**< Штатный деинсталлятор. */
    QFutureWatcher<QList<Leftover>> *m_scanWatcher = nullptr;  /**< Фоновый поиск. */
    QFutureWatcher<RemovalReport> *m_removalWatcher = nullptr; /**< Фоновое удаление. */
    std::atomic_bool m_cancelled{false};                       /**< Запрос отмены поиска. */
    bool m_scanActive = false;         /**< Поиск запущен и ещё не завершён. */
    QList<Leftover> m_leftovers;       /**< Найденные остатки. */
    RemovalReport m_report;            /**< Результат удаления. */
    QString m_uninstallerMessage;      /**< Итог штатного деинсталлятора. */
    bool m_reportAvailable = false;    /**< Есть журнал удаления. */
    bool m_removalRunning = false;     /**< Идёт необратимая операция. */
    bool m_programListChanged = false; /**< Список программ нужно перечитать. */

    QStackedWidget *m_pages = nullptr;            /**< Страницы мастера. */
    QCheckBox *m_runUninstaller = nullptr;        /**< Запускать штатный деинсталлятор. */
    QComboBox *m_mode = nullptr;                  /**< Режим удаления. */
    QPushButton *m_startButton = nullptr;         /**< Кнопка «Продолжить». */
    QLabel *m_progressTitle = nullptr;            /**< Заголовок текущего шага. */
    QLabel *m_progressDetail = nullptr;           /**< Источник или подробность шага. */
    QProgressBar *m_progressBar = nullptr;        /**< Ход поиска. */
    QPushButton *m_cancelButton = nullptr;        /**< Отмена текущего шага. */
    QTreeView *m_leftoverTree = nullptr;          /**< Дерево остатков. */
    LeftoverTreeModel *m_leftoverModel = nullptr; /**< Модель дерева. */
    QLabel *m_leftoverSummary = nullptr;          /**< Сколько найдено и отмечено. */
    QLabel *m_processHint = nullptr;              /**< Состояние списка процессов. */
    QListWidget *m_processList = nullptr;         /**< Процессы программы. */
    QPushButton *m_terminateButton = nullptr;     /**< Завершить выбранные процессы. */
    QPushButton *m_removeButton = nullptr;        /**< Удалить отмеченные остатки. */
    QPushButton *m_exportXml = nullptr;           /**< Экспорт в XML. */
    QPushButton *m_exportJson = nullptr;          /**< Экспорт в JSON. */
    QLabel *m_resultTitle = nullptr;              /**< Заголовок итога. */
    QPlainTextEdit *m_reportView = nullptr;       /**< Текст журнала. */
    QPushButton *m_openQuarantine = nullptr;      /**< Открыть каталог карантина. */
    QPushButton *m_saveReportButton = nullptr;    /**< Сохранить журнал. */

    friend class BatchWizardTest;         /**< Проверяет переходы с изолированными исполнителями. */
    friend class RemovalWizardDialogTest; /**< Тест вызывает шаги мастера напрямую. */
};

} // namespace electroclean

#endif
