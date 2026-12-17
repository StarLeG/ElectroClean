// SPDX-License-Identifier: GPL-3.0-or-later

#include "systemstartuprequest.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QProcess>
#include <QtTest>

namespace startup = electroclean::systemstartup;

class SystemStartupRequestTest : public QObject
{
    Q_OBJECT

private slots:
    void encodesNameWithoutInjectingArguments();
    void rejectsUnsupportedRequests();
    void validatesFileNamesBeforeOpeningCommonStartup();
    void revisionIncludesRegistryTypeAndContent();
    void deployedHelperRejectsUnsupportedVerb();
};

void SystemStartupRequestTest::encodesNameWithoutInjectingArguments()
{
    const startup::Request original{startup::Source::Run32, L"Пример \"один\"\\ --admin",
                                    std::wstring(64, L'a'), false};
    const auto parts = QString::fromStdWString(startup::encodeArguments(original)).split(u' ');
    QCOMPARE(parts.size(), 4);
    QVERIFY(!parts.at(1).contains(u'"'));
    QVERIFY(!parts.at(1).contains(u'\\'));
    const auto decoded =
        startup::decodeArguments(parts.at(0).toStdWString(), parts.at(1).toStdWString(),
                                 parts.at(2).toStdWString(), parts.at(3).toStdWString());
    QVERIFY(decoded);
    QCOMPARE(decoded->source, original.source);
    QCOMPARE(QString::fromStdWString(decoded->name), QString::fromStdWString(original.name));
    QCOMPARE(QString::fromStdWString(decoded->revision),
             QString::fromStdWString(original.revision));
    QCOMPARE(decoded->enabled, original.enabled);
}

void SystemStartupRequestTest::rejectsUnsupportedRequests()
{
    const std::wstring stamp(64, L'a');
    QVERIFY(!startup::decodeArguments(L"run-once", L"4100", stamp, L"enable"));
    QVERIFY(!startup::decodeArguments(L"HKLM\\SOFTWARE", L"4100", stamp, L"enable"));
    QVERIFY(!startup::decodeArguments(L"run64", L"4100", stamp, L"delete"));
    QVERIFY(!startup::decodeArguments(L"run64", L"4100", L"bad", L"enable"));
    QVERIFY(!startup::decodeArguments(L"run64", L"410", stamp, L"enable"));
    QVERIFY(!startup::decodeArguments(L"run64", L"41000000", stamp, L"enable"));
    QVERIFY(!startup::decodeArguments(L"run64", L"xz00", stamp, L"enable"));
    QVERIFY(!startup::decodeArguments(L"run64", std::wstring(4100, L'a'), stamp, L"enable"));
    QVERIFY(startup::decodeArguments(L"run64", L"4100", stamp, L"enable"));
}

void SystemStartupRequestTest::validatesFileNamesBeforeOpeningCommonStartup()
{
    const auto commonFolder = startup::Source::CommonFolder;
    QVERIFY(startup::validName(commonFolder, L"Пример Windows.lnk"));
    QVERIFY(startup::validName(commonFolder, L"app.exe"));
    for (const auto *name :
         {L"..", L"..\\outside.lnk", L"folder/item", L"C:\\item.lnk", L"app.exe:alt", L"CON.lnk",
          L"LPT².txt", L"ends with space ", L"file."}) {
        QVERIFY(!startup::validName(commonFolder, name));
        const startup::Request escaped{startup::Source::Run64, name, std::wstring(64, L'a'), true};
        const auto parts = QString::fromStdWString(startup::encodeArguments(escaped)).split(u' ');
        QCOMPARE(parts.size(), 4);
        QVERIFY(!startup::decodeArguments(L"common-folder", parts.at(1).toStdWString(),
                                          escaped.revision, L"enable"));
    }
}

void SystemStartupRequestTest::revisionIncludesRegistryTypeAndContent()
{
    const wchar_t value[] = L"example.exe";
    const wchar_t changed[] = L"example.exe --different";
    const auto first = startup::registryRevision(1, value, sizeof(value));
    QCOMPARE(first.size(), std::size_t(64));
    QVERIFY(first == startup::registryRevision(1, value, sizeof(value)));
    QVERIFY(first != startup::registryRevision(2, value, sizeof(value)));
    QVERIFY(first != startup::registryRevision(1, changed, sizeof(changed)));
    QVERIFY(startup::registryRevision(1, value, startup::maxRegistryCommandBytes + 1).empty());
    const auto original = startup::fileRevision({1, 2, 3, 4, 5, 6});
    QCOMPARE(original.size(), std::size_t(64));
    QVERIFY(original != startup::fileRevision({1, 2, 3, 4, 5, 7}));
}

void SystemStartupRequestTest::deployedHelperRejectsUnsupportedVerb()
{
    const QString helper =
        QCoreApplication::applicationDirPath() + QLatin1String("/electroclean-startup-helper.exe");
    QVERIFY(QFileInfo(helper).isFile());
    QProcess process;
    process.start(helper, {QStringLiteral("invalid-source"), QStringLiteral("4100"),
                           QString(64, u'a'), QStringLiteral("enable")});
    QVERIFY2(process.waitForFinished(5000), qPrintable(process.errorString()));
    QCOMPARE(process.exitStatus(), QProcess::NormalExit);
    QCOMPARE(process.exitCode(), static_cast<int>(startup::Result::InvalidRequest));
}

QTEST_GUILESS_MAIN(SystemStartupRequestTest)
#include "tst_systemstartuprequest.moc"
