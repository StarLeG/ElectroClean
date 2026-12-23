// SPDX-License-Identifier: GPL-3.0-or-later

#include "systemstartuprequest.h"
#include "windowsstartupmanager.h"

#include <algorithm>
#include <array>

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QUuid>
#include <QtTest>
#include <qt_windows.h>

using namespace electroclean;

namespace electroclean {
extern StartupChangeResult (*g_systemLaunch)(const systemstartup::Request &);
extern StartupChangeResult (*g_taskStateChange)(const QString &, bool);
} // namespace electroclean

namespace {

LSTATUS writeValue(const QString &key, const QString &name, DWORD type, const void *data,
                   DWORD size)
{
    HKEY handle = nullptr;
    auto result = RegCreateKeyExW(HKEY_CURRENT_USER, key.toStdWString().c_str(), 0, nullptr, 0,
                                  KEY_SET_VALUE, nullptr, &handle, nullptr);
    if (result == ERROR_SUCCESS) {
        result = RegSetValueExW(handle, name.toStdWString().c_str(), 0, type,
                                static_cast<const BYTE *>(data), size);
        RegCloseKey(handle);
    }
    return result;
}

LSTATUS writeCommand(const QString &key, const QString &name, const QString &command,
                     DWORD type = REG_SZ)
{
    const auto value = command.toStdWString();
    const auto bytes = static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t));
    return writeValue(key, name, type, value.c_str(), bytes);
}

bool createFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly);
}

systemstartup::Request g_capturedRequest{};
int g_launchCount = 0;

StartupChangeResult captureSystemLaunch(const systemstartup::Request &request)
{
    g_capturedRequest = request;
    ++g_launchCount;
    return StartupChangeResult::Applied;
}

} // namespace

class WindowsStartupManagerTest : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();
    void readsRegistryAndFolder();
    void readsShellLinkWithoutResolvingIt();
    void honoursCancellationAndSkipsRemoteFolders();
    void togglesRunWithoutChangingItsCommand();
    void togglesFolderWithoutChangingItsShortcut();
    void refusesStaleAndReadOnlyEntries();
    void addsAndRemovesOnlyTheSelectedRunValue();
    void addsShortcutAndDeletesOnlyUnchangedShortcuts();
    void rejectsUnsafeSystemStartupEntriesBeforeElevation();
    void preparesSystemShortcutRequestWithoutElevation();
    void togglesScheduledTaskThroughTaskStateChange();

private:
    QString m_root;
    StartupChangeResult (*m_systemLaunch)(const systemstartup::Request &) = nullptr;
    StartupChangeResult (*m_taskStateChange)(const QString &, bool) = nullptr;
};

void WindowsStartupManagerTest::init()
{
    m_root = QStringLiteral("Software\\ElectroCleanTest\\Startup-") +
             QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_systemLaunch = g_systemLaunch;
    m_taskStateChange = g_taskStateChange;
}

void WindowsStartupManagerTest::cleanup()
{
    g_systemLaunch = m_systemLaunch;
    g_taskStateChange = m_taskStateChange;
    const auto result = RegDeleteTreeW(HKEY_CURRENT_USER, m_root.toStdWString().c_str());
    QVERIFY(result == ERROR_SUCCESS || result == ERROR_FILE_NOT_FOUND);
}

