// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file actionlogger.h
 * @brief Трассировка действий пользователя и вызванных ими вызовов.
 *
 * Пишет JSON Lines в <каталог-программы>/log/session.jsonl, затирая файл при
 * каждом запуске. Каждое действие пользователя получает идентификатор
 * корреляции; вызовы API и прочие события, произошедшие, пока это действие
 * «текущее», наследуют тот же идентификатор. По нему читается вся цепочка:
 * действие в интерфейсе, запрос и ответ, сущность (база, IPC, состояние).
 *
 * Потокобезопасен. Зависит только от Qt Core, Gui, Widgets и Network.
 */

#ifndef ELECTROCLEAN_UI_ACTIONLOGGER_H
#define ELECTROCLEAN_UI_ACTIONLOGGER_H

#include <QAtomicInteger>
#include <QElapsedTimer>
#include <QFile>
#include <QHash>
#include <QJsonObject>
#include <QMutex>
#include <QObject>
#include <QString>

class QEvent;
class QNetworkReply;
class QWidget;

/**
 * @brief Журнал действий пользователя и порождённых ими вызовов.
 * @note Единственный экземпляр на процесс, доступ через instance().
 */
class ActionLogger : public QObject
{
    Q_OBJECT

public:
    /**
     * @brief Возвращает единственный экземпляр журнала.
     * @return Ссылка на экземпляр, живущий до конца процесса.
     */
    static ActionLogger &instance();

    /**
     * @brief Открывает журнал и ставит фильтр событий на всё приложение.
     * @param[in] logDirectory Каталог журнала; по умолчанию — log рядом с программой.
     * @pre Вызывается один раз, когда QApplication уже создан, но главное окно
     *      ещё не показано.
     */
    void init(const QString &logDirectory = {});

    /**
     * @brief Начинает действие пользователя и делает его текущим.
     *
     * Нужен для действий, которые общий фильтр не ловит: пункт меню, щелчок по
     * самостоятельно отрисованному виджету.
     * @param[in] source Что именно сделал пользователь.
     * @param[in] details Дополнительные сведения о действии.
     * @return Идентификатор корреляции начатого действия.
     */
    QString beginAction(const QString &source, const QJsonObject &details = QJsonObject());

    /**
     * @brief Записывает исходящий запрос.
     * @param[in] method Метод запроса, например GET или POST.
     * @param[in] urlPath Путь адреса без параметров запроса.
     * @param[in] correlationId Идентификатор корреляции; по умолчанию — текущего действия.
     * @return Идентификатор запроса, которым ответ связывается с запросом.
     */
    QString logApiRequest(const QString &method, const QString &urlPath,
                          const QString &correlationId = currentCorrelationId());

    /**
     * @brief Записывает ответ на ранее записанный запрос.
     * @param[in] requestId Идентификатор запроса, возвращённый logApiRequest().
     * @param[in] status Код состояния ответа.
     * @param[in] elapsedMs Длительность запроса, миллисекунды.
     * @param[in] correlationId Идентификатор корреляции; по умолчанию — текущего действия.
     */
    void logApiResponse(const QString &requestId, int status, qint64 elapsedMs,
                        const QString &correlationId = currentCorrelationId());

    /**
     * @brief Наблюдает за QNetworkReply от запроса до ответа.
     *
     * Вызывается сразу после того, как QNetworkAccessManager вернул ответ.
     * Запрос пишется немедленно, ответ — когда reply завершится; оба под
     * идентификатором корреляции, захваченным в момент вызова.
     * @param[in] reply Наблюдаемый ответ; владение остаётся у вызывающего.
     * @param[in] method Метод запроса.
     * @param[in] urlPath Путь адреса без параметров запроса.
     * @param[in] correlationId Идентификатор корреляции; по умолчанию — текущего действия.
     */
    void traceReply(QNetworkReply *reply, const QString &method, const QString &urlPath,
                    const QString &correlationId = currentCorrelationId());

