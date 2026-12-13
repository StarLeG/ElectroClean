// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file tst_actionlogger.cpp
 * @brief Сквозные проверки JSONL-журнала с виджетами Qt и локальным ответом без сети.
 */

#include "actionlogger.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTimeEdit>
#include <QDoubleSpinBox>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLCDNumber>
#include <QLabel>
#include <QLineEdit>
#include <QNetworkReply>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollBar>
#include <QSlider>
#include <QTemporaryDir>
#include <QtTest>

namespace {

/** @brief Ответ завершается только по явной команде теста, без сетевого менеджера. */
class LocalReply final : public QNetworkReply
{
public:
    /**
     * @brief Устанавливает HTTP-статус перед отправкой сигнала finished.
     * @param[in] status Статус ответа.
     */
    void finish(int status)
    {
        setAttribute(QNetworkRequest::HttpStatusCodeAttribute, status);
        setFinished(true);
        emit finished();
    }

    /** @brief У локального ответа нет операции, которую нужно отменять. */
    void abort() override {}

protected:
    /** @brief Тело ответа отсутствует. @return Признак конца данных. */
    qint64 readData(char *, qint64) override { return -1; }
};

} // namespace

/** @brief Проверяет содержимое журнала и связи событий, а не только вызовы API. */
class TestActionLogger : public QObject
{
    Q_OBJECT

private:
    QString m_path;
    qint64 m_offset = 0;

    /**
     * @brief Читает только события текущего теста после последнего flush.
     * @param[in] event Имя события или пустая строка для всех записей.
     * @return События в порядке записи.
     */
    QList<QJsonObject> records(const QString &event = {}) const
    {
        QFile file(m_path);
        if (!file.open(QIODevice::ReadOnly) || !file.seek(m_offset)) {
            QTest::qFail("Журнал недоступен", __FILE__, __LINE__);
            return {};
        }
        QList<QJsonObject> result;
        while (!file.atEnd()) {
            const auto record = QJsonDocument::fromJson(file.readLine());
            if (!record.isObject()) {
                QTest::qFail("Некорректная запись JSONL", __FILE__, __LINE__);
                return {};
            }
            const auto object = record.object();
            if (event.isEmpty() || object.value(QStringLiteral("event")).toString() == event)
                result.append(object);
        }
        return result;
    }

private slots:
    void initTestCase()
    {
        /** Каталог создан до singleton: при завершении QFile закроется до удаления каталога. */
        static QTemporaryDir directory;
        QVERIFY(directory.isValid());
        m_path = directory.filePath(QStringLiteral("session.jsonl"));
        QFile previous(m_path);
        QVERIFY(previous.open(QIODevice::WriteOnly));
        QCOMPARE(previous.write("old session\n"), 12);
        previous.close();
        ActionLogger::instance().init(directory.path());
        const auto session = records();
        QCOMPARE(session.size(), 1);
        const auto &start = session.first();
        QCOMPARE(start.value(QStringLiteral("cat")).toString(), QStringLiteral("session"));
        QCOMPARE(start.value(QStringLiteral("event")).toString(), QStringLiteral("start"));
        QCOMPARE(start.value(QStringLiteral("seq")).toInt(), 1);
        QCOMPARE(start.value(QStringLiteral("app")).toString(),
                 QCoreApplication::applicationName());
        QVERIFY(!start.contains(QStringLiteral("corr")));
        QVERIFY(
            QDateTime::fromString(start.value(QStringLiteral("ts")).toString(), Qt::ISODateWithMs)
                .isValid());
    }

    void init()
    {
        QCoreApplication::sendPostedEvents(&ActionLogger::instance(), QEvent::MetaCall);
        m_offset = QFileInfo(m_path).size();
    }

