// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file actionlogger.cpp
 * @brief Реализация журнала действий пользователя.
 */

#include "actionlogger.h"

#include <QAbstractButton>
#include <QAbstractSlider>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QDateTimeEdit>
#include <QDir>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QKeyEvent>
#include <QLCDNumber>
#include <QLabel>
#include <QLineEdit>
#include <QMetaObject>
#include <QMutexLocker>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProgressBar>
#include <QRadioButton>
#include <QScrollBar>
#include <QSpinBox>
#include <QStringList>
#include <QUuid>
#include <QWidget>

namespace {

// Действие, выполняемое сейчас в этом потоке. Интерфейс работает в главном
// потоке, поэтому локального для потока значения достаточно, чтобы привязать
// синхронно вызванные события к щелчку или нажатию, которое их породило.
thread_local QString t_currentCorrelation;

/**
 * @brief Текущий момент в UTC с миллисекундами.
 * @return Строка в формате ISO 8601.
 */
QString isoTimestamp()
{
    return QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
}

} // namespace

ActionLogger &ActionLogger::instance()
{
    static ActionLogger logger;
    return logger;
}

QString ActionLogger::newId()
{
    return QUuid::createUuid().toString(QUuid::Id128).left(12);
}

QString ActionLogger::currentCorrelationId()
{
    return t_currentCorrelation;
}

void ActionLogger::init(const QString &logDirectory)
{
    const QString directory = logDirectory.isEmpty()
                                  ? QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("log"))
                                  : logDirectory;
    QDir().mkpath(directory);

    m_file.setFileName(QDir(directory).filePath(QStringLiteral("session.jsonl")));
    // Журнал затирается при каждом запуске: это протокол одной сессии.
    if (!m_file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        qWarning("ActionLogger: не удалось открыть %s", qUtf8Printable(m_file.fileName()));
        return;
    }
    m_uptime.start();

    QJsonObject meta;
    meta[QStringLiteral("app")] = QCoreApplication::applicationName();
    meta[QStringLiteral("version")] = QCoreApplication::applicationVersion();
    meta[QStringLiteral("pid")] = QString::number(QCoreApplication::applicationPid());
    write(QStringLiteral("session"), QStringLiteral("start"), meta, QString());

    if (QCoreApplication *application = QCoreApplication::instance())
        application->installEventFilter(this);
}

QString ActionLogger::beginAction(const QString &source, const QJsonObject &details)
{
    const QString correlation = newId();
    t_currentCorrelation = correlation;

    QJsonObject fields = details;
    fields[QStringLiteral("source")] = source;
    write(QStringLiteral("gui"), QStringLiteral("action"), fields, correlation);

    // В очередь, чтобы выполниться после слота, обработавшего событие: базовый
    // снимок ещё хранит прежние значения, а виджеты — уже новые, и разница
    // «до/после» получается чистой.
    QMetaObject::invokeMethod(
        this,
        [this, correlation] { captureParamChanges(QStringLiteral("after-action"), correlation); },
        Qt::QueuedConnection);

    return correlation;
}

bool ActionLogger::eventFilter(QObject *watched, QEvent *event)
{
    switch (event->type()) {
    case QEvent::MouseButtonRelease:
        // Только настоящие интерактивные элементы, а не любой щелчок по компоновке.
        if (qobject_cast<QAbstractButton *>(watched))
            beginAction(describe(watched));
        break;

    case QEvent::KeyPress: {
        const auto *keyEvent = static_cast<QKeyEvent *>(event);
        if (keyEvent->key() == Qt::Key_Return || keyEvent->key() == Qt::Key_Enter) {
            QJsonObject fields;
            fields[QStringLiteral("key")] = QStringLiteral("Enter");
            beginAction(describe(watched), fields);
        }
        break;
    }
    case QEvent::WindowActivate:
        // Окно вышло на передний план: фиксируем состояние его параметров как
        // базу для последующих сравнений.
        if (auto *window = qobject_cast<QWidget *>(watched))
            if (window->isWindow())
                snapshotWindow(window);
        break;
    default:
        break;
    }
    // Событие не поглощается: журнал только наблюдает.
    return false;
}

QString ActionLogger::describe(QObject *object)
{
    if (!object)
        return QStringLiteral("unknown");

    const QString name = object->objectName();
    const QString className = QString::fromLatin1(object->metaObject()->className());

    QString description =
        name.isEmpty() ? className : name + QStringLiteral(" (") + className + QStringLiteral(")");
    if (const auto *button = qobject_cast<QAbstractButton *>(object)) {
        const QString text = button->text();
        if (!text.isEmpty())
            description += QStringLiteral(" [") + text + QStringLiteral("]");
    }
    return description;
}