    /**
     * @brief Записывает событие произвольной сущности программы.
     *
     * Запрос к базе, сообщение IPC, переход состояния, фоновая задача.
     * Значения ключей, похожих на секрет, маскируются.
     * @param[in] event Имя события.
     * @param[in] data Поля события: идентификаторы и счётчики, не целые записи.
     * @param[in] correlationId Идентификатор корреляции; по умолчанию — текущего действия.
     */
    void logEntity(const QString &event, const QJsonObject &data,
                   const QString &correlationId = currentCorrelationId());

    /**
     * @brief Снимает значения всех значимых виджетов окна.
     *
     * И редактируемые поля, и телеметрия только для чтения. Вызывается само при
     * активации окна и служит базой для последующего сравнения «до/после».
     * @param[in] window Окно, чьи параметры снимаются.
     */
    void snapshotWindow(QWidget *window);

    /**
     * @brief Записывает параметры активного окна, изменившиеся с прошлого снимка.
     *
     * Выполняется само после каждого действия пользователя и каждого ответа API.
     * @param[in] reason Почему снят этот снимок изменений.
     * @param[in] correlationId Идентификатор корреляции; по умолчанию — текущего действия.
     */
    void captureParamChanges(const QString &reason,
                             const QString &correlationId = currentCorrelationId());

    /**
     * @brief Возвращает идентификатор корреляции текущего действия этого потока.
     * @return Идентификатор либо пустая строка, если действия нет.
     */
    static QString currentCorrelationId();

    /**
     * @brief Маскирует значения ключей, похожих на секрет.
     *
     * Пароль, токен, ключ API и подобные заменяются на «***». Применяется к
     * данным logEntity() автоматически.
     * @param[in] object Исходный объект.
     * @return Копия, в которой секретные значения скрыты.
     */
    static QJsonObject redact(QJsonObject object);

protected:
    /**
     * @brief Наблюдает события приложения, не поглощая их.
     * @param[in] watched Объект, получивший событие.
     * @param[in] event Событие.
     * @return Всегда false: журнал только наблюдает.
     */
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    ActionLogger() = default;

    /**
     * @brief Пишет одну строку журнала.
     * @param[in] category Категория: gui, api, entity, params, session.
     * @param[in] event Имя события внутри категории.
     * @param[in] fields Дополнительные поля строки.
     * @param[in] correlationId Идентификатор корреляции; пустой — не пишется.
     */
    void write(const QString &category, const QString &event, QJsonObject fields,
               const QString &correlationId);

    /**
     * @brief Создаёт новый короткий идентификатор.
     * @return Двенадцать символов из UUID.
     */
    static QString newId();

    /**
     * @brief Описывает объект для журнала: имя, класс, подпись кнопки.
     * @param[in] object Описываемый объект.
     * @return Читаемое описание.
     */
    static QString describe(QObject *object);

    /**
     * @brief Снимает значения значимых виджетов окна.
     * @param[in] window Окно.
     * @return Пары «путь виджета — значение».
     */
    QHash<QString, QString> scanParams(QWidget *window) const;

    /**
     * @brief Строит путь виджета из имён объектов вверх по родителям.
     * @param[in] widget Виджет.
     * @return Путь вида «окно/панель/поле».
     */
    QString widgetPath(QWidget *widget) const;

    /**
     * @brief Читает значение виджета, если оно осмысленно.
     * @param[in] widget Виджет.
     * @param[out] ok true, если виджет несёт значение, которое стоит записать.
     * @return Значение либо пустая строка.
     */
    QString widgetValue(QWidget *widget, bool *ok) const;

    QFile m_file;                                /**< Открытый файл журнала. */
    QMutex m_mutex;                              /**< Защищает файл и счётчик строк. */
    QElapsedTimer m_uptime;                      /**< Время с момента запуска. */
    quint64 m_sequence = 0;                      /**< Порядковый номер строки, под m_mutex. */
    QAtomicInteger<quint64> m_requestCounter{0}; /**< Источник идентификаторов запросов. */

    QHash<QString, QString> m_baseline; /**< Последний снимок активного окна. */
    QString m_baselineWindow;           /**< Имя окна, к которому относится снимок. */
};

#endif