void WindowsStartupManagerTest::readsRegistryAndFolder()
{
    using Scope = WindowsStartupManager::Scope;
    using View = WindowsStartupManager::RegistryView;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QDir root(directory.path());
    QVERIFY(root.mkdir(QStringLiteral("Startup")));
    const QDir folder(root.filePath(QStringLiteral("Startup")));
    const QString existingFile =
        QDir::toNativeSeparators(root.filePath(QStringLiteral("demo tool.exe")));
    QVERIFY(createFile(existingFile));
    QVERIFY(createFile(folder.filePath(QStringLiteral("example.cmd"))));
    QVERIFY(createFile(folder.filePath(QStringLiteral("desktop.ini"))));
    const QString missingFile =
        QDir::toNativeSeparators(root.filePath(QStringLiteral("missing.exe")));
    const QString run = m_root + QStringLiteral("\\Run");
    const QString once = m_root + QStringLiteral("\\RunOnce");
    const QString runApproval = m_root + QStringLiteral("\\ApprovedRun");
    const QString folderApproval = m_root + QStringLiteral("\\ApprovedFolder");
    const QString quotedCommand = u'"' + existingFile + QStringLiteral("\" --demo");
    const QString quotedMissing = u'"' + missingFile + u'"';
    QCOMPARE(writeCommand(run, QStringLiteral("Name\\with/slash"), quotedCommand), ERROR_SUCCESS);
    QCOMPARE(writeCommand(run, {}, quotedMissing), ERROR_SUCCESS);
    QCOMPARE(
        writeCommand(run, QStringLiteral("Remote"), QStringLiteral("\"\\\\host\\share\\a.exe\"")),
        ERROR_SUCCESS);
    QCOMPARE(writeCommand(once, QStringLiteral("Once"),
                          QStringLiteral("%SystemRoot%\\System32\\cmd.exe"), REG_EXPAND_SZ),
             ERROR_SUCCESS);
    const BYTE disabled[12] = {3};
    const BYTE unknown[12] = {10};
    QCOMPARE(writeValue(runApproval, QStringLiteral("Name\\with/slash"), REG_BINARY, disabled,
                        sizeof(disabled)),
             ERROR_SUCCESS);
    QCOMPARE(
        writeValue(runApproval, QStringLiteral("Remote"), REG_BINARY, unknown, sizeof(unknown)),
        ERROR_SUCCESS);
    QCOMPARE(writeValue(folderApproval, QStringLiteral("example.cmd"), REG_BINARY, disabled,
                        sizeof(disabled)),
             ERROR_SUCCESS);
    const DWORD nonCommand = 7;
    QCOMPARE(writeValue(run, QStringLiteral("IgnoredNumber"), REG_DWORD, &nonCommand,
                        sizeof(nonCommand)),
             ERROR_SUCCESS);

    const WindowsStartupManager manager(
        {{Scope::User, StartupSource::Run, run, View::Native, {runApproval}},
         {Scope::User, StartupSource::RunOnce, once, View::Native, {}}},
        {{Scope::User, folder.path(), {folderApproval}}});
    QList<int> progress;
    const auto loaded = manager.load([] { return false; },
                                     [&progress](int done, int total) {
                                         QCOMPARE(total, 3);
                                         progress.append(done);
                                     });
    QCOMPARE(progress, (QList<int>{0, 1, 2, 3}));
    QVERIFY(loaded.incompleteSources.isEmpty());
    QCOMPARE(loaded.entries.size(), 5);
    QMap<QString, StartupEntry> entries;
    for (const auto &entry : loaded.entries)
        entries.insert(entry.name, entry);
    QVERIFY(entries.contains(QStringLiteral("Name\\with/slash")));
    const auto app = entries.value(QStringLiteral("Name\\with/slash"));
    QCOMPARE(app.source, StartupSource::Run);
    QCOMPARE(app.status, StartupStatus::Disabled);
    QCOMPARE(app.target, StartupTarget::Exists);
    QCOMPARE(app.command, quotedCommand);
    QCOMPARE(app.location, QStringLiteral("HKCU\\") + run);
    QVERIFY(entries.contains(QString{}));
    QCOMPARE(entries.value(QString{}).target, StartupTarget::Missing);
    QCOMPARE(entries.value(QStringLiteral("Remote")).status, StartupStatus::Unknown);
    QCOMPARE(entries.value(QStringLiteral("Remote")).target, StartupTarget::Unchecked);
    const auto oneTime = entries.value(QStringLiteral("Once"));
    QCOMPARE(oneTime.source, StartupSource::RunOnce);
    QCOMPARE(oneTime.status, StartupStatus::Enabled);
    QCOMPARE(oneTime.command, QStringLiteral("%SystemRoot%\\System32\\cmd.exe"));
    QCOMPARE(oneTime.target, StartupTarget::Exists);
    const auto inFolder = entries.value(QStringLiteral("example.cmd"));
    QCOMPARE(inFolder.source, StartupSource::Folder);
    QCOMPARE(inFolder.status, StartupStatus::Disabled);
    QCOMPARE(inFolder.target, StartupTarget::Exists);
}

