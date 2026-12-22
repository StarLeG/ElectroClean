// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file tst_systemstartuprequest.cpp
 * @brief Проверки запросов системной автозагрузки в изолированных папках и ветках реестра.
 */

#include "systemstartupadd.h"

#include <algorithm>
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
#include <sddl.h>
#include <shobjidl.h>
#include <wrl/client.h>

namespace startup = electroclean::systemstartup;
Q_DECLARE_METATYPE(startup::Source)

namespace {

struct TestRegistryTree
{
    const QString path = QStringLiteral("Software\\ElectroCleanTest\\SystemRemoval-") +
                         QUuid::createUuid().toString(QUuid::WithoutBraces);
    ~TestRegistryTree() { RegDeleteTreeW(HKEY_CURRENT_USER, path.toStdWString().c_str()); }
};

using RegistryKey = std::unique_ptr<std::remove_pointer_t<HKEY>, decltype(&RegCloseKey)>;

/**
 * @brief Читает двоичное состояние автозагрузки из тестового реестра.
 * @param root Корень тестовой ветки.
 * @param key Подраздел StartupApproved.
 * @param name Имя записи.
 * @return Сохранённые байты или пустой массив при ошибке чтения.
 */
QByteArray readApproval(HKEY root, const std::wstring &key, const std::wstring &name)
{
    const auto path =
        L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\" + key;
    DWORD size = 0;
    if (RegGetValueW(root, path.c_str(), name.c_str(), RRF_RT_REG_BINARY, nullptr, nullptr,
                     &size) != ERROR_SUCCESS)
        return {};
    QByteArray state(size, '\0');
    if (RegGetValueW(root, path.c_str(), name.c_str(), RRF_RT_REG_BINARY, nullptr, state.data(),
                     &size) != ERROR_SUCCESS)
        return {};
    return state;
}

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

struct CloseObject
{
    void operator()(void *value) const
    {
        if (value != INVALID_HANDLE_VALUE)
            CloseHandle(value);
    }
};
using ObjectHandle = std::unique_ptr<void, CloseObject>;

struct CurrentDirectoryGuard
{
    explicit CurrentDirectoryGuard(const std::wstring &path)
    {
        original.resize(GetCurrentDirectoryW(0, nullptr));
        if (original.empty() ||
            !GetCurrentDirectoryW(static_cast<DWORD>(original.size()), original.data()) ||
            !SetCurrentDirectoryW(path.c_str()))
            original.clear();
    }
    ~CurrentDirectoryGuard()
    {
        if (!original.empty())
            SetCurrentDirectoryW(original.c_str());
    }
    CurrentDirectoryGuard(const CurrentDirectoryGuard &) = delete;
    CurrentDirectoryGuard &operator=(const CurrentDirectoryGuard &) = delete;
    std::wstring original;
};

bool acceptsAcl(const wchar_t *sddl, bool driveRoot = false)
{
    PSECURITY_DESCRIPTOR raw = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl, SDDL_REVISION_1, &raw, nullptr))
        return false;
    const std::unique_ptr<void, decltype(&LocalFree)> descriptor(raw, &LocalFree);
    PSID owner = nullptr;
    PACL dacl = nullptr;
    BOOL defaulted = FALSE;
    BOOL daclPresent = FALSE;
    return GetSecurityDescriptorOwner(raw, &owner, &defaulted) &&
           GetSecurityDescriptorDacl(raw, &daclPresent, &dacl, &defaulted) && daclPresent &&
           startup::hasTrustedWritePermissions(owner, dacl, driveRoot);
}

} // namespace