QString ActionLogger::logApiRequest(const QString &method, const QString &urlPath,
                                    const QString &correlationId)
{
    const quint64 number = m_requestCounter.fetchAndAddOrdered(1) + 1;
    const QString requestId = QStringLiteral("req-") + QString::number(number);

    QJsonObject fields;
    fields[QStringLiteral("reqId")] = requestId;
    fields[QStringLiteral("method")] = method;
    fields[QStringLiteral("path")] = urlPath;
    write(QStringLiteral("api"), QStringLiteral("request"), fields, correlationId);
    return requestId;
}

void ActionLogger::logApiResponse(const QString &requestId, int status, qint64 elapsedMs,
                                  const QString &correlationId)
{
    QJsonObject fields;
    fields[QStringLiteral("reqId")] = requestId;
    fields[QStringLiteral("status")] = status;
    fields[QStringLiteral("elapsedMs")] = static_cast<double>(elapsedMs);
    write(QStringLiteral("api"), QStringLiteral("response"), fields, correlationId);
}

void ActionLogger::traceReply(QNetworkReply *reply, const QString &method, const QString &urlPath,
                              const QString &correlationId)
{
    if (!reply)
        return;

    const QString requestId = logApiRequest(method, urlPath, correlationId);
    auto *timer = new QElapsedTimer;
    timer->start();

    QObject::connect(
        reply, &QNetworkReply::finished, this, [this, reply, requestId, correlationId, timer] {
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            logApiResponse(requestId, status, timer->elapsed(), correlationId);
            // Ответ часто обновляет показания на экране — фиксируем, что изменилось.
            captureParamChanges(QStringLiteral("after-response"), correlationId);
            delete timer;
            // Ответ остаётся вызывающему: его обработчик сам прочитает и удалит reply.
        });
}

void ActionLogger::logEntity(const QString &event, const QJsonObject &data,
                             const QString &correlationId)
{
    write(QStringLiteral("entity"), event, redact(data), correlationId);
}

QJsonObject ActionLogger::redact(QJsonObject object)
{
    static const QStringList sensitive = {
        QStringLiteral("password"), QStringLiteral("passwd"),        QStringLiteral("token"),
        QStringLiteral("secret"),   QStringLiteral("authorization"), QStringLiteral("apikey"),
        QStringLiteral("api_key"),  QStringLiteral("cookie"),        QStringLiteral("session")};

    const QStringList keys = object.keys();
    for (const QString &key : keys) {
        const QString lower = key.toLower();
        for (const QString &marker : sensitive) {
            if (lower.contains(marker)) {
                object[key] = QStringLiteral("***");
                break;
            }
        }
    }
    return object;
}

void ActionLogger::snapshotWindow(QWidget *window)
{
    if (!window)
        return;

    const QHash<QString, QString> scan = scanParams(window);

    // Активация окна приходит несколько раз подряд. Повторный одинаковый снимок
    // того же окна не пишется ещё одной строкой.
    if (!m_baseline.isEmpty() && window->objectName() == m_baselineWindow && scan == m_baseline) {
        m_baseline = scan;
        return;
    }

    m_baseline = scan;
    m_baselineWindow = window->objectName();

    QJsonObject params;
    for (auto it = m_baseline.constBegin(); it != m_baseline.constEnd(); ++it)
        params[it.key()] = it.value();

    QJsonObject fields;
    fields[QStringLiteral("window")] = window->objectName().isEmpty()
                                           ? QString::fromLatin1(window->metaObject()->className())
                                           : window->objectName();
    fields[QStringLiteral("count")] = params.size();
    fields[QStringLiteral("params")] = params;
    write(QStringLiteral("params"), QStringLiteral("snapshot"), fields, currentCorrelationId());
}

void ActionLogger::captureParamChanges(const QString &reason, const QString &correlationId)
{
    QWidget *window = QApplication::activeWindow();
    if (!window)
        return;

    const QHash<QString, QString> now = scanParams(window);

    QJsonArray changes;
    for (auto it = now.constBegin(); it != now.constEnd(); ++it) {
        const auto previous = m_baseline.constFind(it.key());
        const bool isNew = previous == m_baseline.constEnd();
        if (isNew || previous.value() != it.value()) {
            QJsonObject change;
            change[QStringLiteral("field")] = it.key();
            change[QStringLiteral("before")] =
                isNew ? QJsonValue(QJsonValue::Null) : QJsonValue(previous.value());
            change[QStringLiteral("after")] = it.value();
            changes.append(change);
        }
    }

    // База обновляется даже без изменений, чтобы следующее сравнение было дешёвым.
    m_baseline = now;
    m_baselineWindow = window->objectName();

    if (changes.isEmpty())
        return;

    QJsonObject fields;
    fields[QStringLiteral("reason")] = reason;
    fields[QStringLiteral("window")] = window->objectName().isEmpty()
                                           ? QString::fromLatin1(window->metaObject()->className())
                                           : window->objectName();
    fields[QStringLiteral("changes")] = changes;
    write(QStringLiteral("params"), QStringLiteral("change"), fields, correlationId);
}