void WindowsStartupManagerTest::readsShellLinkWithoutResolvingIt()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QDir root(directory.path());
    QVERIFY(root.mkdir(QStringLiteral("Startup")));
    const QString folder = root.filePath(QStringLiteral("Startup"));
    const QString target = root.filePath(QStringLiteral("test app.exe"));
    const QString shortcut = QDir(folder).filePath(QStringLiteral("test app.lnk"));
    QVERIFY(createFile(target));
    QVERIFY(QFile::link(target, shortcut));

    const WindowsStartupManager manager({}, {{WindowsStartupManager::Scope::User, folder, {}}});
    const auto read = [&manager] { return manager.load([] { return false; }, [](int, int) {}); };
    const auto first = read();
    QVERIFY(first.incompleteSources.isEmpty());
    QCOMPARE(first.entries.size(), 1);
    QCOMPARE(first.entries.first().name, QStringLiteral("test app.lnk"));
    QCOMPARE(first.entries.first().command, u'"' + QDir::toNativeSeparators(target) + u'"');
    QCOMPARE(first.entries.first().target, StartupTarget::Exists);

    QVERIFY(QFile::remove(target));
    const auto second = read();
    QCOMPARE(second.entries.size(), 1);
    QCOMPARE(second.entries.first().target, StartupTarget::Missing);
}

void WindowsStartupManagerTest::honoursCancellationAndSkipsRemoteFolders()
{
    const QString remotePath = QStringLiteral("\\\\host\\share\\Startup");
    const WindowsStartupManager manager({}, {{WindowsStartupManager::Scope::User, remotePath, {}}});
    const auto skipped = manager.load([] { return false; }, [](int, int) {});
    QVERIFY(skipped.entries.isEmpty());
    QCOMPARE(skipped.incompleteSources, QStringList{remotePath});
    const auto cancelled =
        manager.load([] { return true; }, [](int done, int) { QCOMPARE(done, 0); });
    QVERIFY(cancelled.entries.isEmpty());
    QVERIFY(cancelled.incompleteSources.isEmpty());
}

void WindowsStartupManagerTest::togglesRunWithoutChangingItsCommand()
{
    using Scope = WindowsStartupManager::Scope;
    using View = WindowsStartupManager::RegistryView;
    const QString run = m_root + QStringLiteral("\\Run");
    const QString approval = m_root + QStringLiteral("\\ApprovedRun");
    const QString name = QStringLiteral("Example\\App");
    const QString command = QStringLiteral("%SystemRoot%\\System32\\cmd.exe /c exit");
    QCOMPARE(writeCommand(run, name, command, REG_EXPAND_SZ), ERROR_SUCCESS);
    const WindowsStartupManager manager(
        {{Scope::User, StartupSource::Run, run, View::Native, {approval}}}, {});
    const auto read = [&manager] {
        return manager.load([] { return false; }, [](int, int) {}).entries.value(0);
    };
    const auto original = read();
    QVERIFY(original.canToggle);
    QCOMPARE(original.status, StartupStatus::Enabled);
    QCOMPARE(manager.setEnabled(original, false), StartupChangeResult::Applied);
    const auto disabled = read();
    QCOMPARE(disabled.status, StartupStatus::Disabled);
    QCOMPARE(disabled.command, command);
    QCOMPARE(disabled.revision, original.revision);

    std::array<BYTE, 12> data{};
    DWORD size = static_cast<DWORD>(data.size());
    QCOMPARE(RegGetValueW(HKEY_CURRENT_USER, approval.toStdWString().c_str(),
                          name.toStdWString().c_str(), RRF_RT_REG_BINARY, nullptr, data.data(),
                          &size),
             ERROR_SUCCESS);
    QCOMPARE(size, DWORD(12));
    QCOMPARE(data.front(), BYTE(3));
    QVERIFY(std::any_of(data.cbegin() + 4, data.cend(), [](BYTE value) { return value != 0; }));
    QCOMPARE(manager.setEnabled(disabled, true), StartupChangeResult::Applied);
    const auto enabled = read();
    QCOMPARE(enabled.status, StartupStatus::Enabled);
    QCOMPARE(enabled.command, command);
    QCOMPARE(enabled.revision, original.revision);
    size = static_cast<DWORD>(data.size());
    QCOMPARE(RegGetValueW(HKEY_CURRENT_USER, approval.toStdWString().c_str(),
                          name.toStdWString().c_str(), RRF_RT_REG_BINARY, nullptr, data.data(),
                          &size),
             ERROR_SUCCESS);
    QCOMPARE(data, (std::array<BYTE, 12>{2}));
}