/** @brief Проверяет валидацию и применение запросов без повышения прав. */
class SystemStartupRequestTest : public QObject
{
    Q_OBJECT

private slots:
    void encodesNameWithoutInjectingArguments();
    void encodesShortcutArgumentsSeparately();
    void createsShortcutWithoutReplacingExisting();
    void rejectsUnsupportedRequests();
    void validatesFileNamesBeforeOpeningCommonStartup();
    void acceptsOnlyExecutablePathsForSystemAddition();
    void rejectsUntrustedOwnershipAndWriteAccess();
    void checksVolumeRootInsteadOfCurrentDirectory();
    void addsOnlyOneValueInTestHiveWithoutOverwriting();
    void preservesStartupApprovalWhenAddingSystemRun();
    void revisionIncludesRegistryTypeAndContent();
    /** @brief Сопоставляет источники автозагрузки с их разделами StartupApproved. */
    void togglesStartupApproval_data();
    /** @brief Проверяет отключение, повторный запрос и включение исходной записи. */
    void togglesStartupApproval();
    /** @brief Задаёт неизвестные и повреждённые состояния StartupApproved. */
    void preservesUnsupportedApproval_data();
    /** @brief Проверяет, что помощник не перезаписывает непонятное состояние. */
    void preservesUnsupportedApproval();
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

void SystemStartupRequestTest::encodesShortcutArgumentsSeparately()
{
    const std::wstring revision(64, L'a');
    startup::Request request{startup::Source::CommonFolder,
                             L"Example",
                             revision,
                             startup::Action::Add,
                             L"C:\\Program Files\\Example\\App.exe",
                             L"--profile \"Work\""};
    const auto parts = QString::fromStdWString(startup::encodeArguments(request)).split(u' ');
    QCOMPARE(parts.size(), 6);
    const auto decoded = startup::decodeArguments(
        parts.at(0).toStdWString(), parts.at(1).toStdWString(), parts.at(2).toStdWString(),
        parts.at(3).toStdWString(), parts.at(4).toStdWString(), parts.at(5).toStdWString());
    QVERIFY(decoded);
    QCOMPARE(decoded->source, startup::Source::CommonFolder);
    QCOMPARE(QString::fromStdWString(decoded->arguments), QStringLiteral("--profile \"Work\""));
    QVERIFY(!startup::decodeArguments(L"common-folder", parts.at(1).toStdWString(), revision,
                                      L"add", parts.at(4).toStdWString()));
    QVERIFY(!startup::decodeArguments(L"run64", parts.at(1).toStdWString(), revision, L"add",
                                      parts.at(4).toStdWString(), parts.at(5).toStdWString()));
}

void SystemStartupRequestTest::createsShortcutWithoutReplacingExisting()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto executable = directory.filePath(QStringLiteral("App.exe"));
    QVERIFY(writeFile(executable, QByteArrayLiteral("example")));
    const auto folder = QDir::toNativeSeparators(directory.filePath(QStringLiteral("startup")));
    QVERIFY(QDir().mkpath(folder));
    startup::Request request{startup::Source::CommonFolder,
                             L"Example",
                             shortcutRevision(executable),
                             startup::Action::Add,
                             QDir::toNativeSeparators(executable).toStdWString(),
                             L"--safe"};
    QCOMPARE(startup::addTrustedShortcut(request, folder.toStdWString()), startup::Result::Applied);
    const QString shortcut = folder + QStringLiteral("\\Example.lnk");
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    QVERIFY(SUCCEEDED(com));
    Microsoft::WRL::ComPtr<IShellLinkW> link;
    Microsoft::WRL::ComPtr<IPersistFile> file;
    QVERIFY(SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                       IID_PPV_ARGS(link.GetAddressOf()))));
    QVERIFY(SUCCEEDED(link.As(&file)));
    QVERIFY(SUCCEEDED(file->Load(shortcut.toStdWString().c_str(), STGM_READ)));
    wchar_t path[MAX_PATH]{};
    wchar_t arguments[1024]{};
    wchar_t workingDirectory[MAX_PATH]{};
    WIN32_FIND_DATAW ignored{};
    QVERIFY(SUCCEEDED(link->GetPath(path, MAX_PATH, &ignored, SLGP_RAWPATH)));
    QVERIFY(SUCCEEDED(link->GetArguments(arguments, 1024)));
    QVERIFY(SUCCEEDED(link->GetWorkingDirectory(workingDirectory, MAX_PATH)));
    QCOMPARE(QString::fromWCharArray(path), QDir::toNativeSeparators(executable));
    QCOMPARE(QString::fromWCharArray(arguments), QStringLiteral("--safe"));
    QCOMPARE(QString::fromWCharArray(workingDirectory),
             QFileInfo(executable).dir().absolutePath().replace(u'/', u'\\'));
    QCOMPARE(startup::addTrustedShortcut(request, folder.toStdWString()),
             startup::Result::AlreadyExists);
    QVERIFY(QFileInfo::exists(shortcut));
    CoUninitialize();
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