    void entity_masksSensitiveKeysWithoutChangingInput()
    {
        const QString marker = QStringLiteral("sensitive-test-value");
        const QStringList keys{QStringLiteral("Password"),      QStringLiteral("passwd"),
                               QStringLiteral("accessToken"),   QStringLiteral("clientSecret"),
                               QStringLiteral("AUTHORIZATION"), QStringLiteral("apiKey"),
                               QStringLiteral("API_KEY"),       QStringLiteral("Cookie"),
                               QStringLiteral("sessionId")};
        QJsonObject fields{{QStringLiteral("count"), 3}};
        for (const auto &key : keys)
            fields.insert(key, marker);
        auto &logger = ActionLogger::instance();
        const auto correlation = logger.beginAction(QStringLiteral("scan"));
        QCOMPARE(correlation.size(), 12);
        QCOMPARE(ActionLogger::currentCorrelationId(), correlation);
        logger.logEntity(QStringLiteral("result"), fields);
        const auto rows = records();
        QCOMPARE(rows.size(), 2);
        const auto &result = rows.last();
        QCOMPARE(rows.first().value(QStringLiteral("corr")).toString(), correlation);
        QCOMPARE(result.value(QStringLiteral("corr")).toString(), correlation);
        QCOMPARE(result.value(QStringLiteral("seq")).toInt(),
                 rows.first().value(QStringLiteral("seq")).toInt() + 1);
        QCOMPARE(result.value(QStringLiteral("cat")).toString(), QStringLiteral("entity"));
        QCOMPARE(result.value(QStringLiteral("count")).toInt(), 3);
        for (const auto &key : keys) {
            QCOMPARE(fields.value(key).toString(), marker);
            QCOMPARE(result.value(key).toString(), QStringLiteral("***"));
        }
        QVERIFY(!QJsonDocument(result).toJson().contains(marker.toUtf8()));
    }

    void traceReply_preservesCorrelationAcrossInterleavedRequests()
    {
        auto &logger = ActionLogger::instance();
        const QString method = QStringLiteral("GET");
        const QString path = QStringLiteral("/example");
        logger.traceReply(nullptr, method, path);
        QVERIFY(records().isEmpty());
        LocalReply reply;
        QSignalSpy finished(&reply, &QNetworkReply::finished);
        QVERIFY(finished.isValid());
        const auto first = logger.beginAction(QStringLiteral("first"));
        logger.traceReply(&reply, method, path);
        const auto second = logger.beginAction(QStringLiteral("second"));
        const auto otherRequest = logger.logApiRequest(method, path);
        const auto requests = records(QStringLiteral("request"));
        QCOMPARE(requests.size(), 2);
        const auto requestId = requests.first().value(QStringLiteral("reqId")).toString();
        QVERIFY(!requestId.isEmpty());
        QVERIFY(requestId != otherRequest);
        QCOMPARE(requests.first().value(QStringLiteral("path")).toString(), path);
        QCOMPARE(requests.first().value(QStringLiteral("method")).toString(), method);
        QCOMPARE(requests.first().value(QStringLiteral("corr")).toString(), first);
        QCOMPARE(requests.last().value(QStringLiteral("corr")).toString(), second);
        QCOMPARE(finished.count(), 0);
        QVERIFY(records(QStringLiteral("response")).isEmpty());
        logger.logApiResponse(otherRequest, 204, 37);
        reply.finish(404);
        QCOMPARE(finished.count(), 1);
        const auto responses = records(QStringLiteral("response"));
        QCOMPARE(responses.size(), 2);
        QCOMPARE(responses.first().value(QStringLiteral("elapsedMs")).toInt(), 37);
        QCOMPARE(responses.first().value(QStringLiteral("reqId")).toString(), otherRequest);
        QCOMPARE(responses.first().value(QStringLiteral("corr")).toString(), second);
        QCOMPARE(responses.last().value(QStringLiteral("reqId")).toString(), requestId);
        QCOMPARE(responses.last().value(QStringLiteral("corr")).toString(), first);
        QCOMPARE(responses.last().value(QStringLiteral("status")).toInt(), 404);
        QVERIFY(responses.last().value(QStringLiteral("elapsedMs")).toDouble(-1) >= 0);
    }