void WindowsStartupManagerTest::togglesFolderWithoutChangingItsShortcut()
{
    using Scope = WindowsStartupManager::Scope;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QDir root(directory.path());
    QVERIFY(root.mkdir(QStringLiteral("Startup")));
    const QString folder = root.filePath(QStringLiteral("Startup"));
    const QString target = root.filePath(QStringLiteral("target.exe"));
    const QString shortcut = QDir(folder).filePath(QStringLiteral("Example.lnk"));
    QVERIFY(createFile(target));
    QVERIFY(QFile::link(target, shortcut));
    QFile file(shortcut);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray originalContents = file.readAll();
    file.close();
    QVERIFY(!originalContents.isEmpty());

    const QString approval = m_root + QStringLiteral("\\ApprovedFolder");
    const WindowsStartupManager manager({}, {{Scope::User, folder, {approval}}});
    const auto read = [&manager] {
        return manager.load([] { return false; }, [](int, int) {}).entries.value(0);
    };
    const auto original = read();
    QVERIFY(original.canToggle);
    QCOMPARE(manager.setEnabled(original, false), StartupChangeResult::Applied);
    const auto disabled = read();
    QCOMPARE(disabled.status, StartupStatus::Disabled);
    QCOMPARE(manager.setEnabled(disabled, true), StartupChangeResult::Applied);
    const auto enabled = read();
    QCOMPARE(enabled.status, StartupStatus::Enabled);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), originalContents);
    file.close();
    QVERIFY(QFile::remove(shortcut));
    QCOMPARE(manager.setEnabled(enabled, false), StartupChangeResult::Changed);
}