void SystemStartupRequestTest::acceptsOnlyExecutablePathsForSystemAddition()
{
    const std::wstring executable = L"C:\\Program Files\\Example\\Desk App.exe";
    const std::wstring revision(64, L'a');
    const startup::Request valid{startup::Source::Run64, L"Example", revision, startup::Action::Add,
                                 executable};
    const auto parts = QString::fromStdWString(startup::encodeArguments(valid)).split(u' ');
    QCOMPARE(parts.size(), 5);
    const auto request = startup::decodeArguments(
        parts.at(0).toStdWString(), parts.at(1).toStdWString(), parts.at(2).toStdWString(),
        parts.at(3).toStdWString(), parts.at(4).toStdWString());
    QVERIFY(request);
    QCOMPARE(request->action, startup::Action::Add);
    QCOMPARE(QString::fromStdWString(request->executable), QString::fromStdWString(executable));
    QVERIFY(!startup::decodeArguments(L"run64", L"4100", revision, L"add"));
    QVERIFY(!startup::decodeArguments(L"run64", L"4100", revision, L"enable",
                                      parts.at(4).toStdWString()));
    QVERIFY(!startup::decodeArguments(L"common-folder", L"4100", revision, L"add",
                                      parts.at(4).toStdWString()));
    for (const auto *invalid :
         {L"relative\\App.exe", L"\\\\server\\share\\App.exe", L"C:\\Program Files\\..\\App.exe",
          L"C:\\Program Files\\App.exe --arg", L"C:\\Program Files\\%env%\\App.exe",
          L"C:\\Program Files\\App.exe:stream", L"C:\\Program Files\\App.cmd"})
        QVERIFY(!startup::validExecutablePath(invalid));
    const std::wstring accepted = L"C:\\Program Files\\" + std::wstring(232, L'A') + L"\\App.exe";
    const std::wstring tooLong = L"C:\\Program Files\\" + std::wstring(235, L'A') + L"\\App.exe";
    QCOMPARE(accepted.size(), std::size_t(257));
    QCOMPARE(tooLong.size(), std::size_t(260));
    QVERIFY(startup::validExecutablePath(accepted));
    QVERIFY(!startup::validExecutablePath(tooLong));
    QVERIFY(
        !startup::isUnderDirectory(L"C:\\Program Files-Other\\Example.exe", L"C:\\Program Files"));
}

void SystemStartupRequestTest::rejectsUntrustedOwnershipAndWriteAccess()
{
    QVERIFY(acceptsAcl(L"O:SYD:(A;;FA;;;SY)(A;;FA;;;BA)(A;;FRFX;;;BU)"));
    QVERIFY(!acceptsAcl(L"O:BUD:(A;;FR;;;BU)"));
    QVERIFY(!acceptsAcl(L"O:BAD:(A;;GA;;;BU)"));
    QVERIFY(!acceptsAcl(L"O:SYD:(A;;FW;;;BU)"));
    QVERIFY(acceptsAcl(L"O:SYD:(A;OICIIO;FA;;;CO)(A;;FR;;;BU)"));
    // На корне разрешены новые соседние каталоги, но не удаление доверенного потомка.
    QVERIFY(acceptsAcl(L"O:SYD:(A;;0x4;;;AU)", true));
    QVERIFY(!acceptsAcl(L"O:SYD:(A;;0x4;;;AU)"));
    QVERIFY(!acceptsAcl(L"O:SYD:(A;;0x40;;;AU)", true));
}