    void snapshot_serializesValuesAndSkipsPrivateAndInternalFields()
    {
        QWidget window;
        window.setObjectName(QStringLiteral("settings"));
        QLineEdit text(QString(201, QLatin1Char('x')), &window);
        text.setObjectName(QStringLiteral("title"));
        QLineEdit masked(QStringLiteral("not-for-log"), &window);
        masked.setObjectName(QStringLiteral("pin"));
        masked.setEchoMode(QLineEdit::Password);
        QLineEdit sensitive(QStringLiteral("not-for-log"), &window);
        sensitive.setObjectName(QStringLiteral("apiKey"));
        QLabel internal(QStringLiteral("not-for-log"), &window);
        internal.setObjectName(QStringLiteral("qt_status"));
        QLabel empty(&window);
        empty.setObjectName(QStringLiteral("empty"));
        QLabel label(QStringLiteral("Ready"), &window);
        QScrollBar scroll(&window);
        scroll.setObjectName(QStringLiteral("scroll"));
        QCheckBox check(&window);
        check.setObjectName(QStringLiteral("enabled"));
        check.setChecked(true);
        QRadioButton radio(&window);
        radio.setObjectName(QStringLiteral("choice"));
        QSpinBox integer(&window);
        integer.setObjectName(QStringLiteral("size"));
        integer.setValue(15);
        QDoubleSpinBox fraction(&window);
        fraction.setObjectName(QStringLiteral("ratio"));
        fraction.setValue(1.25);
        QDateTimeEdit date(&window);
        date.setObjectName(QStringLiteral("date"));
        date.setDateTime(QDateTime(QDate(2025, 6, 11), QTime(12, 0)));
        QComboBox combo(&window);
        combo.setObjectName(QStringLiteral("group"));
        combo.addItem(QStringLiteral("Store"));
        QSlider slider(&window);
        slider.setObjectName(QStringLiteral("level"));
        slider.setValue(38);
        QProgressBar progress(&window);
        progress.setObjectName(QStringLiteral("progress"));
        progress.setValue(50);
        QLCDNumber lcd(&window);
        lcd.setObjectName(QStringLiteral("count"));
        lcd.display(99);

        auto &logger = ActionLogger::instance();
        logger.snapshotWindow(nullptr);
        logger.snapshotWindow(&window);
        logger.snapshotWindow(&window);
        const auto snapshots = records(QStringLiteral("snapshot"));
        QCOMPARE(snapshots.size(), 1);
        const auto params = snapshots.first().value(QStringLiteral("params")).toObject();
        QCOMPARE(snapshots.first().value(QStringLiteral("count")).toInt(), params.size());
        const QString truncated = QString(200, QLatin1Char('x')) + QStringLiteral("…");
        QCOMPARE(params.value(QStringLiteral("settings/title")).toString(), truncated);
        QCOMPARE(params.value(QStringLiteral("settings/QLabel")).toString(),
                 QStringLiteral("Ready"));
        QCOMPARE(params.value(QStringLiteral("settings/enabled")).toString(),
                 QStringLiteral("true"));
        QCOMPARE(params.value(QStringLiteral("settings/choice")).toString(),
                 QStringLiteral("false"));
        QCOMPARE(params.value(QStringLiteral("settings/size")).toString(), QStringLiteral("15"));
        QCOMPARE(params.value(QStringLiteral("settings/ratio")).toString(), QStringLiteral("1.25"));
        QCOMPARE(params.value(QStringLiteral("settings/date")).toString(),
                 date.dateTime().toString(Qt::ISODate));
        QCOMPARE(params.value(QStringLiteral("settings/group")).toString(),
                 QStringLiteral("Store"));
        QCOMPARE(params.value(QStringLiteral("settings/level")).toString(), QStringLiteral("38"));
        QCOMPARE(params.value(QStringLiteral("settings/progress")).toString(),
                 QStringLiteral("50"));
        QCOMPARE(params.value(QStringLiteral("settings/count")).toString(), QStringLiteral("99"));
        QVERIFY(!params.contains(QStringLiteral("settings/scroll")));
        QVERIFY(!params.contains(QStringLiteral("settings/empty")));
        QVERIFY(!QJsonDocument(params).toJson().contains("not-for-log"));
    }