void WindowsStartupManagerTest::refusesStaleAndReadOnlyEntries()
{
    using Scope = WindowsStartupManager::Scope;
    using View = WindowsStartupManager::RegistryView;
    const QString run = m_root + QStringLiteral("\\Run");
    const QString once = m_root + QStringLiteral("\\RunOnce");
    const QString approval = m_root + QStringLiteral("\\ApprovedRun");
    const QString name = QStringLiteral("Example");
    const QString command = QStringLiteral("cmd.exe /c exit");
    QCOMPARE(writeCommand(run, name, command), ERROR_SUCCESS);
    QCOMPARE(writeCommand(once, name, command), ERROR_SUCCESS);
    const WindowsStartupManager manager(
        {{Scope::User, StartupSource::Run, run, View::Native, {approval}},
         {Scope::User, StartupSource::RunOnce, once, View::Native, {}}},
        {});
    const auto read = [&manager] {
        return manager.load([] { return false; }, [](int, int) {}).entries;
    };
    const auto entries = read();
    QCOMPARE(entries.size(), 2);
    const auto original = entries.at(0);
    QVERIFY(original.canToggle);
    auto oneTime = entries.at(1);
    QVERIFY(!oneTime.canToggle);
    oneTime.canToggle = true;
    QCOMPARE(manager.setEnabled(oneTime, false), StartupChangeResult::ReadOnly);
    auto forged = original;
    forged.location.replace(0, 4, QStringLiteral("HKLM"));
    QCOMPARE(manager.setEnabled(forged, false), StartupChangeResult::ReadOnly);

    QCOMPARE(writeCommand(run, name, QStringLiteral("cmd.exe /c ver")), ERROR_SUCCESS);
    QCOMPARE(manager.setEnabled(original, false), StartupChangeResult::Changed);
    QCOMPARE(read().first().status, StartupStatus::Enabled);
    QCOMPARE(writeCommand(run, name, command), ERROR_SUCCESS);
    const BYTE otherState[12] = {7};
    QCOMPARE(writeValue(approval, name, REG_BINARY, otherState, sizeof(otherState)), ERROR_SUCCESS);
    QCOMPARE(manager.setEnabled(original, false), StartupChangeResult::Changed);
    const auto disabled = read().first();
    QVERIFY(!disabled.canToggle);
    QCOMPARE(disabled.status, StartupStatus::Disabled);
    QCOMPARE(manager.setEnabled(disabled, true), StartupChangeResult::ReadOnly);
}

void WindowsStartupManagerTest::addsAndRemovesOnlyTheSelectedRunValue()
{
    using Scope = WindowsStartupManager::Scope;
    using View = WindowsStartupManager::RegistryView;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString target = QDir(directory.path()).filePath(QStringLiteral("sample app.exe"));
    QVERIFY(createFile(target));
    const QString run = m_root + QStringLiteral("\\Run");
    const QString approval = m_root + QStringLiteral("\\ApprovedRun");
    const QString neighbor = QStringLiteral("Neighbor");
    const QString neighborCommand = QStringLiteral("other.exe");
    QCOMPARE(writeCommand(run, neighbor, neighborCommand), ERROR_SUCCESS);
    const WindowsStartupManager manager(
        {{Scope::User, StartupSource::Run, run, View::Native, {approval}}}, {});
    NewStartupEntry draft{QStringLiteral("Test App"), target,
                          QStringLiteral("--name \"two words\""), StartupSource::Run};
    QCOMPARE(manager.add(draft), StartupChangeResult::Applied);
    const auto find = [&manager](const QString &name) {
        const auto snapshot = manager.load([] { return false; }, [](int, int) {});
        for (const auto &entry : snapshot.entries) {
            if (entry.name == name)
                return entry;
        }
        return StartupEntry{};
    };
    const auto original = find(draft.name);
    QVERIFY(original.canRemove);
    QCOMPARE(original.command,
             QString(u'"' + QDir::toNativeSeparators(target) + u'"' + u' ' + draft.arguments));
    auto duplicate = draft;
    duplicate.name = draft.name.toUpper();
    duplicate.arguments = QStringLiteral("--replacement");
    QCOMPARE(manager.add(duplicate), StartupChangeResult::AlreadyExists);
    QCOMPARE(find(draft.name).command, original.command);
    draft.name = QStringLiteral("Too long");
    draft.arguments = QString(260, u'x');
    QCOMPARE(manager.add(draft), StartupChangeResult::InvalidInput);
    QVERIFY(find(draft.name).name.isEmpty());

    QCOMPARE(manager.remove(original, StartupRemovalMode::DryRun), StartupChangeResult::Planned);
    QCOMPARE(find(original.name).command, original.command);
    const QString changedCommand = QStringLiteral("other.exe --changed");
    QCOMPARE(writeCommand(run, original.name, changedCommand), ERROR_SUCCESS);
    QCOMPARE(manager.remove(original, StartupRemovalMode::Apply), StartupChangeResult::Changed);
    const auto updated = find(original.name);
    QCOMPARE(updated.command, changedCommand);
    QCOMPARE(manager.remove(updated, StartupRemovalMode::Apply), StartupChangeResult::Applied);
    QVERIFY(find(original.name).name.isEmpty());
    QCOMPARE(find(neighbor).command, neighborCommand);
    QVERIFY(QFile::exists(target));
}

