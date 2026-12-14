// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file tst_processmatching.cpp
 * @brief Проверка отбора процессов удаляемой программы.
 */

#include "processmatching.h"

#include <QCoreApplication>
#include <QtTest>

namespace electroclean {

/** @brief Проверяет, какие процессы попадают в список программы. */
class ProcessMatchingTest : public QObject
{
    Q_OBJECT

private slots:
    /** @brief Процесс из каталога установки считается процессом программы. */
    void processInInstallLocation_isMatched();
    /** @brief Совпадение по имени файла достаточно для показа процесса. */
    void processWithProgramName_isMatched();
    /** @brief Слабое совпадение по издателю процессом программы не считается. */
    void publisherOnly_isNotMatched();
    /** @brief Собственный процесс приложения исключается. */
    void ownProcess_isNotMatched();
    /** @brief Пустые поля и нулевой идентификатор отбрасываются. */
    void invalidProcess_isNotMatched();
    /** @brief programProcesses сохраняет порядок и отбрасывает лишние. */
    void programProcesses_filtersInOrder();

private:
    /** @brief Программа для проверок. */
    static InstalledProgram program()
    {
        InstalledProgram value;
        value.name = QStringLiteral("Vendor App");
        value.publisher = QStringLiteral("Vendor");
        value.installLocation = QStringLiteral("C:/Program Files/Vendor App");
        return value;
    }
};

void ProcessMatchingTest::processInInstallLocation_isMatched()
{
    ProgramProcess process;
    process.processId = 100;
    process.name = QStringLiteral("app.exe");
    process.executablePath = QStringLiteral("C:/Program Files/Vendor App/app.exe");

    QVERIFY(processBelongsToProgram(process, program()));
}

void ProcessMatchingTest::processWithProgramName_isMatched()
{
    ProgramProcess process;
    process.processId = 101;
    process.name = QStringLiteral("Vendor App.exe");
    process.executablePath = QStringLiteral("D:/Temp/renamed.exe");

    QVERIFY(processBelongsToProgram(process, program()));
}

void ProcessMatchingTest::publisherOnly_isNotMatched()
{
    ProgramProcess process;
    process.processId = 102;
    process.name = QStringLiteral("Vendor.exe");
    process.executablePath = QStringLiteral("D:/Temp/Vendor.exe");

    QVERIFY(!processBelongsToProgram(process, program()));
}

void ProcessMatchingTest::ownProcess_isNotMatched()
{
    ProgramProcess process;
    process.processId = QCoreApplication::applicationPid();
    process.name = QStringLiteral("Vendor App.exe");
    process.executablePath = QStringLiteral("C:/Program Files/Vendor App/Vendor App.exe");

    QVERIFY(!processBelongsToProgram(process, program()));
}

void ProcessMatchingTest::invalidProcess_isNotMatched()
{
    ProgramProcess process;
    process.processId = 0;
    process.name = QStringLiteral("Vendor App.exe");
    QVERIFY(!processBelongsToProgram(process, program()));

    process.processId = 103;
    process.name.clear();
    process.executablePath.clear();
    QVERIFY(!processBelongsToProgram(process, program()));
}

void ProcessMatchingTest::programProcesses_filtersInOrder()
{
    ProgramProcess first;
    first.processId = 200;
    first.name = QStringLiteral("app.exe");
    first.executablePath = QStringLiteral("C:/Program Files/Vendor App/app.exe");

    ProgramProcess unrelated;
    unrelated.processId = 201;
    unrelated.name = QStringLiteral("other.exe");
    unrelated.executablePath = QStringLiteral("C:/Other/other.exe");

    ProgramProcess second;
    second.processId = 202;
    second.name = QStringLiteral("Vendor App.exe");
    second.executablePath = QStringLiteral("D:/Temp/renamed.exe");

    const QList<ProgramProcess> selected =
        programProcesses({unrelated, first, unrelated, second}, program());
    QCOMPARE(selected.size(), 2);
    QCOMPARE(selected.at(0).processId, qint64(200));
    QCOMPARE(selected.at(1).processId, qint64(202));
}

} // namespace electroclean

QTEST_GUILESS_MAIN(electroclean::ProcessMatchingTest)

#include "tst_processmatching.moc"