    void eventFilter_logsOnlyActionsAndKeepsEventsDeliverable()
    {
        QWidget window;
        QPushButton button(QStringLiteral("Apply"), &window);
        button.setObjectName(QStringLiteral("apply"));
        QLineEdit field(&window);
        field.setObjectName(QStringLiteral("field"));
        QSignalSpy clicked(&button, &QPushButton::clicked);
        QSignalSpy accepted(&field, &QLineEdit::returnPressed);
        QVERIFY(clicked.isValid() && accepted.isValid());
        QTest::mouseClick(&field, Qt::LeftButton);
        QTest::keyClick(&field, Qt::Key_A);
        QVERIFY(records(QStringLiteral("action")).isEmpty());
        QCOMPARE(clicked.count(), 0);
        QCOMPARE(accepted.count(), 0);
        QTest::mouseClick(&button, Qt::LeftButton);
        QCOMPARE(clicked.count(), 1);
        const auto clicks = records(QStringLiteral("action"));
        QCOMPARE(clicks.size(), 1);
        QCOMPARE(clicks.first().value(QStringLiteral("source")).toString(),
                 QStringLiteral("apply (QPushButton) [Apply]"));
        QTest::keyClick(&field, Qt::Key_Return);
        QCOMPARE(accepted.count(), 1);
        const auto actions = records(QStringLiteral("action"));
        QVERIFY(actions.size() >= 2);
        QCOMPARE(actions.at(1).value(QStringLiteral("key")).toString(), QStringLiteral("Enter"));
        QCOMPARE(actions.at(1).value(QStringLiteral("source")).toString(),
                 QStringLiteral("field (QLineEdit)"));
    }

    void capture_changesOnlyAfterTheActionAndOnlyOnce()
    {
        QWidget window;
        window.setObjectName(QStringLiteral("editor"));
        QLineEdit field(QStringLiteral("before"), &window);
        field.setObjectName(QStringLiteral("value"));
        window.show();
        window.activateWindow();
        QTRY_COMPARE(QApplication::activeWindow(), &window);
        QTRY_VERIFY(!records(QStringLiteral("snapshot")).isEmpty());
        auto &logger = ActionLogger::instance();
        const auto correlation = logger.beginAction(QStringLiteral("apply"));
        field.setText(QStringLiteral("after"));
        QVERIFY(records(QStringLiteral("change")).isEmpty());
        QTRY_COMPARE(records(QStringLiteral("change")).size(), 1);
        const auto row = records(QStringLiteral("change")).first();
        QCOMPARE(row.value(QStringLiteral("corr")).toString(), correlation);
        QCOMPARE(row.value(QStringLiteral("reason")).toString(), QStringLiteral("after-action"));
        const auto changes = row.value(QStringLiteral("changes")).toArray();
        QCOMPARE(changes.size(), 1);
        const auto change = changes.first().toObject();
        QCOMPARE(change.value(QStringLiteral("field")).toString(), QStringLiteral("editor/value"));
        QCOMPARE(change.value(QStringLiteral("before")).toString(), QStringLiteral("before"));
        QCOMPARE(change.value(QStringLiteral("after")).toString(), QStringLiteral("after"));
        logger.captureParamChanges(QStringLiteral("again"));
        QCOMPARE(records(QStringLiteral("change")).size(), 1);
        QLabel added(QStringLiteral("new"), &window);
        added.setObjectName(QStringLiteral("status"));
        logger.captureParamChanges(QStringLiteral("insert"));
        const auto updated = records(QStringLiteral("change"));
        QCOMPARE(updated.size(), 2);
        const auto addedFields = updated.last().value(QStringLiteral("changes")).toArray();
        QCOMPARE(addedFields.size(), 1);
        QVERIFY(addedFields.first().toObject().value(QStringLiteral("before")).isNull());
    }
};

QTEST_MAIN(TestActionLogger)
#include "tst_actionlogger.moc"