void WindowsStartupManagerTest::addsShortcutAndDeletesOnlyUnchangedShortcuts()
{
    using Scope = WindowsStartupManager::Scope;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QDir root(directory.path());
    QVERIFY(root.mkdir(QStringLiteral("Startup")));
    const QString folder = root.filePath(QStringLiteral("Startup"));
    const QString target = QDir(folder).filePath(QStringLiteral("original.exe"));
    QVERIFY(createFile(target));
    const QString approval = m_root + QStringLiteral("\\ApprovedFolder");
    const WindowsStartupManager manager({}, {{Scope::User, folder, {approval}}});
    NewStartupEntry draft{QStringLiteral("My App"), target, QStringLiteral("--demo \"two words\""),
                          StartupSource::Folder};
    QCOMPARE(manager.add(draft), StartupChangeResult::Applied);
    const auto find = [&manager](const QString &name) {
        const auto snapshot = manager.load([] { return false; }, [](int, int) {});
        for (const auto &entry : snapshot.entries) {
            if (entry.name == name)
                return entry;
        }
        return StartupEntry{};
    };
    const QString shortcutName = QStringLiteral("My App.lnk");
    const auto original = find(shortcutName);
    QVERIFY(original.canRemove);
    QCOMPARE(original.command,
             QString(u'"' + QDir::toNativeSeparators(target) + u'"' + u' ' + draft.arguments));
    QCOMPARE(manager.add(draft), StartupChangeResult::AlreadyExists);
    QCOMPARE(find(shortcutName).revision, original.revision);
    draft.name = QStringLiteral("..\\outside");
    QCOMPARE(manager.add(draft), StartupChangeResult::InvalidInput);
    QVERIFY(!QFile::exists(root.filePath(QStringLiteral("outside.lnk"))));

    auto executable = find(QStringLiteral("original.exe"));
    QVERIFY(!executable.name.isEmpty());
    QVERIFY(!executable.canRemove);
    executable.canRemove = true;
    QCOMPARE(manager.remove(executable, StartupRemovalMode::Apply), StartupChangeResult::ReadOnly);
    QCOMPARE(manager.remove(original, StartupRemovalMode::DryRun), StartupChangeResult::Planned);
    QFile shortcut(original.location);
    QVERIFY(shortcut.exists());
    QVERIFY(shortcut.open(QIODevice::WriteOnly | QIODevice::Append));
    QCOMPARE(shortcut.write("changed"), qint64(7));
    shortcut.close();
    QCOMPARE(manager.remove(original, StartupRemovalMode::Apply), StartupChangeResult::Changed);
    QVERIFY(shortcut.exists());
    QCOMPARE(manager.remove(find(shortcutName), StartupRemovalMode::Apply),
             StartupChangeResult::Applied);
    QVERIFY(!shortcut.exists());
    QVERIFY(QFile::exists(target));
}

void WindowsStartupManagerTest::rejectsUnsafeSystemStartupEntriesBeforeElevation()
{
    WindowsStartupManager manager;
    NewStartupEntry invalid{QString{}, QString{}, QString{}, StartupSource::Run, true};
    QCOMPARE(manager.add(invalid), StartupChangeResult::InvalidInput);
    invalid.name = QStringLiteral("System");
    invalid.arguments = QStringLiteral("--argument");
    invalid.executable = QStringLiteral("C:/Program Files/Example/App.exe");
    QCOMPARE(manager.add(invalid), StartupChangeResult::InvalidInput);

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString outside = QDir(directory.path()).filePath(QStringLiteral("App.exe"));
    QVERIFY(createFile(outside));
    NewStartupEntry entry{QStringLiteral("System"), outside, QString{}, StartupSource::Run, true};
    QCOMPARE(manager.add(entry), StartupChangeResult::UnsafeExecutable);
    entry.executable =
        QStringLiteral("C:/Program Files/") + QString(260, u'A') + QStringLiteral(".exe");
    QCOMPARE(manager.add(entry), StartupChangeResult::UnsafeExecutable);
}

