// SPDX-License-Identifier: GPL-3.0-or-later

#include "systemstartupoperations.h"

#include <memory>
#include <type_traits>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryDir>
#include <QUuid>
#include <QtTest>
#include <qt_windows.h>

namespace startup = electroclean::systemstartup;

namespace {

struct TestRegistryTree
{
    const QString path = QStringLiteral("Software\\ElectroCleanTest\\SystemRemoval-") +
                         QUuid::createUuid().toString(QUuid::WithoutBraces);
    ~TestRegistryTree() { RegDeleteTreeW(HKEY_CURRENT_USER, path.toStdWString().c_str()); }
};

using RegistryKey = std::unique_ptr<std::remove_pointer_t<HKEY>, decltype(&RegCloseKey)>;

bool writeFile(const QString &path, const QByteArray &contents)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::Truncate) &&
           file.write(contents) == contents.size();
}

std::wstring shortcutRevision(const QString &path)
{
    WIN32_FILE_ATTRIBUTE_DATA info{};
    if (!GetFileAttributesExW(QDir::toNativeSeparators(path).toStdWString().c_str(),
                              GetFileExInfoStandard, &info))
        return {};
    return startup::fileRevision(
        {info.ftCreationTime.dwLowDateTime, info.ftCreationTime.dwHighDateTime,
         info.ftLastWriteTime.dwLowDateTime, info.ftLastWriteTime.dwHighDateTime,
         info.nFileSizeHigh, info.nFileSizeLow});
}

} // namespace

class SystemStartupRequestTest : public QObject
{
    Q_OBJECT

private slots:
    void encodesNameWithoutInjectingArguments();
    void rejectsUnsupportedRequests();
    void validatesFileNamesBeforeOpeningCommonStartup();
    void revisionIncludesRegistryTypeAndContent();
    void removesOnlyUnchangedSystemRunValueInTestHive();
    void removesOnlyUnchangedShortcutInTestFolder();
    void deployedHelperRejectsUnsupportedVerb();
};

void SystemStartupRequestTest::encodesNameWithoutInjectingArguments()
{
    const startup::Request original{startup::Source::Run32, L"Пример \"один\"\\ --admin",
                                    std::wstring(64, L'a'), startup::Action::Disable};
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
    QCOMPARE(decoded->action, original.action);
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
    const auto removal = startup::decodeArguments(L"run64", L"4100", stamp, L"remove");
    QVERIFY(removal);
    QCOMPARE(removal->action, startup::Action::Remove);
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
        const startup::Request escaped{startup::Source::Run64, name, std::wstring(64, L'a'),
                                       startup::Action::Enable};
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

void SystemStartupRequestTest::removesOnlyUnchangedSystemRunValueInTestHive()
{
    const TestRegistryTree tree;
    HKEY raw = nullptr;
    QCOMPARE(RegCreateKeyExW(HKEY_CURRENT_USER, tree.path.toStdWString().c_str(), 0, nullptr, 0,
                             KEY_READ | KEY_WRITE, nullptr, &raw, nullptr),
             ERROR_SUCCESS);
    const RegistryKey root(raw, &RegCloseKey);
    raw = nullptr;
    QCOMPARE(RegCreateKeyExW(root.get(), L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run", 0,
                             nullptr, 0, KEY_QUERY_VALUE | KEY_SET_VALUE | KEY_WOW64_64KEY, nullptr,
                             &raw, nullptr),
             ERROR_SUCCESS);
    const RegistryKey run(raw, &RegCloseKey);
    const wchar_t value[] = L"example.exe --original";
    const wchar_t changed[] = L"example.exe --changed";
    const auto write = [&run](const wchar_t *name, const wchar_t *command, DWORD size) {
        return RegSetValueExW(run.get(), name, 0, REG_SZ, reinterpret_cast<const BYTE *>(command),
                              size);
    };
    QCOMPARE(write(L"Target", value, sizeof(value)), ERROR_SUCCESS);
    QCOMPARE(write(L"Neighbor", value, sizeof(value)), ERROR_SUCCESS);
    startup::Request request{startup::Source::Run64, L"Target",
                             startup::registryRevision(REG_SZ, value, sizeof(value)),
                             startup::Action::Remove};
    QVERIFY(!request.revision.empty());

    QCOMPARE(write(L"Target", changed, sizeof(changed)), ERROR_SUCCESS);
    QCOMPARE(startup::applyRequest(request, root.get(), {}), startup::Result::Changed);
    DWORD size = 0;
    QCOMPARE(RegQueryValueExW(run.get(), L"Target", nullptr, nullptr, nullptr, &size),
             ERROR_SUCCESS);
    QCOMPARE(size, static_cast<DWORD>(sizeof(changed)));
    request.revision = startup::registryRevision(REG_SZ, changed, sizeof(changed));
    QCOMPARE(startup::applyRequest(request, root.get(), {}), startup::Result::Applied);
    QCOMPARE(RegQueryValueExW(run.get(), L"Target", nullptr, nullptr, nullptr, &size),
             ERROR_FILE_NOT_FOUND);
    QCOMPARE(RegQueryValueExW(run.get(), L"Neighbor", nullptr, nullptr, nullptr, &size),
             ERROR_SUCCESS);
    QCOMPARE(size, static_cast<DWORD>(sizeof(value)));
}

void SystemStartupRequestTest::removesOnlyUnchangedShortcutInTestFolder()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QDir folder(directory.path());
    const QString shortcut = folder.filePath(QStringLiteral("Example.LNK"));
    const QString executable = folder.filePath(QStringLiteral("App.exe"));
    QVERIFY(writeFile(shortcut, QByteArrayLiteral("example shortcut")));
    QVERIFY(writeFile(executable, QByteArrayLiteral("example program")));
    const auto nativeFolder = QDir::toNativeSeparators(folder.path()).toStdWString();
    startup::Request request{startup::Source::CommonFolder, L"Example.LNK",
                             shortcutRevision(shortcut), startup::Action::Remove};
    QVERIFY(!request.revision.empty());
    const startup::Request notShortcut{startup::Source::CommonFolder, L"App.exe",
                                       shortcutRevision(executable), startup::Action::Remove};
    // Для операций с папкой реестр не используется; запись идёт только во временную папку.
    QCOMPARE(startup::applyRequest(notShortcut, HKEY_CURRENT_USER, nativeFolder),
             startup::Result::InvalidRequest);
    QVERIFY(QFileInfo::exists(executable));

    QVERIFY(writeFile(shortcut, QByteArrayLiteral("replaced shortcut")));
    QCOMPARE(startup::applyRequest(request, HKEY_CURRENT_USER, nativeFolder),
             startup::Result::Changed);
    QVERIFY(QFileInfo::exists(shortcut));
    request.revision = shortcutRevision(shortcut);
    QCOMPARE(startup::applyRequest(request, HKEY_CURRENT_USER, nativeFolder),
             startup::Result::Applied);
    QVERIFY(!QFileInfo::exists(shortcut));
    QVERIFY(QFileInfo::exists(executable));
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
