// SPDX-License-Identifier: GPL-3.0-or-later

#include "windowsscheduledstartup.h"

#include <QtTest>

using electroclean::parseScheduledStartupTask;
using electroclean::StartupSource;
using electroclean::StartupStatus;

namespace {

QString taskXml(const QString &body)
{
    return QString::fromLatin1(R"xml(<?xml version="1.0" encoding="UTF-16"?>
<Task version="1.2" xmlns="http://schemas.microsoft.com/windows/2004/02/mit/task">)xml") +
           body + QLatin1String("</Task>");
}

} // namespace

class WindowsScheduledStartupTest : public QObject
{
    Q_OBJECT

private slots:
    void readsLogonTaskAndActionPrincipal();
    void ignoresOtherTriggersAndForeignNamespaces();
    void respectsTaskAndTriggerStatus_data();
    void respectsTaskAndTriggerStatus();
    void doesNotProbeOneTargetForMultipleActions();
    void handlesNonExecActionAndMissingPrincipal();
    void rejectsMalformedXmlAndDtd();
};

void WindowsScheduledStartupTest::readsLogonTaskAndActionPrincipal()
{
    const auto xml = taskXml(QString::fromLatin1(R"xml(
<Triggers><LogonTrigger><UserId>EXAMPLE\trigger-user</UserId></LogonTrigger></Triggers>
<Principals>
  <Principal id="Other"><UserId>EXAMPLE\unrelated</UserId></Principal>
  <Principal id="Active"><GroupId>S-1-5-32-545</GroupId></Principal>
</Principals>
<Actions Context="Active">
  <Exec><Command>%SystemRoot%\example.exe</Command><Arguments>--label &quot;A &amp; B&quot;</Arguments></Exec>
</Actions>)xml"));
    const QString path = QStringLiteral("\\Example\\Desk logon");
    const auto result = parseScheduledStartupTask(xml, path, true);
    QVERIFY(result.valid);
    QVERIFY(result.startup);
    const auto &entry = result.startup->entry;
    QCOMPARE(entry.name, QStringLiteral("Desk logon"));
    QCOMPARE(entry.location, path);
    QCOMPARE(entry.source, StartupSource::ScheduledTask);
    QCOMPARE(entry.status, StartupStatus::Enabled);
    QCOMPARE(entry.account, QStringLiteral("S-1-5-32-545"));
    QCOMPARE(entry.command, QStringLiteral("\"%SystemRoot%\\example.exe\" --label \"A & B\""));
    QCOMPARE(result.startup->executablePath, QStringLiteral("%SystemRoot%\\example.exe"));
    QVERIFY(entry.canToggle);
    QVERIFY(entry.requiresElevation);
    QVERIFY(!entry.canRemove);
}

void WindowsScheduledStartupTest::ignoresOtherTriggersAndForeignNamespaces()
{
    const auto xml = taskXml(QString::fromLatin1(R"xml(
<Triggers>
  <BootTrigger/>
  <TimeTrigger><Enabled>true</Enabled></TimeTrigger>
  <EventTrigger><Subscription>&lt;LogonTrigger/&gt;</Subscription></EventTrigger>
  <SessionStateChangeTrigger><StateChange>SessionUnlock</StateChange></SessionStateChangeTrigger>
  <LogonTrigger xmlns="urn:not-the-scheduler"/>
</Triggers>)xml"));
    const auto result = parseScheduledStartupTask(xml, QStringLiteral("\\Other task"), true);
    QVERIFY(result.valid);
    QVERIFY(!result.startup);
}

void WindowsScheduledStartupTest::respectsTaskAndTriggerStatus_data()
{
    QTest::addColumn<QString>("triggers");
    QTest::addColumn<int>("taskEnabled");
    QTest::addColumn<StartupStatus>("expected");
    const QString en = QStringLiteral("<LogonTrigger/>");
    const QString off = QStringLiteral("<LogonTrigger><Enabled>0</Enabled></LogonTrigger>");
    const QString unknown =
        QStringLiteral("<LogonTrigger><Enabled>invalid</Enabled></LogonTrigger>");
    QTest::newRow("enabled") << en << 1 << StartupStatus::Enabled;
    QTest::newRow("task-disabled") << en << 0 << StartupStatus::Disabled;
    QTest::newRow("trigger-disabled") << off << 1 << StartupStatus::Disabled;
    QTest::newRow("one-trigger-enabled") << QString(off + en) << 1 << StartupStatus::Enabled;
    QTest::newRow("task-state-unreadable") << en << -1 << StartupStatus::Unknown;
    QTest::newRow("trigger-state-unreadable")
        << QString(off + unknown) << 1 << StartupStatus::Unknown;
    QTest::newRow("disabled-logon-with-enabled-timer")
        << QString(off + QLatin1String("<TimeTrigger/>")) << 1 << StartupStatus::Disabled;
}

void WindowsScheduledStartupTest::respectsTaskAndTriggerStatus()
{
    QFETCH(QString, triggers);
    QFETCH(int, taskEnabled);
    QFETCH(StartupStatus, expected);
    const auto xml = taskXml(QStringLiteral("<Triggers>%1</Triggers>").arg(triggers));
    const std::optional<bool> enabled =
        taskEnabled < 0 ? std::nullopt : std::optional<bool>(taskEnabled != 0);
    const auto result = parseScheduledStartupTask(xml, QStringLiteral("\\Example"), enabled);
    QVERIFY(result.valid);
    QVERIFY(result.startup);
    QCOMPARE(result.startup->entry.status, expected);
    QCOMPARE(result.startup->entry.canToggle,
             enabled.has_value() && expected != StartupStatus::Unknown);
    QCOMPARE(result.startup->entry.requiresElevation, result.startup->entry.canToggle);
}

void WindowsScheduledStartupTest::doesNotProbeOneTargetForMultipleActions()
{
    const auto xml = taskXml(QString::fromLatin1(R"xml(
<Triggers><LogonTrigger/></Triggers>
<Principals><Principal><UserId>EXAMPLE\worker</UserId></Principal></Principals>
<Actions>
  <Exec><Command>"C:\Tools\First tool.exe"</Command><Arguments>--profile default</Arguments></Exec>
  <ComHandler><ClassId>{11111111-2222-3333-4444-555555555555}</ClassId></ComHandler>
  <Exec><Command>C:\Tools\Second.exe</Command></Exec>
</Actions>)xml"));
    const auto result = parseScheduledStartupTask(xml, QStringLiteral("\\Multi action"), true);
    QVERIFY(result.valid);
    QVERIFY(result.startup);
    QCOMPARE(result.startup->entry.account, QStringLiteral("EXAMPLE\\worker"));
    QCOMPARE(result.startup->entry.command,
             QStringLiteral(
                 "\"C:\\Tools\\First tool.exe\" --profile default\n\"C:\\Tools\\Second.exe\""));
    QVERIFY(result.startup->executablePath.isEmpty());
}

void WindowsScheduledStartupTest::handlesNonExecActionAndMissingPrincipal()
{
    const auto xml = taskXml(QString::fromLatin1(R"xml(
<Triggers><LogonTrigger/></Triggers>
<Principals><Principal id="Other"><UserId>EXAMPLE\unrelated</UserId></Principal></Principals>
<Actions Context="Unknown"><ComHandler/></Actions>)xml"));
    const auto result = parseScheduledStartupTask(xml, QStringLiteral("\\Com only"), true);
    QVERIFY(result.valid);
    QVERIFY(result.startup);
    QVERIFY(result.startup->entry.account.isEmpty());
    QVERIFY(result.startup->entry.command.isEmpty());
    QVERIFY(result.startup->executablePath.isEmpty());
}

void WindowsScheduledStartupTest::rejectsMalformedXmlAndDtd()
{
    const QString path = QStringLiteral("\\Example");
    const auto malformed = taskXml(QStringLiteral("<Triggers><LogonTrigger></Triggers>"));
    QVERIFY(!parseScheduledStartupTask(malformed, path, true).valid);
    QVERIFY(!parseScheduledStartupTask(QStringLiteral("<Task><LogonTrigger/></Task>"), path, true)
                 .valid);
    const QString withDtd =
        QStringLiteral("<!DOCTYPE Task [<!ENTITY x 'example'>]>"
                       "<Task xmlns='http://schemas.microsoft.com/windows/2004/02/mit/task'>"
                       "<Triggers><LogonTrigger/></Triggers></Task>");
    QVERIFY(!parseScheduledStartupTask(withDtd, path, true).valid);
}

QTEST_GUILESS_MAIN(WindowsScheduledStartupTest)
#include "tst_windowsscheduledstartup.moc"
