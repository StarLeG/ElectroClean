// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file tst_uninstallrunner.cpp
 * @brief Проверка разбора и запуска команды штатного деинсталлятора.
 */

#include "uninstallrunner.h"

#include <QTemporaryDir>
#include <QtTest>

namespace electroclean {

/** @brief Проверяет разбор команды и асинхронный запуск процесса. */
class UninstallRunnerTest : public QObject
{
    Q_OBJECT

private slots:
    /** @brief Команда без исполняемого файла недействительна. */
    void parse_emptyCommand_isInvalid();
    /** @brief Кавычки вокруг пути сохраняют пробелы в имени файла. */
    void parse_quotedProgram_extractsArguments_data();
    /** @brief Кавычки вокруг пути сохраняют пробелы в имени файла. */
    void parse_quotedProgram_extractsArguments();
    /** @brief Незакавыченный существующий путь с пробелами не режется. */
    void parse_unquotedExistingPath_usesWholeString();
    /** @brief Успешный процесс испускает finished с кодом 0. */
    void start_successfulProcess_reportsSuccess();
    /** @brief Ненулевой код возврата считается неудачей. */
    void start_failingProcess_reportsExitCode();
    /** @brief Отмена завершает процесс и помечает результат отменённым. */
    void cancel_runningProcess_reportsCancelled();
    /** @brief Повторный запуск во время работы отклоняется. */
    void start_whileRunning_isRejected();
    /** @brief Пустая команда не запускает процесс. */
    void start_emptyCommand_reportsError();

private:
    /** @brief Команда, которая сразу завершается с нужным кодом. */
    static QString exitCommand(int code);
    /** @brief Команда, которая работает заметно дольше теста. */
    static QString longRunningCommand();
};

QString UninstallRunnerTest::exitCommand(int code)
{
#ifdef Q_OS_WIN
    return QStringLiteral("cmd /c exit %1").arg(code);
#else
    return QStringLiteral("sh -c \"exit %1\"").arg(code);
#endif
}

QString UninstallRunnerTest::longRunningCommand()
{
#ifdef Q_OS_WIN
    return QStringLiteral("ping -n 30 127.0.0.1");
#else
    return QStringLiteral("sleep 30");
#endif
}

void UninstallRunnerTest::parse_emptyCommand_isInvalid()
{
    QVERIFY(!UninstallCommand::parse(QString()).isValid());
    QVERIFY(!UninstallCommand::parse(QStringLiteral("   ")).isValid());
}

void UninstallRunnerTest::parse_quotedProgram_extractsArguments_data()
{
    QTest::addColumn<QString>("commandLine");
    QTest::addColumn<QString>("program");
    QTest::addColumn<QStringList>("arguments");

    QTest::newRow("quoted path") << QStringLiteral(
                                        "\"C:\\Program Files\\Vendor App\\uninst.exe\" /S /quiet")
                                 << QStringLiteral("C:\\Program Files\\Vendor App\\uninst.exe")
                                 << QStringList{QStringLiteral("/S"), QStringLiteral("/quiet")};
    QTest::newRow("msiexec")
        << QStringLiteral("MsiExec.exe /X{12345678-1234-1234-1234-1234567890AB}")
        << QStringLiteral("MsiExec.exe")
        << QStringList{QStringLiteral("/X{12345678-1234-1234-1234-1234567890AB}")};
    QTest::newRow("single program") << QStringLiteral("\"C:\\Tools\\remove.exe\"")
                                    << QStringLiteral("C:\\Tools\\remove.exe") << QStringList{};
}

void UninstallRunnerTest::parse_quotedProgram_extractsArguments()
{
    QFETCH(QString, commandLine);
    QFETCH(QString, program);
    QFETCH(QStringList, arguments);

    const UninstallCommand command = UninstallCommand::parse(commandLine);
    QVERIFY(command.isValid());
    QCOMPARE(command.program, program);
    QCOMPARE(command.arguments, arguments);
}

void UninstallRunnerTest::parse_unquotedExistingPath_usesWholeString()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("Vendor App Setup.exe"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.close();

    const UninstallCommand command = UninstallCommand::parse(path);
    QVERIFY(command.isValid());
    QCOMPARE(command.program, path);
    QVERIFY(command.arguments.isEmpty());
}

void UninstallRunnerTest::start_successfulProcess_reportsSuccess()
{
    UninstallRunner runner;
    QSignalSpy started(&runner, &UninstallRunner::started);
    QSignalSpy finished(&runner, &UninstallRunner::finished);
    QString error;

    QVERIFY2(runner.start(exitCommand(0), error), qPrintable(error));
    QCOMPARE(started.count(), 1);
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 10000);
    const QList<QVariant> arguments = finished.takeFirst();
    QCOMPARE(arguments.at(0).toBool(), true);
    QCOMPARE(arguments.at(1).toInt(), 0);
    QVERIFY(!arguments.at(2).toString().isEmpty());
    QVERIFY(!runner.isRunning());
}

void UninstallRunnerTest::start_failingProcess_reportsExitCode()
{
    UninstallRunner runner;
    QSignalSpy finished(&runner, &UninstallRunner::finished);
    QString error;

    QVERIFY2(runner.start(exitCommand(3), error), qPrintable(error));
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 10000);
    const QList<QVariant> arguments = finished.takeFirst();
    QCOMPARE(arguments.at(0).toBool(), false);
    QCOMPARE(arguments.at(1).toInt(), 3);
}

void UninstallRunnerTest::cancel_runningProcess_reportsCancelled()
{
    UninstallRunner runner;
    QSignalSpy finished(&runner, &UninstallRunner::finished);
    QString error;

    QVERIFY2(runner.start(longRunningCommand(), error), qPrintable(error));
    QTRY_VERIFY_WITH_TIMEOUT(runner.isRunning(), 5000);
    runner.cancel();
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 10000);
    const QList<QVariant> arguments = finished.takeFirst();
    QCOMPARE(arguments.at(0).toBool(), false);
    QVERIFY(arguments.at(2).toString().contains(QStringLiteral("отмен"), Qt::CaseInsensitive));
}

void UninstallRunnerTest::start_whileRunning_isRejected()
{
    UninstallRunner runner;
    QSignalSpy finished(&runner, &UninstallRunner::finished);
    QString error;

    QVERIFY2(runner.start(longRunningCommand(), error), qPrintable(error));
    QTRY_VERIFY_WITH_TIMEOUT(runner.isRunning(), 5000);

    QString secondError;
    QVERIFY(!runner.start(exitCommand(0), secondError));
    QVERIFY(!secondError.isEmpty());

    runner.cancel();
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 10000);
}

void UninstallRunnerTest::start_emptyCommand_reportsError()
{
    UninstallRunner runner;
    QSignalSpy finished(&runner, &UninstallRunner::finished);
    QString error;

    QVERIFY(!runner.start(QString(), error));
    QVERIFY(!error.isEmpty());
    QCOMPARE(finished.count(), 0);
}

} // namespace electroclean

QTEST_GUILESS_MAIN(electroclean::UninstallRunnerTest)

#include "tst_uninstallrunner.moc"