void SystemStartupRequestTest::checksVolumeRootInsteadOfCurrentDirectory()
{
    wchar_t systemDirectory[MAX_PATH]{};
    const UINT systemLength = GetSystemDirectoryW(systemDirectory, MAX_PATH);
    QVERIFY(systemLength > 0 && systemLength < MAX_PATH);
    const std::wstring executable = std::wstring(systemDirectory) + L"\\where.exe";
    const DWORD attributes = GetFileAttributesW(executable.c_str());
    QVERIFY(attributes != INVALID_FILE_ATTRIBUTES);
    QVERIFY((attributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) == 0);
    const std::wstring drive = executable.substr(0, 3);
    QCOMPARE(drive.back(), L'\\');

    wchar_t temporaryDirectory[MAX_PATH]{};
    const DWORD temporaryLength = GetTempPathW(MAX_PATH, temporaryDirectory);
    QVERIFY(temporaryLength > 0 && temporaryLength < MAX_PATH);
    // Текущий каталог диска намеренно не является его корнем: открытие «C:»
    // без завершающего разделителя попадает сюда, а не в корень.
    CurrentDirectoryGuard currentDirectory(temporaryDirectory);
    QVERIFY(!currentDirectory.original.empty());
    ObjectHandle decoy(
        CreateFileW(drive.substr(0, 2).c_str(), FILE_READ_ATTRIBUTES,
                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                    FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    QVERIFY(decoy && decoy.get() != INVALID_HANDLE_VALUE);
    std::wstring opened(32768, L'\0');
    const DWORD openedLength = GetFinalPathNameByHandleW(
        decoy.get(), opened.data(), static_cast<DWORD>(opened.size()), FILE_NAME_NORMALIZED);
    std::wstring expectedTemporary(32768, L'\0');
    const DWORD expectedLength = GetLongPathNameW(temporaryDirectory, expectedTemporary.data(),
                                                  static_cast<DWORD>(expectedTemporary.size()));
    QVERIFY(openedLength > 0 && openedLength < opened.size());
    QVERIFY(expectedLength > 1 && expectedLength < expectedTemporary.size());
    const DWORD rootLength =
        expectedTemporary[expectedLength - 1] == L'\\' ? expectedLength - 1 : expectedLength;
    const std::wstring expectedRoot =
        std::wstring(L"\\\\?\\") + expectedTemporary.substr(0, rootLength);
    QVERIFY(CompareStringOrdinal(opened.data(), static_cast<int>(openedLength),
                                 expectedRoot.c_str(), static_cast<int>(expectedRoot.size()),
                                 TRUE) == CSTR_EQUAL);

    const TestRegistryTree tree;
    HKEY raw = nullptr;
    QCOMPARE(RegCreateKeyExW(HKEY_CURRENT_USER, tree.path.toStdWString().c_str(), 0, nullptr, 0,
                             KEY_READ | KEY_WRITE, nullptr, &raw, nullptr),
             ERROR_SUCCESS);
    const RegistryKey root(raw, &RegCloseKey);
    startup::Request request{startup::Source::Run64, L"Sandbox entry",
                             shortcutRevision(QString::fromStdWString(executable)),
                             startup::Action::Add, executable};
    QVERIFY(request.revision.size() == 64);

    QCOMPARE(startup::addTrustedRunValue(request, root.get(), {std::wstring(systemDirectory)}),
             startup::Result::Applied);
    raw = nullptr;
    QCOMPARE(RegOpenKeyExW(root.get(), L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run", 0,
                           KEY_QUERY_VALUE | KEY_WOW64_64KEY, &raw),
             ERROR_SUCCESS);
    const RegistryKey run(raw, &RegCloseKey);
    wchar_t stored[MAX_PATH]{};
    DWORD size = sizeof(stored);
    QCOMPARE(
        RegGetValueW(run.get(), nullptr, L"Sandbox entry", RRF_RT_REG_SZ, nullptr, stored, &size),
        ERROR_SUCCESS);
    QCOMPARE(QString::fromWCharArray(stored),
             QStringLiteral("\"%1\"").arg(QString::fromStdWString(executable)));
}

void SystemStartupRequestTest::addsOnlyOneValueInTestHiveWithoutOverwriting()
{
    const TestRegistryTree tree;
    HKEY raw = nullptr;
    QCOMPARE(RegCreateKeyExW(HKEY_CURRENT_USER, tree.path.toStdWString().c_str(), 0, nullptr, 0,
                             KEY_READ | KEY_WRITE, nullptr, &raw, nullptr),
             ERROR_SUCCESS);
    const RegistryKey root(raw, &RegCloseKey);
    const startup::Request request{startup::Source::Run64, L"New entry", std::wstring(64, L'a'),
                                   startup::Action::Add,
                                   L"C:\\Program Files\\Example\\Desk App.exe"};
    auto outside = request;
    outside.executable = L"C:\\Users\\Public\\Example.exe";
    QCOMPARE(startup::addTrustedRunValue(outside, root.get(), {L"C:\\Program Files"}),
             startup::Result::UnsafeExecutable);
    QCOMPARE(startup::addVerifiedRunValue(request, root.get()), startup::Result::Applied);
    auto repeat = request;
    repeat.name = L"NEW ENTRY"; // Имена значений Windows нечувствительны к регистру.
    repeat.executable = L"C:\\Program Files\\Example\\Other.exe";
    QCOMPARE(startup::addVerifiedRunValue(repeat, root.get()), startup::Result::AlreadyExists);

    raw = nullptr;
    QCOMPARE(RegOpenKeyExW(root.get(), L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run", 0,
                           KEY_QUERY_VALUE | KEY_WOW64_64KEY, &raw),
             ERROR_SUCCESS);
    const RegistryKey run(raw, &RegCloseKey);
    wchar_t stored[260]{};
    DWORD size = sizeof(stored);
    QCOMPARE(RegGetValueW(run.get(), nullptr, L"New entry", RRF_RT_REG_SZ, nullptr, stored, &size),
             ERROR_SUCCESS);
    QCOMPARE(QString::fromWCharArray(stored),
             QStringLiteral("\"C:\\Program Files\\Example\\Desk App.exe\""));
    DWORD count = 0;
    QCOMPARE(RegQueryInfoKeyW(run.get(), nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                              &count, nullptr, nullptr, nullptr, nullptr),
             ERROR_SUCCESS);
    QCOMPARE(count, DWORD(1));
}

void SystemStartupRequestTest::preservesStartupApprovalWhenAddingSystemRun()
{
    const TestRegistryTree tree;
    HKEY raw = nullptr;
    QCOMPARE(RegCreateKeyExW(HKEY_CURRENT_USER, tree.path.toStdWString().c_str(), 0, nullptr, 0,
                             KEY_READ | KEY_WRITE, nullptr, &raw, nullptr),
             ERROR_SUCCESS);
    const RegistryKey root(raw, &RegCloseKey);
    raw = nullptr;
    QCOMPARE(RegCreateKeyExW(
                 root.get(),
                 L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run", 0,
                 nullptr, 0, KEY_SET_VALUE | KEY_QUERY_VALUE | KEY_WOW64_64KEY, nullptr, &raw,
                 nullptr),
             ERROR_SUCCESS);
    const RegistryKey approval(raw, &RegCloseKey);
    const BYTE status[] = {3, 0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8};
    QCOMPARE(RegSetValueExW(approval.get(), L"Preserved", 0, REG_BINARY, status, sizeof(status)),
             ERROR_SUCCESS);

    startup::Request outside{startup::Source::Run64, L"Outside", std::wstring(64, L'a'),
                             startup::Action::Add, L"C:\\Users\\Public\\Example.exe"};
    QCOMPARE(startup::addTrustedRunValue(outside, root.get(), {L"C:\\Program Files"}),
             startup::Result::UnsafeExecutable);
    startup::Request missing{startup::Source::Run64, L"Missing", std::wstring(64, L'a'),
                             startup::Action::Add, L"C:\\Program Files\\Missing\\App.exe"};
    QCOMPARE(startup::addTrustedRunValue(missing, root.get(), {L"C:\\Program Files"}),
             startup::Result::Changed);

    const startup::Request request{startup::Source::Run64, L"Preserved", std::wstring(64, L'a'),
                                   startup::Action::Add,
                                   L"C:\\Program Files\\Example\\Desk App.exe"};
    QCOMPARE(startup::addVerifiedRunValue(request, root.get()), startup::Result::Applied);
    BYTE stored[sizeof(status)]{};
    DWORD size = sizeof(stored);
    DWORD type = 0;
    QCOMPARE(RegQueryValueExW(approval.get(), L"Preserved", nullptr, &type, stored, &size),
             ERROR_SUCCESS);
    QCOMPARE(type, DWORD(REG_BINARY));
    QCOMPARE(size, DWORD(sizeof(status)));
    QVERIFY(std::equal(std::begin(stored), std::end(stored), std::begin(status)));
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

void SystemStartupRequestTest::togglesStartupApproval_data()
{
    QTest::addColumn<startup::Source>("source");
    QTest::addColumn<QString>("approvalKey");
    QTest::newRow("run64") << startup::Source::Run64 << QStringLiteral("Run");
    QTest::newRow("run32") << startup::Source::Run32 << QStringLiteral("Run32");
    QTest::newRow("shortcut") << startup::Source::CommonFolder << QStringLiteral("StartupFolder");
}

void SystemStartupRequestTest::togglesStartupApproval()
{
    QFETCH(startup::Source, source);
    QFETCH(QString, approvalKey);
    const TestRegistryTree tree;
    HKEY raw = nullptr;
    QCOMPARE(RegCreateKeyExW(HKEY_CURRENT_USER, tree.path.toStdWString().c_str(), 0, nullptr, 0,
                             KEY_READ | KEY_WRITE, nullptr, &raw, nullptr),
             ERROR_SUCCESS);
    const RegistryKey root(raw, &RegCloseKey);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto folder = QDir::toNativeSeparators(directory.path()).toStdWString();
    startup::Request request{source, L"Example", {}, startup::Action::Disable};
    if (source == startup::Source::CommonFolder) {
        request.name = L"Example.lnk";
        const auto shortcut = directory.filePath(QString::fromStdWString(request.name));
        QVERIFY(writeFile(shortcut, QByteArrayLiteral("example shortcut")));
        request.revision = shortcutRevision(shortcut);
    } else {
        const wchar_t command[] = L"example.exe --original";
        QCOMPARE(RegSetKeyValueW(root.get(), L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run",
                                 request.name.c_str(), REG_SZ, command, sizeof(command)),
                 ERROR_SUCCESS);
        request.revision = startup::registryRevision(REG_SZ, command, sizeof(command));
    }

    QCOMPARE(startup::applyRequest(request, root.get(), folder), startup::Result::Applied);
    const auto disabled = readApproval(root.get(), approvalKey.toStdWString(), request.name);
    QCOMPARE(disabled.size(), 12);
    QCOMPARE(disabled.first(4), QByteArray::fromHex("03000000"));
    QVERIFY(disabled.last(8) != QByteArray(8, '\0'));
    QCOMPARE(startup::applyRequest(request, root.get(), folder), startup::Result::Changed);

    request.action = startup::Action::Enable;
    QCOMPARE(startup::applyRequest(request, root.get(), folder), startup::Result::Applied);
    QCOMPARE(readApproval(root.get(), approvalKey.toStdWString(), request.name),
             QByteArray::fromHex("020000000000000000000000"));
}

void SystemStartupRequestTest::preservesUnsupportedApproval_data()
{
    QTest::addColumn<QByteArray>("state");
    QTest::newRow("truncated") << QByteArray::fromHex("02000000");
    QTest::newRow("oversized") << QByteArray::fromHex("02000000000000000000000001");
    QTest::newRow("reserved-byte") << QByteArray::fromHex("020100000000000000000000");
    QTest::newRow("unknown-status") << QByteArray::fromHex("070000000000000000000000");
}

void SystemStartupRequestTest::preservesUnsupportedApproval()
{
    QFETCH(QByteArray, state);
    const TestRegistryTree tree;
    HKEY raw = nullptr;
    QCOMPARE(RegCreateKeyExW(HKEY_CURRENT_USER, tree.path.toStdWString().c_str(), 0, nullptr, 0,
                             KEY_READ | KEY_WRITE, nullptr, &raw, nullptr),
             ERROR_SUCCESS);
    const RegistryKey root(raw, &RegCloseKey);
    const wchar_t command[] = L"example.exe";
    const startup::Request request{startup::Source::Run64, L"Example",
                                   startup::registryRevision(REG_SZ, command, sizeof(command)),
                                   startup::Action::Disable};
    const wchar_t approval[] =
        L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run";
    QCOMPARE(RegSetKeyValueW(root.get(), L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run",
                             request.name.c_str(), REG_SZ, command, sizeof(command)),
             ERROR_SUCCESS);
    QCOMPARE(RegSetKeyValueW(root.get(), approval, request.name.c_str(), REG_BINARY,
                             state.constData(), static_cast<DWORD>(state.size())),
             ERROR_SUCCESS);

    QCOMPARE(startup::applyRequest(request, root.get(), {}), startup::Result::ReadOnly);
    QCOMPARE(readApproval(root.get(), L"Run", request.name), state);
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