QHash<QString, QString> ActionLogger::scanParams(QWidget *window) const
{
    QHash<QString, QString> result;
    if (!window)
        return result;

    QList<QWidget *> widgets = window->findChildren<QWidget *>();
    widgets.prepend(window);

    for (QWidget *widget : widgets) {
        const QString objectName = widget->objectName();
        // Служебные виджеты Qt, например qt_spinbox_lineedit, дублируют родителя.
        if (objectName.startsWith(QLatin1String("qt_")))
            continue;
        // Безымянный виджет с безымянным родителем — почти наверняка внутренняя
        // обвязка, а не параметр, интересный пользователю.
        if (objectName.isEmpty()) {
            QWidget *parent = widget->parentWidget();
            if (!parent || parent->objectName().isEmpty())
                continue;
        }

        bool ok = false;
        const QString value = widgetValue(widget, &ok);
        if (!ok)
            continue;

        const QString path = widgetPath(widget);
        const QString lower = path.toLower();
        if (lower.contains(QStringLiteral("password")) ||
            lower.contains(QStringLiteral("passwd")) || lower.contains(QStringLiteral("token")) ||
            lower.contains(QStringLiteral("secret")) || lower.contains(QStringLiteral("apikey")) ||
            lower.contains(QStringLiteral("api_key")))
            continue;

        result.insert(path, value.length() > 200 ? value.left(200) + QStringLiteral("…") : value);
    }
    return result;
}

QString ActionLogger::widgetPath(QWidget *widget) const
{
    QStringList parts;
    QObject *object = widget;
    int depth = 0;
    while (object && depth++ < 6) {
        QString segment = object->objectName();
        if (segment.isEmpty())
            segment = QString::fromLatin1(object->metaObject()->className());
        parts.prepend(segment);

        QWidget *asWidget = qobject_cast<QWidget *>(object);
        if (asWidget && asWidget->isWindow())
            break;
        object = object->parent();
    }
    return parts.join(QLatin1Char('/'));
}

QString ActionLogger::widgetValue(QWidget *widget, bool *ok) const
{
    *ok = true;

    if (auto *lineEdit = qobject_cast<QLineEdit *>(widget)) {
        // Поле пароля не читается ни при каком режиме эха, кроме обычного.
        if (lineEdit->echoMode() != QLineEdit::Normal) {
            *ok = false;
            return {};
        }
        return lineEdit->text();
    }
    if (auto *checkBox = qobject_cast<QCheckBox *>(widget))
        return checkBox->isChecked() ? QStringLiteral("true") : QStringLiteral("false");
    if (auto *radioButton = qobject_cast<QRadioButton *>(widget))
        return radioButton->isChecked() ? QStringLiteral("true") : QStringLiteral("false");
    if (auto *spinBox = qobject_cast<QSpinBox *>(widget))
        return QString::number(spinBox->value());
    if (auto *doubleSpinBox = qobject_cast<QDoubleSpinBox *>(widget))
        return QString::number(doubleSpinBox->value());
    if (auto *dateTimeEdit = qobject_cast<QDateTimeEdit *>(widget))
        return dateTimeEdit->dateTime().toString(Qt::ISODate);
    if (auto *comboBox = qobject_cast<QComboBox *>(widget))
        return comboBox->currentText();
    // Полоса прокрутки — тоже QAbstractSlider, но это служебный виджет, а не значение.
    if (qobject_cast<QScrollBar *>(widget)) {
        *ok = false;
        return {};
    }
    if (auto *slider = qobject_cast<QAbstractSlider *>(widget))
        return QString::number(slider->value());

    if (auto *progressBar = qobject_cast<QProgressBar *>(widget))
        return QString::number(progressBar->value());
    if (auto *lcdNumber = qobject_cast<QLCDNumber *>(widget))
        return QString::number(lcdNumber->value());
    if (auto *label = qobject_cast<QLabel *>(widget)) {
        if (label->text().isEmpty()) {
            *ok = false;
            return {};
        }
        return label->text();
    }

    *ok = false;
    return {};
}

void ActionLogger::write(const QString &category, const QString &event, QJsonObject fields,
                         const QString &correlationId)
{
    QMutexLocker lock(&m_mutex);
    if (!m_file.isOpen())
        return;

    QJsonObject line;
    line[QStringLiteral("ts")] = isoTimestamp();
    line[QStringLiteral("seq")] = static_cast<double>(++m_sequence);
    line[QStringLiteral("upMs")] = static_cast<double>(m_uptime.isValid() ? m_uptime.elapsed() : 0);
    line[QStringLiteral("cat")] = category;
    line[QStringLiteral("event")] = event;
    if (!correlationId.isEmpty())
        line[QStringLiteral("corr")] = correlationId;

    for (auto it = fields.begin(); it != fields.end(); ++it)
        line[it.key()] = it.value();

    const QByteArray json = QJsonDocument(line).toJson(QJsonDocument::Compact);
    m_file.write(json);
    m_file.write("\n");
    // Каждая строка сразу на диске: при аварийном завершении журнал остаётся читаемым.
    m_file.flush();
}