void WindowsStartupManagerTest::preparesSystemShortcutRequestWithoutElevation()
{
    WindowsStartupManager denied({}, {});
    NewStartupEntry shortcut{QStringLiteral("Example"), QString{}, QStringLiteral("--safe"),
                             StartupSource::Folder, true};
    QCOMPARE(denied.add(shortcut), StartupChangeResult::ReadOnly);

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString executable = QDir(directory.path()).filePath(QStringLiteral("App.exe"));
    QVERIFY(createFile(executable));
    shortcut.executable = executable;
    g_launchCount = 0;
    g_systemLaunch = &captureSystemLaunch;
    WindowsStartupManager manager;
    QCOMPARE(manager.add(shortcut), StartupChangeResult::Applied);
    QCOMPARE(g_launchCount, 1);
    QCOMPARE(g_capturedRequest.source, systemstartup::Source::CommonFolder);
    QCOMPARE(QString::fromStdWString(g_capturedRequest.name), QStringLiteral("Example"));
    QCOMPARE(QString::fromStdWString(g_capturedRequest.executable),
             QDir::toNativeSeparators(executable));
    QCOMPARE(QString::fromStdWString(g_capturedRequest.arguments), QStringLiteral("--safe"));
    QCOMPARE(g_capturedRequest.action, systemstartup::Action::Add);

    shortcut.executable = QDir(directory.path()).filePath(QStringLiteral("App.cmd"));
    QVERIFY(createFile(shortcut.executable));
    QCOMPARE(manager.add(shortcut), StartupChangeResult::InvalidInput);
    shortcut.executable = executable;
    shortcut.arguments = QStringLiteral("--broken\nline");
    QCOMPARE(manager.add(shortcut), StartupChangeResult::InvalidInput);
    QCOMPARE(g_launchCount, 1);
}

namespace {

QString g_taskPath;
bool g_taskEnabled = false;
int g_taskChangeCount = 0;

StartupChangeResult captureTaskStateChange(const QString &path, bool enabled)
{
    g_taskPath = path;
    g_taskEnabled = enabled;
    ++g_taskChangeCount;
    return StartupChangeResult::Applied;
}

} // namespace

void WindowsStartupManagerTest::togglesScheduledTaskThroughTaskStateChange()
{
    g_taskChangeCount = 0;
    g_launchCount = 0;
    g_taskStateChange = &captureTaskStateChange;
    WindowsStartupManager manager;
    StartupEntry task{QStringLiteral("Desk logon"),
                      QString{},
                      QStringLiteral("\\Example\\Desk logon"),
                      StartupSource::ScheduledTask,
                      StartupStatus::Enabled,
                      StartupTarget::Unchecked,
                      true,
                      {},
                      false,
                      {},
                      true};
    QCOMPARE(manager.setEnabled(task, false), StartupChangeResult::Applied);
    QCOMPARE(g_taskChangeCount, 1);
    QCOMPARE(g_launchCount, 0);
    QCOMPARE(g_taskPath, QStringLiteral("\\Example\\Desk logon"));
    QCOMPARE(g_taskEnabled, false);

    task.canToggle = false;
    QCOMPARE(manager.setEnabled(task, false), StartupChangeResult::ReadOnly);
    task.canToggle = true;
    task.status = StartupStatus::Unknown;
    QCOMPARE(manager.setEnabled(task, false), StartupChangeResult::ReadOnly);
    QCOMPARE(g_taskChangeCount, 1);
}

QTEST_GUILESS_MAIN(WindowsStartupManagerTest)
#include "tst_windowsstartupmanager.moc"
