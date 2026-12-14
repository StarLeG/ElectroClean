// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file tst_processmanager.cpp
 * @brief Проверка перечисления и завершения процессов платформы.
 */

#include "processmanager.h"

#include <QCoreApplication>
#include <QProcess>
#include <QtTest>

namespace electroclean {

/** @brief Проверяет реальный снимок процессов и завершение своего процесса. */
class ProcessManagerTest : public QObject
{
    Q_OBJECT

private slots:
    /** @brief Текущий процесс присутствует в снимке системы. */
    void processes_containsCurrentProcess();
    /** @brief Запущенный тестом процесс находится по идентификатору. */
    void processes_containsSpawnedProcess();
    /** @brief terminate завершает запущенный процесс. */
    void terminate_runningProcess_stopsIt();
    /** @brief Недопустимый идентификатор отклоняется с ошибкой. */
    void terminate_invalidId_reportsError();

private:
    /** @brief Ищет процесс по идентификатору. */
    static bool contains(const QList<ProgramProcess> &processes, qint64 processId);
    /** @brief Запускает долго живущий процесс средствами системы. */
    static void startLongRunning(QProcess &process);
};

bool ProcessManagerTest::contains(const QList<ProgramProcess> &processes, qint64 processId)
{
    for (const ProgramProcess &process : processes) {
        if (process.processId == processId)
            return true;
    }
    return false;
}

void ProcessManagerTest::startLongRunning(QProcess &process)
{
#ifdef Q_OS_WIN
    process.start(QStringLiteral("ping"),
                  {QStringLiteral("-n"), QStringLiteral("30"), QStringLiteral("127.0.0.1")});
#else
    process.start(QStringLiteral("sleep"), {QStringLiteral("30")});
#endif
}

void ProcessManagerTest::processes_containsCurrentProcess()
{
    const std::unique_ptr<IProcessManager> manager = createProcessManager();
    QVERIFY(manager != nullptr);
    const QList<ProgramProcess> processes = manager->processes();
    QVERIFY(!processes.isEmpty());
    QVERIFY(contains(processes, QCoreApplication::applicationPid()));
}

void ProcessManagerTest::processes_containsSpawnedProcess()
{
    QProcess child;
    startLongRunning(child);
    QVERIFY2(child.waitForStarted(10000), qPrintable(child.errorString()));
    const qint64 processId = child.processId();
    QVERIFY(processId > 0);

    const std::unique_ptr<IProcessManager> manager = createProcessManager();
    QTRY_VERIFY_WITH_TIMEOUT(contains(manager->processes(), processId), 5000);

    child.kill();
    QVERIFY(child.waitForFinished(5000));
}

void ProcessManagerTest::terminate_runningProcess_stopsIt()
{
    QProcess child;
    startLongRunning(child);
    QVERIFY2(child.waitForStarted(10000), qPrintable(child.errorString()));
    const qint64 processId = child.processId();

    const std::unique_ptr<IProcessManager> manager = createProcessManager();
    QTRY_VERIFY_WITH_TIMEOUT(contains(manager->processes(), processId), 5000);

    QString error;
    QVERIFY2(manager->terminate(processId, error), qPrintable(error));
    QVERIFY(child.waitForFinished(5000));
    QVERIFY(child.state() == QProcess::NotRunning);
    // Windows сообщает о принудительном завершении как об обычном выходе с
    // ненулевым кодом, Linux — как о завершении сигналом.
    QVERIFY(child.exitStatus() == QProcess::CrashExit || child.exitCode() != 0);
}

void ProcessManagerTest::terminate_invalidId_reportsError()
{
    const std::unique_ptr<IProcessManager> manager = createProcessManager();
    QString error;
    QVERIFY(!manager->terminate(0, error));
    QVERIFY(!error.isEmpty());

    error.clear();
    QVERIFY(!manager->terminate(-1, error));
    QVERIFY(!error.isEmpty());
}

} // namespace electroclean

QTEST_GUILESS_MAIN(electroclean::ProcessManagerTest)

#include "tst_processmanager.moc"
